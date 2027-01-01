/**\file lib/p5/p5uniprop.c
  \p{NAME} / \P{NAME} in perl patterns: the names PCRE2 does not know (potion_regex_prop, called by core/regex.c before
  a pattern with a property is compiled).

  PCRE2 has the general categories, the scripts, the bidi classes and the binary properties. This adds perl's other
  spellings of them (Is.., General_Category=.., the posix names), the blocks (InXxx, Block=Xxx, uniblocks.h) and the
  user defined properties (sub InXxx / IsXxx, perlunicode "User-Defined Character Properties"). An unknown name dies
  as in perl. Not known: Age, Canonical_Combining_Class and the other enumerated properties.

  uniblocks.h: the lines "FROM..TO; NAME" of Unicode's Blocks.txt, NAME in lower case without " ", "-" and "_".

  (c) 2027 perl11.com */
#define PCRE2_CODE_UNIT_WIDTH 8
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <pcre2.h>
#include "p5.h"
#include "uniblocks.h"

extern PN (*potion_regex_prop)(Potion *P, PN pattern, unsigned options);

typedef struct { char *p; size_t n, cap; } sbuf;
static void sb_add(sbuf *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) {
    b->cap = (b->n + n + 64) * 2;
    b->p = realloc(b->p, b->cap);
    if (!b->p) potion_allocation_error();
  }
  memcpy(b->p + b->n, s, n);
  b->p[b->n += n] = 0;
}

/* ---- sets of characters: sorted, disjoint ranges ---- */
typedef struct { unsigned (*r)[2]; size_t n, cap; } cset;
#define UNIMAX 0x10FFFF
static void cs_push(cset *s, unsigned lo, unsigned hi) {
  if (hi > UNIMAX) hi = UNIMAX;
  if (lo > hi) return;
  if (s->n == s->cap) {
    s->cap = s->cap ? s->cap * 2 : 16;
    s->r = realloc(s->r, s->cap * sizeof *s->r);
    if (!s->r) potion_allocation_error();
  }
  s->r[s->n][0] = lo; s->r[s->n++][1] = hi;
}
static int cs_cmp(const void *a, const void *b) {
  const unsigned *x = a, *y = b;
  return x[0] < y[0] ? -1 : x[0] > y[0];
}
static void cs_norm(cset *s) {
  size_t i, k = 0;
  if (!s->n) return;
  qsort(s->r, s->n, sizeof *s->r, cs_cmp);
  for (i = 1; i < s->n; i++)
    if (s->r[i][0] <= s->r[k][1] + 1) { if (s->r[i][1] > s->r[k][1]) s->r[k][1] = s->r[i][1]; }
    else { k++; s->r[k][0] = s->r[i][0]; s->r[k][1] = s->r[i][1]; }
  s->n = k + 1;
}
static void cs_invert(cset *s) {
  cset o = {0};
  size_t i;
  unsigned from = 0;
  for (i = 0; i < s->n; i++) {
    if (s->r[i][0] > from) cs_push(&o, from, s->r[i][0] - 1);
    from = s->r[i][1] + 1;
  }
  cs_push(&o, from, UNIMAX);
  free(s->r);
  *s = o;
}
/* A op B: '+' union, '-' A without B, '&' both */
static void cs_op(cset *a, cset *b, char op) {
  size_t i;
  if (op == '&') { cs_invert(a); cs_invert(b); }
  else if (op == '-') cs_invert(a);
  for (i = 0; i < b->n; i++) cs_push(a, b->r[i][0], b->r[i][1]);
  cs_norm(a);
  if (op != '+') cs_invert(a);
}
/* as the inside of a bracketed class; the surrogates, which PCRE2 does not take, are left out */
static void cs_class(sbuf *o, const cset *s) {
  size_t i;
  char b[40];
  for (i = 0; i < s->n; i++) {
    unsigned lo = s->r[i][0], hi = s->r[i][1];
    if (lo < 0xD800 && hi > 0xDFFF) { sb_add(o, b, (size_t)sprintf(b, "\\x{%X}-\\x{D7FF}", lo)); lo = 0xE000; }
    if (lo >= 0xD800 && lo <= 0xDFFF) lo = 0xE000;
    if (hi >= 0xD800 && hi <= 0xDFFF) hi = 0xD7FF;
    if (lo > hi) continue;
    sb_add(o, b, (size_t)sprintf(b, lo == hi ? "\\x{%X}" : "\\x{%X}-\\x{%X}", lo, hi));
  }
}

