/* p6uni.c - Unicode for the p6 strings (included by libp6.c): graphemes (UAX #29), normal forms (UAX #15), case
 * mappings, the Uni types. A Raku string is a sequence of graphemes: here it is UTF-8 in NFC (literals, decoded
 * and joined text are normalized), and positions and lengths count graphemes. The tables: tools/gen-p6uni.py */
#include "p6uni.h"

#define P6U_FIND(tab, c) ({ long lo_ = 0, hi_ = (long)(sizeof tab / sizeof tab[0]) - 1, r_ = -1; \
  while (lo_ <= hi_) { long m_ = (lo_ + hi_) / 2; if ((c) < tab[m_].lo) hi_ = m_ - 1; else if ((c) > tab[m_].hi) lo_ = m_ + 1; else { r_ = m_; break; } } r_; })
#define P6U_FINDC(tab, x) ({ long lo_ = 0, hi_ = (long)(sizeof tab / sizeof tab[0]) - 1, r_ = -1; \
  while (lo_ <= hi_) { long m_ = (lo_ + hi_) / 2; if ((x) < tab[m_].c) hi_ = m_ - 1; else if ((x) > tab[m_].c) lo_ = m_ + 1; else { r_ = m_; break; } } r_; })

static int p6u_class(unsigned long c) {
  long i;
  if (c >= 0x20 && c < 0x7f) return GB_Other;
  if (c >= 0xac00 && c <= 0xd7a3) return (c - 0xac00) % 28 ? GB_LVT : GB_LV;
  i = P6U_FIND(p6u_gcb, c);
  return i < 0 ? GB_Other : p6u_gcb[i].v;
}
/* one character of valid or invalid UTF-8 (a stray byte is itself); its length in *l */
static unsigned long p6u_get(const unsigned char *s, size_t n, int *l) {
  int k = s[0] < 0x80 ? 1 : s[0] >= 0xc2 && s[0] < 0xe0 ? 2 : s[0] >= 0xe0 && s[0] < 0xf0 ? 3 : s[0] >= 0xf0 && s[0] < 0xf8 ? 4 : 1, i;
  unsigned long c = s[0];
  *l = 1;
  if (k == 1 || (size_t)k > n) return c;
  c &= 0x7f >> k;
  for (i = 1; i < k; i++) { if ((s[i] & 0xc0) != 0x80) return s[0]; c = (c << 6) | (s[i] & 63); }
  *l = k;
  return c;
}
/* the bytes of the first grapheme of S */
static size_t p6u_gnext(const unsigned char *s, size_t n) {
  int l, a, b, ri, pict, conj;
  size_t i;
  if (!n) return 0;
  if (s[0] < 0x80 && s[0] != '\r' && (n == 1 || s[1] < 0x80)) return 1;
  a = p6u_class(p6u_get(s, n, &l));
  i = (size_t)l;
  ri = (a & 15) == GB_Regional_Indicator;
  pict = (a & 15) == GB_ExtPict;       /* 1: ExtPict Extend*, 2: .. ZWJ */
  conj = (a & 48) == GB_IC;             /* 1: a consonant (and extenders), 2: with a linker */
  while (i < n) {
    int ca = a & 15, cb, brk = 1, ib;
    if (s[i] < 0x80 && s[i] >= 0x20 && ca != GB_Prepend) break;
    b = p6u_class(p6u_get(s + i, n - i, &l));
    cb = b & 15; ib = b & 48;
    if (ca == GB_CR && cb == GB_LF) brk = 0;
    else if (ca == GB_CR || ca == GB_LF || ca == GB_Control || cb == GB_CR || cb == GB_LF || cb == GB_Control) brk = 1;
    else if (ca == GB_L && (cb == GB_L || cb == GB_V || cb == GB_LV || cb == GB_LVT)) brk = 0;
    else if ((ca == GB_LV || ca == GB_V) && (cb == GB_V || cb == GB_T)) brk = 0;
    else if ((ca == GB_LVT || ca == GB_T) && cb == GB_T) brk = 0;
    else if (cb == GB_Extend || cb == GB_ZWJ || cb == GB_SpacingMark || ca == GB_Prepend) brk = 0;
    else if (conj == 2 && ib == GB_IC) brk = 0;
    else if (pict == 2 && cb == GB_ExtPict) brk = 0;
    else if (ri == 1 && cb == GB_Regional_Indicator) brk = 0;
    if (brk) break;
    ri = cb == GB_Regional_Indicator ? ri + 1 : 0;
    pict = cb == GB_ExtPict ? 1 : cb == GB_Extend && pict == 1 ? 1 : cb == GB_ZWJ && pict == 1 ? 2 : 0;
    conj = ib == GB_IC ? 1 : ib == GB_IL && conj ? 2 : ib == GB_IE ? conj : 0;
    a = b;
    i += (size_t)l;
  }
  return i;
}
static int p6u_ascii(const char *s, size_t n) { size_t i; for (i = 0; i < n; i++) if ((unsigned char)s[i] >= 0x80 || s[i] == '\r') return 0; return 1; }

