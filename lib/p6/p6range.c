/* p6range.c - Range (included by libp6.c): a..b is the eager list of its elements (so every list native takes it), marked
 * as a Range by its uniq: P6_RNG0 + the slot with the end points and the excluded ends (1 the first, 2 the last). A copy of
 * the list is a plain List. An endless range is the counting range (p6_is_lazy) with the count Inf. */
#define P6_RNG0 0xE0000000u
#define P6_RNGMAX 1000000L
static PN p6_rng_ends;             /* rooted: lo, hi of slot 0, of slot 1, .. */
static unsigned char *p6_rng_fl;
static long p6_rng_n, p6_rng_cap, *p6_rng_hash, p6_rng_hcap;

static long p6_rng_h(PN lo, PN hi, int f) { return (long)(((unsigned long)lo * 31 + (unsigned long)hi) * 2654435761UL + (unsigned long)f) & (p6_rng_hcap - 1); }
static PN p6_rng_mark(Potion *P, PN t, PN lo, PN hi, int flags) {
  long i = -1, h = 0;
  int ints = PN_IS_INT(lo) && PN_IS_INT(hi);
  if (!PN_IS_TUPLE(t)) return t;
  if (p6_rng_n * 2 >= p6_rng_hcap) {
    p6_rng_hcap = p6_rng_hcap ? p6_rng_hcap * 2 : 256;
    free(p6_rng_hash);
    p6_rng_hash = calloc((size_t)p6_rng_hcap, sizeof *p6_rng_hash);
    if (!p6_rng_hash) potion_allocation_error();
    for (i = 0; i < p6_rng_n; i++) {
      PN a = PN_TUPLE_AT(p6_rng_ends, 2 * i), b = PN_TUPLE_AT(p6_rng_ends, 2 * i + 1);
      if (!PN_IS_INT(a) || !PN_IS_INT(b)) continue;
      for (h = p6_rng_h(a, b, p6_rng_fl[i]); p6_rng_hash[h]; h = (h + 1) & (p6_rng_hcap - 1)) { }
      p6_rng_hash[h] = i + 1;
    }
    i = -1;
  }
  if (ints)
    for (h = p6_rng_h(lo, hi, flags); p6_rng_hash[h]; h = (h + 1) & (p6_rng_hcap - 1)) {
      long k = p6_rng_hash[h] - 1;
      if (PN_TUPLE_AT(p6_rng_ends, 2 * k) == lo && PN_TUPLE_AT(p6_rng_ends, 2 * k + 1) == hi && p6_rng_fl[k] == flags) { i = k; break; }
    }
  if (i < 0) {
    if (p6_rng_n >= P6_RNGMAX) return t; /* a plain list */
    if (p6_rng_n == p6_rng_cap) {
      p6_rng_cap = p6_rng_cap ? p6_rng_cap * 2 : 64;
      p6_rng_fl = realloc(p6_rng_fl, (size_t)p6_rng_cap);
      if (!p6_rng_fl) potion_allocation_error();
    }
    i = p6_rng_n++;
    if (ints) p6_rng_hash[h] = i + 1;
    p6_rng_fl[i] = (unsigned char)flags;
    p6_rng_ends = PN_PUSH(p6_rng_ends, lo);
    p6_rng_ends = PN_PUSH(p6_rng_ends, hi);
  }
  ((struct PNObject *)potion_fwd(t))->uniq = (PNUniq)(P6_RNG0 + (unsigned)i);
  return t;
}
/* V is a Range: its end points and excluded ends */
static int p6_rng(PN v, PN *lo, PN *hi, int *f) {
  unsigned u;
  long i;
  if (!PN_IS_TUPLE(v)) return 0;
  u = (unsigned)((struct PNObject *)potion_fwd(v))->uniq;
  if (u < P6_RNG0 || (i = (long)(u - P6_RNG0)) >= p6_rng_n) return 0;
  *lo = PN_TUPLE_AT(p6_rng_ends, 2 * i); *hi = PN_TUPLE_AT(p6_rng_ends, 2 * i + 1); *f = p6_rng_fl[i];
  return 1;
}
static int p6_isrng(PN v) { PN a, b; int f; return p6_rng(v, &a, &b, &f); }
#define P6_ARRUNIQ 0xDFFFFFFFu /* the uniq of an Array: [..], @a = LIST; its items are changed in place */
static int p6_isarr(PN v) { return PN_IS_TUPLE(v) && ((struct PNObject *)potion_fwd(v))->uniq == P6_ARRUNIQ; }
static PN p6_mkarr(PN v) { if (PN_IS_TUPLE(v)) ((struct PNObject *)potion_fwd(v))->uniq = P6_ARRUNIQ; return v; }
/* @a = V: a new array of the items of a list or range, of the pairs of a hash, or of the one value */
static PN p6_aslist(Potion *P, PN cl, PN self, PN v) {
  PN out;
  PN_SIZE i;
  if (p6_is_lazy(v)) return v;
  if (PN_IS_TABLE(v)) v = potion_send(v, potion_str(P, "list"));
  if (!PN_IS_TUPLE(v) || ((struct PNObject *)potion_fwd(v))->uniq == P6_PAIRUNIQ || p6_jkind(v)) return p6_mkarr(v == PN_NIL ? PN_TUP0() : PN_TUP(v));
  out = PN_TUP0();
  for (i = 0; i < PN_TUPLE_LEN(v); i++) out = PN_PUSH(out, PN_TUPLE_AT(v, i));
  return p6_mkarr(out);
}
static PN p6_arr(Potion *P, PN cl, PN self, PN v) { return p6_mkarr(v); }
/* [@a]: a new list */
static PN p6l_newarray(Potion *P, PN cl, PN self, PN v) {
  PN out = PN_TUP0();
  PN_SIZE i;
  if (!PN_IS_TUPLE(v) || ((struct PNObject *)potion_fwd(v))->uniq == P6_PAIRUNIQ) return p6_mkarr(PN_TUP(v));
  if (p6_is_lazy(v)) return v;
  for (i = 0; i < PN_TUPLE_LEN(v); i++) out = PN_PUSH(out, PN_TUPLE_AT(v, i));
  return p6_mkarr(out);
}
static PN p6_rng_raku(Potion *P, PN v) { /* 1..^3 */
  PN lo, hi, r, h;
  int f;
  p6_rng(v, &lo, &hi, &f);
  if (lo == PN_ZERO && f == 2) { h = p6_raku(P, hi, 0); return potion_strcat(P, "^", PN_STR_PTR(h)); }
  r = p6_raku(P, lo, 0);
  r = potion_strcat(P, PN_STR_PTR(r), f & 1 ? "^.." : "..");
  if (f & 2) r = potion_strcat(P, PN_STR_PTR(r), "^");
  h = p6_raku(P, hi, 0);
  return potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(h));
}
/* A ~~ 1..^3: between the ends; a Range lies within */
static int p6_rng_has(Potion *P, PN a, PN r) {
  PN lo, hi, al, ah;
  int f, af = 0, c, d;
  p6_rng(r, &lo, &hi, &f);
  if (!p6_rng(a, &al, &ah, &af)) { if (PN_IS_TUPLE(a) || a == PN_NIL) return 0; al = ah = a; }
  if (PN_IS_NUM(lo) || PN_IS_BIG(lo) || PN_IS_NUM(hi)) {
    double x, y;
    if (PN_IS_STR(al)) { char *e; (void)strtod(PN_STR_PTR(al), &e); if (*e || e == PN_STR_PTR(al)) return 0; }
    x = p6c_dbl(p6_ev(P, al)); y = p6c_dbl(p6_ev(P, ah));
    if (isnan(x) || isnan(y)) return 0;
    c = (x > p6c_dbl(lo)) - (x < p6c_dbl(lo)); d = (y > p6c_dbl(hi)) - (y < p6c_dbl(hi));
  } else {
    c = (int)PN_INT(p6_cmp(P, PN_NIL, PN_NIL, al, lo)); d = (int)PN_INT(p6_cmp(P, PN_NIL, PN_NIL, ah, hi));
  }
  return (c > 0 || (c == 0 && !((f & 1) && !(af & 1)))) && (d < 0 || (d == 0 && !((f & 2) && !(af & 2))));
}
static int p6_rng_same(Potion *P, PN a, PN b) { /* eqv of two values, one of them a Range */
  PN x = p6_isrng(a) && p6_isrng(b) ? p6_rng_raku(P, a) : PN_NIL, y;
  if (x == PN_NIL) return 0;
  y = p6_rng_raku(P, b);
  return !strcmp(PN_STR_PTR(x), PN_STR_PTR(y));
}
static int p6_isinf(PN v) { return PN_IS_DBL(v) && isinf(PN_DBL(v)); }