/* ---- names ---- */
static void loose(const char *s, size_t n, char *o, size_t on) { /* lower case, no " ", "-", "_" */
  size_t i, k = 0;
  for (i = 0; i < n && k + 1 < on; i++) if (!isspace((unsigned char)s[i]) && s[i] != '-' && s[i] != '_') o[k++] = (char)tolower((unsigned char)s[i]);
  o[k] = 0;
}
static const char *const prop_names[] = { /* loose name, what PCRE2 calls it (the inside of a class), the same negated */
  "casedletter", "\\p{L&}", "\\P{L&}", "lc", "\\p{L&}", "\\P{L&}", "l&", "\\p{L&}", "\\P{L&}", "l", "\\p{L}", "\\P{L}",
  "letter", "\\p{L}", "\\P{L}", "uppercaseletter", "\\p{Lu}", "\\P{Lu}", "lowercaseletter", "\\p{Ll}", "\\P{Ll}",
  "titlecaseletter", "\\p{Lt}", "\\P{Lt}", "titlecase", "\\p{Lt}", "\\P{Lt}", "title", "\\p{Lt}", "\\P{Lt}",
  "modifierletter", "\\p{Lm}", "\\P{Lm}", "otherletter", "\\p{Lo}", "\\P{Lo}", "mark", "\\p{M}", "\\P{M}", "combiningmark", "\\p{M}", "\\P{M}",
  "nonspacingmark", "\\p{Mn}", "\\P{Mn}", "spacingmark", "\\p{Mc}", "\\P{Mc}", "enclosingmark", "\\p{Me}", "\\P{Me}",
  "number", "\\p{N}", "\\P{N}", "decimalnumber", "\\p{Nd}", "\\P{Nd}", "digit", "\\p{Nd}", "\\P{Nd}", "xposixdigit", "\\p{Nd}", "\\P{Nd}",
  "letternumber", "\\p{Nl}", "\\P{Nl}", "othernumber", "\\p{No}", "\\P{No}", "punctuation", "\\p{P}", "\\P{P}", "punct", "\\p{P}", "\\P{P}",
  "connectorpunctuation", "\\p{Pc}", "\\P{Pc}", "dashpunctuation", "\\p{Pd}", "\\P{Pd}", "openpunctuation", "\\p{Ps}", "\\P{Ps}",
  "closepunctuation", "\\p{Pe}", "\\P{Pe}", "initialpunctuation", "\\p{Pi}", "\\P{Pi}", "finalpunctuation", "\\p{Pf}", "\\P{Pf}",
  "otherpunctuation", "\\p{Po}", "\\P{Po}", "symbol", "\\p{S}", "\\P{S}", "mathsymbol", "\\p{Sm}", "\\P{Sm}", "currencysymbol", "\\p{Sc}", "\\P{Sc}",
  "modifiersymbol", "\\p{Sk}", "\\P{Sk}", "othersymbol", "\\p{So}", "\\P{So}", "separator", "\\p{Z}", "\\P{Z}", "spaceseparator", "\\p{Zs}", "\\P{Zs}",
  "lineseparator", "\\p{Zl}", "\\P{Zl}", "paragraphseparator", "\\p{Zp}", "\\P{Zp}", "other", "\\p{C}", "\\P{C}", "control", "\\p{Cc}", "\\P{Cc}",
  "cntrl", "\\p{Cc}", "\\P{Cc}", "xposixcntrl", "\\p{Cc}", "\\P{Cc}", "format", "\\p{Cf}", "\\P{Cf}", "surrogate", "\\p{Cs}", "\\P{Cs}",
  "privateuse", "\\p{Co}", "\\P{Co}", "unassigned", "\\p{Cn}", "\\P{Cn}", "assigned", "\\P{Cn}", "\\p{Cn}",
  "alpha", "\\p{Alphabetic}", "\\P{Alphabetic}", "xposixalpha", "\\p{Alphabetic}", "\\P{Alphabetic}",
  "alnum", "\\p{Alphabetic}\\p{Nd}", "^\\p{Alphabetic}\\p{Nd}", "xposixalnum", "\\p{Alphabetic}\\p{Nd}", "^\\p{Alphabetic}\\p{Nd}",
  "lower", "\\p{Lowercase}", "\\P{Lowercase}", "xposixlower", "\\p{Lowercase}", "\\P{Lowercase}",
  "upper", "\\p{Uppercase}", "\\P{Uppercase}", "xposixupper", "\\p{Uppercase}", "\\P{Uppercase}",
  "ascii", "\\x00-\\x7f", "\\x{80}-\\x{D7FF}\\x{E000}-\\x{10FFFF}", "blank", "\\h", "\\H", "horizspace", "\\h", "\\H", "xposixblank", "\\h", "\\H",
  "vertspace", "\\v", "\\V", "graph", "[:graph:]", "[:^graph:]", "xposixgraph", "[:graph:]", "[:^graph:]", "print", "[:print:]", "[:^print:]",
  "xposixprint", "[:print:]", "[:^print:]", "space", "\\s", "\\S", "spaceperl", "\\s", "\\S", "xposixspace", "\\s", "\\S", "xperlspace", "\\s", "\\S",
  "word", "\\w", "\\W", "xposixword", "\\w", "\\W", "w", "\\w", "\\W", "xposixpunct", "[:punct:]", "[:^punct:]",
  "xdigit", "\\p{Hex_Digit}", "\\P{Hex_Digit}", "xposixxdigit", "\\p{Hex_Digit}", "\\P{Hex_Digit}",
  "any", "\\x{0}-\\x{D7FF}\\x{E000}-\\x{10FFFF}", "", "all", "\\x{0}-\\x{D7FF}\\x{E000}-\\x{10FFFF}", "", "unicode", "\\x{0}-\\x{D7FF}\\x{E000}-\\x{10FFFF}", "",
  NULL };
