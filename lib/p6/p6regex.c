/** \file lib/p6/p6regex.c
  Raku regexes on PCRE2 (core/regex.c): the Raku syntax of a regex literal is translated to a PCRE pattern
  when the literal is evaluated (p6_regexp), named regexes (`my regex name { .. }`, also token and rule) when
  they are declared (p6_rx_decl). Included by libp6.c.

  Translated: whitespace and # comments are insignificant (`:s` / rule: whitespace is \s*), alphanumerics
  are literal, any other character must be escaped or quoted ('..', ".."), `.` matches any character, `^ $`
  the string ends, `^^ $$` line ends, `\N \T \R \x[41]` and the usual escapes, `[ ]` groups, `( )` captures,
  `| ||` alternatives, `* + ?` with `? ! :` modifiers, `** N`, `** N..M`, `** N..*`, `% sep` / `%% sep`
  separators, `<[a..z]>` `<-[..]>` `<+alpha -[x]>` classes, `<:L>` Unicode properties, `<alpha> <digit>
  <alnum> <upper> <lower> <space> <punct> <xdigit> <ident> <ws> <wb> ..` (`<.name>` does not capture),
  `<?before X> <!before X> <?after X> <!after X>`, `<?> <!>`, `<( )>`, `<< >> « »`, `$<name>=...` named
  captures, `<name>` of a named regex, `~` goals, `:i :s :r` adverbs, `{ code }` blocks are skipped.
  Not: variable interpolation (`$x`, `<$x>`, `<@a>`), `<{ code }>`, `&` conjunctions, `:ex :ov`, `:sym<>`.

  Captures: each PCRE group the translation makes is recorded as (parent group, key): the key is the
  positional index of a ( ) capture inside its parent (Raku numbers captures per nesting level) or the name
  of a named capture; groups made only for the translation have the key nil. After a match p6_rx_match
  builds `$/` from them: a table with "$text", "$from", "$to", integer keys for the positional captures and
  the names, each a table of the same form. */

typedef struct { char *b; size_t n, cap; } p6rx_buf;
typedef struct {
  const char *s;
  size_t i, n;
  int sigspace, depth;
  Potion *P;
  PN groups;         /* (parent, key) per PCRE group, in PCRE group order */
  int cur;           /* the capture group the parsing is inside, 0 the whole match */
  int npos[64];      /* the next positional index inside capture group g (g < 64) */
  int ngroups;
  const char *self;  /* the name of the regex being declared: <self> recurses */
} p6rx_in;

static PN p6_rx_named;  /* name -> (PCRE text, groups) of the declared regexes */

static void rb_put(p6rx_buf *o, const char *s, size_t n) {
  if (o->n + n + 1 > o->cap) {
    size_t c = o->cap ? o->cap * 2 : 64;
    char *nb;
    while (c < o->n + n + 1) c *= 2;
    nb = realloc(o->b, c);
    if (!nb) potion_allocation_error();
    o->b = nb;
    o->cap = c;
  }
  memcpy(o->b + o->n, s, n);
  o->n += n;
  o->b[o->n] = 0;
}
static void rb_s(p6rx_buf *o, const char *s) { rb_put(o, s, strlen(s)); }
static void rb_c(p6rx_buf *o, char c) { rb_put(o, &c, 1); }
static void rb_buf(p6rx_buf *o, p6rx_buf *t) { if (t->n) rb_put(o, t->b, t->n); }
static void rb_free(p6rx_buf *t) { free(t->b); t->b = NULL; t->n = t->cap = 0; }

static int rx_at(p6rx_in *in, size_t k) { return in->i + k < in->n ? (unsigned char)in->s[in->i + k] : 0; }
static int rx_word(int c) { return isalnum(c) || c == '_' || c >= 0x80; }

/* whitespace and comments; 1 if there was any */
static int rx_ws(p6rx_in *in) {
  int any = 0;
  for (;;) {
    int c = rx_at(in, 0);
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { in->i++; any = 1; }
    else if (c == '#') { while (in->i < in->n && in->s[in->i] != '\n') in->i++; any = 1; }
    else return any;
  }
}

/* a new PCRE capture group of key (a positional index, a name, or nil for a group of the translation) */
static int rx_group(p6rx_in *in, PN key) {
  Potion *P = in->P;
  in->groups = PN_PUSH(in->groups, PN_PUSH(PN_TUP(PN_NUM(in->cur)), key));
  return ++in->ngroups;
}
static PN rx_nextpos(p6rx_in *in) { int g = in->cur < 64 ? in->cur : 63; return PN_NUM(in->npos[g]++); }

/* a literal character for PCRE (outside a class) */
static void rx_lit(p6rx_buf *o, const char *s, size_t n) {
  size_t k;
  for (k = 0; k < n; k++) {
    unsigned char c = (unsigned char)s[k];
    if (c < 0x80 && !isalnum(c) && c != '_' && c != ' ') rb_c(o, '\\');
    if (c == ' ') { rb_s(o, "\\x20"); continue; }
    rb_c(o, (char)c);
  }
}
/* the length of the UTF-8 character at s */
static size_t rx_u8len(const char *s, size_t max) {
  unsigned char c = (unsigned char)s[0];
  size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
  return n > max ? max : n;
}

static int rx_alt(p6rx_in *in, p6rx_buf *o, int term);

