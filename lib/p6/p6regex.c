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
/* the match adverbs: :g, :ov (also :ex), :x(N), :nth(N) / :2nd, :c(N), :p(N); c and p are -1 when not given */
typedef struct { long g, ov, x, nth, c, p; } p6rx_fl;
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
  PN vals;           /* the values of the \001K N\001 placeholders: interpolated variables, code blocks */
  p6rx_fl fl;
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
    else if (c == '#' && rx_at(in, 1) == '`' && strchr("([{<", rx_at(in, 2))) { /* #`[ embedded comment ] */
      int open = rx_at(in, 2), close = open == '(' ? ')' : open == '[' ? ']' : open == '{' ? '}' : '>', d = 0;
      in->i += 2;
      do { if (in->s[in->i] == open) d++; else if (in->s[in->i] == close) d--; in->i++; } while (in->i < in->n && d);
      any = 1;
    }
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
  case 'c': case 'C':
    if (rx_at(in, 0) == '[') { /* \c[65], \c[LINE FEED, SPACE]: by code point or a few names; \C[..]: not those */
      static const struct { const char *n; unsigned cp; } nm[] = {
        { "NULL", 0 }, { "CHARACTER TABULATION", 9 }, { "TAB", 9 }, { "LINE FEED", 10 }, { "LF", 10 }, { "NEW LINE", 10 },
        { "LINE TABULATION", 11 }, { "FORM FEED", 12 }, { "FF", 12 }, { "CARRIAGE RETURN", 13 }, { "CR", 13 },
        { "ESCAPE", 27 }, { "SPACE", 32 }, { "DELETE", 127 }, { "NO-BREAK SPACE", 0xA0 }, { "NEXT LINE", 0x85 },
        { "LINE SEPARATOR", 0x2028 }, { "PARAGRAPH SEPARATOR", 0x2029 }, { 0, 0 } };
      int ok = 1, k;
      p6rx_buf cs = { 0 };
      in->i++;
      while (in->i < in->n && in->s[in->i] != ']') {
        size_t st, en;
        char cb[24];
        while (in->i < in->n && (in->s[in->i] == ' ' || in->s[in->i] == ',')) in->i++;
        st = in->i;
        while (in->i < in->n && in->s[in->i] != ',' && in->s[in->i] != ']') in->i++;
        en = in->i;
        while (en > st && in->s[en - 1] == ' ') en--;
        if (en == st) continue;
        if (isdigit((unsigned char)in->s[st])) { snprintf(cb, sizeof cb, "\\x{%lx}", strtol(in->s + st, NULL, 10)); rb_s(&cs, cb); continue; }
        for (k = 0; nm[k].n; k++) {
          size_t q = 0;
          if (strlen(nm[k].n) != en - st) continue;
          while (q < en - st && toupper((unsigned char)in->s[st + q]) == nm[k].n[q]) q++;
          if (q == en - st) break;
        }
        if (!nm[k].n) { ok = 0; continue; }
        snprintf(cb, sizeof cb, "\\x{%x}", nm[k].cp);
        rb_s(&cs, cb);
      }
      if (in->i < in->n) in->i++;
      if (!ok) rb_s(o, inclass ? "" : "(?!)"); /* an unknown name */
      else if (c == 'C') { if (!inclass) { rb_s(o, "[^"); rb_buf(o, &cs); rb_c(o, ']'); } }
      else rb_buf(o, &cs);
      rb_free(&cs);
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
  while (in->i < in->n && (rx_word(rx_at(in, 0)) || ((rx_at(in, 0) == '-' || rx_at(in, 0) == '\'') && rx_word(rx_at(in, 1))))) in->i++;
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

static PN p6_rx_translate_in(Potion *P, const char *src, size_t n, int sigspace, const char *self, PN vals,
                             PN *groups, p6rx_fl *fl);
static PN p6_regex_apply(Potion *, PN, PN, PN);

/* an interpolated value: a regex is matched as it is (its captures do not capture), a string as literal text or,
 * asregex (<$x>, <{..}>), as Raku regex source; a list is the alternation of its elements */
static void rx_interp(p6rx_in *in, p6rx_buf *o, PN v, int asregex) {
  Potion *P = in->P;
  if (PN_IS_TUPLE(v)) {
    PN_SIZE k;
    rb_s(o, "(?:");
    for (k = 0; k < PN_TUPLE_LEN(v); k++) { if (k) rb_c(o, '|'); rx_interp(in, o, PN_TUPLE_AT(v, k), asregex); }
    if (!PN_TUPLE_LEN(v)) rb_s(o, "(?!)");
    rb_c(o, ')');
  } else if (PN_IS_CLOSURE(v) && PN_CLOSURE(v)->method == (PN_F)p6_regex_apply) {
    PN g = PN_CLOSURE(v)->data[1];
    PN_SIZE k;
    for (k = 0; PN_IS_TUPLE(g) && k < PN_TUPLE_LEN(g); k++) rx_group(in, PN_NIL);
    rb_s(o, "(?:");
    rb_s(o, PN_STR_PTR(PN_CLOSURE(v)->data[0]));
    rb_c(o, ')');
  } else {
    PN s = p6_strval(P, v);
    char *copy = strdup(PN_STR_PTR(s)); /* the translation allocates */
    if (!copy) potion_allocation_error();
    if (asregex) {
      PN g, r = p6_rx_translate_in(P, copy, strlen(copy), in->sigspace, NULL, PN_TUP0(), &g, NULL);
      PN_SIZE k;
      for (k = 0; k < PN_TUPLE_LEN(g); k++) rx_group(in, PN_NIL);
      rb_s(o, "(?:");
      rb_s(o, PN_STR_PTR(r));
      rb_c(o, ')');
    } else { rb_s(o, "(?:"); rx_lit(o, copy, strlen(copy)); rb_c(o, ')'); }
    free(copy);
  }
}

/* \001 K N \001: the value N of the translator (syn/pvip_to_pn.c p6_rx_scan): K v $x, a @a, r <$x> / <{..}>,
 * A <@a>; c { code }, q <?{ .. }>, n <!{ .. }> are callouts run during the match (p6_rx_callout) */
static void rx_placeholder(p6rx_in *in, p6rx_buf *o) {
  Potion *P = in->P;
  int kind = rx_at(in, 1);
  long idx = 0;
  in->i += 2;
  while (isdigit(rx_at(in, 0))) idx = idx * 10 + (in->s[in->i++] - '0');
  if (rx_at(in, 0) == 1) in->i++;
  if (kind == 'c' || kind == 'q' || kind == 'n') {
    char cb[32];
    snprintf(cb, sizeof cb, "(?C\"%c%ld\")", kind, idx);
    rb_s(o, cb);
    return;
  }
  if (!PN_IS_TUPLE(in->vals) || idx >= (long)PN_TUPLE_LEN(in->vals)) { rb_s(o, "(?!)"); return; }
  {
    PN v = PN_TUPLE_AT(in->vals, idx);
    rx_interp(in, o, v, kind == 'r' || kind == 'A');
  }
}

/* one atom into o; 0 when there is none at the input position */
static int rx_atom(p6rx_in *in, p6rx_buf *o) {
  Potion *P = in->P;
  int c = rx_at(in, 0);
  if (!c) return 0;
  if (c == '\\') { rx_esc(in, o, 0); return 1; }
  if (c == 1) { rx_placeholder(in, o); return 1; }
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

/* adverbs inside the regex: :i :s, the match adverbs :g :ov :x(N) :2x :nth(N) :2nd :c(N) :p(N); 1 if one was read */
static int rx_adverb(p6rx_in *in, p6rx_buf *o) {
  size_t st;
  int neg = 0;
  long num = -1, arg = -1;
  if (rx_at(in, 0) != ':' || !(isalnum(rx_at(in, 1)) || rx_at(in, 1) == '!')) return 0;
  in->i++;
  if (rx_at(in, 0) == '!') { neg = 1; in->i++; }
  if (isdigit(rx_at(in, 0))) { num = 0; while (isdigit(rx_at(in, 0))) num = num * 10 + (in->s[in->i++] - '0'); } /* :2x :1st */
  st = in->i;
  while (in->i < in->n && rx_word(rx_at(in, 0))) in->i++;
  if (rx_at(in, 0) == '(') { /* :x(3): a number argument (other arguments are skipped) */
    int d = 0;
    const char *a0 = in->s + in->i + 1;
    if (isdigit((unsigned char)*a0)) arg = strtol(a0, NULL, 10);
    do { if (in->s[in->i] == '(') d++; else if (in->s[in->i] == ')') d--; in->i++; } while (in->i < in->n && d);
  }
  {
    const char *a = in->s + st;
    size_t l = in->i - st;
#define RXA(s) (l >= sizeof(s) - 1 && !memcmp(a, s, sizeof(s) - 1) && (l == sizeof(s) - 1 || a[sizeof(s) - 1] == '('))
    if (num >= 0) {
      if (l == 1 && *a == 'x') in->fl.x = num;
      else if (RXA("st") || RXA("nd") || RXA("rd") || RXA("th")) in->fl.nth = num;
    } else if (RXA("i") || RXA("ignorecase") || RXA("ii") || RXA("samecase")) rb_s(o, neg ? "(?-i)" : "(?i)");
    else if (RXA("s") || RXA("sigspace") || RXA("ss") || RXA("samespace")) in->sigspace = !neg;
    else if (RXA("g") || RXA("global")) in->fl.g = !neg;
    else if (RXA("ov") || RXA("overlap") || RXA("ex") || RXA("exhaustive")) in->fl.ov = !neg;
    else if (RXA("x")) in->fl.x = arg > 0 ? arg : 1;
    else if (RXA("nth")) in->fl.nth = arg > 0 ? arg : 1;
    else if (RXA("c") || RXA("continue")) in->fl.c = arg >= 0 ? arg : 0;
    else if (RXA("p") || RXA("pos")) in->fl.p = arg >= 0 ? arg : 0;
    else if (RXA("my")) { while (in->i < in->n && in->s[in->i] != ';') in->i++; if (in->i < in->n) in->i++; }
#undef RXA
  }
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

/* the PCRE text of Raku regex source and its groups; sigspace for rule, vals the placeholder values, fl the match
 * adverbs (may be NULL) */
static PN p6_rx_translate_in(Potion *P, const char *src, size_t n, int sigspace, const char *self, PN vals,
                             PN *groups, p6rx_fl *fl) {
  p6rx_in in;
  p6rx_buf o = { 0 };
  PN r;
  memset(&in, 0, sizeof in);
  in.s = src;
  in.n = n;
  in.P = P;
  in.sigspace = sigspace;
  in.groups = PN_TUP0();
  in.self = self;
  in.vals = vals;
  in.fl.c = in.fl.p = -1;
  rx_alt(&in, &o, 0);
  r = potion_str2(P, o.b ? o.b : "", o.n);
  rb_free(&o);
  if (groups) *groups = in.groups;
  if (fl) *fl = in.fl;
  return r;
}
static PN p6_rx_translate(Potion *P, PN src, int sigspace, const char *self, PN vals, PN *groups, p6rx_fl *fl) {
  PN r;
  char *copy;
  if (!PN_IS_STR(src)) src = p6_strval(P, src);
  copy = malloc(PN_STR_LEN(src) + 1); /* the translation allocates: the GC moves the source string */
  if (!copy) potion_allocation_error();
  memcpy(copy, PN_STR_PTR(src), PN_STR_LEN(src) + 1);
  r = p6_rx_translate_in(P, copy, strlen(copy), sigspace, self, vals, groups, fl);
  free(copy);
  return r;
}

/* ---- matching ---- */
/* the closure of a regex: data 0 the PCRE text, 1 its groups (false: a perl regex, no $/), 2 the match adverbs
 * (g, ov, x, nth, c, p), 3 the placeholder values (the closures of the callouts) */
static PN p6_rx_closure(Potion *P, PN pcre, PN groups, p6rx_fl *fl, PN vals) {
  PN regex = potion_closure_new(P, (PN_F)p6_regex_apply, potion_sig(P, "subject=o"), 4), f;
  p6rx_fl d = { 0, 0, 0, 0, -1, -1 };
  if (!fl) fl = &d;
  f = PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(PN_NUM(fl->g)), PN_NUM(fl->ov)), PN_NUM(fl->x)), PN_NUM(fl->nth)),
              PN_NUM(fl->c)), PN_NUM(fl->p));
  PN_CLOSURE(regex)->data[0] = pcre;
  PN_CLOSURE(regex)->data[1] = groups;
  PN_CLOSURE(regex)->data[2] = f;
  PN_CLOSURE(regex)->data[3] = PN_IS_TUPLE(vals) ? vals : PN_TUP0();
  PN_TOUCH(regex);
  return regex;
}
static int p6_is_rx(PN v) { return PN_IS_CLOSURE(v) && PN_CLOSURE(v)->method == (PN_F)p6_regex_apply; }
static void p6_rx_getfl(PN rx, p6rx_fl *fl) {
  PN f = PN_CLOSURE(rx)->data[2];
  fl->g = PN_INT(PN_TUPLE_AT(f, 0)); fl->ov = PN_INT(PN_TUPLE_AT(f, 1)); fl->x = PN_INT(PN_TUPLE_AT(f, 2));
  fl->nth = PN_INT(PN_TUPLE_AT(f, 3)); fl->c = PN_INT(PN_TUPLE_AT(f, 4)); fl->p = PN_INT(PN_TUPLE_AT(f, 5));
}