static const struct { const char *name; const char *r; } posix_ascii[] = { /* PosixXxx: the ASCII characters, pairs */
  { "posixalpha", "AZaz" }, { "posixalnum", "09AZaz" }, { "posixdigit", "09" }, { "posixlower", "az" }, { "posixupper", "AZ" },
  { "posixword", "09AZ__az" }, { "posixpunct", "!/:@[`{~" }, { "posixxdigit", "09AFaf" }, { "posixgraph", "!~" }, { "posixprint", " ~" },
  { "posixspace", "\t\r  " }, { "perlspace", "\t\r  " }, { "posixblank", "\t\t  " }, { "posixcntrl", "\x01\x1f\x7f\x7f" }, { NULL, NULL } };

static const struct { const char *name, *s; } prop_alias[] = {
  /* blocks */ { "greek", "greekandcoptic" }, { "hangul", "hangulsyllables" }, { "jamo", "hanguljamo" }, { "latin1sup", "latin1supplement" },
  { "latinexta", "latinextendeda" }, { "latinextb", "latinextendedb" }, { "latinextadditional", "latinextendedadditional" },
  { "diacriticals", "combiningdiacriticalmarks" }, { "cjk", "cjkunifiedideographs" }, { "punctuation", "generalpunctuation" },
  { "mathoperators", "mathematicaloperators" }, { "katakanaext", "katakanaphoneticextensions" }, { "cyrillicsup", "cyrillicsupplement" },
  { "ascii", "basiclatin" }, { "latin1", "latin1supplement" },
  /* bidi classes */ { "bc:lefttoright", "bc:l" }, { "bc:righttoleft", "bc:r" }, { "bc:arabicletter", "bc:al" }, { "bc:europeannumber", "bc:en" },
  { "bc:europeanseparator", "bc:es" }, { "bc:europeanterminator", "bc:et" }, { "bc:arabicnumber", "bc:an" }, { "bc:commonseparator", "bc:cs" },
  { "bc:nonspacingmark", "bc:nsm" }, { "bc:boundaryneutral", "bc:bn" }, { "bc:paragraphseparator", "bc:b" }, { "bc:segmentseparator", "bc:s" },
  { "bc:whitespace", "bc:ws" }, { "bc:otherneutral", "bc:on" }, { NULL, NULL } };