/* ---- normal forms, on arrays of code points ---- */
typedef struct { unsigned *c; size_t n, cap; } p6u_buf;
static void p6u_add(p6u_buf *b, unsigned long c) {
  if (b->n == b->cap) { b->cap = b->cap ? b->cap * 2 : 32; b->c = realloc(b->c, b->cap * sizeof *b->c); if (!b->c) potion_allocation_error(); }
  b->c[b->n++] = (unsigned)c;
}
static int p6u_cc(unsigned long c) { long i; if (c < 0x300) return 0; i = P6U_FIND(p6u_ccc, c); return i < 0 ? 0 : p6u_ccc[i].v; }
static void p6u_decomp(p6u_buf *o, unsigned long c, int compat) {
  long i;
  int k;
  if (c < 0xa0) { p6u_add(o, c); return; }
  if (c >= 0xac00 && c <= 0xd7a3) { /* Hangul */
    unsigned long s = c - 0xac00;
    p6u_add(o, 0x1100 + s / 588); p6u_add(o, 0x1161 + s % 588 / 28);
    if (s % 28) p6u_add(o, 0x11a7 + s % 28);
    return;
  }
  i = P6U_FINDC(p6u_dec, c);
  if (i >= 0 && compat && p6u_dec[i].kn) { for (k = 0; k < p6u_dec[i].kn; k++) p6u_add(o, p6u_pool[p6u_dec[i].k + k]); return; }
  if (i >= 0 && p6u_dec[i].dn) { for (k = 0; k < p6u_dec[i].dn; k++) p6u_add(o, p6u_pool[p6u_dec[i].d + k]); return; }
  p6u_add(o, c);
}
static unsigned p6u_compose(unsigned a, unsigned b) { /* 0: none */
  long lo = 0, hi = (long)(sizeof p6u_comp / sizeof p6u_comp[0]) - 1;
  if (a >= 0x1100 && a < 0x1113 && b >= 0x1161 && b < 0x1176) return 0xac00 + ((a - 0x1100) * 21 + (b - 0x1161)) * 28;
  if (a >= 0xac00 && a <= 0xd7a3 && !((a - 0xac00) % 28) && b > 0x11a7 && b < 0x11c3) return a + (b - 0x11a7);
  while (lo <= hi) {
    long m = (lo + hi) / 2;
    if (p6u_comp[m].a < a || (p6u_comp[m].a == a && p6u_comp[m].b < b)) lo = m + 1;
    else if (p6u_comp[m].a > a || p6u_comp[m].b > b) hi = m - 1;
    else return p6u_comp[m].c;
  }
  return 0;
}
/* B in the form: compat K, composed C */
static void p6u_norm(p6u_buf *b, int compat, int compose) {
  p6u_buf o = { 0, 0, 0 };
  size_t i, j;
  for (i = 0; i < b->n; i++) p6u_decomp(&o, b->c[i], compat);
  for (i = 1; i < o.n; i++) { /* the canonical order: a stable sort of each run of marks */
    int k = p6u_cc(o.c[i]);
    unsigned c = o.c[i];
    if (!k) continue;
    for (j = i; j > 0 && p6u_cc(o.c[j - 1]) > k; j--) o.c[j] = o.c[j - 1];
    o.c[j] = c;
  }
  if (compose && o.n) {
    size_t out = 1;
    long starter = p6u_cc(o.c[0]) ? -1 : 0;
    int last = p6u_cc(o.c[0]) ? 256 : 0;
    for (i = 1; i < o.n; i++) {
      unsigned c = o.c[i], r;
      int k = p6u_cc(c);
      if (starter >= 0 && (last < k || last == 0) && (r = p6u_compose(o.c[starter], c))) { o.c[starter] = r; continue; }
      if (!k) starter = (long)out;
      last = k;
      o.c[out++] = c;
    }
    o.n = out;
  }
  free(b->c);
  *b = o;
}
static void p6u_from(p6u_buf *b, const char *s, size_t n) { size_t i; int l; for (i = 0; i < n; i += (size_t)l) p6u_add(b, p6u_get((const unsigned char *)s + i, n - i, &l)); }
static PN p6u_tostr(Potion *P, p6u_buf *b) {
  char *t = malloc(b->n * 4 + 1);
  size_t i, o = 0;
  PN r;
  if (!t) potion_allocation_error();
  for (i = 0; i < b->n; i++) o += (size_t)p6_cp_enc(b->c[i], t + o);
  r = PN_STRN(t, o);
  free(t);
  return r;
}
/* the string in NFC; the string itself when nothing can change (no character from U+0300 on) */
static PN p6u_nfc(Potion *P, PN s) {
  p6u_buf b = { 0, 0, 0 };
  size_t i, n;
  const unsigned char *p;
  if (!PN_IS_STR(s)) return s;
  p = (const unsigned char *)PN_STR_PTR(s); n = PN_STR_LEN(s);
  for (i = 0; i < n && p[i] < 0xcc; i++) { }
  if (i == n) return s;
  for (i = 0; i < n; ) { int l; unsigned long c = p6u_get(p + i, n - i, &l); if (l == 1 && c >= 0x80) return s; i += (size_t)l; } /* bytes, no text */
  p6u_from(&b, (const char *)p, n);
  p6u_norm(&b, 0, 1);
  s = p6u_tostr(P, &b);
  free(b.c);
  return s;
}
static PN p6_nfc(Potion *P, PN cl, PN self, PN s) { return p6u_nfc(P, s); }

/* the characters a string is counted in: the letters and digits of some scripts (S03, Autoincrement precedence) */
static const struct { unsigned long lo, hi, skip; } p6_mag[] = { { 'A', 'Z', 0 }, { 'a', 'z', 0 }, { '0', '9', 0 }, { 0x391, 0x3a9, 0x3a2 }, { 0x3b1, 0x3c9, 0x3c2 },
  { 0x5d0, 0x5ea, 0 }, { 0x410, 0x42f, 0 }, { 0x430, 0x44f, 0 }, { 0x660, 0x669, 0 }, { 0x6f0, 0x6f9, 0 }, { 0x966, 0x96f, 0 }, { 0x9e6, 0x9ef, 0 }, { 0xa66, 0xa6f, 0 },
  { 0xae6, 0xaef, 0 }, { 0xb66, 0xb6f, 0 }, { 0xe50, 0xe59, 0 }, { 0xff10, 0xff19, 0 }, { 0x2070, 0x2079, 0 }, { 0x2080, 0x2089, 0 }, { 0x2160, 0x216b, 0 }, { 0x2170, 0x217b, 0 }, { 0x2460, 0x2473, 0 },
  { 0x249c, 0x24b5, 0 }, { 0x2581, 0x2588, 0 }, { 0x2680, 0x2685, 0 }, { 0x1f37a, 0x1f37b, 0 }, { 0, 0, 0 } };
static int p6_magof(unsigned long c) { int k; for (k = 0; p6_mag[k].hi; k++) if (c >= p6_mag[k].lo && c <= p6_mag[k].hi) return k; return -1; }
/* the next (UP) or previous value of a string: the last run of counted characters in front of the first `.` is one
 * number in them: "az" -> "ba", "Zz9" -> "AAa0", "b0" <- "a9"; "a0" has no previous one */
static PN p6_strstep(Potion *P, PN self, int up) {
  long n, e, i, st, k;
  unsigned long *c = p6_cps(self, &n), ins = 0;
  p6u_buf b = { 0, 0, 0 };
  PN r;
  for (e = 0; e < n && c[e] != '.'; e++) { }
  for (e--; e >= 0 && p6_magof(c[e]) < 0; e--) { }
  if (e < 0) { free(c); return self; }
  for (st = e; st > 0 && p6_magof(c[st - 1]) >= 0; st--) { }
  for (i = e; i >= st; i--) {
    k = p6_magof(c[i]);
    if (c[i] != (up ? p6_mag[k].hi : p6_mag[k].lo)) {
      c[i] += up ? 1 : (unsigned long)-1;
      if (c[i] == p6_mag[k].skip) c[i] += up ? 1 : (unsigned long)-1;
      break;
    }
    c[i] = up ? p6_mag[k].lo : p6_mag[k].hi;
    if (i == st) {
      if (!up) { free(c); return p6_die(P, PN_NIL, PN_NIL, PN_STR("Decrement out of range")); }
      ins = c[i] == '0' || (p6_mag[k].hi - p6_mag[k].lo == 9 && c[i] > 0x600) ? c[i] + 1 : c[i]; /* "99" -> "100", "zz" -> "aaa" */
    }
  }
  for (i = 0; i < n; i++) { if (ins && i == st) p6u_add(&b, ins); p6u_add(&b, c[i]); }
  free(c);
  r = p6u_tostr(P, &b);
  free(b.c);
  return r;
}
static PN p6c_str_pred(Potion *P, PN cl, PN self) { return p6_strstep(P, self, 0); }
static PN p6c_str_succ(Potion *P, PN cl, PN self) { return p6_strstep(P, self, 1); }