/* the byte offset of character c of s, the byte after the character at byte b */
static long p6_u8byte(PN s, long c) {
  const unsigned char *t = (const unsigned char *)PN_STR_PTR(s);
  long b = 0, n = (long)PN_STR_LEN(s);
  while (c > 0 && b < n) { b++; while (b < n && (t[b] & 0xC0) == 0x80) b++; c--; }
  return b;
}
static long p6_u8next(PN s, long b) {
  const unsigned char *t = (const unsigned char *)PN_STR_PTR(s);
  long n = (long)PN_STR_LEN(s);
  b++;
  while (b < n && (t[b] & 0xC0) == 0x80) b++;
  return b;
}
static long p6_u8chars(PN s, long b) {
  const unsigned char *t = (const unsigned char *)PN_STR_PTR(s);
  long k, c = 0;
  for (k = 0; k < b; k++) if ((t[k] & 0xC0) != 0x80) c++;
  return c;
}

/* the match object from byte offsets ov (start, end per PCRE group, -1 unset; group 0 the whole match): a table
 * "$text" "$from" "$to" (characters) "$orig", the captures by the (parent, key) groups of the translation */
static PN p6_rx_build(Potion *P, PN groups, PN subj, const long *ov, int n) {
  PN all = PN_TUP0(), m;
  int g;
  for (g = 0; g < n; g++) {
    PN t = PN_NIL;
    if (ov[2 * g] >= 0) {
      PN text = potion_str2(P, PN_STR_PTR(subj) + ov[2 * g], (size_t)(ov[2 * g + 1] - ov[2 * g]));
      t = potion_table_empty(P);
      potion_table_put(P, PN_NIL, t, potion_str(P, "$text"), text);
      potion_table_put(P, PN_NIL, t, potion_str(P, "$from"), PN_NUM(p6_u8chars(subj, ov[2 * g])));
      potion_table_put(P, PN_NIL, t, potion_str(P, "$to"), PN_NUM(p6_u8chars(subj, ov[2 * g + 1])));
      potion_table_put(P, PN_NIL, t, potion_str(P, "$orig"), subj);
    }
    all = PN_PUSH(all, t);
  }
  m = PN_TUPLE_AT(all, 0);
  for (g = 0; PN_IS_TUPLE(groups) && g < (int)PN_TUPLE_LEN(groups) && g + 1 < n; g++) {
    PN e = PN_TUPLE_AT(groups, g), key = PN_TUPLE_AT(e, 1), par;
    long p = PN_INT(PN_TUPLE_AT(e, 0));
    if (key == PN_NIL) continue;
    while (p > 0 && p - 1 < (long)PN_TUPLE_LEN(groups) && PN_TUPLE_AT(PN_TUPLE_AT(groups, p - 1), 1) == PN_NIL)
      p = PN_INT(PN_TUPLE_AT(PN_TUPLE_AT(groups, p - 1), 0)); /* a group of the translation is transparent */
    par = p >= 0 && p < n ? PN_TUPLE_AT(all, p) : PN_NIL;
    if (!PN_IS_TABLE(par)) continue;
    /* a name used twice (alternatives): the one that matched */
    if (PN_TUPLE_AT(all, g + 1) != PN_NIL || potion_table_at(P, PN_NIL, par, key) == PN_NIL)
      potion_table_put(P, PN_NIL, par, key, PN_TUPLE_AT(all, g + 1));
  }
  return m;
}