/* \x[41], \c[..]: the bracketed code */
static void rx_esc(p6rx_in *in, p6rx_buf *o, int inclass) {
  int c = rx_at(in, 1);
  in->i += 2;
  switch (c) {
  case 'N': rb_s(o, inclass ? "" : "[^\\n]"); return;
  case 'T': rb_s(o, inclass ? "" : "[^\\t]"); return;
  case 'R': rb_s(o, inclass ? "" : "[^\\r]"); return;
  case 'n': rb_s(o, inclass ? "\\n" : "(?:\\r\\n|\\n|\\r)"); return;
  case 'x': case 'X': case 'o': case 'O':
    if (rx_at(in, 0) == '[') {
      size_t st = ++in->i;
      while (in->i < in->n && in->s[in->i] != ']') in->i++;
      if (c == 'X' || c == 'O') rb_s(o, inclass ? "" : "[^"); /* \X[41]: not that character */
      rb_s(o, c == 'x' || c == 'X' ? "\\x{" : "\\o{");
      rb_put(o, in->s + st, in->i - st);
      rb_c(o, '}');
      if ((c == 'X' || c == 'O') && !inclass) rb_c(o, ']');
      if (in->i < in->n) in->i++;
      return;
    }
    break;
  case 'c':
    if (rx_at(in, 0) == '[') { /* \c[NAME]: not supported, a character that never matches */
      while (in->i < in->n && in->s[in->i] != ']') in->i++;
      if (in->i < in->n) in->i++;
      rb_s(o, inclass ? "" : "(?!)");
      return;
    }
    break;
  case 0: return;
  }
  if (isalnum(c) && !strchr("dDwWsShHvVtrefe0", c)) { rb_c(o, (char)c); return; } /* \K, \Q .. are no Raku escapes */
  rb_c(o, '\\');
  rb_c(o, (char)c);
}

/* the body of [..] in <[..]>, up to the ], as a PCRE class body */
static void rx_class(p6rx_in *in, p6rx_buf *o) {
  while (in->i < in->n && in->s[in->i] != ']') {
    int c = rx_at(in, 0);
    if (c == ' ' || c == '\t' || c == '\n') { in->i++; continue; }
    if (c == '#') { while (in->i < in->n && in->s[in->i] != '\n') in->i++; continue; }
    if (c == '.' && rx_at(in, 1) == '.') { rb_c(o, '-'); in->i += 2; continue; }
    if (c == '\\') { rx_esc(in, o, 1); continue; }
    {
      size_t l = rx_u8len(in->s + in->i, in->n - in->i);
      if (l == 1 && strchr("[]^-\\", c)) rb_c(o, '\\');
      rb_put(o, in->s + in->i, l);
      in->i += l;
    }
  }
  if (in->i < in->n) in->i++;
}

static const char *rx_builtin(const char *nm, size_t l) {
  static const struct { const char *n, *p; } b[] = {
    { "alpha", "[\\p{L}_]" }, { "upper", "\\p{Lu}" }, { "lower", "\\p{Ll}" }, { "digit", "\\p{Nd}" },
    { "xdigit", "[0-9A-Fa-f]" }, { "alnum", "[\\p{L}\\p{Nd}_]" }, { "space", "\\s" }, { "blank", "\\h" },
    { "cntrl", "\\p{Cc}" }, { "punct", "\\p{P}" }, { "graph", "[^\\s\\p{C}]" }, { "print", "[^\\p{C}]" },
    { "ident", "[\\p{L}_][\\p{L}\\p{Nd}_]*" }, { "ws", "(?!(?<=\\w)(?=\\w))\\s*" },
    { "wb", "\\b" }, { "ww", "(?<=\\w)(?=\\w)" }, { "null", "" }, { "fail", "(?!)" }, { "word", "\\w" },
    { 0, 0 } };
  int k;
  for (k = 0; b[k].n; k++) if (strlen(b[k].n) == l && !memcmp(b[k].n, nm, l)) return b[k].p;
  return NULL;
}

/* a class combination after <: [..], -[..], +alpha, :L .. up to the > */
static void rx_combo(p6rx_in *in, p6rx_buf *o) {
  p6rx_buf pos = { 0 }, neg = { 0 };
  int npos = 0, nneg = 0, first = 1, firstneg = 0;
  for (;;) {
    int sign = '+';
    p6rx_buf one = { 0 };
    rx_ws(in);
    if (rx_at(in, 0) == '>' || in->i >= in->n) break;
    if (rx_at(in, 0) == '+' || rx_at(in, 0) == '-') { sign = rx_at(in, 0); in->i++; rx_ws(in); }
    if (first) { firstneg = sign == '-'; first = 0; }
    if (rx_at(in, 0) == '[') {
      in->i++;
      rb_c(&one, '[');
      rx_class(in, &one);
      rb_c(&one, ']');
    } else if (rx_at(in, 0) == ':') { /* <:L>, <:!L>, <:Letter> */
      int not = 0;
      size_t st;
      in->i++;
      if (rx_at(in, 0) == '!') { not = 1; in->i++; }
      st = in->i;
      while (in->i < in->n && rx_word(rx_at(in, 0))) in->i++;
      rb_s(&one, not ? "\\P{" : "\\p{");
      rb_put(&one, in->s + st, in->i - st);
      rb_c(&one, '}');
    } else if (rx_word(rx_at(in, 0))) {
      size_t st = in->i;
      const char *b;
      while (in->i < in->n && rx_word(rx_at(in, 0))) in->i++;
      b = rx_builtin(in->s + st, in->i - st);
      rb_s(&one, b ? b : "(?!)");
    } else { in->i++; rb_free(&one); continue; }
    if (sign == '-') { if (nneg++) rb_c(&neg, '|'); rb_buf(&neg, &one); }
    else { if (npos++) rb_c(&pos, '|'); rb_buf(&pos, &one); }
    rb_free(&one);
  }
  if (in->i < in->n) in->i++; /* > */
  if (!npos) { rb_s(&pos, "[\\s\\S]"); npos = 1; (void)firstneg; }
  rb_s(o, "(?:");
  if (nneg) { rb_s(o, "(?!"); rb_buf(o, &neg); rb_c(o, ')'); }
  if (npos > 1) { rb_s(o, "(?:"); rb_buf(o, &pos); rb_c(o, ')'); } else rb_buf(o, &pos);
  rb_c(o, ')');
  rb_free(&pos);
  rb_free(&neg);
}