/* ---- case ---- */
#define P6U_CASE(name, tab, xtab) \
  static int name(unsigned long c, unsigned *o) { \
    long i = P6U_FIND(tab, c); \
    if (i >= 0 && (c - tab[i].lo) % (unsigned)tab[i].st == 0) { o[0] = (unsigned)((long)c + tab[i].d); return 1; } \
    i = P6U_FINDC(xtab, c); \
    if (i < 0) { o[0] = (unsigned)c; return 1; } \
    o[0] = xtab[i].m[0]; o[1] = xtab[i].m[1]; o[2] = xtab[i].m[2]; \
    return o[2] ? 3 : 2; \
  }
P6U_CASE(p6u_upc, p6u_up, p6u_upx)
P6U_CASE(p6u_loc, p6u_lo, p6u_lox)
P6U_CASE(p6u_tic, p6u_ti, p6u_tix)
P6U_CASE(p6u_foc, p6u_fo, p6u_fox)
/* WHICH 'u' 'l' 'f'; 't' the first title case, 'T' and the others lower, 'L' the first lower */
static PN p6u_case(Potion *P, PN s, char which) {
  p6u_buf in = { 0, 0, 0 }, o = { 0, 0, 0 };
  size_t i;
  PN r;
  s = p6c_str(P, s);
  p6u_from(&in, PN_STR_PTR(s), PN_STR_LEN(s));
  for (i = 0; i < in.n; i++) {
    unsigned m[3], c = in.c[i];
    int k = 1, j;
    m[0] = c;
    if (which == 'u') k = p6u_upc(c, m);
    else if (which == 'f') k = p6u_foc(c, m);
    else if (which == 'l' || (which == 'L' && !i) || (which == 'T' && i)) {
      if (c == 0x3a3) { /* a final sigma */
        int prev = i > 0 && (p6u_upc(in.c[i - 1], m), p6u_loc(in.c[i - 1], m + 1), m[0] != m[1]), next = i + 1 < in.n && (p6u_upc(in.c[i + 1], m), p6u_loc(in.c[i + 1], m + 1), m[0] != m[1]);
        m[0] = prev && !next ? 0x3c2 : 0x3c3;
      } else k = p6u_loc(c, m);
    } else if ((which == 't' || which == 'T') && !i) k = p6u_tic(c, m);
    for (j = 0; j < k; j++) p6u_add(&o, m[j]);
  }
  p6u_norm(&o, 0, 1);
  r = p6u_tostr(P, &o);
  free(in.c); free(o.c);
  return r;
}

/* ---- Uni, NFC, NFD, NFKC, NFKD: lists of code points ---- */
static PN p6u_vt[5];
static const char *p6u_names[5] = { "Uni", "NFC", "NFD", "NFKC", "NFKD" };
#define P6U_LIST(v) (((struct PNObject *)potion_fwd(v))->ivars[0])
static int p6u_kind(PN v) { int i; if (PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER) for (i = 0; i < 5; i++) if (PN_TYPE(v) == ((struct PNVtable *)potion_fwd(p6u_vt[i]))->type) return i; return -1; }
static PN p6u_make(Potion *P, int kind, p6u_buf *b) {
  PN l = PN_TUP0(), o;
  size_t i;
  for (i = 0; i < b->n; i++) l = PN_PUSH(l, PN_NUM((long)b->c[i]));
  o = potion_object_new(P, PN_NIL, p6u_vt[kind]);
  P6U_LIST(o) = l;
  PN_TOUCH(o);
  return o;
}
static void p6u_cps(Potion *P, PN v, p6u_buf *b) { /* of a Str, a Uni or a list */
  PN_SIZE i;
  if (p6u_kind(v) >= 0) v = P6U_LIST(v);
  if (PN_IS_TUPLE(v)) { for (i = 0; i < PN_TUPLE_LEN(v); i++) { PN x = PN_TUPLE_AT(v, i); if (PN_IS_TUPLE(x)) p6u_cps(P, x, b); else p6u_add(b, (unsigned long)p6c_dbl(p6_nv(P, x))); } return; }
  v = p6c_str(P, v);
  p6u_from(b, PN_STR_PTR(v), PN_STR_LEN(v));
}
static PN p6_uni_new(Potion *P, PN cl, PN self, PN kind, PN vals) {
  p6u_buf b = { 0, 0, 0 };
  PN r;
  int k;
  for (k = 4; k > 0 && !(PN_IS_STR(kind) && !strcmp(p6u_names[k], PN_STR_PTR(kind))); k--) { }
  p6u_cps(P, vals, &b);
  if (k) p6u_norm(&b, k >= 3, k & 1);
  r = p6u_make(P, k, &b);
  free(b.c);
  return r;
}
static PN p6u_form(Potion *P, PN v, int k) {
  p6u_buf b = { 0, 0, 0 };
  PN r;
  p6u_cps(P, v, &b);
  p6u_norm(&b, k >= 3, k & 1);
  r = p6u_make(P, k, &b);
  free(b.c);
  return r;
}
static PN p6u_m_nfc(Potion *P, PN cl, PN self) { return p6u_form(P, self, 1); }
static PN p6u_m_nfd(Potion *P, PN cl, PN self) { return p6u_form(P, self, 2); }
static PN p6u_m_nfkc(Potion *P, PN cl, PN self) { return p6u_form(P, self, 3); }
static PN p6u_m_nfkd(Potion *P, PN cl, PN self) { return p6u_form(P, self, 4); }
static PN p6u_m_uni(Potion *P, PN cl, PN self) { p6u_buf b = { 0, 0, 0 }; PN r; p6u_cps(P, self, &b); r = p6u_make(P, 0, &b); free(b.c); return r; }
static PN p6u_m_list(Potion *P, PN cl, PN self) { return P6U_LIST(self); }
static PN p6u_m_elems(Potion *P, PN cl, PN self) { return PN_NUM((long)PN_TUPLE_LEN(P6U_LIST(self))); }
static PN p6u_m_bool(Potion *P, PN cl, PN self) { return PN_BOOL(PN_TUPLE_LEN(P6U_LIST(self)) > 0); }
static PN p6u_m_at(Potion *P, PN cl, PN self, PN i) { return p6_atpos(P, cl, self, P6U_LIST(self), i); }
static PN p6u_m_str(Potion *P, PN cl, PN self) {
  p6u_buf b = { 0, 0, 0 };
  PN r;
  p6u_cps(P, self, &b);
  p6u_norm(&b, 0, 1);
  r = p6u_tostr(P, &b);
  free(b.c);
  return r;
}
static PN p6u_text(Potion *P, PN self, int raku) { /* NFC:0x<0061 0062>, Uni.new(0x0061, 0x0062).NFC */
  PN l = P6U_LIST(self), r;
  long i, n = (long)PN_TUPLE_LEN(l);
  int k = p6u_kind(self);
  char *t = malloc((size_t)n * 10 + 40), *o;
  if (!t) potion_allocation_error();
  o = t + (raku ? sprintf(t, "Uni.new(") : sprintf(t, "%s:0x<", p6u_names[k]));
  for (i = 0; i < n; i++) o += sprintf(o, raku ? i ? ", 0x%04lx" : "0x%04lx" : i ? " %04lx" : "%04lx", (unsigned long)PN_INT(PN_TUPLE_AT(l, i)));
  if (!raku) strcpy(o, ">"); else if (k) sprintf(o, ").%s", p6u_names[k]); else strcpy(o, ")");
  r = potion_str(P, t);
  free(t);
  return r;
}
static PN p6u_m_gist(Potion *P, PN cl, PN self) { return p6u_text(P, self, 0); }
static PN p6u_m_raku(Potion *P, PN cl, PN self) { return p6u_text(P, self, 1); }
static PN p6u_m_cmp(Potion *P, PN cl, PN self, PN o) { return p6u_kind(o) >= 0 ? p6_cmp(P, cl, self, P6U_LIST(self), P6U_LIST(o)) : PN_NUM(-1); }
static PN p6u_m_codes(Potion *P, PN cl, PN self) { p6u_buf b = { 0, 0, 0 }; p6u_cps(P, self, &b); free(b.c); return PN_NUM((long)b.n); }