/* a callout of a code block in the regex, (?C"q3"): the closure 3 runs with the match so far as $/; { } blocks
 * (c) continue, <?{ }> (q) fails when the result is false, <!{ }> (n) when it is true */
typedef struct { PN rx, subj; } p6rx_cb;
static int p6_sm_true(PN r);
static int p6_rx_callout(Potion *P, void *data, const char *tag, long start, long pos, const size_t *ov, int top) {
  p6rx_cb *c = (p6rx_cb *)data;
  PN vals = PN_CLOSURE(c->rx)->data[3], f, r;
  long idx = strtol(tag + 1, NULL, 10), buf[2 * 32];
  int k, n = top > 32 ? 32 : top, t;
  if (!PN_IS_TUPLE(vals) || idx < 0 || idx >= (long)PN_TUPLE_LEN(vals)) return 0;
  f = PN_TUPLE_AT(vals, idx);
  if (n < 1) n = 1;
  for (k = 0; k < n; k++) {
    buf[2 * k] = ov[2 * k] == (size_t)-1 ? -1 : (long)ov[2 * k];
    buf[2 * k + 1] = ov[2 * k + 1] == (size_t)-1 ? -1 : (long)ov[2 * k + 1];
  }
  buf[0] = start; buf[1] = pos;
  potion_define_global(P, potion_str(P, "$*MATCH"), p6_rx_build(P, PN_CLOSURE(c->rx)->data[1], c->subj, buf, n));
  r = PN_IS_CLOSURE(f) ? p6_invoke(P, f, P->lobby, PN_TUP0()) : f;
  t = p6_sm_true(r);
  return tag[0] == 'q' ? !t : tag[0] == 'n' ? t : 0;
}