static const char *alias_of(const char *n) {
  int i;
  for (i = 0; prop_alias[i].name; i++) if (!strcmp(prop_alias[i].name, n)) return prop_alias[i].s;
  return n;
}
/* does PCRE2 take \p{NAME}? */
static int pcre_knows(const char *name) {
  char b[300];
  int err;
  PCRE2_SIZE off;
  pcre2_code *c;
  if (snprintf(b, sizeof b, "\\p{%s}", name) >= (int)sizeof b) return 0;
  c = pcre2_compile((PCRE2_SPTR)b, PCRE2_ZERO_TERMINATED, PCRE2_UTF | PCRE2_UCP, &err, &off, NULL);
  if (!c) return 0;
  pcre2_code_free(c);
  return 1;
}
/* the characters a class body matches: one pass over all of Unicode */
static void cs_of_class(cset *s, const char *body) {
  static char *all;
  static size_t alln;
  sbuf b = {0};
  int err;
  PCRE2_SIZE off, at = 0;
  pcre2_code *c;
  pcre2_match_data *m;
  if (!all) {
    unsigned u;
    all = malloc(4 * 0x110000);
    if (!all) potion_allocation_error();
    for (u = 0; u <= UNIMAX; u++) {
      if (u >= 0xD800 && u <= 0xDFFF) continue;
      if (u < 0x80) all[alln++] = (char)u;
      else if (u < 0x800) { all[alln++] = (char)(0xC0 | u >> 6); all[alln++] = (char)(0x80 | (u & 63)); }
      else if (u < 0x10000) { all[alln++] = (char)(0xE0 | u >> 12); all[alln++] = (char)(0x80 | (u >> 6 & 63)); all[alln++] = (char)(0x80 | (u & 63)); }
      else { all[alln++] = (char)(0xF0 | u >> 18); all[alln++] = (char)(0x80 | (u >> 12 & 63)); all[alln++] = (char)(0x80 | (u >> 6 & 63)); all[alln++] = (char)(0x80 | (u & 63)); }
    }
  }
  sb_add(&b, "[", 1); sb_add(&b, body, strlen(body)); sb_add(&b, "]++", 3);
  c = pcre2_compile((PCRE2_SPTR)b.p, b.n, PCRE2_UTF | PCRE2_UCP, &err, &off, NULL);
  free(b.p);
  if (!c) return;
  m = pcre2_match_data_create(1, NULL);
  while (at < alln && pcre2_match(c, (PCRE2_SPTR)all, alln, at, PCRE2_NO_UTF_CHECK, m, NULL) >= 0) {
    PCRE2_SIZE *ov = pcre2_get_ovector_pointer(m);
    const unsigned char *p;
    unsigned v[2];
    int k;
    for (k = 0; k < 2; k++) { /* the first and the last character of the run */
      p = (const unsigned char *)all + (k ? ov[1] - 1 : ov[0]);
      while ((*p & 0xC0) == 0x80) p--;
      v[k] = *p < 0x80 ? *p : *p < 0xE0 ? (*p & 31u) << 6 | (p[1] & 63u) : *p < 0xF0 ? (*p & 15u) << 12 | (p[1] & 63u) << 6 | (p[2] & 63u)
           : (*p & 7u) << 18 | (p[1] & 63u) << 12 | (p[2] & 63u) << 6 | (p[3] & 63u);
    }
    cs_push(s, v[0], v[1]);
    at = ov[1];
  }
  pcre2_match_data_free(m);
  pcre2_code_free(c);
}