/* ---- string methods ---- */
/* the named arguments of contains, index ..: :i / :ignorecase, :m / :ignoremark, :overlap; they are taken out of V */
typedef struct { int i, m, overlap; } p6u_opt;
static int p6u_adv(PN *v, int n, p6u_opt *o) {
  int k, j = 0;
  memset(o, 0, sizeof *o);
  for (k = 0; k < n; k++) {
    PN x;
    if (p6l_pair(v[k], "i", &x) || p6l_pair(v[k], "ignorecase", &x)) o->i |= p6_sm_true(x);
    else if (p6l_pair(v[k], "m", &x) || p6l_pair(v[k], "ignoremark", &x)) o->m |= p6_sm_true(x);
    else if (p6l_pair(v[k], "overlap", &x)) o->overlap |= p6_sm_true(x);
    else v[j++] = v[k];
  }
  for (k = j; k < n; k++) v[k] = PN_NIL;
  return j;
}
/* the graphemes of S folded as OPT says: [0] the offsets of each in the text T */
typedef struct { char *t; size_t *at; long n; } p6u_str;
static void p6u_split(PN s, p6u_opt *o, p6u_str *r) {
  const unsigned char *p = (const unsigned char *)PN_STR_PTR(s);
  size_t n = PN_STR_LEN(s), i, cap = n * 3 + 16, w = 0;
  r->t = malloc(cap * 2); r->at = malloc((n + 2) * sizeof *r->at); r->n = 0;
  if (!r->t || !r->at) potion_allocation_error();
  for (i = 0; i < n; ) {
    size_t g = p6u_gnext(p + i, n - i), j;
    r->at[r->n++] = w;
    if (!o->i && !o->m) { memcpy(r->t + w, p + i, g); w += g; }
    else {
      p6u_buf b = { 0, 0, 0 };
      int l;
      for (j = 0; j < g; j += (size_t)l) { unsigned m[3]; int k, c = 1; m[0] = (unsigned)p6u_get(p + i + j, g - j, &l); if (o->i) c = p6u_foc(m[0], m); for (k = 0; k < c; k++) p6u_add(&b, m[k]); }
      if (o->m) { p6u_norm(&b, 0, 0); if (b.n && !p6u_cc(b.c[0])) { size_t q, z = 0; for (q = 0; q < b.n; q++) if (!p6u_cc(b.c[q])) b.c[z++] = b.c[q]; b.n = z; } }
      for (j = 0; j < b.n; j++) { if (w + 8 > cap * 2) { cap *= 2; r->t = realloc(r->t, cap * 2); } w += (size_t)p6_cp_enc(b.c[j], r->t + w); }
      free(b.c);
    }
    i += g;
  }
  r->at[r->n] = w;
}
static void p6u_done(p6u_str *s) { free(s->t); free(s->at); }
static int p6u_match(p6u_str *h, long at, p6u_str *n) { /* N at the grapheme AT of H */
  if (at < 0 || at + n->n > h->n) return 0;
  return h->at[at + n->n] - h->at[at] == n->at[n->n] && !memcmp(h->t + h->at[at], n->t, n->at[n->n]);
}
/* WHAT: 'i' index, 'r' rindex, 'c' contains, 's' starts-with, 'e' ends-with, 'q' substr-eq, 'I' indices */
static PN p6u_find(Potion *P, PN self, PN a, PN b, PN c, PN d, int what) {
  PN v[4] = { a, b, c, d }, r = PN_NIL, out = PN_TUP0();
  p6u_opt o;
  p6u_str h, n;
  long pos = -1, i, at = -1;
  p6u_adv(v, 4, &o);
  self = p6c_str(P, self);
  if (what == 'i' && PN_IS_TUPLE(v[0])) { /* the first of several needles */
    PN_SIZE k;
    for (k = 0; k < PN_TUPLE_LEN(v[0]); k++) { PN x = p6u_find(P, self, PN_TUPLE_AT(v[0], k), v[1], c, d, 'i'); if (x != PN_NIL && (r == PN_NIL || PN_INT(x) < PN_INT(r))) r = x; }
    return r;
  }
  v[0] = p6c_str(P, v[0]);
  if (v[1] != PN_NIL && v[1] != PN_P5NOARG) pos = (long)p6c_dbl(p6_nv(P, v[1]));
  p6u_split(self, &o, &h);
  p6u_split(v[0], &o, &n);
  if (what == 's') at = p6u_match(&h, 0, &n);
  else if (what == 'e') at = p6u_match(&h, h.n - n.n, &n);
  else if (what == 'q') at = p6u_match(&h, pos < 0 ? 0 : pos, &n);
  else if (what == 'r') { for (i = pos < 0 || pos > h.n - n.n ? h.n - n.n : pos; i >= 0; i--) if (p6u_match(&h, i, &n)) { at = i; break; } }
  else for (i = pos < 0 ? 0 : pos; i + n.n <= h.n; i++) if (p6u_match(&h, i, &n)) {
    at = i;
    if (what != 'I') break;
    out = PN_PUSH(out, PN_NUM(i));
    if (!o.overlap && n.n > 1) i += n.n - 1;
  }
  p6u_done(&h); p6u_done(&n);
  if (what == 'I') return out;
  if (what == 'i' || what == 'r') return at < 0 ? PN_NIL : PN_NUM(at);
  return PN_BOOL(what == 'c' ? at >= 0 : at == 1);
}
#define P6U_FN(name, w) \
  static PN p6u_m_##name(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d) { return p6u_find(P, self, a, b, c, d, w); } \
  static PN p6u_f_##name(Potion *P, PN cl, PN self, PN s, PN a, PN b, PN c, PN d) { return p6u_find(P, s, a, b, c, d, w); }
P6U_FN(index, 'i') P6U_FN(rindex, 'r') P6U_FN(contains, 'c') P6U_FN(starts, 's') P6U_FN(ends, 'e') P6U_FN(substreq, 'q') P6U_FN(indices, 'I')