/* the match at byte offset pos or later: the match ($/; true for a perl regex) and its byte bounds, or nil */
static PN p6_rx_next(Potion *P, PN subj, PN rx, long pos, long *bs, long *be) {
  p6rx_cb cb;
  PN vals = PN_CLOSURE(rx)->data[3], rec;
  long ov[2 * 64];
  int k, n;
  cb.rx = rx;
  cb.subj = subj;
  rec = potion_regex_exec(P, subj, PN_CLOSURE(rx)->data[0], pos,
                          PN_IS_TUPLE(vals) && PN_TUPLE_LEN(vals) ? p6_rx_callout : NULL, &cb);
  if (!PN_IS_TUPLE(rec) || PN_TUPLE_LEN(rec) < 2) return PN_NIL;
  subj = cb.subj; /* the callouts may have moved it */
  *bs = PN_INT(PN_TUPLE_AT(rec, 0));
  *be = PN_INT(PN_TUPLE_AT(rec, 1));
  if (PN_CLOSURE(rx)->data[1] == PN_FALSE) return PN_TRUE;
  n = (int)PN_TUPLE_LEN(rec) / 2;
  if (n > 64) n = 64;
  for (k = 0; k < 2 * n; k++) ov[k] = PN_TUPLE_AT(rec, k) == PN_NIL ? -1 : PN_INT(PN_TUPLE_AT(rec, k));
  return p6_rx_build(P, PN_CLOSURE(rx)->data[1], subj, ov, n);
}

/* the matches from byte offset start: a list of (match, byte start, byte end); ov: overlapping (the next one
 * starts a character after the start of the last), max: at most that many, anchored: the first one at start */
static PN p6_rx_scan(Potion *P, PN subj, PN rx, long start, int ov, long max, int anchored) {
  PN out = PN_TUP0();
  long pos = start, n = 0;
  while (pos <= (long)PN_STR_LEN(subj)) {
    long bs = 0, be = 0;
    PN m = p6_rx_next(P, subj, rx, pos, &bs, &be);
    if (m == PN_NIL || (anchored && bs != start)) break;
    out = PN_PUSH(out, PN_PUSH(PN_PUSH(PN_TUP(m), PN_NUM(bs)), PN_NUM(be)));
    if (max && ++n >= max) break;
    if (!max) n++;
    pos = ov ? p6_u8next(subj, bs) : be == bs ? p6_u8next(subj, be) : be; /* an empty match: one character on */
    if (anchored) start = be; /* :p with :g: the next match where the last one ended */
  }
  return out;
}
static PN p6_rx_subj(Potion *P, PN s) { return PN_IS_STR(s) ? s : p6_strval(P, s); }
static void p6_rx_setmatch(Potion *P, PN rx, PN m) {
  if (PN_CLOSURE(rx)->data[1] != PN_FALSE) potion_define_global(P, potion_str(P, "$*MATCH"), m);
}

/* match by the adverbs fl: true / false, $/ the match (:g :ov :x: the list of the matches, :nth: the nth one) */
static PN p6_rx_run(Potion *P, PN rx, PN subj, p6rx_fl *fl) {
  long start = fl->c >= 0 ? p6_u8byte(subj, fl->c) : fl->p >= 0 ? p6_u8byte(subj, fl->p) : 0;
  int anch = fl->p >= 0;
  if (fl->g || fl->ov || fl->x || fl->nth) {
    PN l = p6_rx_scan(P, subj, rx, start, (int)fl->ov, fl->nth ? fl->nth : fl->x, anch), ms = PN_TUP0();
    PN_SIZE k;
    for (k = 0; k < PN_TUPLE_LEN(l); k++) ms = PN_PUSH(ms, PN_TUPLE_AT(PN_TUPLE_AT(l, k), 0));
    if (fl->nth) {
      int ok = (long)PN_TUPLE_LEN(ms) >= fl->nth;
      p6_rx_setmatch(P, rx, ok ? PN_TUPLE_AT(ms, fl->nth - 1) : PN_NIL);
      return ok ? PN_TRUE : PN_FALSE;
    }
    if (fl->x && (long)PN_TUPLE_LEN(ms) < fl->x) { p6_rx_setmatch(P, rx, PN_NIL); return PN_FALSE; }
    p6_rx_setmatch(P, rx, ms);
    return PN_TUPLE_LEN(ms) ? PN_TRUE : PN_FALSE;
  }
  {
    PN l = p6_rx_scan(P, subj, rx, start, 0, 1, anch);
    PN m = PN_TUPLE_LEN(l) ? PN_TUPLE_AT(PN_TUPLE_AT(l, 0), 0) : PN_NIL;
    p6_rx_setmatch(P, rx, m);
    return m != PN_NIL ? PN_TRUE : PN_FALSE;
  }
}

/* the regex as a function (smartmatch, grep, ..): true or false, $/ set */
static PN p6_regex_apply(Potion *P, PN cl, PN self, PN subject) {
  p6rx_fl fl;
  p6_rx_getfl(cl, &fl);
  return p6_rx_run(P, cl, p6_rx_subj(P, subject), &fl);
}