/* ---- methods of every list; on a plain list they die or give the undefined value as raku ---- */
static PN p6_rng_bounds(Potion *P, PN cl, PN self) { PN a, b; int f; return p6_rng(self, &a, &b, &f) ? PN_PUSH(PN_TUP(a), b) : p6_die(P, cl, self, PN_STR("No such method 'bounds' for invocant of type 'List'")); }
static PN p6_rng_exmin(Potion *P, PN cl, PN self) { PN a, b; int f; return PN_BOOL(p6_rng(self, &a, &b, &f) && (f & 1)); }
static PN p6_rng_exmax(Potion *P, PN cl, PN self) { PN a, b; int f; return PN_BOOL(p6_rng(self, &a, &b, &f) && (f & 2)); }
static PN p6_rng_infinite(Potion *P, PN cl, PN self) { PN a, b; int f; return PN_BOOL(p6_rng(self, &a, &b, &f) && (p6_isinf(a) || p6_isinf(b))); }
static PN p6_rng_isint(Potion *P, PN cl, PN self) { PN a, b; int f; return PN_BOOL(p6_rng(self, &a, &b, &f) && (PN_IS_INT(a) || PN_IS_BIG(a)) && (PN_IS_INT(b) || PN_IS_BIG(b))); }
static PN p6_rng_islazy(Potion *P, PN cl, PN self) { return PN_BOOL(p6_is_lazy(self) && p6_isinf(PN_TUPLE_AT(self, 2))); }
static PN p6_rng_intbounds(Potion *P, PN cl, PN self) {
  PN a, b;
  int f;
  if (!p6_rng(self, &a, &b, &f) || !(PN_IS_INT(a) || (PN_IS_DBL(a) && PN_DBL(a) == floor(PN_DBL(a)) && !p6_isinf(a))) || p6_isinf(b)) return p6_die(P, cl, self, PN_STR("Cannot determine integer bounds"));
  { int64_t x = (int64_t)p6c_dbl(a) + (f & 1), y = (int64_t)floor(p6c_dbl(b)) - ((f & 2) && floor(p6c_dbl(b)) == p6c_dbl(b)); return PN_PUSH(PN_TUP(PN_NUM(x)), PN_NUM(y)); }
}
static PN p6_rng_rand(Potion *P, PN cl, PN self) {
  PN a, b;
  int f;
  if (!p6_rng(self, &a, &b, &f)) return PN_NIL;
  return potion_double(P, p6c_dbl(a) + (p6c_dbl(b) - p6c_dbl(a)) * ((double)(potion_rand_int() & 0x7fffffff) / 2147483648.0));
}
/* min and max of a Range are its end points */
static PN p6_rng_end(PN v, int hi) { PN a, b; int f; return p6_rng(v, &a, &b, &f) ? hi ? b : a : PN_NIL; }

static void p6_range_init(Potion *P) {
  PN tv = PN_VTABLE(PN_TTUPLE);
  potion_gc_root(P, &p6_rng_ends);
  p6_rng_ends = PN_TUP0();
  potion_method(P->lobby, "p6_aslist", p6_aslist, "v=o");
  potion_method(P->lobby, "p6_arr", p6_arr, "v=o");
  potion_method(P->lobby, "p6l_newarray", p6l_newarray, "v=o");
  potion_method(tv, "bounds", p6_rng_bounds, 0);
  potion_method(tv, "excludes-min", p6_rng_exmin, 0);
  potion_method(tv, "excludes-max", p6_rng_exmax, 0);
  potion_method(tv, "infinite", p6_rng_infinite, 0);
  potion_method(tv, "is-int", p6_rng_isint, 0);
  potion_method(tv, "is-lazy", p6_rng_islazy, 0);
  potion_method(tv, "int-bounds", p6_rng_intbounds, 0);
  potion_method(tv, "rand", p6_rng_rand, 0);
}