/* comb: the graphemes; comb(N): pieces of N; comb("b"): every "b"; a limit */
static PN p6u_comb(Potion *P, PN cl, PN self, PN a, PN b) {
  PN out = PN_TUP0(), s = p6c_str(P, self), x;
  long k = 1, lim = b == PN_NIL || b == PN_P5NOARG || p6_is_whatever(b) ? -1 : PN_IS_DBL(b) && isinf(PN_DBL(b)) ? -1 : (long)p6c_dbl(p6_nv(P, b));
  size_t i = 0, n = PN_STR_LEN(s);
  if (PN_IS_STR(a)) {
    PN ix = p6u_find(P, s, a, PN_NIL, PN_NIL, PN_NIL, 'I');
    for (i = 0; i < PN_TUPLE_LEN(ix) && lim; i++, lim--) out = PN_PUSH(out, a);
    return out;
  }
  if (a != PN_NIL && a != PN_P5NOARG) k = (long)p6c_dbl(p6_nv(P, a));
  if (k < 1) k = 1;
  while (i < n && lim) {
    size_t st = i;
    long q;
    for (q = 0; q < k && i < n; q++) i += p6u_gnext((const unsigned char *)PN_STR_PTR(s) + i, n - i);
    x = PN_STRN(PN_STR_PTR(s) + st, i - st);
    out = PN_PUSH(out, x);
    lim--;
  }
  return out;
}
static PN p6u_f_comb(Potion *P, PN cl, PN self, PN m, PN s, PN l) { return p6u_comb(P, cl, s, m, l); }
static int p6u_space(unsigned long c) { return c == ' ' || (c >= 9 && c <= 13) || c == 0x85 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000; }
static PN p6u_words(Potion *P, PN cl, PN self, PN b) {
  PN out = PN_TUP0(), s = p6c_str(P, self), x;
  long lim = b == PN_NIL || b == PN_P5NOARG || p6_is_whatever(b) ? -1 : PN_IS_DBL(b) && isinf(PN_DBL(b)) ? -1 : (long)p6c_dbl(p6_nv(P, b));
  size_t i = 0, n = PN_STR_LEN(s), st;
  int l;
  while (lim) {
    while (i < n && p6u_space(p6u_get((const unsigned char *)PN_STR_PTR(s) + i, n - i, &l))) i += (size_t)l;
    if (i >= n) break;
    for (st = i; i < n && !p6u_space(p6u_get((const unsigned char *)PN_STR_PTR(s) + i, n - i, &l)); i += (size_t)l) { }
    x = PN_STRN(PN_STR_PTR(s) + st, i - st);
    out = PN_PUSH(out, x);
    lim--;
  }
  return out;
}
/* .wordcase: every word title cased, the rest lower */
static PN p6u_wordcase(Potion *P, PN cl, PN self) {
  PN s = p6c_str(P, self), r = PN_STR(""), w;
  size_t i = 0, n = PN_STR_LEN(s), st;
  while (i < n) {
    int l, in = 0;
#define P6U_LETTER(c) ((c) == '\'' || (c) == '-' || isdigit((int)((c) < 128 ? (c) : 0)) || (c) >= 0xaa || isalpha((int)((c) < 128 ? (c) : 0)))
    for (st = i; i < n; i += (size_t)l) { unsigned long c = p6u_get((const unsigned char *)PN_STR_PTR(s) + i, n - i, &l); int w1 = P6U_LETTER(c) && !p6u_space(c); if (i == st) in = w1; else if (w1 != in) break; }
    w = PN_STRN(PN_STR_PTR(s) + st, i - st);
    if (in) w = p6u_case(P, w, 'T');
    r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(w));
  }
  return r;
}
/* .indent(N): N > 0 spaces more behind the indentation of each line (the same character where it has only one kind), N < 0
 * outdents (a tab explodes to the next multiple of 8), * outdents by the smallest indentation */