/* a named regex or builtin as an atom; cap: capture it under its name */
static void rx_call(p6rx_in *in, p6rx_buf *o, const char *nm, size_t l, int cap, int look) {
  Potion *P = in->P;
  const char *b = rx_builtin(nm, l);
  PN name = PN_STRN((char *)nm, l), d = PN_IS_TABLE(p6_rx_named) ? potion_table_at(in->P, PN_NIL, p6_rx_named, name) : PN_NIL;
  if (look) rb_s(o, look > 0 ? "(?=" : "(?!");
  if (in->self && strlen(in->self) == l && !memcmp(in->self, nm, l)) { /* <self>: recursion into the regex itself */
    rb_s(o, "(?R)");
  } else if (d != PN_NIL) {
    if (cap && !look) {
      int g = rx_group(in, name), save = in->cur;
      PN sub = PN_TUPLE_AT(d, 1);
      PN_SIZE k;
      in->cur = g;
      rb_s(o, "(");
      /* its groups are nested in this one: renumbered after the groups made so far */
      for (k = 0; k < PN_TUPLE_LEN(sub); k++) {
        PN e = PN_TUPLE_AT(sub, k);
        long par = PN_INT(PN_TUPLE_AT(e, 0));
        in->groups = PN_PUSH(in->groups, PN_PUSH(PN_TUP(PN_NUM(par ? par + g : g)), PN_TUPLE_AT(e, 1)));
      }
      in->ngroups += (int)PN_TUPLE_LEN(sub);
      rb_s(o, PN_STR_PTR(PN_TUPLE_AT(d, 0)));
      rb_c(o, ')');
      in->cur = save;
    } else {
      /* not captured: its own groups still count in PCRE, keep them as groups of the translation */
      PN sub = PN_TUPLE_AT(d, 1);
      PN_SIZE k;
      for (k = 0; k < PN_TUPLE_LEN(sub); k++) rx_group(in, PN_NIL);
      rb_s(o, "(?:");
      rb_s(o, PN_STR_PTR(PN_TUPLE_AT(d, 0)));
      rb_c(o, ')');
    }
  } else if (b) {
    if (cap && !look) { rx_group(in, name); rb_c(o, '('); rb_s(o, b); rb_c(o, ')'); }
    else { rb_s(o, "(?:"); rb_s(o, b); rb_c(o, ')'); }
  } else rb_s(o, "(?!)"); /* an unknown rule */
  if (look) rb_c(o, ')');
}

/* the atom after < (the < is consumed) */
static void rx_angle(p6rx_in *in, p6rx_buf *o) {
  Potion *P = in->P;
  int c = rx_at(in, 0), look = 0, cap = 1;
  size_t st;
  if (c == '[' || c == '-' || c == '+' || c == ':') { rx_combo(in, o); return; }
  if (c == '(') { in->i++; rb_s(o, "\\K"); return; }                     /* <( */
  if (c == '<') { in->i++; while (rx_at(in, 0) == '<') in->i++; if (rx_at(in, 0) == '>') in->i++; rb_s(o, "\\b"); return; }
  if (c == '?' && rx_at(in, 1) == '>') { in->i += 2; return; }           /* <?> */
  if (c == '!' && rx_at(in, 1) == '>') { in->i += 2; rb_s(o, "(?!)"); return; }
  if (c == '~' && rx_at(in, 1) == '~') { in->i += 2; while (in->i < in->n && in->s[in->i] != '>') in->i++; in->i++; rb_s(o, "(?R)"); return; }
  if (c == '?') { look = 1; cap = 0; in->i++; }
  else if (c == '!') { look = -1; cap = 0; in->i++; }
  else if (c == '.') { cap = 0; in->i++; }
  c = rx_at(in, 0);
  if (c == '[' || c == '-' || c == '+' || c == ':') { /* <?[..]> <![..]> */
    if (look) rb_s(o, look > 0 ? "(?=" : "(?!");
    rx_combo(in, o);
    if (look) rb_c(o, ')');
    return;
  }
  if (!rx_word(c)) { /* <{..}>, <$x>, <@a>, <&f>: not supported */
    int d = 1;
    while (in->i < in->n && d) { if (in->s[in->i] == '<') d++; else if (in->s[in->i] == '>') d--; in->i++; }
    rb_s(o, "(?!)");
    return;
  }
  st = in->i;
  while (in->i < in->n && (rx_word(rx_at(in, 0)) || (rx_at(in, 0) == '-' && rx_word(rx_at(in, 1))))) in->i++;
  {
    const char *nm = in->s + st;
    size_t l = in->i - st;
    if ((l == 6 && !memcmp(nm, "before", 6)) || (l == 5 && !memcmp(nm, "after", 5))) {
      int after = l == 5;
      rx_ws(in);
      rb_s(o, after ? (look < 0 ? "(?<!" : "(?<=") : (look < 0 ? "(?!" : "(?="));
      rx_alt(in, o, '>');
      rb_c(o, ')');
      if (rx_at(in, 0) == '>') in->i++;
      return;
    }
    if (rx_at(in, 0) == '=') { /* <name=other>: other captured as name */
      size_t s2 = ++in->i;
      int g;
      while (in->i < in->n && (rx_word(rx_at(in, 0)) || rx_at(in, 0) == '.')) in->i++;
      g = rx_group(in, PN_STRN((char *)nm, l));
      (void)g;
      rb_c(o, '(');
      rx_call(in, o, in->s + s2 + (in->s[s2] == '.'), in->i - s2 - (in->s[s2] == '.'), 0, 0);
      rb_c(o, ')');
    } else rx_call(in, o, nm, l, cap, look);
    /* <name(args)> / <name: args>: the arguments are dropped */
    if (rx_at(in, 0) == '(') { int d = 0; do { if (in->s[in->i] == '(') d++; else if (in->s[in->i] == ')') d--; in->i++; } while (in->i < in->n && d); }
    while (in->i < in->n && in->s[in->i] != '>') in->i++;
    if (in->i < in->n) in->i++;
  }
}