/* /pat/, m/pat/, rx{pat}, regex { pat }: the regex as a closure; vals: the interpolated values (p6_regexpv) */
PN p6_regexp(Potion *P, PN cl, PN self, PN pat) {
  p6rx_fl fl;
  PN groups, pcre = p6_rx_translate(P, pat, 0, NULL, PN_TUP0(), &groups, &fl);
  return p6_rx_closure(P, pcre, groups, &fl, PN_TUP0());
}
PN p6_regexpv(Potion *P, PN cl, PN self, PN pat, PN vals) {
  p6rx_fl fl;
  PN groups, pcre = p6_rx_translate(P, pat, 0, NULL, vals, &groups, &fl);
  return p6_rx_closure(P, pcre, groups, &fl, vals);
}

/* m:P5/pat/: perl's syntax, the pattern as it is */
PN p6_rx_p5(Potion *P, PN cl, PN self, PN pat) {
  return p6_rx_closure(P, pat, PN_FALSE, NULL, PN_TUP0());
}

/* my regex name { .. } (kind token / rule / regex): known by name to the regexes translated later, <name> */
PN p6_rx_decl(Potion *P, PN cl, PN self, PN kind, PN name, PN body, PN vals) {
  PN groups, pcre;
  char nb[128];
  int rule = PN_IS_STR(kind) && !strcmp(PN_STR_PTR(kind), "rule");
  snprintf(nb, sizeof nb, "%s", PN_IS_STR(name) ? PN_STR_PTR(name) : "");
  pcre = p6_rx_translate(P, body, rule, nb, vals, &groups, NULL);
  if (!PN_IS_TABLE(p6_rx_named)) { p6_rx_named = potion_table_empty(P); potion_gc_root(P, &p6_rx_named); }
  potion_table_put(P, PN_NIL, p6_rx_named, name, PN_PUSH(PN_TUP(pcre), groups));
  return p6_rx_closure(P, pcre, groups, NULL, vals);
}

/* ---- substitution ---- */
static PN p6_subst_last; /* the value of the last s///: its match, the list of them for :g, false */

/* s with the regex rx: each match ($/ set) is replaced by repl, a closure called per match or a value; fl the
 * adverbs (:g, :x, :nth, :c, :p, :ov); the new string */
static PN p6_rx_subst_run(Potion *P, PN s, PN rx, PN repl, p6rx_fl *fl) {
  long start = fl->c >= 0 ? p6_u8byte(s, fl->c) : fl->p >= 0 ? p6_u8byte(s, fl->p) : 0, last = 0;
  int all = fl->g || fl->ov || fl->x;
  PN l = p6_rx_scan(P, s, rx, start, (int)fl->ov, fl->nth ? fl->nth : all ? fl->x : 1, fl->p >= 0), ms = PN_TUP0(), r;
  PN_SIZE k, from = 0;
  p6rx_buf o = { 0 };
  if (fl->nth) from = PN_TUPLE_LEN(l) >= (PN_SIZE)fl->nth ? (PN_SIZE)fl->nth - 1 : PN_TUPLE_LEN(l);
  if (fl->x && (long)PN_TUPLE_LEN(l) < fl->x) from = PN_TUPLE_LEN(l);
  for (k = from; k < PN_TUPLE_LEN(l); k++) {
    PN e = PN_TUPLE_AT(l, k), m = PN_TUPLE_AT(e, 0), rv;
    long bs = PN_INT(PN_TUPLE_AT(e, 1)), be = PN_INT(PN_TUPLE_AT(e, 2));
    if (bs < last) continue; /* :ov: an overlapping match is not replaced twice */
    p6_rx_setmatch(P, rx, m);
    /* a block gets the match as its argument (-> $m { .. }), a plain one also has it in $/ */
    rv = PN_IS_CLOSURE(repl) && !p6_is_rx(repl) ? p6_invoke(P, repl, P->lobby, PN_TUP(m)) : repl;
    rv = p6_strval(P, rv);
    rb_put(&o, PN_STR_PTR(s) + last, (size_t)(bs - last)); /* s is re-read: the call may have moved it */
    rb_put(&o, PN_STR_PTR(rv), PN_STR_LEN(rv));
    last = be;
    ms = PN_PUSH(ms, m);
  }
  rb_put(&o, PN_STR_PTR(s) + last, PN_STR_LEN(s) - (size_t)last);
  r = potion_str2(P, o.b ? o.b : "", o.n);
  rb_free(&o);
  p6_subst_last = all ? ms : PN_TUPLE_LEN(ms) ? PN_TUPLE_AT(ms, 0) : PN_FALSE;
  if (all) p6_rx_setmatch(P, rx, ms);
  return r;
}

/* s/pat/repl/ (mode 1: a perl pattern): the new string; repl is a closure (the replacement, a double quoted
 * string, evaluated per match) */
PN p6_subst(Potion *P, PN cl, PN self, PN s, PN pat, PN vals, PN repl, PN mode) {
  p6rx_fl fl = { 0, 0, 0, 0, -1, -1 };
  PN rx;
  if (PN_IS_INT(mode) && (PN_INT(mode) & 1)) rx = p6_rx_closure(P, pat, PN_FALSE, NULL, PN_TUP0());
  else {
    PN groups, pcre = p6_rx_translate(P, pat, 0, NULL, vals, &groups, &fl);
    rx = p6_rx_closure(P, pcre, groups, &fl, vals);
  }
  if (PN_IS_INT(mode) && (PN_INT(mode) & 2)) fl.g = 1;
  return p6_rx_subst_run(P, p6_rx_subj(P, s), rx, repl, &fl);
}
/* the value of a s/// expression (its assignment is the argument): the match or the list of the matches */
PN p6_substret(Potion *P, PN cl, PN self, PN assigned) { return p6_subst_last; }

/* ---- methods: the translator passes the arguments as one list (a native method cannot count its optional
 * arguments); named arguments are pairs ---- */