static PN p6u_indent(Potion *P, PN cl, PN self, PN by) {
  PN s = p6c_str(P, self), r;
  const char *p = PN_STR_PTR(s);
  size_t n = PN_STR_LEN(s), i, e, o = 0;
  long k = 0;
  char *t;
  int star = p6_is_whatever(by);
  if (star) { /* the smallest indentation */
    long best = -1;
    for (i = 0; i < n; i = e + 1) {
      long w = 0;
      size_t j;
      int l;
      for (e = i; e < n && p[e] != '\n'; e++) { }
      for (j = i; j < e; j += (size_t)l) { unsigned long c = p6u_get((const unsigned char *)p + j, e - j, &l); if (c == '\t') w = (w / 8 + 1) * 8; else if (p6u_space(c)) w++; else break; }
      if (j < e && (best < 0 || w < best)) best = w;
    }
    k = best > 0 ? -best : 0;
  } else k = (long)p6c_dbl(p6_nv(P, by));
  if (!k) return s;
  t = malloc((n + 1) * 9 + (size_t)labs(k) * (n + 1) * 3 + 1);
  if (!t) potion_allocation_error();
  for (i = 0; i < n; i = e + 1) {
    size_t j;
    int l, same = 1;
    unsigned long c0 = 0;
    for (e = i; e < n && p[e] != '\n'; e++) { }
    for (j = i; j < e; j += (size_t)l) { unsigned long c = p6u_get((const unsigned char *)p + j, e - j, &l); if (!p6u_space(c)) break; if (!c0) c0 = c; else if (c != c0) same = 0; }
    if (e == i) { } /* an empty line stays */
    else if (k > 0) {
      memcpy(t + o, p + i, j - i); o += j - i;
      if (c0 == '\t' && same && k % 8 == 0) { memset(t + o, '\t', (size_t)k / 8); o += (size_t)k / 8; }
      else { long q; unsigned long ch = c0 && same && c0 != '\t' ? c0 : ' '; for (q = 0; q < k; q++) o += (size_t)p6_cp_enc(ch, t + o); }
      memcpy(t + o, p + j, e - j); o += e - j;
    } else { /* columns from the right: the tabs explode */
      long w = 0, want;
      size_t q;
      for (q = i; q < j; q += (size_t)l) w = p6u_get((const unsigned char *)p + q, j - q, &l) == '\t' ? (w / 8 + 1) * 8 : w + 1;
      want = w + k > 0 ? w + k : 0;
      for (q = i, w = 0; q < j; q += (size_t)l) {
        unsigned long c = p6u_get((const unsigned char *)p + q, j - q, &l);
        long nw = c == '\t' ? (w / 8 + 1) * 8 : w + 1;
        if (nw > want) break;
        memcpy(t + o, p + q, (size_t)l); o += (size_t)l; w = nw;
      }
      for (; w < want; w++) t[o++] = ' ';
      memcpy(t + o, p + j, e - j); o += e - j;
    }
    if (e < n) t[o++] = '\n';
  }
  r = PN_STRN(t, o);
  free(t);
  return r;
}
/* .parse-base(16) */
static PN p6u_parse_base(Potion *P, PN cl, PN self, PN base) {
  PN s = p6c_str(P, self), v = PN_ZERO;
  const char *p = PN_STR_PTR(s);
  long b = (long)p6c_dbl(p6_nv(P, base)), i = 0, n = (long)PN_STR_LEN(s);
  int neg = 0, dig = 0, frac = 0;
  double f = 0, sc = 1;
  char m[120];
  if (b < 2 || b > 36) { snprintf(m, sizeof m, "base argument to parse-base out of range. Is: %ld, should be in 2..36", b); return p6_die(P, cl, self, potion_str(P, m)); }
  if (n >= 3 && !memcmp(p, "\xe2\x88\x92", 3)) { neg = 1; i = 3; } else if (*p == '-' || *p == '+') { neg = *p == '-'; i = 1; }
  for (; i < n; i++) {
    int c = (unsigned char)PN_STR_PTR(s)[i], d = isdigit(c) ? c - '0' : isalpha(c) ? tolower(c) - 'a' + 10 : 99;
    if (c == '.' && !frac && dig) { frac = 1; continue; }
    if (c == '_' && dig && i + 1 < n) continue;
    if (d >= b) { snprintf(m, sizeof m, "Cannot convert string to number: malformed base-%ld number", b); return p6_die(P, cl, self, potion_str(P, m)); }
    dig = 1;
    if (frac) { sc /= (double)b; f += d * sc; }
    else v = potion_big_add(P, potion_big_mul(P, v, PN_NUM(b)), PN_NUM(d));
  }
  if (!dig) { snprintf(m, sizeof m, "Cannot convert string to number: malformed base-%ld number", b); return p6_die(P, cl, self, potion_str(P, m)); }
  if (frac) return p6c_num(P, (neg ? -1 : 1) * (p6c_dbl(v) + f));
  return neg ? potion_big_sub(P, PN_ZERO, v) : v;
}
/* "abc".samecase("AbC"): the case of the pattern, its last one for the rest */
static PN p6u_samecase(Potion *P, PN cl, PN self, PN pat) {
  p6u_buf a = { 0, 0, 0 }, b = { 0, 0, 0 }, o = { 0, 0, 0 };
  size_t i;
  unsigned u[3], l[3];
  PN r;
  p6u_cps(P, self, &a); p6u_cps(P, pat, &b);
  for (i = 0; i < a.n; i++) {
    unsigned p = b.n ? b.c[i < b.n ? i : b.n - 1] : 0, m[3];
    int k = 1, j, up;
    m[0] = a.c[i];
    if (p) { p6u_upc(p, u); p6u_loc(p, l); up = u[0] != l[0] ? (p == u[0] ? 1 : -1) : 0; if (up > 0) k = p6u_upc(a.c[i], m); else if (up < 0) k = p6u_loc(a.c[i], m); }
    for (j = 0; j < k; j++) p6u_add(&o, m[j]);
  }
  r = p6u_tostr(P, &o);
  free(a.c); free(b.c); free(o.c);
  return r;
}
/* "abc".samemark("äbc"): the marks of the pattern's characters */
static PN p6u_samemark(Potion *P, PN cl, PN self, PN pat) {
  PN s = p6c_str(P, self), q = p6c_str(P, pat), r;
  size_t i = 0, j = 0, n = PN_STR_LEN(s), m = PN_STR_LEN(q), k;
  p6u_buf o = { 0, 0, 0 }, marks = { 0, 0, 0 };
  while (i < n) {
    size_t g = p6u_gnext((const unsigned char *)PN_STR_PTR(s) + i, n - i), h;
    p6u_buf a = { 0, 0, 0 };
    p6u_from(&a, PN_STR_PTR(s) + i, g);
    p6u_norm(&a, 0, 0);
    if (j < m) {
      p6u_buf b = { 0, 0, 0 };
      h = p6u_gnext((const unsigned char *)PN_STR_PTR(q) + j, m - j);
      p6u_from(&b, PN_STR_PTR(q) + j, h);
      p6u_norm(&b, 0, 0);
      marks.n = 0;
      for (k = 1; k < b.n; k++) p6u_add(&marks, b.c[k]);
      free(b.c);
      j += h;
    }
    if (a.n) p6u_add(&o, a.c[0]);
    for (k = 0; k < marks.n; k++) p6u_add(&o, marks.c[k]);
    free(a.c);
    i += g;
  }
  p6u_norm(&o, 0, 1);
  r = p6u_tostr(P, &o);
  free(o.c); free(marks.c);
  return r;
}

static PN p6u_m_uc(Potion *P, PN cl, PN self) { return p6u_case(P, self, 'u'); }
static PN p6u_m_lc(Potion *P, PN cl, PN self) { return p6u_case(P, self, 'l'); }
static PN p6u_m_tc(Potion *P, PN cl, PN self) { return p6u_case(P, self, 't'); }
static PN p6u_m_tclc(Potion *P, PN cl, PN self) { return p6u_case(P, self, 'T'); }
static PN p6u_m_fc(Potion *P, PN cl, PN self) { return p6u_case(P, self, 'f'); }
static PN p6u_f_uc(Potion *P, PN cl, PN self, PN a) { return p6u_case(P, a, 'u'); }
static PN p6u_f_lc(Potion *P, PN cl, PN self, PN a) { return p6u_case(P, a, 'l'); }
static PN p6u_f_tc(Potion *P, PN cl, PN self, PN a) { return p6u_case(P, a, 't'); }
static PN p6u_f_tclc(Potion *P, PN cl, PN self, PN a) { return p6u_case(P, a, 'T'); }
static PN p6u_f_fc(Potion *P, PN cl, PN self, PN a) { return p6u_case(P, a, 'f'); }
static PN p6u_f_wordcase(Potion *P, PN cl, PN self, PN a) { return p6u_wordcase(P, cl, a); }
static PN p6u_f_samecase(Potion *P, PN cl, PN self, PN a, PN b) { return p6u_samecase(P, cl, a, b); }
static PN p6u_f_indent(Potion *P, PN cl, PN self, PN a, PN b) { return p6u_indent(P, cl, a, b); }
static PN p6u_f_words(Potion *P, PN cl, PN self, PN a, PN l) { return p6u_words(P, cl, a, l); }
static PN p6u_m_chars(Potion *P, PN cl, PN self) { return PN_NUM(p6c_nchars(p6c_str(P, self))); }
static PN p6u_m_flip(Potion *P, PN cl, PN self) {
  PN s = p6c_str(P, self), r;
  size_t n = PN_STR_LEN(s), i, g;
  char *t = malloc(n + 1);
  if (!t) potion_allocation_error();
  for (i = 0; i < n; i += g) { g = p6u_gnext((const unsigned char *)PN_STR_PTR(s) + i, n - i); memcpy(t + n - i - g, PN_STR_PTR(s) + i, g); }
  r = PN_STRN(t, n);
  free(t);
  return r;
}
static PN p6u_f_flip(Potion *P, PN cl, PN self, PN a) { return p6u_m_flip(P, cl, a); }
static PN p6u_f_codes(Potion *P, PN cl, PN self, PN a) { return p6u_m_codes(P, cl, a); }
static PN p6u_unitype(Potion *P, PN cl, PN self, PN kind) { int k; for (k = 4; k > 0 && strcmp(p6u_names[k], PN_STR_PTR(kind)); k--) { } return p6u_vt[k]; }