/* one atom into o; 0 when there is none at the input position */
static int rx_atom(p6rx_in *in, p6rx_buf *o) {
  Potion *P = in->P;
  int c = rx_at(in, 0);
  if (!c) return 0;
  if (c == '\\') { rx_esc(in, o, 0); return 1; }
  if (c == '\'' || c == '"') { /* a quoted literal */
    int q = c;
    in->i++;
    rb_s(o, "(?:");
    while (in->i < in->n && in->s[in->i] != q) {
      if (in->s[in->i] == '\\' && in->i + 1 < in->n) { rx_lit(o, in->s + in->i + 1, 1); in->i += 2; continue; }
      { size_t l = rx_u8len(in->s + in->i, in->n - in->i); rx_lit(o, in->s + in->i, l); in->i += l; }
    }
    if (in->i < in->n) in->i++;
    rb_c(o, ')');
    return 1;
  }
  if ((unsigned char)c == 0xE2 && rx_at(in, 1) == 0x80 && (rx_at(in, 2) == 0x98 || rx_at(in, 2) == 0x9C)) { /* ‘..’ “..” */
    int closer = rx_at(in, 2) == 0x98 ? 0x99 : 0x9D;
    in->i += 3;
    rb_s(o, "(?:");
    while (in->i + 2 < in->n && !((unsigned char)in->s[in->i] == 0xE2 && (unsigned char)in->s[in->i + 1] == 0x80 && (unsigned char)in->s[in->i + 2] == closer)) {
      size_t l = rx_u8len(in->s + in->i, in->n - in->i);
      rx_lit(o, in->s + in->i, l);
      in->i += l;
    }
    in->i += 3;
    rb_c(o, ')');
    return 1;
  }
  if ((unsigned char)c == 0xC2 && (rx_at(in, 1) == 0xAB || rx_at(in, 1) == 0xBB)) { in->i += 2; rb_s(o, "\\b"); return 1; } /* « » */
  if (rx_word(c)) { size_t l = rx_u8len(in->s + in->i, in->n - in->i); rb_put(o, in->s + in->i, l); in->i += l; return 1; }
  switch (c) {
  case '.': in->i++; rb_s(o, "[\\s\\S]"); return 1;
  case '^':
    if (rx_at(in, 1) == '^') { in->i += 2; rb_s(o, "(?m:^)"); } else { in->i++; rb_s(o, "\\A"); }
    return 1;
  case '$':
    if (rx_at(in, 1) == '$') { in->i += 2; rb_s(o, "(?m:$)"); return 1; }
    if (rx_at(in, 1) == '<' || isdigit(rx_at(in, 1))) { /* $<name>=atom, $0=atom */
      size_t st, l;
      PN key;
      in->i++;
      if (rx_at(in, 0) == '<') {
        st = ++in->i;
        while (in->i < in->n && in->s[in->i] != '>') in->i++;
        l = in->i - st;
        key = PN_STRN((char *)in->s + st, l);
        in->i++;
      } else { while (isdigit(rx_at(in, 0))) in->i++; key = PN_NIL; }
      rx_ws(in);
      if (rx_at(in, 0) == '=') {
        int g, save = in->cur;
        in->i++;
        rx_ws(in);
        if (key == PN_NIL) key = rx_nextpos(in);
        g = rx_group(in, key);
        in->cur = g;
        rb_c(o, '(');
        if (rx_at(in, 0) == '(') { /* $<n>=( .. ): the parens are the named capture */
          in->i++;
          rx_alt(in, o, ')');
          if (rx_at(in, 0) == ')') in->i++;
        } else rx_atom(in, o);
        rb_c(o, ')');
        in->cur = save;
        return 1;
      }
      rb_s(o, "(?!)"); /* a backreference to a capture: not supported */
      return 1;
    }
    if (rx_word(rx_at(in, 1))) { in->i++; while (in->i < in->n && (rx_word(rx_at(in, 0)) || rx_at(in, 0) == '-')) in->i++; rb_s(o, "(?!)"); return 1; } /* $var */
    in->i++;
    rb_s(o, "\\z");
    return 1;
  case '[':
    in->i++;
    rb_s(o, "(?:");
    rx_alt(in, o, ']');
    if (rx_at(in, 0) == ']') in->i++;
    rb_c(o, ')');
    return 1;
  case '(': {
    int g, save = in->cur;
    in->i++;
    g = rx_group(in, rx_nextpos(in));
    in->cur = g;
    if (g < 64) in->npos[g] = 0;
    rb_c(o, '(');
    rx_alt(in, o, ')');
    if (rx_at(in, 0) == ')') in->i++;
    rb_c(o, ')');
    in->cur = save;
    return 1;
  }
  case '<':
    if (rx_at(in, 1) == '<' && rx_at(in, 2) != '<') { in->i += 2; rb_s(o, "\\b"); return 1; } /* << */
    in->i++;
    rx_angle(in, o);
    return 1;
  case '>':
    if (rx_at(in, 1) == '>') { in->i += 2; rb_s(o, "\\b"); return 1; } /* >> */
    return 0;
  case '{': { /* a code block: skipped */
    int d = 0;
    do { if (in->s[in->i] == '{') d++; else if (in->s[in->i] == '}') d--; in->i++; } while (in->i < in->n && d);
    return 1;
  }
  case '*': case '+': case '?': case '|': case '&': case ')': case ']': case '~': case '%': case ':': case '}':
    return 0;
  }
  { size_t l = rx_u8len(in->s + in->i, in->n - in->i); rx_lit(o, in->s + in->i, l); in->i += l; }
  return 1;
}