static int p6_rx_isnamed(PN a, const char *key) {
  return PN_IS_TUPLE(a) && PN_TUPLE_LEN(a) == 2 && PN_IS_STR(PN_TUPLE_AT(a, 0)) && !strcmp(PN_STR_PTR(PN_TUPLE_AT(a, 0)), key);
}
static long p6_rx_num(PN v) { return PN_IS_INT(v) ? PN_INT(v) : v == PN_TRUE ? 1 : PN_IS_DBL(v) ? (long)PN_DBL(v) : 0; }
/* the regex of a method argument: a regex, or a string matched as literal text; named :g :i :x :nth :c :p :ov
 * override its adverbs; the positional arguments after the pattern into rest */
static PN p6_rx_args(Potion *P, PN args, p6rx_fl *fl, PN *rest) {
  PN pat = PN_NIL, rx;
  PN_SIZE i;
  int n = 0, icase = 0;
  p6rx_fl over = { -1, -1, -1, -1, -2, -2 };
  if (!PN_IS_TUPLE(args)) args = PN_TUP(args);
  *rest = PN_TUP0();
  for (i = 0; i < PN_TUPLE_LEN(args); i++) {
    PN a = PN_TUPLE_AT(args, i);
    if (p6_rx_isnamed(a, "g") || p6_rx_isnamed(a, "global")) over.g = PN_TEST(PN_TUPLE_AT(a, 1)) && PN_TUPLE_AT(a, 1) != PN_FALSE;
    else if (p6_rx_isnamed(a, "i") || p6_rx_isnamed(a, "ignorecase")) icase = PN_TEST(PN_TUPLE_AT(a, 1)) && PN_TUPLE_AT(a, 1) != PN_FALSE;
    else if (p6_rx_isnamed(a, "ov") || p6_rx_isnamed(a, "overlap")) over.ov = 1;
    else if (p6_rx_isnamed(a, "x")) over.x = p6_rx_num(PN_TUPLE_AT(a, 1));
    else if (p6_rx_isnamed(a, "nth")) over.nth = p6_rx_num(PN_TUPLE_AT(a, 1));
    else if (p6_rx_isnamed(a, "c") || p6_rx_isnamed(a, "continue")) over.c = p6_rx_num(PN_TUPLE_AT(a, 1));
    else if (p6_rx_isnamed(a, "p") || p6_rx_isnamed(a, "pos")) over.p = p6_rx_num(PN_TUPLE_AT(a, 1));
    else if (n++ == 0) pat = a;
    else *rest = PN_PUSH(*rest, a);
  }
  if (p6_is_rx(pat)) {
    rx = pat;
    if (icase) rx = p6_rx_closure(P, PN_STRCAT("(?i)", PN_STR_PTR(PN_CLOSURE(pat)->data[0])), PN_CLOSURE(pat)->data[1], NULL, PN_CLOSURE(pat)->data[3]);
    p6_rx_getfl(pat, fl);
  } else {
    p6rx_buf o = { 0 };
    PN s = p6_strval(P, pat == PN_NIL ? PN_STR("") : pat);
    char *copy = strdup(PN_STR_PTR(s));
    if (!copy) potion_allocation_error();
    if (icase) rb_s(&o, "(?i)");
    rx_lit(&o, copy, strlen(copy));
    free(copy);
    rx = p6_rx_closure(P, potion_str2(P, o.b ? o.b : "", o.n), PN_TUP0(), NULL, PN_TUP0());
    rb_free(&o);
    fl->g = fl->ov = fl->x = fl->nth = 0;
    fl->c = fl->p = -1;
  }
  if (over.g >= 0) fl->g = over.g;
  if (over.ov >= 0) fl->ov = over.ov;
  if (over.x >= 0) fl->x = over.x;
  if (over.nth >= 0) fl->nth = over.nth;
  if (over.c >= -1) fl->c = over.c;
  if (over.p >= -1) fl->p = over.p;
  return rx;
}

/* $s.subst(pattern, replacement, :g ..): a string replacement is literal text, a block is called per match */
PN p6_substm(Potion *P, PN cl, PN self, PN s, PN args) {
  p6rx_fl fl;
  PN rest, rx = p6_rx_args(P, args, &fl, &rest);
  return p6_rx_subst_run(P, p6_rx_subj(P, s), rx, PN_TUPLE_LEN(rest) ? PN_TUPLE_AT(rest, 0) : PN_STR(""), &fl);
}

/* $s.match(pattern, :g ..): $/ (also set): the match, the list of the matches, or nil */
PN p6_matchm(Potion *P, PN cl, PN self, PN s, PN args) {
  p6rx_fl fl;
  PN rest, rx = p6_rx_args(P, args, &fl, &rest);
  if (p6_rx_run(P, rx, p6_rx_subj(P, s), &fl) != PN_TRUE) return fl.g || fl.ov ? PN_TUP0() : PN_NIL;
  return potion_send(P->lobby, potion_str(P, "$*MATCH"));
}

/* $s.comb(regex): the texts of the matches; $s.split(regex): the texts between them (other arguments: the
 * string methods) */