/* ---- collation (UTS #10, non-ignorable): unicmp, coll, .collate ---- */
#include "p6coll.h"
typedef struct { unsigned short p, s, t; } p6k_ce;
typedef struct { p6k_ce *e; size_t n, cap; } p6k_key;
static void p6k_push(p6k_key *k, unsigned p, unsigned s, unsigned t) {
  if (k->n == k->cap) { k->cap = k->cap ? k->cap * 2 : 32; k->e = realloc(k->e, k->cap * sizeof *k->e); if (!k->e) potion_allocation_error(); }
  k->e[k->n].p = (unsigned short)p; k->e[k->n].s = (unsigned short)s; k->e[k->n++].t = (unsigned short)t;
}
static void p6k_char(p6k_key *k, unsigned long c) { /* the elements of one character */
  long i = P6U_FIND(p6k_run, c);
  int j;
  unsigned a, b;
  if (i >= 0) { p6k_push(k, (unsigned)((int)p6k_run[i].p + p6k_run[i].d * (int)(c - p6k_run[i].lo)), p6k_run[i].s, p6k_run[i].t); return; }
  i = P6U_FINDC(p6k_many, c);
  if (i >= 0) { for (j = 0; j < p6k_many[i].n; j++) p6k_push(k, p6k_pool[p6k_many[i].at + j].p, p6k_pool[p6k_many[i].at + j].s, p6k_pool[p6k_many[i].at + j].t); return; }
  /* the implicit weights */
  if ((c >= 0x17000 && c <= 0x18aff) || (c >= 0x18d00 && c <= 0x18dff)) { a = (c >= 0x18800 && c <= 0x18aff) || c >= 0x18d80 ? 0xfb01 : 0xfb00; b = (unsigned)(c - 0x17000); }
  else if (c >= 0x1b170 && c <= 0x1b2ff) { a = 0xfb02; b = (unsigned)(c - 0x1b170); }
  else if (c >= 0x18b00 && c <= 0x18cff) { a = 0xfb03; b = (unsigned)(c - 0x18b00); }
  else {
    int core = (c >= 0x4e00 && c <= 0x9fff) || (c >= 0xfa0e && c <= 0xfa29);
    int ext = (c >= 0x3400 && c <= 0x4dbf) || (c >= 0x20000 && c <= 0x2a6df) || (c >= 0x2a700 && c <= 0x2b73f) || (c >= 0x2b740 && c <= 0x2b81d) || (c >= 0x2b820 && c <= 0x2cead) || (c >= 0x2ceb0 && c <= 0x2ebe0) || (c >= 0x2ebf0 && c <= 0x2ee5d) || (c >= 0x30000 && c <= 0x33479);
    a = (unsigned)((core ? 0xfb40 : ext ? 0xfb80 : 0xfbc0) + (c >> 15)); b = (unsigned)(c & 0x7fff);
  }
  p6k_push(k, a, 0x20, 2); p6k_push(k, b | 0x8000, 0, 0);
}
static long p6k_find(const unsigned *c, int n) { /* the contraction of these N characters */
  long lo = 0, hi = (long)(sizeof p6k_con / sizeof p6k_con[0]) - 1;
  unsigned w[3] = { 0, 0, 0 };
  int i;
  for (i = 0; i < n; i++) w[i] = c[i];
  while (lo <= hi) {
    long m = (lo + hi) / 2;
    for (i = 0; i < 3 && w[i] == p6k_con[m].c[i]; i++) { }
    if (i == 3) return m;
    if (w[i] < p6k_con[m].c[i]) hi = m - 1; else lo = m + 1;
  }
  return -1;
}
static void p6k_make(p6k_key *k, p6u_buf *b) { /* B in NFD; a mark taken by a contraction is set to P6K_USED */
#define P6K_USED 0xffffffffu
  size_t i, j, end;
  for (i = 0; i < b->n; i = end) {
    unsigned s[3];
    int n = 1, q, last = 0;
    long f = -1, g;
    end = i + 1;
    s[0] = b->c[i];
    if (s[0] == P6K_USED) continue;
    if (s[0] >= 0x80 || (end < b->n && b->c[end] >= 0x300)) {
      for (q = 3; q > 1; q--) { /* the longest contraction that is there */
        int z;
        if (i + (size_t)q > b->n) continue;
        for (z = 1; z < q; z++) s[z] = b->c[i + (size_t)z];
        if ((g = p6k_find(s, q)) >= 0) { f = g; n = q; end = i + (size_t)q; break; }
      }
      for (j = end; n < 3 && j < b->n; j++) { /* then marks behind other marks, unless one between them has as high a class */
        int cc = b->c[j] == P6K_USED ? 0 : p6u_cc(b->c[j]);
        if (b->c[j] == P6K_USED) continue;
        if (!cc) break;
        if (!(last && last >= cc)) {
          s[n] = b->c[j];
          if ((g = p6k_find(s, n + 1)) >= 0) { f = g; n++; b->c[j] = P6K_USED; continue; }
        }
        last = cc;
      }
    }
    if (f < 0) p6k_char(k, s[0]);
    else for (q = 0; q < p6k_con[f].n; q++) { int at = p6k_con[f].at + q; p6k_push(k, p6k_pool[at].p, p6k_pool[at].s, p6k_pool[at].t); }
  }
}
static int p6k_level(p6k_key *a, p6k_key *b, int lv) {
#define P6K_W(k, i) (lv == 0 ? (k)->e[i].p : lv == 1 ? (k)->e[i].s : (k)->e[i].t)
  size_t i = 0, j = 0;
  while (1) {
    unsigned x, y;
    while (i < a->n && !P6K_W(a, i)) i++;
    while (j < b->n && !P6K_W(b, j)) j++;
    if (i >= a->n || j >= b->n) return (i < a->n) - (j < b->n);
    x = P6K_W(a, i); y = P6K_W(b, j);
    if (x != y) return x < y ? -1 : 1;
    i++; j++;
  }
}
static int p6k_cmp(Potion *P, PN a, PN b) {
  p6u_buf x = { 0, 0, 0 }, y = { 0, 0, 0 };
  p6k_key k = { 0, 0, 0 }, l = { 0, 0, 0 };
  int lv, r = 0;
  size_t i;
  p6u_cps(P, a, &x); p6u_cps(P, b, &y);
  p6u_norm(&x, 0, 0); p6u_norm(&y, 0, 0);
  for (i = 0; !r && (i < x.n || i < y.n); i++) { /* the tie break: the code points */
    if (i >= x.n || i >= y.n) r = i < x.n ? 1 : -1;
    else if (x.c[i] != y.c[i]) r = x.c[i] < y.c[i] ? -1 : 1;
  }
  if (r) {
    int q = 0;
    p6k_make(&k, &x); p6k_make(&l, &y);
    for (lv = 0; lv < 3 && !q; lv++) q = p6k_level(&k, &l, lv);
    if (q) r = q;
  }
  free(x.c); free(y.c); free(k.e); free(l.e);
  return r;
}
static PN p6_unicmp(Potion *P, PN cl, PN self, PN a, PN b) { return p6_order(P, cl, self, PN_NUM(p6k_cmp(P, a, b))); }
static PN p6_ucmp_n(Potion *P, PN cl, PN self, PN a, PN b) { return PN_NUM(p6k_cmp(P, a, b)); }
static PN p6_collate(Potion *P, PN cl, PN self) {
  PN f = potion_closure_new(P, (PN_F)p6_ucmp_n, potion_sig(P, "a=o,b=o"), 0);
  return potion_send(self, PN_STR("sort"), f);
}