/* a number of ** N..M */
static long rx_num(p6rx_in *in, int *star) {
  long v = 0;
  *star = 0;
  if (rx_at(in, 0) == '*') { in->i++; *star = 1; return -1; }
  while (isdigit(rx_at(in, 0))) { v = v * 10 + (rx_at(in, 0) - '0'); in->i++; }
  return v;
}

/* a group of the translation that opens before the groups made since gbefore: inserted as group gbefore + 1,
 * the later groups move up by one (also as parents) */
static int rx_insert_group(p6rx_in *in, int gbefore) {
  Potion *P = in->P;
  PN out = PN_TUP0();
  PN_SIZE k;
  int g = gbefore + 1;
  for (k = 0; k < PN_TUPLE_LEN(in->groups); k++) {
    PN e = PN_TUPLE_AT(in->groups, k);
    long par = PN_INT(PN_TUPLE_AT(e, 0));
    if ((int)k == gbefore) out = PN_PUSH(out, PN_PUSH(PN_TUP(PN_NUM(in->cur)), PN_NIL));
    if ((int)k >= gbefore && par >= g) e = PN_PUSH(PN_TUP(PN_NUM(par + 1)), PN_TUPLE_AT(e, 1));
    out = PN_PUSH(out, e);
  }
  if ((int)PN_TUPLE_LEN(in->groups) == gbefore) out = PN_PUSH(out, PN_PUSH(PN_TUP(PN_NUM(in->cur)), PN_NIL));
  in->groups = out;
  in->ngroups++;
  return g;
}

/* an atom with its quantifier and separator */
static int rx_quant(p6rx_in *in, p6rx_buf *o) {
  p6rx_buf a = { 0 };
  size_t save;
  long lo = 1, hi = 1;
  int q = 0, gbefore = in->ngroups;
  if (!rx_atom(in, &a)) { rb_free(&a); return 0; }
  save = in->i;
  rx_ws(in);
  if (rx_at(in, 0) == '*' && rx_at(in, 1) == '*') {
    int st1, st2;
    in->i += 2;
    rx_ws(in);
    if (rx_at(in, 0) == '{') in->i++;
    if (rx_at(in, 0) == '^') { in->i++; lo = 0; hi = rx_num(in, &st1) - 1; }
    else {
      lo = rx_num(in, &st1);
      if (st1) { lo = 0; hi = -1; }
      else if (rx_at(in, 0) == '.' && rx_at(in, 1) == '.') {
        int excl;
        in->i += 2;
        excl = rx_at(in, 0) == '^';
        if (excl) in->i++;
        hi = rx_num(in, &st2);
        if (st2) hi = -1; else if (excl) hi--;
      } else hi = lo;
    }
    if (rx_at(in, 0) == '}') in->i++;
    q = 1;
  } else if (rx_at(in, 0) == '*') { in->i++; lo = 0; hi = -1; q = 1; }
  else if (rx_at(in, 0) == '+') { in->i++; lo = 1; hi = -1; q = 1; }
  else if (rx_at(in, 0) == '?') { in->i++; lo = 0; hi = 1; q = 1; }
  if (!q) { in->i = save; rb_buf(o, &a); rb_free(&a); return 1; }
  {
    const char *mod = "";
    size_t s2 = in->i;
    if (rx_at(in, 0) == '?') { in->i++; mod = "?"; }
    else if (rx_at(in, 0) == '!') in->i++;
    else if (rx_at(in, 0) == ':' && !isalpha(rx_at(in, 1))) { in->i++; mod = "+"; }
    (void)s2;
    s2 = in->i;
    rx_ws(in);
    if (rx_at(in, 0) == '%') { /* atom+ % sep: atom (sep atom)* through a subroutine call, no copy of its groups */
      int trailing = rx_at(in, 1) == '%', g;
      p6rx_buf sep = { 0 };
      char nb[32];
      in->i += trailing ? 2 : 1;
      rx_ws(in);
      g = rx_insert_group(in, gbefore);
      rx_quant(in, &sep);
      snprintf(nb, sizeof nb, "(?%d)", g);
      if (lo == 0) rb_s(o, "(?:");
      rb_c(o, '(');
      rb_buf(o, &a);
      rb_s(o, ")(?:");
      rb_buf(o, &sep);
      rb_s(o, nb);
      rb_c(o, ')');
      {
        char qb[48];
        long l2 = lo > 1 ? lo - 1 : 0, h2 = hi < 0 ? -1 : hi - 1;
        if (h2 < 0) snprintf(qb, sizeof qb, "{%ld,}", l2); else snprintf(qb, sizeof qb, "{%ld,%ld}", l2, h2 < l2 ? l2 : h2);
        rb_s(o, qb);
      }
      if (trailing) { rb_s(o, "(?:"); rb_buf(o, &sep); rb_s(o, ")?"); }
      if (lo == 0) rb_s(o, ")?");
      rb_free(&sep);
      rb_free(&a);
      return 1;
    }
    in->i = s2;
    rb_s(o, "(?:");
    rb_buf(o, &a);
    rb_c(o, ')');
    if (lo == 0 && hi == -1) rb_c(o, '*');
    else if (lo == 1 && hi == -1) rb_c(o, '+');
    else if (lo == 0 && hi == 1) rb_c(o, '?');
    else {
      char qb[48];
      if (hi < 0) snprintf(qb, sizeof qb, "{%ld,}", lo);
      else if (hi == lo) snprintf(qb, sizeof qb, "{%ld}", lo);
      else snprintf(qb, sizeof qb, "{%ld,%ld}", lo, hi < lo ? lo : hi);
      rb_s(o, qb);
    }
    rb_s(o, mod);
  }
  rb_free(&a);
  return 1;
}