PN p6_combm(Potion *P, PN cl, PN self, PN s, PN args) {
  p6rx_fl fl;
  PN rest, rx, l, out = PN_TUP0();
  PN_SIZE k;
  if (!PN_IS_TUPLE(args) || !PN_TUPLE_LEN(args)) return potion_send(p6_rx_subj(P, s), potion_str(P, "comb"));
  if (!PN_IS_CLOSURE(PN_TUPLE_AT(args, 0))) /* comb(2), comb('b'): no regex */
    return potion_send(p6_rx_subj(P, s), potion_str(P, "comb"), PN_TUPLE_AT(args, 0), PN_TUPLE_LEN(args) > 1 ? PN_TUPLE_AT(args, 1) : PN_NIL);
  rx = p6_rx_args(P, args, &fl, &rest);
  s = p6_rx_subj(P, s);
  l = p6_rx_scan(P, s, rx, 0, (int)fl.ov, PN_TUPLE_LEN(rest) ? p6_rx_num(PN_TUPLE_AT(rest, 0)) : 0, 0);
  for (k = 0; k < PN_TUPLE_LEN(l); k++) {
    PN e = PN_TUPLE_AT(l, k);
    long bs = PN_INT(PN_TUPLE_AT(e, 1)), be = PN_INT(PN_TUPLE_AT(e, 2));
    out = PN_PUSH(out, potion_str2(P, PN_STR_PTR(s) + bs, (size_t)(be - bs)));
  }
  return out;
}
PN p6_splitm(Potion *P, PN cl, PN self, PN s, PN args) {
  p6rx_fl fl;
  PN rest, rx, l, out = PN_TUP0();
  PN_SIZE k;
  long last = 0;
  if (PN_IS_TUPLE(args) && PN_TUPLE_LEN(args) && !p6_is_rx(PN_TUPLE_AT(args, 0)))
    return potion_send(p6_rx_subj(P, s), potion_str(P, "split"), PN_TUPLE_AT(args, 0));
  rx = p6_rx_args(P, args, &fl, &rest);
  s = p6_rx_subj(P, s);
  l = p6_rx_scan(P, s, rx, 0, 0, PN_TUPLE_LEN(rest) ? p6_rx_num(PN_TUPLE_AT(rest, 0)) - 1 : 0, 0);
  for (k = 0; k < PN_TUPLE_LEN(l); k++) {
    PN e = PN_TUPLE_AT(l, k);
    long bs = PN_INT(PN_TUPLE_AT(e, 1)), be = PN_INT(PN_TUPLE_AT(e, 2));
    if (be == bs && (bs == 0 || bs == (long)PN_STR_LEN(s))) continue; /* an empty match at an end splits nothing */
    out = PN_PUSH(out, potion_str2(P, PN_STR_PTR(s) + last, (size_t)(bs - last)));
    last = be;
  }
  out = PN_PUSH(out, potion_str2(P, PN_STR_PTR(s) + last, PN_STR_LEN(s) - (size_t)last));
  return out;
}

/* ---- tr/// and .trans ---- */
/* the characters of a tr list: "a..z" ranges, \ escapes; UTF-8 characters as strings */
static PN p6_tr_chars(Potion *P, PN spec) {
  PN out = PN_TUP0();
  char *copy = strdup(PN_STR_PTR(p6_strval(P, spec))), *c;
  if (!copy) potion_allocation_error();
  for (c = copy; *c; ) {
    size_t l = rx_u8len(c, strlen(c));
    if (*c == '\\' && c[1]) { c++; l = rx_u8len(c, strlen(c)); }
    if (l == 1 && c[1] == '.' && c[2] == '.' && c[3]) { /* a..z (ASCII ranges) */
      int a = (unsigned char)c[0], b = (unsigned char)c[3], k;
      for (k = a; k <= b && k < 0x80; k++) { char ch = (char)k; out = PN_PUSH(out, potion_str2(P, &ch, 1)); }
      c += 4;
      continue;
    }
    out = PN_PUSH(out, potion_str2(P, c, l));
    c += l;
  }
  free(copy);
  return out;
}
/* s with the characters of from replaced by those of to (the last one repeats when to is shorter) */
static PN p6_tr_run(Potion *P, PN s, PN from, PN to) {
  PN f = p6_tr_chars(P, from), t = p6_tr_chars(P, to), r;
  p6rx_buf o = { 0 };
  size_t b = 0;
  s = p6_rx_subj(P, s);
  while (b < PN_STR_LEN(s)) {
    size_t l = rx_u8len(PN_STR_PTR(s) + b, PN_STR_LEN(s) - b);
    PN_SIZE k;
    int done = 0;
    for (k = 0; k < PN_TUPLE_LEN(f); k++) {
      PN fc = PN_TUPLE_AT(f, k);
      if (PN_STR_LEN(fc) == l && !memcmp(PN_STR_PTR(fc), PN_STR_PTR(s) + b, l)) {
        if (PN_TUPLE_LEN(t)) {
          PN tc = PN_TUPLE_AT(t, k < PN_TUPLE_LEN(t) ? k : PN_TUPLE_LEN(t) - 1);
          rb_put(&o, PN_STR_PTR(tc), PN_STR_LEN(tc));
        }
        done = 1;
        break;
      }
    }
    if (!done) rb_put(&o, PN_STR_PTR(s) + b, l);
    b += l;
  }
  r = potion_str2(P, o.b ? o.b : "", o.n);
  rb_free(&o);
  return r;
}
/* tr/from/to/ */
PN p6_trans(Potion *P, PN cl, PN self, PN s, PN from, PN to) { return p6_tr_run(P, s, from, to); }
/* $s.trans('abc' => 'xyz', ..): pairs of character lists (a regex key replaces its matches) */
PN p6_transm(Potion *P, PN cl, PN self, PN s, PN args) {
  PN_SIZE i;
  if (!PN_IS_TUPLE(args)) args = PN_TUP(args);
  s = p6_rx_subj(P, s);
  for (i = 0; i < PN_TUPLE_LEN(args); i++) {
    PN a = PN_TUPLE_AT(args, i);
    if (!PN_IS_TUPLE(a) || PN_TUPLE_LEN(a) != 2) continue;
    if (p6_is_rx(PN_TUPLE_AT(a, 0))) {
      p6rx_fl fl = { 1, 0, 0, 0, -1, -1 };
      s = p6_rx_subst_run(P, s, PN_TUPLE_AT(a, 0), PN_TUPLE_AT(a, 1), &fl);
    } else s = p6_tr_run(P, s, PN_TUPLE_AT(a, 0), PN_TUPLE_AT(a, 1));
  }
  return s;
}