static void p6_uni_init(Potion *P) {
  PN sv = PN_VTABLE(PN_TSTRING);
  int i;
  potion_method(P->lobby, "p6_unicmp", p6_unicmp, "a=o,b=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "collate", p6_collate, 0);
  for (i = 0; i < 5; i++) {
    PN iv = PN_TUP(PN_STR("__cps"));
    potion_gc_root(P, &p6u_vt[i]);
    p6u_vt[i] = potion_class(P, 0, i ? p6u_vt[0] : 0, i ? PN_NIL : iv);
    iv = potion_str(P, p6u_names[i]);
    ((struct PNVtable *)p6u_vt[i])->name = iv;
    PN_TOUCH(p6u_vt[i]);
  }
  { static const struct { const char *n; PN_F f; const char *sig; } m[] = {
      { "list", (PN_F)p6u_m_list, 0 }, { "List", (PN_F)p6u_m_list, 0 }, { "Array", (PN_F)p6u_m_list, 0 }, { "Seq", (PN_F)p6u_m_list, 0 }, { "values", (PN_F)p6u_m_list, 0 },
      { "elems", (PN_F)p6u_m_elems, 0 }, { "codes", (PN_F)p6u_m_elems, 0 }, { "Int", (PN_F)p6u_m_elems, 0 }, { "Numeric", (PN_F)p6u_m_elems, 0 },
      { "Bool", (PN_F)p6u_m_bool, 0 }, { "at", (PN_F)p6u_m_at, "i=o" }, { "AT-POS", (PN_F)p6u_m_at, "i=o" }, { "Str", (PN_F)p6u_m_str, 0 }, { "string", (PN_F)p6u_m_str, 0 },
      { "gist", (PN_F)p6u_m_gist, 0 }, { "raku", (PN_F)p6u_m_raku, 0 }, { "perl", (PN_F)p6u_m_raku, 0 }, { "cmp", (PN_F)p6u_m_cmp, "o=o" }, { 0, 0, 0 } };
    for (i = 0; m[i].n; i++) potion_send(p6u_vt[0], PN_def, potion_str(P, m[i].n), PN_FUNC(m[i].f, (char *)m[i].sig)); }
  for (i = 0; i < 2; i++) {
    PN vt = i ? sv : p6u_vt[0];
    potion_method(vt, "NFC", p6u_m_nfc, 0);
    potion_method(vt, "NFD", p6u_m_nfd, 0);
    potion_method(vt, "NFKC", p6u_m_nfkc, 0);
    potion_method(vt, "NFKD", p6u_m_nfkd, 0);
  }
  { static const struct { const char *n; PN_F f; const char *sig; } m[] = {
      { "uc", (PN_F)p6u_m_uc, 0 }, { "lc", (PN_F)p6u_m_lc, 0 }, { "tc", (PN_F)p6u_m_tc, 0 }, { "tclc", (PN_F)p6u_m_tclc, 0 }, { "fc", (PN_F)p6u_m_fc, 0 },
      { "chars", (PN_F)p6u_m_chars, 0 }, { "flip", (PN_F)p6u_m_flip, 0 }, { "wordcase", (PN_F)p6u_wordcase, 0 }, { "codes", (PN_F)p6u_m_codes, 0 }, { "indent", (PN_F)p6u_indent, "n=o" }, { "parse-base", (PN_F)p6u_parse_base, "b=o" },
      { "samecase", (PN_F)p6u_samecase, "p=o" }, { "samemark", (PN_F)p6u_samemark, "p=o" }, { "comb", (PN_F)p6u_comb, "|a=o,b=o" }, { "words", (PN_F)p6u_words, "|l=o" },
      { "index", (PN_F)p6u_m_index, "a=o|b=o,c=o,d=o" }, { "rindex", (PN_F)p6u_m_rindex, "a=o|b=o,c=o,d=o" }, { "contains", (PN_F)p6u_m_contains, "a=o|b=o,c=o,d=o" },
      { "starts-with", (PN_F)p6u_m_starts, "a=o|b=o,c=o,d=o" }, { "ends-with", (PN_F)p6u_m_ends, "a=o|b=o,c=o,d=o" }, { "substr-eq", (PN_F)p6u_m_substreq, "a=o|b=o,c=o,d=o" },
      { "indices", (PN_F)p6u_m_indices, "a=o|b=o,c=o,d=o" }, { 0, 0, 0 } };
    for (i = 0; m[i].n; i++) potion_send(sv, PN_def, potion_str(P, m[i].n), PN_FUNC(m[i].f, (char *)m[i].sig)); }
  { static const struct { const char *n; PN_F f; const char *sig; } m[] = {
      { "uc", (PN_F)p6u_f_uc, "a=o" }, { "lc", (PN_F)p6u_f_lc, "a=o" }, { "tc", (PN_F)p6u_f_tc, "a=o" }, { "tclc", (PN_F)p6u_f_tclc, "a=o" }, { "fc", (PN_F)p6u_f_fc, "a=o" },
      { "wordcase", (PN_F)p6u_f_wordcase, "a=o" }, { "samecase", (PN_F)p6u_f_samecase, "a=o,b=o" }, { "indent", (PN_F)p6u_f_indent, "a=o,b=o" }, { "comb", (PN_F)p6u_f_comb, "m=o,s=o|l=o" },
      { "words", (PN_F)p6u_f_words, "a=o|l=o" }, { "flip", (PN_F)p6u_f_flip, "a=o" }, { "codes", (PN_F)p6u_f_codes, "a=o" }, { "index", (PN_F)p6u_f_index, "s=o,a=o|b=o,c=o,d=o" }, { "rindex", (PN_F)p6u_f_rindex, "s=o,a=o|b=o,c=o,d=o" },
      { "indices", (PN_F)p6u_f_indices, "s=o,a=o|b=o,c=o,d=o" }, { "p6_nfc", (PN_F)p6_nfc, "s=o" }, { "p6_uni_new", (PN_F)p6_uni_new, "kind=o,vals=o" }, { "p6_unitype", (PN_F)p6u_unitype, "kind=o" }, { 0, 0, 0 } };
    for (i = 0; m[i].n; i++) potion_send(P->lobby, PN_def, potion_str(P, m[i].n), PN_FUNC(m[i].f, (char *)m[i].sig)); }
}