/* adverbs inside the regex: :i :s :r ..; 1 if one was read */
static int rx_adverb(p6rx_in *in, p6rx_buf *o) {
  size_t st;
  int neg = 0;
  if (rx_at(in, 0) != ':' || !(isalpha(rx_at(in, 1)) || rx_at(in, 1) == '!')) return 0;
  in->i++;
  if (rx_at(in, 0) == '!') { neg = 1; in->i++; }
  st = in->i;
  while (in->i < in->n && rx_word(rx_at(in, 0))) in->i++;
  {
    const char *a = in->s + st;
    size_t l = in->i - st;
    if ((l == 1 && *a == 'i') || (l == 10 && !memcmp(a, "ignorecase", 10))) rb_s(o, neg ? "(?-i)" : "(?i)");
    else if ((l == 1 && *a == 's') || (l == 8 && !memcmp(a, "sigspace", 8))) in->sigspace = !neg;
    else if (l == 2 && !memcmp(a, "my", 2)) { while (in->i < in->n && in->s[in->i] != ';') in->i++; if (in->i < in->n) in->i++; }
  }
  if (rx_at(in, 0) == '(') { int d = 0; do { if (in->s[in->i] == '(') d++; else if (in->s[in->i] == ')') d--; in->i++; } while (in->i < in->n && d); }
  return 1;
}

/* a sequence up to | & or the terminator */
static void rx_seq(p6rx_in *in, p6rx_buf *o, int term) {
  int atoms = 0;
  for (;;) {
    int ws = rx_ws(in), c = rx_at(in, 0);
    if (!c || c == term || c == '|' || c == '&') return;
    if (ws && in->sigspace && atoms) rb_s(o, "\\s*");
    if (c == ')' && rx_at(in, 1) == '>') { /* )>: the rest must follow, but is not part of the match */
      in->i += 2;
      rb_s(o, "(?=");
      rx_seq(in, o, term);
      rb_c(o, ')');
      return;
    }
    if (rx_adverb(in, o)) continue;
    if (c == '~') { /* A ~ B C: A C B (the goal B after the inner C) */
      p6rx_buf b = { 0 };
      in->i++;
      rx_ws(in);
      rx_quant(in, &b);
      rx_ws(in);
      rx_quant(in, o);
      rb_buf(o, &b);
      rb_free(&b);
      atoms++;
      continue;
    }
    if (!rx_quant(in, o)) { in->i++; continue; } /* a stray character: skipped */
    atoms++;
  }
}

/* alternatives, | and || (no longest token matching: the first that matches) */
static int rx_alt(p6rx_in *in, p6rx_buf *o, int term) {
  int first = 1;
  rx_ws(in);
  while (rx_at(in, 0) == '|') in->i++; /* a leading | */
  for (;;) {
    if (!first) rb_c(o, '|');
    first = 0;
    rx_seq(in, o, term);
    if (rx_at(in, 0) == '|') { while (rx_at(in, 0) == '|') in->i++; continue; }
    if (rx_at(in, 0) == '&') { while (rx_at(in, 0) == '&') in->i++; rb_s(o, ""); continue; } /* & is not supported: an alternative */
    return 1;
  }
}