/* the class body for \p{NAME} (NEG: \P) into O; 0: no such property. USER: the characters of a user defined one */
static int prop_user(Potion *P, const char *name, int ci, cset *out, int depth, char *bad, size_t badn);
static int prop_body(Potion *P, const char *name, size_t n, int neg, int ci, sbuf *o, int depth, char *bad, size_t badn) {
  char nm[200], key[200], *v;
  cset s = {0};
  int i, set = 0;
  while (n && isspace((unsigned char)*name)) { name++; n--; }
  if (n && *name == '^') { neg = !neg; name++; n--; }
  while (n && isspace((unsigned char)*name)) { name++; n--; }
  while (n && isspace((unsigned char)name[n - 1])) n--;
  if (!n || n >= sizeof nm) return 0;
  memcpy(key, name, n); key[n] = 0;
  i = prop_user(P, key, ci, &s, depth, bad, badn);
  if (i < 0) return 0;
  if (i) set = 1;
  if (!strncmp(key, "utf8::", 6)) memmove(key, key + 6, strlen(key + 6) + 1);
  if (!set && strstr(key, "::")) return 0;
  if (!set) {
    char *eq = strpbrk(key, "=:"), vb[200];
    if (eq) { /* PROP=VALUE */
      loose(eq + 1, strlen(eq + 1), vb, sizeof vb);
      loose(key, (size_t)(eq - key), nm, sizeof nm);
      if (!strncmp(nm, "is", 2) && nm[2]) memmove(nm, nm + 2, strlen(nm + 2) + 1);
      if (!strcmp(nm, "gc") || !strcmp(nm, "generalcategory") || !strcmp(nm, "category")) strcpy(nm, vb);
      else if (!strcmp(nm, "blk") || !strcmp(nm, "block")) snprintf(nm, sizeof nm, "in%.190s", vb);
      else if (!strcmp(nm, "sc") || !strcmp(nm, "script") || !strcmp(nm, "scx") || !strcmp(nm, "scriptextensions")) {
        int x = !strcmp(nm, "scx") || !strcmp(nm, "scriptextensions");
        snprintf(nm, sizeof nm, "%s:%.190s", x ? "scx" : "sc", vb);
      } else if (!strcmp(nm, "bc") || !strcmp(nm, "bidiclass")) { char bb[200]; snprintf(bb, sizeof bb, "bc:%.190s", vb); strcpy(nm, alias_of(bb)); }
      else if (!strcmp(vb, "y") || !strcmp(vb, "yes") || !strcmp(vb, "t") || !strcmp(vb, "true")) ;
      else if (!strcmp(vb, "n") || !strcmp(vb, "no") || !strcmp(vb, "f") || !strcmp(vb, "false")) neg = !neg;
      else return 0;
    } else {
      loose(key, strlen(key), nm, sizeof nm);
      if (key[0] && !strcmp(key, "L_")) strcpy(nm, "l&");
      if (!strncmp(nm, "is", 2) && nm[2]) memmove(nm, nm + 2, strlen(nm + 2) + 1);
    }
    for (i = 0; prop_names[i]; i += 3)
      if (!strcmp(prop_names[i], nm)) { v = (char *)prop_names[i + (neg ? 2 : 1)];
        if (!*v) return 2; /* \P{Any}: nothing */
        sb_add(o, v, strlen(v)); return 1; }
    for (i = 0; posix_ascii[i].name && !set; i++)
      if (!strcmp(posix_ascii[i].name, nm)) { const char *r; for (r = posix_ascii[i].r; *r; r += 2) cs_push(&s, (unsigned char)r[0], (unsigned char)r[1]); set = 1; }
    if (!set && strncmp(nm, "in", 2) && pcre_knows(nm)) {
      sb_add(o, neg ? "\\P{" : "\\p{", 3); sb_add(o, nm, strlen(nm)); sb_add(o, "}", 1);
      return 1;
    }
    for (i = 0; p5_blocks[i].name && !set; i++)
      if (!strcmp(p5_blocks[i].name, nm) || (!strncmp(nm, "in", 2) && !strcmp(p5_blocks[i].name, alias_of(nm + 2)))) { cs_push(&s, p5_blocks[i].lo, p5_blocks[i].hi); set = 1; }
    if (!set && !strcmp(nm, "latin1")) { cs_push(&s, 0x80, 0xFF); set = 1; }
    if (!set && !strncmp(nm, "in", 2) && pcre_knows(nm)) {
      sb_add(o, neg ? "\\P{" : "\\p{", 3); sb_add(o, nm, strlen(nm)); sb_add(o, "}", 1);
      return 1;
    }
    if (!set) return 0;
  }
  if (neg) cs_invert(&s);
  i = s.n ? 1 : 2;
  cs_class(o, &s);
  free(s.r);
  return i;
}
/* sub InXxx / IsXxx (in the package of NAME, else main): 1 and its characters, 0: no such sub, -1: a bad line (BAD) */
static int prop_user(Potion *P, const char *name, int ci, cset *out, int depth, char *bad, size_t badn) {
  const char *last = strrchr(name, ':'), *l;
  char qn[220], *text, *s, *e;
  PN f, r;
  last = last ? last + 1 : name;
  if (strncmp(last, "In", 2) && strncmp(last, "Is", 2)) return 0;
  if (!strncmp(name, "utf8::", 6) || depth > 8) return 0;
  for (l = last; *l; l++) if (!isalnum((unsigned char)*l) && *l != '_' && !(*l & 0x80)) return 0;
  f = PN_NIL;
  if (last == name) {
    PN pkg = potion_send(P->lobby, PN_STR("$P5::EVALPKG"));
    if (PN_IS_STR(pkg) && PN_STR_LEN(pkg)) { snprintf(qn, sizeof qn, "%.100s::%s", PN_STR_PTR(pkg), name); f = p5_sub_get(P, potion_str(P, qn)); }
  }
  if (f == PN_NIL) f = p5_sub_get(P, potion_str(P, name));
  if (f == PN_NIL) { snprintf(qn, sizeof qn, "main::%s", name); f = p5_sub_get(P, potion_str(P, qn)); }
  if (f == PN_NIL && !strncmp(name, "main::", 6)) f = p5_sub_get(P, potion_str(P, name + 6));
  if (f == PN_NIL) return 0;
  { PN a = PN_PUSH(PN_TUP0(), ci ? PN_NUM(1) : PN_NUM(0)); r = potion_send(f, PN_STR("p5callv"), a); }
  r = p5_tostr(P, p5_listret_scalar(r));
  text = strdup(PN_STR_PTR(r)); /* the nested subs allocate */
  if (!text) potion_allocation_error();
  for (s = text; *s; s = e) {
    unsigned lo, hi;
    char *q, *h;
    e = strchr(s, '\n');
    if (e) *e++ = 0; else e = s + strlen(s);
    if ((q = strchr(s, '#'))) *q = 0;
    while (*s == ' ' || *s == '\t') s++;
    for (q = s + strlen(s); q > s && isspace((unsigned char)q[-1]); ) *--q = 0;
    if (!*s) continue;
    if (strchr("+-!&", *s)) { /* +utf8::Name, -main::IsFoo, !utf8::Name, &utf8::Name */
      cset b = {0};
      sbuf body = {0};
      char op = *s++;
      while (isspace((unsigned char)*s)) s++;
      if (s[strspn(s, "0123456789abcdefABCDEF \t.")] == 0) { /* -0061: a range */
        lo = (unsigned)strtoul(s, &h, 16);
        while (*h == ' ' || *h == '\t' || *h == '.') h++;
        cs_push(&b, lo, *h ? (unsigned)strtoul(h, NULL, 16) : lo);
        if (op == '!') cs_invert(&b);
        cs_op(out, &b, op == '!' ? '+' : op);
        free(b.r);
        continue;
      }
      switch (prop_body(P, s, strlen(s), op == '!', ci, &body, depth + 1, bad, badn)) {
        case 0: snprintf(bad, badn, "%s", s); free(text); free(body.p); return -1;
        case 1: cs_of_class(&b, body.p);
      }
      free(body.p);
      cs_op(out, &b, op == '!' ? '+' : op);
      free(b.r);
      continue;
    }
    lo = (unsigned)strtoul(s, &h, 16);
    if (h == s) { snprintf(bad, badn, "%s", s); free(text); return -1; }
    while (*h == ' ' || *h == '\t' || *h == '.') h++;
    hi = *h ? (unsigned)strtoul(h, NULL, 16) : lo;
    cs_push(out, lo, hi);
    cs_norm(out);
  }
  free(text);
  return 1;
}