/* ---- Match methods (a match is a table with "$text") ---- */
static int p6_is_match(Potion *P, PN m) { return PN_IS_TABLE(m) && potion_table_at(P, PN_NIL, m, potion_str(P, "$text")) != PN_NIL; }
/* the positional captures of a match; the (key, value) pairs of another hash */
static PN p6_match_list(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0();
  long k;
  if (p6_is_match(P, self)) {
    for (k = 0; ; k++) {
      PN v = potion_table_at(P, PN_NIL, self, PN_NUM(k));
      if (v == PN_NIL) break;
      out = PN_PUSH(out, v);
    }
    return out;
  }
  {
    PN keys = potion_send(self, potion_str(P, "keys"));
    PN_SIZE i;
    for (i = 0; PN_IS_TUPLE(keys) && i < PN_TUPLE_LEN(keys); i++)
      out = PN_PUSH(out, PN_PUSH(PN_TUP(PN_TUPLE_AT(keys, i)), potion_table_at(P, PN_NIL, self, PN_TUPLE_AT(keys, i))));
  }
  return out;
}
static PN p6_match_orig(Potion *P, PN cl, PN self) { return PN_IS_TABLE(self) ? potion_table_at(P, PN_NIL, self, potion_str(P, "$orig")) : PN_NIL; }
/* the text of the original string before / after the match */
static PN p6_match_side(Potion *P, PN self, int after) {
  PN o = p6_match_orig(P, PN_NIL, self), f, t;
  long b;
  if (!PN_IS_STR(o)) return PN_STR("");
  f = potion_table_at(P, PN_NIL, self, potion_str(P, "$from"));
  t = potion_table_at(P, PN_NIL, self, potion_str(P, "$to"));
  if (!after) return potion_str2(P, PN_STR_PTR(o), (size_t)p6_u8byte(o, PN_INT(f)));
  b = p6_u8byte(o, PN_INT(t));
  return potion_str2(P, PN_STR_PTR(o) + b, PN_STR_LEN(o) - (size_t)b);
}
static PN p6_match_pre(Potion *P, PN cl, PN self) { return p6_match_side(P, self, 0); }
static PN p6_match_post(Potion *P, PN cl, PN self) { return p6_match_side(P, self, 1); }
static PN p6_match_chars(Potion *P, PN cl, PN self) {
  PN t = p6_strval(P, self);
  return PN_NUM(p6_u8chars(t, (long)PN_STR_LEN(t)));
}
/* say of a match: ｢text｣ (another hash: its string) */
static PN p6_table_string_core;
static PN p6_match_string(Potion *P, PN cl, PN self) {
  if (p6_is_match(P, self)) {
    PN t = potion_table_at(P, PN_NIL, self, potion_str(P, "$text"));
    PN r = PN_STRCAT("\xEF\xBD\xA2", PN_STR_PTR(t));
    return PN_STRCAT(PN_STR_PTR(r), "\xEF\xBD\xA3");
  }
  {
    PN argv[1] = { self };
    return potion_call(P, p6_table_string_core, 1, argv);
  }
}
/* an interpolated value of a regex: undef is the empty string (a list literal would drop a nil and shift the
 * indexes of the later values) */
PN p6_rxv(Potion *P, PN cl, PN self, PN v) { return v == PN_NIL ? PN_STR("") : v; }

/* a match is Cool: these string methods of a table work on its text ($m.uc) */
static PN p6_match_fwd(Potion *P, PN cl, PN self) {
  return potion_send(p6_strval(P, self), PN_CLOSURE(cl)->data[0]);
}

static void p6_regex_init(Potion *P) {
  PN tv = PN_VTABLE(PN_TTABLE);
  potion_gc_root(P, &p6_subst_last);
  p6_table_string_core = potion_lookup(P, PN_NIL, tv, PN_string);
  potion_gc_root(P, &p6_table_string_core);
  potion_method(tv, "string", p6_match_string, 0);
  potion_method(tv, "list", p6_match_list, 0);
  {
    static const char *fwd[] = { "uc", "lc", "tc", "fc", "flip", "trim", "Int", "Numeric", "Num", "words", "ords",
                                 "succ", "pred", "uniname", 0 };
    int k;
    for (k = 0; fwd[k]; k++) {
      PN name = potion_str(P, fwd[k]), f;
      if (strcmp(fwd[k], "uc") && strcmp(fwd[k], "lc") && potion_lookup(P, PN_NIL, tv, name) != PN_NIL) continue; /* a hash method of the same name wins (not the object uc/lc of libp5) */
      f = potion_closure_new(P, (PN_F)p6_match_fwd, PN_NIL, 1);
      PN_CLOSURE(f)->data[0] = name;
      PN_TOUCH(f);
      potion_def_method(P, PN_NIL, tv, name, f);
    }
  }
  potion_method(tv, "orig", p6_match_orig, 0);
  potion_method(tv, "prematch", p6_match_pre, 0);
  potion_method(tv, "postmatch", p6_match_post, 0);
  potion_method(tv, "chars", p6_match_chars, 0);
  potion_method(P->lobby, "p6_regexp", p6_regexp, "a=o");
  potion_method(P->lobby, "p6_regexpv", p6_regexpv, "a=o,v=o");
  potion_method(P->lobby, "p6_rx_p5", p6_rx_p5, "a=o");
  potion_method(P->lobby, "p6_rx_decl", p6_rx_decl, "kind=o,name=o,body=o,vals=o");
  potion_method(P->lobby, "p6_subst", p6_subst, "s=o,p=o,v=o,r=o,m=o");
  potion_method(P->lobby, "p6_substret", p6_substret, "a=o");
  potion_method(P->lobby, "p6_substm", p6_substm, "s=o,args=o");
  potion_method(P->lobby, "p6_matchm", p6_matchm, "s=o,args=o");
  potion_method(P->lobby, "p6_combm", p6_combm, "s=o,args=o");
  potion_method(P->lobby, "p6_splitm", p6_splitm, "s=o,args=o");
  potion_method(P->lobby, "p6_transm", p6_transm, "s=o,args=o");
  potion_method(P->lobby, "p6_trans", p6_trans, "s=o,f=o,t=o");
  potion_method(P->lobby, "p6_rxv", p6_rxv, "v=o");
}