/* the PCRE text of a Raku regex and its groups; sigspace for rule */
static PN p6_rx_translate(Potion *P, PN src, int sigspace, const char *self, PN *groups) {
  p6rx_in in;
  p6rx_buf o = { 0 };
  PN r;
  char *copy;
  if (!PN_IS_STR(src)) src = p6_strval(P, src);
  copy = malloc(PN_STR_LEN(src) + 1); /* the translation allocates: the GC moves the source string */
  if (!copy) potion_allocation_error();
  memcpy(copy, PN_STR_PTR(src), PN_STR_LEN(src) + 1);
  memset(&in, 0, sizeof in);
  in.s = copy;
  in.n = strlen(copy);
  in.P = P;
  in.sigspace = sigspace;
  in.groups = PN_TUP0();
  in.self = self;
  rx_alt(&in, &o, 0);
  r = potion_str2(P, o.b ? o.b : "", o.n);
  rb_free(&o);
  free(copy);
  if (groups) *groups = in.groups;
  return r;
}

/* the match object of the last match: groups is the (parent, key) list of the translation */
static PN p6_rx_match(Potion *P, PN groups) {
  PN M = potion_send(P->lobby, potion_str(P, "@^M")), F = potion_send(P->lobby, potion_str(P, "@-")),
     T = potion_send(P->lobby, potion_str(P, "@+")), m, all;
  PN_SIZE g, n;
  if (!PN_IS_TUPLE(M) || !PN_TUPLE_LEN(M)) return PN_NIL;
  n = PN_TUPLE_LEN(M);
  all = PN_TUP0();
  for (g = 0; g < n; g++) {
    PN t = PN_NIL;
    if (PN_TUPLE_AT(M, g) != PN_NIL) {
      t = potion_table_empty(P);
      potion_table_put(P, PN_NIL, t, potion_str(P, "$text"), PN_TUPLE_AT(M, g));
      if (PN_IS_TUPLE(F) && g < PN_TUPLE_LEN(F)) potion_table_put(P, PN_NIL, t, potion_str(P, "$from"), PN_TUPLE_AT(F, g));
      if (PN_IS_TUPLE(T) && g < PN_TUPLE_LEN(T)) potion_table_put(P, PN_NIL, t, potion_str(P, "$to"), PN_TUPLE_AT(T, g));
    }
    all = PN_PUSH(all, t);
  }
  m = PN_TUPLE_AT(all, 0);
  for (g = 0; PN_IS_TUPLE(groups) && g < PN_TUPLE_LEN(groups) && g + 1 < n; g++) {
    PN e = PN_TUPLE_AT(groups, g), key = PN_TUPLE_AT(e, 1), par;
    long p = PN_INT(PN_TUPLE_AT(e, 0));
    if (key == PN_NIL) continue;
    while (p > 0 && p - 1 < (long)PN_TUPLE_LEN(groups) && PN_TUPLE_AT(PN_TUPLE_AT(groups, p - 1), 1) == PN_NIL)
      p = PN_INT(PN_TUPLE_AT(PN_TUPLE_AT(groups, p - 1), 0)); /* a group of the translation is transparent */
    par = p >= 0 && p < (long)n ? PN_TUPLE_AT(all, p) : PN_NIL;
    if (!PN_IS_TABLE(par)) continue;
    /* a name used twice (alternatives): the one that matched */
    if (PN_TUPLE_AT(all, g + 1) != PN_NIL || potion_table_at(P, PN_NIL, par, key) == PN_NIL)
      potion_table_put(P, PN_NIL, par, key, PN_TUPLE_AT(all, g + 1));
  }
  return m;
}

static PN p6_regex_apply(Potion *P, PN cl, PN self, PN subject) {
  PN r = potion_regex_match(P, cl, subject, PN_CLOSURE(cl)->data[0]);
  if (PN_CLOSURE(cl)->data[1] != PN_FALSE) /* a Raku regex: $/ (a p5 regex leaves it) */
    potion_define_global(P, potion_str(P, "$*MATCH"), r == PN_TRUE ? p6_rx_match(P, PN_CLOSURE(cl)->data[1]) : PN_NIL);
  return r;
}

static PN p6_rx_closure(Potion *P, PN pcre, PN groups) {
  PN regex = potion_closure_new(P, (PN_F)p6_regex_apply, potion_sig(P, "subject=o"), 2);
  PN_CLOSURE(regex)->data[0] = pcre;
  PN_CLOSURE(regex)->data[1] = groups;
  PN_TOUCH(regex);
  return regex;
}

/* /pat/, m/pat/, rx{pat}, regex { pat }: the regex as a closure */
PN p6_regexp(Potion *P, PN cl, PN self, PN pat) {
  PN groups, pcre = p6_rx_translate(P, pat, 0, NULL, &groups);
  return p6_rx_closure(P, pcre, groups);
}

/* m:P5/pat/: perl's syntax, the pattern as it is */
PN p6_rx_p5(Potion *P, PN cl, PN self, PN pat) {
  return p6_rx_closure(P, pat, PN_FALSE);
}

/* my regex name { .. } (kind token / rule / regex): known by name to the regexes translated later, <name> */
PN p6_rx_decl(Potion *P, PN cl, PN self, PN kind, PN name, PN body) {
  PN groups, pcre;
  char nb[128];
  int rule = PN_IS_STR(kind) && !strcmp(PN_STR_PTR(kind), "rule");
  snprintf(nb, sizeof nb, "%s", PN_IS_STR(name) ? PN_STR_PTR(name) : "");
  pcre = p6_rx_translate(P, body, rule, nb, &groups);
  if (!PN_IS_TABLE(p6_rx_named)) { p6_rx_named = potion_table_empty(P); potion_gc_root(P, &p6_rx_named); }
  potion_table_put(P, PN_NIL, p6_rx_named, name, PN_PUSH(PN_TUP(pcre), groups));
  return p6_rx_closure(P, pcre, groups);
}