/* the pattern with every \p and \P PCRE2 would reject or read differently replaced */
static PN p5_regex_prop(Potion *P, PN pattern, unsigned options) {
  size_t n = PN_STR_LEN(pattern), i = 0;
  char *p = malloc(n + 1);
  sbuf o = {0};
  int cls = 0, changed = 0;
  PN r = pattern;
  if (!p) potion_allocation_error();
  memcpy(p, PN_STR_PTR(pattern), n); p[n] = 0;
  while (i < n) {
    if (p[i] == '\\' && i + 1 < n) {
      size_t a, b, end;
      sbuf body = {0};
      char bad[200] = "";
      int ok;
      if (p[i + 1] == 'Q') { a = i; while (i < n && !(p[i] == '\\' && p[i + 1] == 'E')) i++; sb_add(&o, p + a, i - a); continue; }
      if (p[i + 1] != 'p' && p[i + 1] != 'P') { sb_add(&o, p + i, 2); i += 2; continue; }
      a = i + 2;
      if (a < n && p[a] == '{') { char *c = strchr(p + a, '}'); if (!c) { sb_add(&o, p + i, 2); i += 2; continue; } a++; b = (size_t)(c - p); end = b + 1; }
      else if (a < n) { b = a + 1; end = b; }
      else { sb_add(&o, p + i, 2); i += 2; continue; }
      ok = prop_body(P, p + a, b - a, p[i + 1] == 'P', (options & PCRE2_CASELESS) != 0, &body, 0, bad, sizeof bad);
      if (!ok) { /* perl's message */
        sbuf m = {0};
        size_t k;
        PN msg;
        const char *q;
        int undef_user = !bad[0] && (!strncmp(p + a, "Is", 2) || !strncmp(p + a, "In", 2));
        for (k = a; undef_user && k < b; k++) if (!isalnum((unsigned char)p[k]) && p[k] != '_') undef_user = 0;
        if (undef_user) { q = "Unknown user-defined property name \\p{main::"; sb_add(&m, q, strlen(q)); sb_add(&m, p + a, b - a); sb_add(&m, "}", 1); }
        else {
          q = "Can't find Unicode property definition \""; sb_add(&m, q, strlen(q));
          if (bad[0]) { sb_add(&m, bad, strlen(bad)); sb_add(&m, "\" in expansion of ", 18); sb_add(&m, p + a, b - a); }
          else { sb_add(&m, p + a, b - a); sb_add(&m, "\"", 1); }
          q = " in regex; marked by <-- HERE in m/"; sb_add(&m, q, strlen(q));
          sb_add(&m, p, end); q = " <-- HERE "; sb_add(&m, q, strlen(q)); sb_add(&m, p + end, n - end); sb_add(&m, "/", 1);
        }
        msg = potion_str2(P, m.p, m.n);
        free(m.p); free(p); free(o.p); free(body.p);
        return potion_send(P->lobby, PN_STR("die"), msg);
      }
      if (ok == 2) { if (!cls) sb_add(&o, "(?!)", 4); } /* the empty set */
      else if (cls && body.p[0] == '^') sb_add(&o, "[:^alnum:]", 10); /* \P{Alnum} inside a class: no marks */
      else if (cls) sb_add(&o, body.p, body.n);
      else if (body.p[0] == '\\' && (body.n == 2 || (body.p[2] == '{' && strchr(body.p, '}') == body.p + body.n - 1 && (body.p[1] | 32) == 'p'))) sb_add(&o, body.p, body.n);
      else { sb_add(&o, "[", 1); sb_add(&o, body.p, body.n); sb_add(&o, "]", 1); }
      free(body.p);
      if (o.n != end || memcmp(o.p, p, end)) changed = 1;
      i = end;
      continue;
    }
    if (cls) { if (p[i] == '[' && p[i + 1] == ':') { char *c = strstr(p + i, ":]"); if (c) { sb_add(&o, p + i, (size_t)(c + 2 - p) - i); i = (size_t)(c + 2 - p); continue; } } if (p[i] == ']') cls = 0; }
    else if (p[i] == '[') { cls = 1; sb_add(&o, p + i++, 1); if (i < n && p[i] == '^') sb_add(&o, p + i++, 1); if (i < n && p[i] == ']') sb_add(&o, p + i++, 1); continue; }
    sb_add(&o, p + i, 1); i++;
  }
  if (changed) r = potion_str2(P, o.p, o.n);
  free(p); free(o.p);
  return r;
}
void p5_uniprop_init(Potion *P) { potion_regex_prop = p5_regex_prop; }