/* s/pat/repl/: the pattern as PCRE (:i flags become (?i)) */
static PN p6_rx_subst_pat(Potion *P, PN pat, int icase) {
  PN r = p6_rx_translate(P, pat, 0, NULL, NULL);
  if (icase) r = PN_STRCAT("(?i)", PN_STR_PTR(r));
  return r;
}

/* the PCRE pattern of a .subst/.match argument: a Raku regex closure, a perl one, or a string matched literally */
static PN p6_rx_pattern_of(Potion *P, PN pat) {
  if (PN_IS_CLOSURE(pat) && PN_CLOSURE(pat)->method == (PN_F)p6_regex_apply) return PN_CLOSURE(pat)->data[0];
  {
    p6rx_buf o = { 0 };
    PN s = p6_strval(P, pat), r;
    char *copy = strdup(PN_STR_PTR(s));
    if (!copy) potion_allocation_error();
    rx_lit(&o, copy, strlen(copy));
    free(copy);
    r = potion_str2(P, o.b ? o.b : "", o.n);
    rb_free(&o);
    return r;
  }
}
/* the named argument :key of a .subst/.match argument list (a pair (key, value)), else nil */
static int p6_rx_isnamed(PN a, const char *key) {
  return PN_IS_TUPLE(a) && PN_TUPLE_LEN(a) == 2 && PN_IS_STR(PN_TUPLE_AT(a, 0)) && !strcmp(PN_STR_PTR(PN_TUPLE_AT(a, 0)), key);
}
/* a literal replacement for pcre2_substitute: $ is $$ */
static PN p6_rx_literal_repl(Potion *P, PN r) {
  p6rx_buf o = { 0 };
  char *copy = strdup(PN_STR_PTR(r)), *c;
  PN out;
  if (!copy) potion_allocation_error();
  for (c = copy; *c; c++) { if (*c == '$') rb_c(&o, '$'); rb_c(&o, *c); }
  free(copy);
  out = potion_str2(P, o.b ? o.b : "", o.n);
  rb_free(&o);
  return out;
}

/* $s.subst(pattern, replacement, :g): the translator passes the arguments as one list (a native method cannot count
 * its optional arguments); a string pattern and the replacement are literal text */
PN p6_substm(Potion *P, PN cl, PN self, PN s, PN args) {
  PN pat = PN_NIL, repl = PN_STR(""), g = PN_FALSE;
  PN_SIZE i;
  int n = 0, icase = 0;
  if (!PN_IS_TUPLE(args)) args = PN_TUP(args);
  for (i = 0; i < PN_TUPLE_LEN(args); i++) {
    PN a = PN_TUPLE_AT(args, i);
    if (p6_rx_isnamed(a, "g") || p6_rx_isnamed(a, "global")) g = PN_TEST(PN_TUPLE_AT(a, 1)) ? PN_TRUE : PN_FALSE;
    else if (p6_rx_isnamed(a, "i") || p6_rx_isnamed(a, "ignorecase")) icase = PN_TEST(PN_TUPLE_AT(a, 1));
    else if (n++ == 0) pat = a;
    else repl = a;
  }
  if (!PN_IS_STR(s)) s = p6_strval(P, s);
  pat = p6_rx_pattern_of(P, pat);
  if (icase) pat = PN_STRCAT("(?i)", PN_STR_PTR(pat));
  if (PN_IS_CLOSURE(repl)) repl = p6_invoke(P, repl, P->lobby, PN_TUP0()); /* a block: called once (not per match) */
  repl = p6_rx_literal_repl(P, p6_strval(P, repl));
  return potion_send(s, potion_str(P, "subst"), pat, repl, g);
}

/* $s.match(pattern): $/ (also set), or nil */
PN p6_matchm(Potion *P, PN cl, PN self, PN s, PN args) {
  PN pat = PN_IS_TUPLE(args) && PN_TUPLE_LEN(args) ? PN_TUPLE_AT(args, 0) : args, r;
  if (PN_IS_CLOSURE(pat) && PN_CLOSURE(pat)->method == (PN_F)p6_regex_apply) r = p6_regex_apply(P, pat, P->lobby, s);
  else {
    PN rx = p6_rx_closure(P, p6_rx_pattern_of(P, pat), PN_TUP0());
    r = p6_regex_apply(P, rx, P->lobby, s);
  }
  return r == PN_TRUE ? potion_send(P->lobby, potion_str(P, "$*MATCH")) : PN_NIL;
}

/* the replacement of s/../../: Raku's $0, $1 are PCRE's ${1}, ${2}, $/ is ${0} */
static PN p6_rx_subst_repl(Potion *P, PN r) {
  p6rx_buf o = { 0 };
  char *copy = strdup(PN_STR_PTR(r)), *c;
  PN out;
  if (!copy) potion_allocation_error();
  for (c = copy; *c; c++) {
    if (c[0] == '$' && isdigit((unsigned char)c[1])) {
      char nb[24];
      long v = strtol(c + 1, &c, 10);
      snprintf(nb, sizeof nb, "${%ld}", v + 1);
      rb_s(&o, nb);
      c--;
    } else if (c[0] == '$' && c[1] == '/') { rb_s(&o, "${0}"); c++; }
    else rb_c(&o, *c);
  }
  free(copy);
  out = potion_str2(P, o.b ? o.b : "", o.n);
  rb_free(&o);
  return out;
}
