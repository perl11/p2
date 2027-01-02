/**\file lib/p5/p5table.c
  p5 list natives on top of the core PNTuple: @_ builder, a..b, map/grep/sort.

  (c) 2026 perl11.com */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include "p5.h"
#include "khash.h"
#include "table.h"

/// p5 @_ builder: the leading arguments up to the first PN_P5NOARG sentinel
/// (see p5_sub_proto in syn/syntax-p5.y); the 12 hidden parameters of a sub
/// which reads @_ are passed as separate arguments.
/* A sub's list result (return @a, return (1, 2), a last statement @{$r}) is a fresh tuple whose uniq is
 * P5_LISTUNIQ: a list context around the call (join, print, @_, @a = (f(), 1), a hash) splices its
 * elements, while an array reference ([1, 2], \@a) stays one value. Assigning it to an array unmarks it. */
#define P5_LISTUNIQ 0xFFFFFFFEu   /* @a, map ..: in scalar context the count */
#define P5_LISTUNIQ_C 0xFFFFFFFFu /* (a, b): in scalar context the last element (the comma operator) */
/* (LIST, @b) / (LIST, do { .. @b }): in scalar context the scalar of the last item, the count K of its elements,
   kept behind the elements (set[len], inside alloc: the collector copies alloc slots); the uniq of any object can be
   any value (P->uniq starts at random), so the marks are only these three */
#define P5_LISTUNIQ_K 0xFFFFFFFDu
int p5_is_listret(PN v) {
  if (!PN_IS_PTR(v)) return 0;
  v = potion_fwd(v);
  return PN_TYPE(v) == PN_TTUPLE && ((struct PNObject *)v)->uniq >= P5_LISTUNIQ_K;
}
static Potion *p5_tblP; /* p5_listret_scalar builds the string of (LIST) x N */
/* a list result in scalar context ($n = f(), scalar(f())) */
PN p5_listret_scalar(PN v) {
  if (!p5_is_listret(v)) return v;
  v = potion_fwd(v);
  if (((struct PNObject *)v)->uniq == P5_LISTUNIQ) return PN_NUM(PN_TUPLE_LEN(v));
  if (((struct PNObject *)v)->uniq == P5_LISTUNIQ_K) {
    struct PNTuple *t = (struct PNTuple *)v;
    if (t->alloc > t->len + 1 && PN_IS_INT(t->set[t->len]) && PN_IS_INT(t->set[t->len + 1]) && p5_tblP) {
      /* (.., (@b) x N): the scalar repetition of the count of @b */
      Potion *P = p5_tblP;
      long rep = PN_INT(t->set[t->len + 1]);
      PN one = potion_send(t->set[t->len], PN_string);
      return rep > 0 ? potion_send(one, PN_STR("repeat"), PN_NUM(rep)) : PN_STR("");
    }
    if (t->alloc > t->len && PN_IS_INT(t->set[t->len])) return t->set[t->len];
  }
  return PN_TUPLE_LEN(v) ? PN_TUPLE_AT(v, PN_TUPLE_LEN(v) - 1) : PN_NIL;
}
/* T with its list result elements spliced in (T itself when there are none) */
PN p5_flatlist(Potion *P, PN t) {
  PN_SIZE i, n;
  PN out;
  if (!PN_IS_TUPLE(t)) return t;
  n = PN_TUPLE_LEN(t);
  for (i = 0; i < n; i++) if (p5_is_listret(PN_TUPLE_AT(t, i))) break;
  if (i == n) return t;
  out = PN_TUP0();
  for (i = 0; i < PN_TUPLE_LEN(t); i++) {
    PN x = PN_TUPLE_AT(t, i);
    if (p5_is_listret(x)) {
      PN_SIZE j;
      for (j = 0; j < PN_TUPLE_LEN(x); j++) out = PN_PUSH(out, PN_TUPLE_AT(x, j));
    } else out = PN_PUSH(out, x);
  }
  return out;
}
/* return LIST: a marked copy of the list (an array variable must not be marked itself) */
static PN p5_listret(Potion *P, PN cl, PN self, PN v, PN comma) {
  PN c;
  PN_SIZE i, n;
  if (!PN_IS_PTR(v) || PN_TYPE(potion_fwd(v)) != PN_TTUPLE || p5_is_listret(v)) return v;
  v = p5_flatlist(P, v);
  n = PN_TUPLE_LEN(v);
  c = potion_tuple_with_size(P, n);
  for (i = 0; i < n; i++) PN_TUPLE_AT(c, i) = PN_TUPLE_AT(v, i);
  PN_TOUCH(c);
  ((struct PNObject *)potion_fwd(c))->uniq = comma == PN_TRUE ? P5_LISTUNIQ_C : P5_LISTUNIQ;
  return c;
}
/* return LIST, LAST with an array valued LAST: HEAD and the elements of LAST, in scalar context the count of LAST */
static PN p5_listretk(Potion *P, PN cl, PN self, PN head, PN last, PN rep) {
  PN c = PN_TUP0();
  PN_SIZE i, k;
  long nrep = rep == PN_NIL || rep == PN_P5NOARG ? -1 : PN_IS_INT(rep) ? PN_INT(rep) : PN_IS_NUM(rep) ? (long)PN_DBL(rep) : 0;
  int count = PN_IS_PTR(last) && PN_TYPE(potion_fwd(last)) == PN_TTUPLE &&
              (!p5_is_listret(last) || ((struct PNObject *)potion_fwd(last))->uniq == P5_LISTUNIQ);
  if (PN_IS_TUPLE(head)) { head = p5_flatlist(P, head); for (i = 0; i < PN_TUPLE_LEN(head); i++) c = PN_PUSH(c, PN_TUPLE_AT(head, i)); }
  else c = PN_PUSH(c, head);
  if (PN_IS_TUPLE(last)) {
    PN l = p5_flatlist(P, last);
    long r;
    k = PN_TUPLE_LEN(l);
    for (r = 0; r < (nrep < 0 ? 1 : nrep); r++) for (i = 0; i < k; i++) c = PN_PUSH(c, PN_TUPLE_AT(l, i));
  }
  else { c = PN_PUSH(c, last); k = 1; count = 0; }
  if (count) { /* the count behind the elements (and the repetition of (LAST) x N): a copy with spare slots */
    PN_SIZE n = PN_TUPLE_LEN(c);
    PN d = potion_tuple_with_size(P, n + (nrep < 0 ? 1 : 2));
    struct PNTuple *t;
    for (i = 0; i < n; i++) PN_TUPLE_AT(d, i) = PN_TUPLE_AT(c, i);
    PN_TOUCH(d);
    t = (struct PNTuple *)potion_fwd(d);
    t->set[n] = PN_NUM(k); t->len = n;
    if (nrep >= 0) t->set[n + 1] = PN_NUM(nrep);
    t->uniq = P5_LISTUNIQ_K;
    return d;
  }
  ((struct PNObject *)potion_fwd(c))->uniq = P5_LISTUNIQ_C;
  return c;
}
static void p5_unmark(PN v) { /* a uniq below the marks */
  if (p5_is_listret(v) || ((struct PNObject *)potion_fwd(v))->uniq == P6_SLIPUNIQ) ((struct PNObject *)potion_fwd(v))->uniq = (PNUniq)potion_rand_int() & 0x7FFFFFFF; /* below the marks */
}
static PN p5_args(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4,
                  PN a5, PN a6, PN a7, PN a8, PN a9, PN a10, PN a11) {
  PN a[12] = { a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11 };
  PN_SIZE i, n = 0, extra = 0;
  PN t, rest = PN_NIL;
  while (n < 12 && a[n] != PN_P5NOARG) n++;
  if (n == 12 && PN_IS_TUPLE(a[11]) && PN_TUPLE_LEN(a[11]) >= 1 && PN_TUPLE_AT(a[11], 0) == PN_P5REST) {
    rest = a[11]; n = 11; extra = PN_TUPLE_LEN(rest) - 1;
  }
  t = potion_tuple_with_size(P, n + extra);
  {
    struct PNTuple *d = (struct PNTuple *)potion_fwd(t);
    for (i = 0; i < n; i++) d->set[i] = a[i];
    for (i = 0; i < extra; i++) d->set[n + i] = PN_TUPLE_AT(rest, i + 1);
  }
  PN_TOUCH(t);
  return p5_flatlist(P, t); /* f(g()): g's list is spread over @_ */
}

/* ---- p5 map / grep / sort: the block reads $_ (map, grep) or $a and $b (sort),
 * which are lobby globals pre-created in p5_table_init ---- */
static void p5_set_global(Potion *P, const char *name, PN val) {
  potion_define_global(P, potion_str(P, name), val);
}

/* LIST.p5map(block): concatenation of the block's values, a list result is flattened */
static PN p5_map0(Potion *P, PN self, PN block, int refs);
static PN p5_map(Potion *P, PN cl, PN self, PN block) { return p5_map0(P, self, block, 0); }
/* map { [..] } LIST: the block value is a reference, not a list to flatten */
static PN p5_mapr(Potion *P, PN cl, PN self, PN block) { return p5_map0(P, self, block, 1); }
static PN p5_map0(Potion *P, PN self, PN block, int refs) {
  PN out = PN_TUP0();
  PN_SIZE i;
  if (!PN_IS_TUPLE(self)) self = PN_TUP(self);
  if (PN_TYPE(block) != PN_TCLOSURE) return out;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) {
    PN r;
    p5_set_global(P, "$_", PN_TUPLE_AT(self, i));
    r = PN_CLOSURE_CALL2(P, block, P->lobby, PN_TUPLE_AT(self, i)); /* the block's $_ parameter */
    if (PN_IS_TUPLE(r) && !refs && p5_class_of(P, r) == PN_NIL) { /* a list; a blessed array is one object */
      PN_SIZE j;
      for (j = 0; j < PN_TUPLE_LEN(r); j++) out = PN_PUSH(out, PN_TUPLE_AT(r, j));
    } else {
      out = PN_PUSH(out, r);
    }
  }
  return out;
}

static PN p5_grep(Potion *P, PN cl, PN self, PN block) {
  PN out = PN_TUP0();
  PN_SIZE i;
  if (!PN_IS_TUPLE(self)) self = PN_TUP(self);
  if (PN_TYPE(block) != PN_TCLOSURE) return out;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) {
    PN el = PN_TUPLE_AT(self, i), r;
    p5_set_global(P, "$_", el);
    r = PN_CLOSURE_CALL2(P, block, P->lobby, el);
    if (p5_is_listret(r)) /* grep { f($_) }: a list result in scalar context */
      r = PN_TUPLE_LEN(r) == 0 ? PN_NIL : ((struct PNObject *)potion_fwd(r))->uniq == P5_LISTUNIQ_C ? PN_TUPLE_AT(r, PN_TUPLE_LEN(r) - 1) : PN_TRUE;
    if (PN_TEST(r) && r != PN_ZERO && r != PN_STR0) out = PN_PUSH(out, el);
  }
  return out;
}

static int p5_sort_cmp(Potion *P, PN block, PN x, PN y) {
  if (PN_TYPE(block) == PN_TCLOSURE) {
    PN r;
    p5_set_global(P, "$a", x);
    p5_set_global(P, "$b", y);
    r = PN_CLOSURE_CALL2(P, block, P->lobby, PN_NIL);
    return PN_IS_NUM(r) ? (PN_DBL(r) < 0 ? -1 : PN_DBL(r) > 0 ? 1 : 0) : 0;
  } else {
    PN sx = p5_tostr(P, x);
    PN sy = p5_tostr(P, y);
    int c = PN_IS_STR(sx) && PN_IS_STR(sy) ? strcmp(PN_STR_PTR(sx), PN_STR_PTR(sy)) : 0;
    return c < 0 ? -1 : c > 0 ? 1 : 0;
  }
}

/* LIST.p5sort(cmp): stable merge sort; cmp is a block using $a/$b, or nil for
 * string order */
static PN p5_sort(Potion *P, PN cl, PN self, PN block) {
  PN_SIZE n, w, i;
  volatile PN a, b, t; /* GC tuples, not malloc'ed arrays: the compare block allocates and a collection moves the elements */
  PN out;
  if (!PN_IS_TUPLE(self)) self = PN_TUP(self);
  n = PN_TUPLE_LEN(self);
  out = potion_tuple_with_size(P, n);
  if (n < 2) {
    if (n) PN_TUPLE_AT(out, 0) = PN_TUPLE_AT(self, 0);
    return out;
  }
  volatile PN sa = potion_send(P->lobby, PN_STR("$a")), sb = potion_send(P->lobby, PN_STR("$b")); /* sort localizes $a and $b */
  a = potion_tuple_with_size(P, n);
  b = potion_tuple_with_size(P, n);
  for (i = 0; i < n; i++) { PN_TUPLE_AT(a, i) = PN_TUPLE_AT(self, i); }
  PN_TOUCH(a);
  for (w = 1; w < n; w *= 2) {
    for (i = 0; i < n; i += 2 * w) {
      PN_SIZE l = i, m = i + w < n ? i + w : n, r = i + 2 * w < n ? i + 2 * w : n, k = i, p = m;
      while (l < m && p < r) {
        int c = p5_sort_cmp(P, block, PN_TUPLE_AT(a, l), PN_TUPLE_AT(a, p));
        PN_TUPLE_AT(b, k) = c <= 0 ? PN_TUPLE_AT(a, l++) : PN_TUPLE_AT(a, p++); k++;
        PN_TOUCH(b);
      }
      while (l < m) { PN_TUPLE_AT(b, k) = PN_TUPLE_AT(a, l++); k++; }
      while (p < r) { PN_TUPLE_AT(b, k) = PN_TUPLE_AT(a, p++); k++; }
      PN_TOUCH(b);
    }
    t = a; a = b; b = t;
  }
  for (i = 0; i < n; i++) { PN_TUPLE_AT(out, i) = PN_TUPLE_AT(a, i); }
  PN_TOUCH(out);
  if (PN_TYPE(block) == PN_TCLOSURE) { p5_set_global(P, "$a", sa); p5_set_global(P, "$b", sb); }
  return out;
}

/// p5 a..b: the tuple of integers from lo to hi (empty if lo > hi)
/* perl's magic string increment: "az" -> "ba", "Zz" -> "AAa", "a9" -> "b0", "zz" -> "aaa"; S must match /^[a-zA-Z]*[0-9]*$/ */
static int p5_magic_ok(const char *s, long n) {
  long i = 0;
  if (n == 0) return 0;
  while (i < n && isalpha((unsigned char)s[i])) i++;
  while (i < n && isdigit((unsigned char)s[i])) i++;
  return i == n;
}
static PN p5_magic_inc(Potion *P, const char *s, long n) {
  char *buf = malloc(n + 2);
  long i = n - 1;
  PN r;
  if (!buf) potion_allocation_error();
  memcpy(buf, s, n);
  for (; i >= 0; i--) {
    char c = buf[i];
    if (c == 'z') buf[i] = 'a';
    else if (c == 'Z') buf[i] = 'A';
    else if (c == '9') buf[i] = '0';
    else { buf[i]++; break; }
  }
  if (i < 0) { /* carried out of the first character: it grows by one (1, a or A) */
    memmove(buf + 1, buf, n);
    buf[0] = buf[1] == '0' ? '1' : buf[1];
    n++;
  }
  r = potion_str2(P, buf, n);
  free(buf);
  return r;
}
/* perl's looks_like_number for a range operand: a number with optional surrounding white space */
static int p5_numlike(PN v) {
  char *e;
  if (!PN_IS_STR(v)) return 1;
  if (PN_STR_LEN(v) == 0) return 0;
  strtod(PN_STR_PTR(v), &e);
  if (e == PN_STR_PTR(v)) return 0;
  while (isspace((unsigned char)*e)) e++;
  return *e == 0;
}
/* a numeric range bound as an int64: 0 if it is beyond that range */
static int p5_range_bound(Potion *P, PN v, int64_t *out) {
  double d;
  if (PN_IS_INT(v)) { *out = PN_INT(v); return 1; }
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TBIGINT) {
    uint64_t u;
    if (!potion_big_to_u64(v, &u)) return 0;
    if (potion_big_cmp(v, PN_NUM(0)) < 0 ? (int64_t)u >= 0 : (int64_t)u < 0) return 0; /* 2**63.. */
    *out = (int64_t)u; return 1;
  }
  if (PN_IS_STR(v)) {
    char *e; long long ll;
    errno = 0; ll = strtoll(PN_STR_PTR(v), &e, 10);
    if (errno == ERANGE) return 0;
    if (*e != '.' && *e != 'e' && *e != 'E') { *out = ll; return 1; }
    d = strtod(PN_STR_PTR(v), NULL);
  } else if (PN_IS_PTR(v) && PN_IS_DBL(v)) d = PN_DBL(v);
  else { *out = v == PN_TRUE ? 1 : 0; return 1; }
  if (!(d >= -9223372036854775808.0 && d < 9223372036854775808.0)) return 0;
  *out = (int64_t)d; return 1;
}
static PN p5_range(Potion *P, PN cl, PN self, PN lo, PN hi) {
  PN t;
  long i, n;
  /* perl's RANGE_IS_NUMERIC: a number on either side, or an undef or numeric looking left side that does not
     start with "0" and a numeric looking (or undef) right side; else 'a'..'e', 'aa'..'zz', '09'..'12': the magic
     string increment up to the length of hi */
#define P5_RISNUM(v) ((v) != PN_NIL && !PN_IS_STR(v))
  if (!(P5_RISNUM(lo) || P5_RISNUM(hi) ||
        (((lo == PN_NIL && hi != PN_NIL) || (PN_IS_STR(lo) && p5_numlike(lo) && PN_STR_PTR(lo)[0] != '0')) &&
         (hi == PN_NIL || p5_numlike(hi))))) {
#undef P5_RISNUM
    PN out = PN_TUP0(), cur = lo == PN_NIL ? PN_STR("") : lo;
    long hl;
    hi = p5_tostr(P, hi);
    hl = PN_STR_LEN(hi);
    while ((long)PN_STR_LEN(cur) <= hl) {
      out = PN_PUSH(out, cur);
      if (PN_STR_LEN(cur) == PN_STR_LEN(hi) && !memcmp(PN_STR_PTR(cur), PN_STR_PTR(hi), hl)) break;
      if (!p5_magic_ok(PN_STR_PTR(cur), PN_STR_LEN(cur))) break; /* the increment would make it a number */
      cur = p5_magic_inc(P, PN_STR_PTR(cur), PN_STR_LEN(cur));
    }
    return out;
  }
  { /* numbers, numeric strings, doubles (truncated), undef (0): PN_DBL of undef was a NULL dereference;
       a bound beyond the 64-bit integers dies, as in perl */
    int64_t a, b;
    if (!p5_range_bound(P, lo, &a) || !p5_range_bound(P, hi, &b))
      return potion_send(P->lobby, PN_STR("die"), PN_STR("Range iterator outside integer range"));
    if (a > b) return PN_TUP0();
    if ((uint64_t)b - (uint64_t)a >= 0x10000000) return potion_send(P->lobby, PN_STR("die"), PN_STR("Out of memory in range"));
    n = (long)(b - a) + 1;
    t = potion_tuple_with_size(P, n); /* one allocation, not n pushes */
    if (a >= -(int64_t)(INTPTR_MAX >> 1) - 1 && b <= (int64_t)(INTPTR_MAX >> 1)) {
      for (i = 0; i < n; i++) PN_TUPLE_AT(t, i) = PN_NUM(a + i);
    } else
      for (i = 0; i < n; i++) { PN v = potion_big_from_i64(P, a + i); PN_TUPLE_AT(t, i) = v; PN_TOUCH(t); }
    return t;
  }
}

/* A..B / A...B in scalar context: the flip-flop. p5flip(ID, THREE, A, B, KA, KB): ID is the source site
 * (each one keeps its own state), A and B are closures, or constants when KA / KB (compared with $.).
 * False ("") until A is true, then the sequence number 1, 2, .. up to the one where B is true, which
 * gets "E0" appended; `..` tests B already on the round A became true, `...` on the next one. */
static struct { char on; long n; } *p5_ff;
static long p5_ff_cap;
static int p5_ff_true(PN v) {
  if (v == PN_NIL || v == PN_FALSE || v == PN_P5NOARG) return 0;
  if (PN_IS_INT(v)) return PN_INT(v) != 0;
  if (PN_IS_DBL(v)) return PN_DBL(v) != 0;
  if (PN_IS_STR(v)) return PN_STR_LEN(v) && !(PN_STR_LEN(v) == 1 && PN_STR_PTR(v)[0] == '0');
  return 1;
}
static int p5_ff_side(Potion *P, PN v, PN konst) {
  if (PN_TEST(konst)) { /* a constant operand is compared with $., the line number of the last read */
    PN ln = potion_send(P->lobby, PN_STR("$."));
    double a = PN_IS_NUM(v) ? PN_DBL(v) : PN_IS_STR(v) ? strtod(PN_STR_PTR(v), NULL) : 0;
    double b = PN_IS_NUM(ln) ? PN_DBL(ln) : PN_IS_STR(ln) ? strtod(PN_STR_PTR(ln), NULL) : 0;
    return a == b; /* an undefined $. is 0: scalar(0..2) is 1 before any read, as in perl */
  }
  return p5_ff_true(p5_call_method(P, v, P->lobby, PN_NIL));
}
static PN p5_flip(Potion *P, PN cl, PN self, PN id, PN three, PN a, PN b, PN ka, PN kb) {
  long i = PN_INT(id);
  if (i >= p5_ff_cap) {
    long nc = i + 16;
    p5_ff = realloc(p5_ff, nc * sizeof(*p5_ff));
    if (!p5_ff) potion_allocation_error();
    memset(p5_ff + p5_ff_cap, 0, (nc - p5_ff_cap) * sizeof(*p5_ff));
    p5_ff_cap = nc;
  }
  if (!p5_ff[i].on) {
    if (!p5_ff_side(P, a, ka)) return PN_STR("");
    p5_ff[i].on = 1; p5_ff[i].n = 1;
    if (!PN_TEST(three) && p5_ff_side(P, b, kb)) { p5_ff[i].on = 0; return PN_STR("1E0"); }
    return PN_NUM(1);
  }
  p5_ff[i].n++;
  if (p5_ff_side(P, b, kb)) {
    char buf[32];
    p5_ff[i].on = 0;
    snprintf(buf, sizeof buf, "%ldE0", p5_ff[i].n);
    return PN_STR(buf);
  }
  return PN_NUM(p5_ff[i].n);
}

/* ---- each / list helpers ---- */

/* iterator positions of each(@a) / each(%h), by the container's uniq (objects move) */
#define P5_EACH_MAX 64
static struct { PNUniq uniq; unsigned pos; } p5_iter[P5_EACH_MAX];
static int p5_iter_n;

static unsigned *p5_iter_slot(PN c) {
  PNUniq u = ((struct PNObject *)c)->uniq;
  int i;
  for (i = 0; i < p5_iter_n; i++)
    if (p5_iter[i].uniq == u) return &p5_iter[i].pos;
  if (p5_iter_n == P5_EACH_MAX) p5_iter_n = 0; /* drop the oldest iterators */
  p5_iter[p5_iter_n].uniq = u;
  p5_iter[p5_iter_n].pos = 0;
  return &p5_iter[p5_iter_n++].pos;
}

/* each: the next (key, value) of a hash or (index, element) of an array, NIL at the end (perl:
 * undef). A raw () is a truthy list element in the while mechanism, so `while (($x) = each %h)`
 * would never terminate; NIL is dropped by the condition and is false. List assignments see the
 * same thing: @tmp = NIL is an empty list, so ($k, $v) get undef like before. */
static PN p5_each(Potion *P, PN cl, PN self) {
  unsigned *pos;
  PN r;
  self = potion_fwd(self);
  if (!PN_IS_PTR(self)) return PN_TUP0();
  pos = p5_iter_slot(self);
  if (PN_IS_TUPLE(self)) {
    if (*pos >= PN_TUPLE_LEN(self)) { *pos = 0; return PN_NIL; }
    r = PN_PUSH(PN_PUSH(PN_TUP0(), PN_NUM(*pos)), PN_TUPLE_AT(self, *pos));
    (*pos)++;
    return r;
  }
  if (PN_TYPE(self) == PN_TTABLE) {
    struct PNTable *t = (struct PNTable *)self;
    unsigned k;
    for (k = *pos; k != kh_end(t); k++)
      if (kh_exist(PN, t, k)) {
        r = PN_PUSH(PN_PUSH(PN_TUP0(), kh_key(PN, t, k)), kh_val(PN, t, k));
        *pos = k + 1;
        return r;
      }
    *pos = 0;
  }
  return PN_NIL;
}

/* each in scalar context (`$k = each %h`, `while (each %h)`): the key (array: the index)
 * of the p5each result, undef at the end. The parser appends p5eachk in scalar contexts. */
static PN p5_eachk(Potion *P, PN cl, PN self) {
  self = potion_fwd(self);
  if (PN_IS_TUPLE(self) && PN_TUPLE_LEN(self) >= 1) return PN_TUPLE_AT(self, 0);
  return PN_NIL;
}
/* p5put: store like the core put, but the expression yields the stored value (perl:
 * `$h{k} = v` / `$a[i] = v` as an expression is v, not the container). The core put
 * returns self (its documented API), which made `while ($h{$i} = <FH>)` loop forever:
 * the readline condition is (VAR = <FH>) != undef, and the container is always defined.
 * The reference-chain form (`$r->[i] = v`, `$h->{k} = v`) sends p5put as a message;
 * the plain-variable form (`$w{k} = v`) is compiled to OP_CALLSET on the container,
 * so the set callset itself is overridden with p5aset/p5tset (see p5_table_init). */
static PN p5aput(Potion *P, PN cl, PN self, PN key, PN value) {
  potion_tuple_put(P, cl, self, key, value);
  return value;
}
PN potion_table_exists(Potion *, PN, PN, PN);
PN potion_table_delete(Potion *, PN, PN, PN);
/* a hash key is a string: $h{1}, $h{1.0} and $h{"1"} are one element */
static PN p5_hk(Potion *P, PN k) { return PN_IS_NUM(k) ? p5_tostr(P, k) : k; }
static PN p5tput(Potion *P, PN cl, PN self, PN key, PN value) {
  potion_table_put(P, cl, self, p5_hk(P, key), value);
  return value;
}
static PN p5_tput_t(Potion *P, PN cl, PN self, PN key, PN value) { return potion_table_put(P, cl, self, p5_hk(P, key), value); }
/* a table made in C may have number keys (p6 match objects): those are found too */
static PN p5_tat(Potion *P, PN cl, PN self, PN key) {
  PN k = p5_hk(P, key), v = potion_table_at(P, cl, self, k);
  return v == PN_NIL && k != key ? potion_table_at(P, cl, self, key) : v;
}
static PN p5_texists(Potion *P, PN cl, PN self, PN key) {
  PN k = p5_hk(P, key), e = potion_table_exists(P, cl, self, k);
  return e != PN_TRUE && k != key ? potion_table_exists(P, cl, self, key) : e;
}
static PN p5_tdelete(Potion *P, PN cl, PN self, PN key) {
  PN k = p5_hk(P, key);
  PN st = p5_stash_of(P, self);
  if (st != PN_NIL && PN_IS_STR(k)) p5_globundef(P, cl, self, PN_STRCAT(PN_STR_PTR(PN_STRCAT(PN_STR_PTR(st), "::")), PN_STR_PTR(k)), PN_NIL); /* delete ${"Pkg::"}{name} */
  if (k != key && potion_table_exists(P, cl, self, k) != PN_TRUE) k = key; /* a number key of a table made in C */
  return potion_table_delete(P, cl, self, k);
}

/* chop(@a[LIST]) / chomp(@h{LIST}): each element of the slice is chopped in place; chop's value is the last
   removed character, chomp's the total number of removed characters ($^CHOPPED/$^CHOMPED of the string methods) */
static PN p5_chop_slice(Potion *P, PN cl, PN self, PN keys, PN chomp) {
  int ch = PN_TEST(chomp), tab;
  long total = 0;
  PN last = PN_STR0;
  PN_SIZE i, nk;
  self = potion_fwd(self);
  tab = PN_TYPE(self) == PN_TTABLE;
  if (!PN_IS_TUPLE(keys)) keys = PN_TUP(keys);
  { /* @a[0, 2..3]: a range item is a list of its own */
    PN flat = PN_TUP0();
    for (i = 0; i < PN_TUPLE_LEN(keys); i++) {
      PN k = PN_TUPLE_AT(keys, i);
      if (PN_IS_TUPLE(k)) { PN_SIZE j; for (j = 0; j < PN_TUPLE_LEN(k); j++) flat = PN_PUSH(flat, PN_TUPLE_AT(k, j)); }
      else flat = PN_PUSH(flat, k);
    }
    keys = flat;
  }
  nk = PN_TUPLE_LEN(keys);
  for (i = 0; i < nk; i++) {
    PN k = PN_TUPLE_AT(keys, i), e, r;
    long ix = 0;
    if (tab) { k = p5_hk(P, k); e = potion_table_at(P, PN_NIL, self, k); }
    else {
      long n = (long)PN_TUPLE_LEN(self);
      ix = PN_IS_INT(k) ? PN_INT(k) : (long)p5_ival(P, k);
      if (ix < 0) ix += n;
      if (ix < 0 || ix >= n) continue;
      e = PN_TUPLE_AT(self, ix);
    }
    if (e == PN_NIL) continue;
    if (!PN_IS_STR(e)) e = p5_tostr(P, e);
    r = potion_send(e, PN_STR(ch ? "p5chomp" : "p5chop"));
    if (ch) { PN c = potion_send(P->lobby, PN_STR("$^CHOMPED")); total += PN_IS_INT(c) ? PN_INT(c) : 0; }
    else last = potion_send(P->lobby, PN_STR("$^CHOPPED"));
    if (tab) potion_table_put(P, PN_NIL, self, k, r);
    else { self = potion_fwd(self); ((struct PNTuple *)self)->set[ix] = r; PN_TOUCH(self); }
  }
  return ch ? PN_NUM(total) : last;
}

/* keys %h / values %h: like the core table methods, but (perl semantics) they also
 * reset the each iterator of the hash. Overrides the core methods in p5 mode; tied
 * hashes keep their own vtable's keys (TIEHASH FIRSTKEY/NEXTKEY). */
static PN p5_hash_kv(Potion *P, PN cl, PN self, int keys) {
  self = potion_fwd(self);
  if (!PN_IS_PTR(self) || PN_TYPE(self) != PN_TTABLE) return PN_TUP0();
  *p5_iter_slot(self) = 0;
  /* allocate the result first: an allocation inside the loop may move the table
   * (a minor GC promotes it) and leave a cached `t` dangling (50000 keys, gcc 13) */
  PN out = potion_tuple_with_size(P, kh_size((struct PNTable *)self));
  struct PNTable *t = (struct PNTable *)potion_fwd(self);
  unsigned k;
  int i = 0;
  for (k = kh_begin(t); k != kh_end(t); ++k)
    if (kh_exist(PN, t, k))
      PN_TUPLE_AT(out, i++) = keys ? kh_key(PN, t, k) : kh_val(PN, t, k);
  PN_TOUCH(out);
  return out;
}
static PN p5_table_reverse(Potion *P, PN cl, PN self) {
  PN pairs = p5_table_pairs(P, potion_fwd(self)), out;
  PN_SIZE i, n;
  if (!PN_IS_TUPLE(pairs)) return PN_TUP0();
  n = PN_TUPLE_LEN(pairs);
  out = potion_tuple_with_size(P, n);
  pairs = p5_table_pairs(P, potion_fwd(self)); /* the allocation may have moved the first tuple */
  for (i = 0; i < n; i++) PN_TUPLE_AT(out, n - 1 - i) = PN_TUPLE_AT(pairs, i);
  PN_TOUCH(out);
  return out;
}
static PN p5_keys(Potion *P, PN cl, PN self) {
  return p5_hash_kv(P, cl, self, 1);
}
static PN p5_values(Potion *P, PN cl, PN self) {
  return p5_hash_kv(P, cl, self, 0);
}
/* keys @a / values @a: the indices / the elements; both reset the each iterator of the array */
static PN p5_akeys(Potion *P, PN cl, PN self) {
  PN_SIZE i, n;
  PN out;
  self = potion_fwd(self);
  *p5_iter_slot(self) = 0;
  n = PN_TUPLE_LEN(self);
  out = potion_tuple_with_size(P, n);
  for (i = 0; i < n; i++) PN_TUPLE_AT(out, i) = PN_NUM(i);
  return out;
}
static PN p5_avalues(Potion *P, PN cl, PN self) {
  PN_SIZE i, n;
  PN out;
  self = potion_fwd(self);
  *p5_iter_slot(self) = 0;
  n = PN_TUPLE_LEN(self);
  out = potion_tuple_with_size(P, n);
  for (i = 0; i < n; i++) PN_TUPLE_AT(out, i) = PN_TUPLE_AT(self, i);
  PN_TOUCH(out);
  return out;
}

/* INDICES.p5slice(container): the slice @a[...] / @h{...}; nested lists in the
 * index list (ranges) are flattened, negative array indices count from the end */
/* the key of a hash slice element: perl keys are strings, but a hash built from numeric literals holds number keys */
PN potion_table_exists(Potion *, PN, PN, PN);
static PN p5_hkey(Potion *P, PN cont, PN idx) {
  PN k = p5_tostr(P, idx);
  if (PN_IS_NUM(idx) && potion_table_exists(P, PN_NIL, cont, k) != PN_TRUE && potion_table_exists(P, PN_NIL, cont, idx) == PN_TRUE) return idx;
  return k;
}
/* an array index: an integer, a numeric string ("2"), a double (2.7 is 2) */
static long p5_slidx(PN idx) {
  if (PN_IS_INT(idx)) return PN_INT(idx);
  if (idx == PN_NIL) return 0;
  if (PN_IS_STR(idx)) return strtol(PN_STR_PTR(idx), NULL, 10);
  return PN_IS_PTR(idx) && PN_IS_NUM(idx) ? (long)PN_DBL(idx) : 0;
}
static PN p5_slice_pick(Potion *P, PN cont, PN idx, PN out) {
  if (PN_IS_TUPLE(idx)) {
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(idx); i++) out = p5_slice_pick(P, cont, PN_TUPLE_AT(idx, i), out);
    return out;
  }
  if (PN_IS_TUPLE(cont)) {
    long n = (long)PN_TUPLE_LEN(cont), k = p5_slidx(idx);
    if (k < 0) k += n;
    return PN_PUSH(out, (k >= 0 && k < n) ? PN_TUPLE_AT(cont, k) : PN_NIL);
  }
  if (PN_IS_PTR(cont) && PN_TYPE(cont) == PN_TTABLE) {
    PN key = p5_hkey(P, cont, idx);
    return PN_PUSH(out, potion_table_at(P, PN_NIL, cont, key));
  }
  return PN_PUSH(out, PN_NIL);
}
static PN p5_slice(Potion *P, PN cl, PN self, PN cont) {
  return p5_slice_pick(P, potion_fwd(cont), self, PN_TUP0());
}

/* INDICES.p5sliceset(container, values): @a[...] = LIST / @h{...} = LIST; the missing values are
 * undef, a list grows as needed. The indices are flattened like in p5_slice_pick. */
PN potion_table_put(Potion *, PN, PN, PN, PN);
static long p5_sliceset_at(Potion *P, PN cont, PN idx, PN vals, long vi) {
  if (PN_IS_TUPLE(idx)) {
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(idx); i++) vi = p5_sliceset_at(P, cont, PN_TUPLE_AT(idx, i), vals, vi);
    return vi;
  }
  {
    PN v = vi < (long)PN_TUPLE_LEN(vals) ? PN_TUPLE_AT(vals, vi) : PN_NIL;
    if (PN_IS_TUPLE(cont)) {
      long n = (long)PN_TUPLE_LEN(cont), k = p5_slidx(idx);
      if (k < 0) k += n;
      if (k >= 0) {
        while ((long)PN_TUPLE_LEN(cont) <= k) potion_tuple_push(P, cont, PN_NIL);
        cont = potion_fwd(cont); /* a grown list may have moved */
        PN_TUPLE_AT(cont, k) = v;
        PN_TOUCH(cont);
      }
    } else if (PN_IS_PTR(cont) && PN_TYPE(cont) == PN_TTABLE) {
      potion_table_put(P, PN_NIL, cont, p5_tostr(P, idx), v);
    }
  }
  return vi + 1;
}
static PN p5_sliceset(Potion *P, PN cl, PN self, PN cont, PN vals) {
  if (!PN_IS_TUPLE(vals)) vals = vals == PN_NIL ? PN_TUP0() : PN_TUP(vals);
  p5_sliceset_at(P, potion_fwd(cont), self, vals, 0);
  return vals;
}

/* CONTAINER.p5sliceof(indices): $r->@[...] / $h->@{...} */
static PN p5_sliceof(Potion *P, PN cl, PN self, PN idx) {
  return p5_slice_pick(P, potion_fwd(self), idx, PN_TUP0());
}
/* $h->%*: the table itself; $r->$#*: the last index */
static PN p5_href(Potion *P, PN cl, PN self) { return self; }
static PN p5_lastidx(Potion *P, PN cl, PN self) { return PN_NUM((long)PN_TUPLE_LEN(self) - 1); }

/* local $h{k} / local $a[i]: CONTAINER.p5lsave(key) is (existed, value), p5lrestore(key, saved)
 * puts the value back, or deletes the key / shortens the list when the element did not exist */
PN potion_table_delete(Potion *, PN, PN, PN);
PN potion_table_exists(Potion *, PN, PN, PN);
static int p5_aidx(PN self, PN idx, long *k);
static PN p5_adelete(Potion *P, PN cl, PN self, PN idx);
/* (existed, value) of $h{k} / $a[i] for `local`. The flag is a full word before the next allocation:
 * an int or bool kept across one may be spilled as a byte beside the stale bytes of an earlier pointer,
 * the moving stack scan took that word for an object start and rewrote it (PN_BOOL(ex) became 870) */
static PN p5_lsave(Potion *P, PN cl, PN self, PN key) {
  PN empty = PN_TUP0(), v = p5_slice_pick(P, potion_fwd(self), key, empty), out;
  long k;
  volatile PN flag = (PN_IS_TUPLE(self) ? p5_aidx(self, key, &k)
         : PN_IS_PTR(self) && PN_TYPE(self) == PN_TTABLE && potion_table_exists(P, PN_NIL, self, p5_tostr(P, key)) == PN_TRUE)
    ? PN_TRUE : PN_FALSE;
  out = PN_PUSH(PN_TUP0(), flag);
  return PN_PUSH(out, PN_TUPLE_AT(v, 0));
}
static PN p5_lrestore(Potion *P, PN cl, PN self, PN key, PN saved) {
  int ex = PN_IS_TUPLE(saved) && PN_TUPLE_AT(saved, 0) == PN_TRUE;
  PN val = PN_IS_TUPLE(saved) ? PN_TUPLE_AT(saved, 1) : PN_NIL;
  if (ex) {
    p5_sliceset_at(P, potion_fwd(self), key, PN_PUSH(PN_TUP0(), val), 0);
  } else if (PN_IS_TUPLE(self)) {
    long k;
    if (p5_aidx(self, key, &k)) p5_adelete(P, cl, self, key);
  } else if (PN_IS_PTR(self) && PN_TYPE(self) == PN_TTABLE) {
    potion_table_delete(P, PN_NIL, self, p5_tostr(P, key));
  }
  return PN_NIL;
}
/* the save stack of `local $r->{k}`: (container, key, saved) per element. p5lmark is its height, p5lpop(MARK) restores the
 * elements above (also those of inner blocks that were left by a return); an eval does it when it catches a die */
static PN p5_lstk;
static long p5_lstk_n;
static PN p5_lpush(Potion *P, PN cl, PN self, PN cont, PN key) {
  PN saved;
  if (!p5_lstk) { p5_lstk = PN_TUP0(); potion_gc_root(P, &p5_lstk); }
  if (!PN_IS_TUPLE(cont) && !(PN_IS_PTR(cont) && PN_TYPE(cont) == PN_TTABLE)) return PN_NIL;
  saved = p5_lsave(P, cl, cont, key);
  p5_lstk = PN_PUSH(p5_lstk, cont); p5_lstk = PN_PUSH(p5_lstk, key); p5_lstk = PN_PUSH(p5_lstk, saved);
  p5_lstk_n += 3;
  return PN_NIL;
}
long p5_lmark(void) { return p5_lstk_n; }
void p5_lpop_to(Potion *P, long mark) {
  while (p5_lstk_n > mark && p5_lstk_n >= 3) {
    PN cont = PN_TUPLE_AT(p5_lstk, p5_lstk_n - 3), key = PN_TUPLE_AT(p5_lstk, p5_lstk_n - 2), saved = PN_TUPLE_AT(p5_lstk, p5_lstk_n - 1);
    int k;
    for (k = 0; k < 3; k++) potion_send(p5_lstk, PN_STR("pop"));
    p5_lstk_n -= 3;
    p5_lrestore(P, PN_NIL, cont, key, saved);
  }
}
static PN p5_lmark_n(Potion *P, PN cl, PN self) { return PN_NUM(p5_lstk_n); }
static PN p5_lpop_n(Potion *P, PN cl, PN self, PN mark) { if (PN_IS_INT(mark)) p5_lpop_to(P, PN_INT(mark)); return PN_NIL; }

/* %h in list context: the key, value pairs */
PN p5_table_pairs(Potion *P, PN tbl) {
  struct PNTable *t = (struct PNTable *)potion_fwd(tbl);
  PN out = PN_TUP0();
  unsigned k;
  for (k = kh_begin(t); k != kh_end(t); k++)
    if (kh_exist(PN, t, k)) { out = PN_PUSH(out, kh_key(PN, t, k)); out = PN_PUSH(out, kh_val(PN, t, k)); t = (struct PNTable *)potion_fwd(tbl); }
  return out;
}
/* LIST.p5ext(OTHER): a new list, OTHER's elements (or OTHER itself) appended: list literal flattening */
static PN p5_ext(Potion *P, PN cl, PN self, PN other) {
  PN_SIZE i, n = PN_IS_TUPLE(self) ? PN_TUPLE_LEN(self) : 0;
  PN out = PN_TUP0();
  for (i = 0; i < n; i++) out = PN_PUSH(out, PN_TUPLE_AT(self, i));
  if (PN_IS_TUPLE(other)) {
    other = p5_flatlist(P, other); /* (@a, f(), 1): the run of scalar items may hold a list result */
    for (i = 0; i < PN_TUPLE_LEN(other); i++) out = PN_PUSH(out, PN_TUPLE_AT(other, i));
  } else if (PN_IS_PTR(other) && PN_TYPE(other) == PN_TTABLE) { /* %h in list context */
    other = p5_table_pairs(P, other);
    for (i = 0; i < PN_TUPLE_LEN(other); i++) out = PN_PUSH(out, PN_TUPLE_AT(other, i));
  } else if (other != PN_NIL) out = PN_PUSH(out, other);
  return out;
}
/* @$r, @{EXPR}: the list a reference points to (undef: empty) */
/* @a in scalar context: the number of elements; a never assigned global array is 0 */
static PN p5_alen(Potion *P, PN cl, PN self) {
  return PN_IS_TUPLE(self) ? PN_NUM(PN_TUPLE_LEN(self)) : PN_ZERO;
}
static PN p5_aref(Potion *P, PN cl, PN self) { return PN_IS_TUPLE(self) ? self : PN_TUP0(); }

/* @a.p5pushall(LIST) / p5unshiftall: the elements of LIST (one item when it is not a list) are added; returns @a */
PN potion_tuple_unshift(Potion *, PN, PN, PN);
/* %h = LIST: a table item of the list (%$r, %other) contributes its pairs */
static PN p5_tuple_table(Potion *P, PN cl, PN self) {
  PN t = potion_table_empty(P), flat = PN_TUP0();
  PN_SIZE i, len;
  self = p5_flatlist(P, self); /* (f(), k => v) */
  len = PN_TUPLE_LEN(self);
  for (i = 0; i < len; i++) {
    PN e = PN_TUPLE_AT(self, i);
    if (PN_TUPLE_LEN(flat) % 2 == 0 && PN_IS_PTR(e) && PN_TYPE(e) == PN_TTABLE) { /* a table where a key is expected */
      PN pr = p5_table_pairs(P, e);
      PN_SIZE j;
      for (j = 0; j < PN_TUPLE_LEN(pr); j++) flat = PN_PUSH(flat, PN_TUPLE_AT(pr, j));
    } else flat = PN_PUSH(flat, e);
  }
  for (i = 0, len = PN_TUPLE_LEN(flat); i < len; i += 2)
    t = potion_table_put(P, 0, t, p5_hk(P, PN_TUPLE_AT(flat, i)), i + 1 < len ? PN_TUPLE_AT(flat, i + 1) : PN_NIL);
  return t;
}
static PN p5_table_table(Potion *P, PN cl, PN self) { /* my %g = %h: a copy */
  PN pr = p5_table_pairs(P, self);
  return p5_tuple_table(P, cl, pr);
}
static PN p5_viv_nil(Potion *P, PN cl, PN self) { return PN_TUP0(); }
static PN p5_viv_self(Potion *P, PN cl, PN self) { return self; }
static PN p5_lreverse_list(Potion *P, PN cl, PN self) { return potion_send(self, PN_STR("reverse")); }
static PN p5_lreverse_one(Potion *P, PN cl, PN self) { return PN_TUP(self); }
/* scalar reverse LIST: the concatenation of the items, reversed as a string */
static PN p5_sreverse(Potion *P, PN cl, PN self) {
  PN s = PN_IS_TUPLE(self) ? potion_send(self, PN_STR("p5join")) : p5_tostr(P, self);
  return PN_IS_STR(s) ? potion_send(s, PN_STR("reverse")) : PN_STR0;
}
/* reverse LIST as the value of a sub: the reversed string when the sub was called in scalar context */
static PN p5_creverse(Potion *P, PN cl, PN self) {
  if (p5_want_ctx() == 0) return p5_sreverse(P, cl, self);
  return PN_IS_TUPLE(self) ? potion_send(self, PN_STR("reverse")) : PN_IS_PTR(self) && PN_TYPE(self) == PN_TTABLE ? p5_table_reverse(P, cl, self)
       : self == PN_NIL ? self : PN_TUP(self);
}
static PN p5_first2(Potion *P, PN cl, PN self, PN a, PN b) { return a; } /* both evaluated in order, the first is the value */
static PN p5_pushall(Potion *P, PN cl, PN self, PN l) {
  PN_SIZE i, n;
  if (l == PN_NIL) return self; /* push @a; (an empty list literal) */
  if (!PN_IS_TUPLE(l)) return potion_tuple_push(P, self, l), self;
  n = PN_TUPLE_LEN(l); /* push @a, @a: only the elements there before */
  for (i = 0; i < n; i++) potion_tuple_push(P, self, PN_TUPLE_AT(l, i));
  return self;
}
/* @$r = LIST / @{EXPR} = LIST: the array the reference points to gets the elements in place, so every holder of the
   reference sees them (the reference is the tuple itself); l is the flattened list or a single item */
static PN p5_asetall(Potion *P, PN cl, PN self, PN l) {
  if (l == self) return self;          /* @$r = @$r */
  PN_GET_TUPLE(self)->len = 0;
  return p5_pushall(P, cl, self, l);
}
/* %h = LIST as a value (join ":", %h = LIST): the hash gets the pairs in place (a later key wins, an odd list ends
   with undef); the value is the pairs with each key once, in the order of its first appearance, its last value */
static PN p5_hassign(Potion *P, PN cl, PN self, PN v) {
  PN l = v == PN_NIL ? PN_TUP0() : PN_IS_TUPLE(v) ? p5_flatlist(P, v) : PN_IS_TABLE(v) ? p5_table_pairs(P, v) : PN_TUP(v);
  PN ks, order = PN_TUP0(), out = PN_TUP0();
  PN_SIZE i;
  if (PN_TUPLE_LEN(l) == 1 && PN_IS_TUPLE(PN_TUPLE_AT(l, 0))) l = PN_TUPLE_AT(l, 0); /* (1..3): the range list */
  if (!PN_IS_PTR(self) || PN_TYPE(self) != PN_TTABLE) return out;
  ks = potion_send(self, PN_STR("keys"));
  for (i = 0; PN_IS_TUPLE(ks) && i < PN_TUPLE_LEN(ks); i++) potion_table_delete(P, PN_NIL, self, PN_TUPLE_AT(ks, i));
  for (i = 0; i < PN_TUPLE_LEN(l); i += 2) {
    PN k = p5_tostr(P, PN_TUPLE_AT(l, i)), val = i + 1 < PN_TUPLE_LEN(l) ? PN_TUPLE_AT(l, i + 1) : PN_NIL;
    if (potion_table_exists(P, PN_NIL, self, k) != PN_TRUE) order = PN_PUSH(order, k);
    potion_table_put(P, PN_NIL, self, k, val);
  }
  for (i = 0; i < PN_TUPLE_LEN(order); i++) {
    PN k = PN_TUPLE_AT(order, i);
    out = PN_PUSH(PN_PUSH(out, k), potion_table_at(P, PN_NIL, self, k));
  }
  return p5_listret(P, PN_NIL, P->lobby, out, PN_FALSE);
}
/* %$r = LIST: the hash the reference points to gets the pairs of the table T in place */
static PN p5_hsetall(Potion *P, PN cl, PN self, PN t) {
  PN ks, src;
  PN_SIZE i;
  if (t == self || !PN_IS_PTR(self) || PN_TYPE(self) != PN_TTABLE) return self; /* %$r = %$r */
  src = PN_IS_PTR(t) && PN_TYPE(t) == PN_TTABLE ? t : potion_send(PN_IS_TUPLE(t) ? t : PN_TUP0(), PN_STR("table"));
  ks = potion_send(self, PN_STR("keys"));
  for (i = 0; PN_IS_TUPLE(ks) && i < PN_TUPLE_LEN(ks); i++) potion_table_delete(P, PN_NIL, self, PN_TUPLE_AT(ks, i));
  ks = potion_send(src, PN_STR("keys"));
  for (i = 0; PN_IS_TUPLE(ks) && i < PN_TUPLE_LEN(ks); i++)
    potion_table_put(P, PN_NIL, self, PN_TUPLE_AT(ks, i), potion_table_at(P, PN_NIL, src, PN_TUPLE_AT(ks, i)));
  return self;
}
static PN p5_unshiftall(Potion *P, PN cl, PN self, PN l) {
  long i;
  if (l == PN_NIL) return self; /* unshift @a; */
  if (!PN_IS_TUPLE(l)) { potion_tuple_unshift(P, PN_NIL, self, l); return self; }
  if (l == self) l = potion_send(l, potion_str(P, "clone")); /* unshift @a, @a */
  for (i = (long)PN_TUPLE_LEN(l) - 1; i >= 0; i--) potion_tuple_unshift(P, PN_NIL, self, PN_TUPLE_AT(l, i));
  return self;
}
/* INDICES.p5slicedel(container): delete @h{LIST} / delete @a[LIST]; the list of the deleted values */
PN potion_table_delete(Potion *, PN, PN, PN);
static PN p5_slicedel_at(Potion *P, PN cont, PN idx, PN out) {
  if (PN_IS_TUPLE(idx)) {
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(idx); i++) out = p5_slicedel_at(P, cont, PN_TUPLE_AT(idx, i), out);
    return out;
  }
  if (PN_IS_TUPLE(cont)) return PN_PUSH(out, p5_adelete(P, PN_NIL, cont, idx));
  { PN key = p5_hkey(P, cont, idx), old = potion_table_at(P, PN_NIL, cont, key);
    potion_table_delete(P, PN_NIL, cont, key);
    return PN_PUSH(out, old); }
}
static PN p5_slicedel(Potion *P, PN cl, PN self, PN cont) {
  return p5_slicedel_at(P, potion_fwd(cont), self, PN_TUP0());
}
/* the last element of a list (splice in scalar context), undef for an empty one */
static PN p5_lastel(Potion *P, PN cl, PN self) { return PN_IS_TUPLE(self) && PN_TUPLE_LEN(self) ? PN_TUPLE_AT(self, PN_TUPLE_LEN(self) - 1) : PN_NIL; }
/* ($u) = LIST / my ($u) = f(): the first element of a list result, the value itself otherwise (perl);
 * a lobby function, not a tuple method: the value may be any type */
/* @_ aliasing for the subs that write $_[N] (perl: the elements of @_ are the caller's variables). A statement of a
   sub that assigns $_[N] publishes the sub's @_ (p5argpub), a call site of such a sub (the parser knows them from a
   text pre-scan, p5_alias_scan) saves the publication of its surroundings (p5argsave), calls, and copies the
   elements of the callee's @_ back into its variable arguments (p5argwb: a \$x reference, or (@_, N) for an argument
   $_[N] of the caller, which then publishes its own @_ for its caller). */
static PN p5_lastargs = PN_NIL;
static PN p5_argpub(Potion *P, PN cl, PN self, PN v, PN args) { p5_lastargs = args; return v; }
static PN p5_argsave(Potion *P, PN cl, PN self) { PN old = p5_lastargs; p5_lastargs = PN_NIL; return old; }
static PN p5_argwb(Potion *P, PN cl, PN self, PN saved, PN result, PN targets) {
  PN args = p5_lastargs, pub = saved;
  PN_SIZE i;
  if (PN_IS_TUPLE(args) && PN_IS_TUPLE(targets)) {
    PN_SIZE pos = 0; /* the argument position of target i: an array argument takes its length */
    for (i = 0; i < PN_TUPLE_LEN(targets) && pos < PN_TUPLE_LEN(args); i++) {
      PN t = PN_TUPLE_AT(targets, i), v = PN_TUPLE_AT(args, pos);
      if (t == PN_FALSE) break; /* an argument of unknown width: the positions after it are unknown */
      if (PN_IS_TUPLE(t) && PN_TUPLE_LEN(t) == 2 && PN_IS_TUPLE(PN_TUPLE_AT(t, 0)) && PN_IS_INT(PN_TUPLE_AT(t, 1))) {
        PN a = PN_TUPLE_AT(t, 0);
        long k = PN_INT(PN_TUPLE_AT(t, 1));
        if (k == -1) { /* @a: its elements */
          PN_SIZE j, n = PN_TUPLE_LEN(a);
          for (j = 0; j < n && pos + j < PN_TUPLE_LEN(args); j++) ((struct PNTuple *)potion_fwd(a))->set[j] = PN_TUPLE_AT(args, pos + j);
          PN_TOUCH(a);
          pos += n;
          continue;
        }
        if (k >= 0 && k < (long)PN_TUPLE_LEN(a)) { ((struct PNTuple *)potion_fwd(a))->set[k] = v; PN_TOUCH(a); pub = a; }
      } else if (PN_IS_PTR(t) && PN_TYPE(t) != PN_TTUPLE && t != PN_NIL)
        potion_send(t, PN_STR("p5assign"), v);
      pos++;
    }
  }
  p5_lastargs = pub;
  return result;
}
static PN p5_firstel(Potion *P, PN cl, PN self, PN v) { return PN_IS_TUPLE(v) && PN_TUPLE_LEN(v) ? PN_TUPLE_AT(v, 0) : v; }
/* @a = f(): the value of a sub call as a list (a scalar result is a one element list) */
static PN p5_aslist(Potion *P, PN cl, PN self, PN v) {
  if (!PN_IS_TUPLE(v)) return PN_TUP(v);
  if (p5_is_listret(v) || ((struct PNObject *)potion_fwd(v))->uniq == P6_SLIPUNIQ) { p5_unmark(v); return v; } /* @a = f(): the list is @a's now */
  return p5_flatlist(P, v);
}
/* (() = LIST): the number of elements in the list (perl idiom for counting) */
/* p5listof(V): V as a list for a list assignment that is counted: a list itself, a hash its pairs, undef the
   empty list, another value one element */
static PN p5_listof(Potion *P, PN cl, PN self, PN v) {
  if (v == PN_NIL) return PN_TUP0();
  if (PN_IS_TUPLE(v)) return p5_flatlist(P, v);
  if (PN_IS_TABLE(v)) return p5_table_pairs(P, v);
  return PN_TUP(v);
}
static PN p5listlen(Potion *P, PN cl, PN self, PN v) {
  if (PN_IS_TABLE(v)) return PN_NUM(2 * PN_INT(potion_send(v, PN_STR("length")))); /* () = %h: the keys and values */
  return PN_IS_TUPLE(v) ? PN_NUM(PN_TUPLE_LEN(v)) : (v == PN_NIL ? PN_NUM(0) : PN_NUM(1));
}

PN potion_tuple_pop(Potion *, PN, PN);
/* $#a = N: resize the list to LEN elements, padding with undef */
static PN p5_setlast(Potion *P, PN cl, PN self, PN len) {
  long n = PN_IS_INT(len) ? PN_INT(len) : (PN_IS_PTR(len) && PN_IS_NUM(len)) ? (long)PN_DBL(len) : 0;
  if (!PN_IS_TUPLE(self)) return self;
  if (n < 0) n = 0;
  while ((long)PN_TUPLE_LEN(self) > n) potion_tuple_pop(P, PN_NIL, self);
  while ((long)PN_TUPLE_LEN(self) < n) potion_tuple_push(P, self, PN_NIL);
  return self;
}

/* splice(@a, OFF, LEN, LIST) in place; returns the removed elements. LEN and LIST are nil when omitted */
PN potion_tuple_repeat(Potion *, PN, PN, PN);
static long p5_int_arg(PN v, long dflt) {
  if (PN_IS_STR(v)) return strtol(PN_STR_PTR(v), NULL, 10); /* splice(@a, "1", "2"): the numbers of the strings */
  return PN_IS_INT(v) ? PN_INT(v) : (PN_IS_PTR(v) && PN_IS_NUM(v)) ? (long)PN_DBL(v) : dflt;
}
static PN p5_splice(Potion *P, PN cl, PN self, PN off, PN len, PN items);
/* p5splice_shape: a splice on a shaped array whose size change was not decidable at compile time */
static PN p5_splice_shape(Potion *P, PN cl, PN self, PN off, PN len, PN items) {
  long n, o, l, i, ins = 0;
  if (PN_IS_TUPLE(self)) {
    n = (long)PN_TUPLE_LEN(self);
    for (i = 0; PN_IS_TUPLE(items) && i < (long)PN_TUPLE_LEN(items); i++) {
      PN it = PN_TUPLE_AT(items, i);
      if (PN_IS_TUPLE(it)) ins += (long)PN_TUPLE_LEN(it); else ins++;
    }
    o = p5_int_arg(off, 0);
    if (o < 0) o += n;
    l = (len == PN_NIL || (PN_IS_PTR(len) && PN_TYPE(len) == PN_TNIL)) ? n - o : p5_int_arg(len, 0);
    if (l < 0) l = n - o + l;
    if (l != ins && l >= 0)
      return potion_send(P->lobby, PN_STR("die"), PN_STR("Invalid modification of shaped array: splice"));
  }
  return p5_splice(P, cl, self, off, len, items);
}
static PN p5_splice(Potion *P, PN cl, PN self, PN off, PN len, PN items) {
  long n, o, l, i;
  PN removed = PN_TUP0(), add = PN_TUP0(), tail = PN_TUP0();
  if (!PN_IS_TUPLE(self)) return removed;
  n = (long)PN_TUPLE_LEN(self);
  o = p5_int_arg(off, 0);
  if (o < 0) o += n;
  if (o < 0) o = 0;
  if (o > n) o = n;
  l = len == PN_NIL ? n - o : p5_int_arg(len, 0);
  if (l < 0) l = n - o + l;
  if (l < 0) l = 0;
  if (l > n - o) l = n - o;
  for (i = 0; i < l; i++) removed = PN_PUSH(removed, PN_TUPLE_AT(self, o + i));
  for (i = o + l; i < n; i++) tail = PN_PUSH(tail, PN_TUPLE_AT(self, i));
  if (PN_IS_TUPLE(items))
    for (i = 0; i < (long)PN_TUPLE_LEN(items); i++) {
      PN it = PN_TUPLE_AT(items, i);
      if (PN_IS_TUPLE(it)) { PN_SIZE j; for (j = 0; j < PN_TUPLE_LEN(it); j++) add = PN_PUSH(add, PN_TUPLE_AT(it, j)); }
      else add = PN_PUSH(add, it);
    }
  else if (items != PN_NIL) add = PN_PUSH(add, items);
  while ((long)PN_TUPLE_LEN(self) > o) potion_tuple_pop(P, PN_NIL, self);
  for (i = 0; i < (long)PN_TUPLE_LEN(add); i++) potion_tuple_push(P, self, PN_TUPLE_AT(add, i));
  for (i = 0; i < (long)PN_TUPLE_LEN(tail); i++) potion_tuple_push(P, self, PN_TUPLE_AT(tail, i));
  PN_TOUCH(self);
  return removed;
}

/* the value of the missing argument I of a closure: the default of its signature entry */
static PN p5_sig_default(Potion *P, PN sig, int i) {
  PN s = potion_sig_at(P, sig, i);
  if (s == PN_NIL || !PN_IS_TUPLE(s)) return PN_NIL;
  if (PN_TUPLE_LEN(s) == 3) return PN_TUPLE_AT(s, 2);
  return PN_TUPLE_LEN(s) > 1 ? potion_type_default((char)PN_INT(PN_TUPLE_AT(s, 1))) : PN_NIL;
}

/* send a message to RECV with the method CLOSURE: RECV is self, ARGS (a list or one value) the
 * arguments, the missing ones take the defaults of the signature (what an OP_CALL fills in, but
 * a call through potion_call does not) */
PN p5_call_method(Potion *P, PN closure, PN recv, PN args) {
  PN argv[16];
  PN_SIZE i, n = PN_IS_TUPLE(args) ? PN_TUPLE_LEN(args) : (args != PN_NIL);
  vPN(Closure) c = PN_CLOSURE(closure);
  if (c->method == (PN_F)potion_c_proto)
    return potion_c_method(P, closure, recv, args);
  PN sig = c->sig;
  PN_SIZE arity = PN_IS_TUPLE(sig) ? (PN_SIZE)potion_sig_arity(P, sig) : 0;
  if (potion_closure_is_vm(closure) && PN_IS_TUPLE(((struct PNProto *)c->data[0])->sig)) {
    PN ary = PN_TUP0();
    sig = ((struct PNProto *)c->data[0])->sig;
    for (i = 0; i < (PN_SIZE)c->arity; i++)
      ary = PN_PUSH(ary, i < n ? (PN_IS_TUPLE(args) ? PN_TUPLE_AT(args, i) : args) : p5_sig_default(P, sig, (int)i));
    return potion_vm(P, c->data[0], recv, ary, c->extra - 1, &c->data[1]);
  }
  if (n > 14) n = 14;
  argv[0] = recv;
  for (i = 0; i < n; i++) argv[i + 1] = PN_IS_TUPLE(args) ? PN_TUPLE_AT(args, i) : args;
  for (i = n; i < arity && i < 14; i++) { argv[i + 1] = p5_sig_default(P, sig, (int)i); }
  return potion_call(P, closure, (arity > n && arity <= 14 ? arity : n) + 1, argv);
}

/* CODE.p5callv(LIST): call a code value computed by any expression, &{$a[1]}(1,2), $h{cb}->(@x) */
static PN p5_callv(Potion *P, PN cl, PN self, PN args) {
  PN argv[13];
  PN_SIZE i, n = PN_IS_TUPLE(args) ? PN_TUPLE_LEN(args) : (args != PN_NIL); /* (x) is x */
  vPN(Closure) c = PN_CLOSURE(self);
  P5_STACK_CHECK();
  if (c->method == (PN_F)potion_c_proto) {
    /* Only hidden @_ slots need the packed tail; ordinary signatures keep all arguments. */
    PN first = PN_IS_TUPLE(c->sig) && PN_TUPLE_LEN(c->sig) ? PN_TUPLE_AT(c->sig, 0) : PN_NIL;
    if (n > 12 && c->arity == 12 && PN_IS_STR(first)
        && !strcmp(PN_STR_PTR(first), "$__a0")) {
      PN rest = PN_PUSH(PN_TUP0(), PN_P5REST);
      argv[0] = P->lobby;
      for (i = 0; i < 11; i++) argv[i + 1] = PN_TUPLE_AT(args, i);
      for (i = 11; i < n; i++) rest = PN_PUSH(rest, PN_TUPLE_AT(args, i));
      argv[12] = rest;
      return potion_c_call(P, self, 13, argv);
    }
    return potion_c_method(P, self, P->lobby, args);
  }
  if (n > 12 && !(c->arity >= 12 && PN_IS_TUPLE(args))) n = 12;
  if (potion_closure_is_vm(self) && PN_IS_TUPLE(((struct PNProto *)c->data[0])->sig)) {
    /* potion_vm_proto's vararg heuristic replaces arguments whose type differs from the
     * optional parameter's default (the number sentinel of the hidden @_ slots) by that
     * default: strings would vanish. Hand the argument tuple to the VM directly. */
    PN ary = PN_TUP0();
    if (n > 12) { /* a hidden @_ sub: the arguments from the 12th on travel as one packed tuple */
      PN rest = PN_PUSH(PN_TUP0(), PN_P5REST);
      for (i = 0; i < 11; i++) ary = PN_PUSH(ary, PN_TUPLE_AT(args, i));
      for (i = 11; i < n; i++) rest = PN_PUSH(rest, PN_TUPLE_AT(args, i));
      ary = PN_PUSH(ary, rest);
      return potion_vm(P, c->data[0], P->lobby, ary, c->extra - 1, &c->data[1]);
    }
    for (i = 0; i < (PN_SIZE)c->arity; i++)
      ary = PN_PUSH(ary, i < n ? (PN_IS_TUPLE(args) ? PN_TUPLE_AT(args, i) : args)
                               : c->arity >= 12 ? PN_P5NOARG : PN_NIL);
    return potion_vm(P, c->data[0], P->lobby, ary, c->extra - 1, &c->data[1]);
  }
  argv[0] = P->lobby;
  for (i = 0; i < 12; i++)
    argv[i + 1] = i >= n ? PN_P5NOARG : PN_IS_TUPLE(args) ? PN_TUPLE_AT(args, i) : args;
  if (n > 12) { /* the arguments from the 12th on travel as one packed tuple */
    PN rest = PN_PUSH(PN_TUP0(), PN_P5REST);
    for (i = 11; i < n; i++) rest = PN_PUSH(rest, PN_TUPLE_AT(args, i));
    argv[12] = rest;
  }
  return potion_call(P, self, 13, argv);
}

/* LIST.p5rest(N): the elements from index N on (the slurpy tail of ($a, @rest) = LIST) */
static PN p5_rest(Potion *P, PN cl, PN self, PN from) {
  PN out = PN_TUP0();
  PN_SIZE i;
  if (!PN_IS_TUPLE(self)) return PN_IS_INT(from) && PN_INT(from) == 0 && self != PN_NIL ? PN_TUP(self) : out;
  for (i = PN_IS_INT(from) ? (PN_SIZE)PN_INT(from) : 0; i < PN_TUPLE_LEN(self); i++) out = PN_PUSH(out, PN_TUPLE_AT(self, i));
  return out;
}

/* exists/delete $a[i] (negative i counts from the end). delete sets the element to undef and
 * shrinks the list when it was the last one (and the undef tail before it); the hash versions are the core table methods */
PN potion_table_exists(Potion *, PN, PN, PN);
PN potion_table_delete(Potion *, PN, PN, PN);
static int p5_aidx(PN self, PN idx, long *k) {
  long n = (long)PN_TUPLE_LEN(self);
  *k = PN_IS_INT(idx) ? PN_INT(idx) : (PN_IS_PTR(idx) && PN_IS_NUM(idx)) ? (long)PN_DBL(idx) : 0;
  if (*k < 0) *k += n;
  return *k >= 0 && *k < n;
}
static PN p5_aexists(Potion *P, PN cl, PN self, PN idx) {
  long k;
  return PN_BOOL(p5_aidx(self, idx, &k));
}
static PN p5_adelete(Potion *P, PN cl, PN self, PN idx) {
  long k;
  PN old;
  if (!p5_aidx(self, idx, &k)) return PN_NIL;
  old = PN_TUPLE_AT(self, k);
  PN_TUPLE_AT(self, k) = PN_NIL;
  PN_TOUCH(self);
  /* perl also drops the deleted slots before it; an undef element is taken as deleted */
  if (k == (long)PN_TUPLE_LEN(self) - 1)
    while (PN_TUPLE_LEN(self) && PN_TUPLE_AT(self, PN_TUPLE_LEN(self) - 1) == PN_NIL) potion_tuple_pop(P, PN_NIL, self);
  return old;
}
/* a string that is a number (perl's looks_like_number, roughly) */
static int p5_sm_numish(PN v) {
  const char *s;
  char *end;
  if (PN_IS_INT(v) || PN_IS_DBL(v) || PN_IS_BIG(v)) return 1;
  if (!PN_IS_STR(v)) return 0;
  s = PN_STR_PTR(v);
  while (*s == ' ' || *s == '\t' || *s == '\n') s++;
  if (!*s) return 0;
  strtod(s, &end);
  if (end == s) return 0;
  while (*end == ' ' || *end == '\t' || *end == '\n') end++;
  return *end == 0;
}
/* p5smartmatch(A, B): A ~~ B and when (B) with A = $_ (perl 5.10..5.40 rules, the common ones): a boolean B
 * is itself, undef tests definedness, code is called with A, an array matches any element (two arrays
 * element by element), a hash tests the key, a number compares numerically, anything else as strings.
 * qr// values are strings in p2: a B of the form (?^flags:..) is matched as a regex (a literal /re/ was a match already). */
static int p5_sm_depth;
/* a qr// value: a string (?^flags:..) */
static int p5_sm_isqr(PN b) { return PN_IS_STR(b) && PN_STR_LEN(b) >= 5 && !strncmp(PN_STR_PTR(b), "(?^", 3) && PN_STR_PTR(b)[PN_STR_LEN(b) - 1] == ')'; }
/* perl's truth: undef, 0, "" and "0" are false */
static int p5_true(Potion *P, PN r) {
  r = p5_listret_scalar(r); /* a sub's list result: its scalar value (an empty list is undef) */
  if (PN_IS_TUPLE(r) && PN_TUPLE_LEN(r) == 0 && p5_class_of(P, r) == PN_NIL) return 0;
  return PN_TEST(r) && r != PN_ZERO && !(PN_IS_STR(r) && (PN_STR_LEN(r) == 0 || (PN_STR_LEN(r) == 1 && PN_STR_PTR(r)[0] == '0')));
}
static PN p5_smartmatch1(Potion *P, PN cl, PN self, PN a, PN b);
static PN p5_smartmatch(Potion *P, PN cl, PN self, PN a, PN b) {
  PN r;
  /* the same array matches itself; two arrays that recurse into themselves elsewhere do not (perl detects the cycle) */
  if (PN_IS_TUPLE(a) && a == b) return PN_TRUE;
  if (p5_sm_depth > 100) return PN_FALSE;
  p5_sm_depth++;
  r = p5_smartmatch1(P, cl, self, a, b);
  p5_sm_depth--;
  return r;
}
static PN p5_smartmatch1(Potion *P, PN cl, PN self, PN a, PN b) {
  PN_SIZE i;
  if (b == PN_TRUE || b == PN_FALSE) return b; /* (PN_IS_BOOL is true for tagged integers too) */
  if (b == PN_NIL) { /* @a ~~ undef: an undef element */
    if (PN_IS_TUPLE(a) && p5_class_of(P, a) == PN_NIL) { for (i = 0; i < PN_TUPLE_LEN(a); i++) if (PN_TUPLE_AT(a, i) == PN_NIL) return PN_TRUE; return PN_FALSE; }
    return PN_BOOL(a == PN_NIL);
  }
  if (p5_class_of(P, b) != PN_NIL || (p5_class_of(P, a) != PN_NIL && PN_IS_PTR(b) && PN_TYPE(b) != PN_TSTRING)) { /* an object: its overloaded ~~, else an error */
    PN obj = p5_class_of(P, b) != PN_NIL ? b : a, code = p5_overload_find(P, obj, "~~");
    if (code == PN_NIL) return potion_send(PN_STR("Smart matching a non-overloaded object breaks encapsulation"), PN_STR("die"));
    return PN_BOOL(p5_true(P, potion_send(code, PN_STR("p5callv"), obj == b ? PN_PUSH(PN_PUSH(PN_TUP(b), a), PN_TRUE) : PN_PUSH(PN_PUSH(PN_TUP(a), b), PN_FALSE))));
  }
  if (PN_IS_PTR(b) && PN_TYPE(b) == PN_TCLOSURE) {
    if (PN_IS_TUPLE(a) && p5_class_of(P, a) == PN_NIL) { /* @a ~~ \&c: c is true for every element */
      for (i = 0; i < PN_TUPLE_LEN(a); i++) if (!p5_true(P, potion_send(b, PN_STR("p5callv"), PN_TUP(PN_TUPLE_AT(a, i))))) return PN_FALSE;
      return PN_TRUE;
    }
    if (PN_IS_TABLE(a)) { /* %h ~~ \&c: for every key */
      PN ks = potion_send(a, PN_STR("keys"));
      for (i = 0; i < PN_TUPLE_LEN(ks); i++) if (!p5_true(P, potion_send(b, PN_STR("p5callv"), PN_TUP(PN_TUPLE_AT(ks, i))))) return PN_FALSE;
      return PN_TRUE;
    }
    return PN_BOOL(p5_true(P, potion_send(b, PN_STR("p5callv"), PN_TUP(a))));
  }
  if (PN_IS_TUPLE(b) && PN_IS_TABLE(a)) { /* %h ~~ @a: an element is a key */
    for (i = 0; i < PN_TUPLE_LEN(b); i++) if (PN_TEST(potion_send(a, PN_STR("p5exists"), p5_tostr(P, PN_TUPLE_AT(b, i))))) return PN_TRUE;
    return PN_FALSE;
  }
  if (p5_sm_isqr(b) && (PN_IS_TABLE(a) || PN_IS_TUPLE(a))) { /* %h ~~ qr//: a key matches, @a ~~ qr//: an element */
    PN l = PN_IS_TABLE(a) ? potion_send(a, PN_STR("keys")) : a;
    for (i = 0; i < PN_TUPLE_LEN(l); i++) if (PN_TEST(potion_send(p5_tostr(P, PN_TUPLE_AT(l, i)), PN_STR("p5match"), b))) return PN_TRUE;
    return PN_FALSE;
  }
  if (PN_IS_TABLE(b) && p5_sm_isqr(a)) { /* qr// ~~ %h */
    PN l = potion_send(b, PN_STR("keys"));
    for (i = 0; i < PN_TUPLE_LEN(l); i++) if (PN_TEST(potion_send(p5_tostr(P, PN_TUPLE_AT(l, i)), PN_STR("p5match"), a))) return PN_TRUE;
    return PN_FALSE;
  }
  if (PN_IS_TUPLE(b)) {
    if (PN_IS_TUPLE(a)) {
      if (PN_TUPLE_LEN(a) != PN_TUPLE_LEN(b)) return PN_FALSE;
      for (i = 0; i < PN_TUPLE_LEN(b); i++)
        if (!PN_TEST(p5_smartmatch(P, cl, self, PN_TUPLE_AT(a, i), PN_TUPLE_AT(b, i)))) return PN_FALSE;
      return PN_TRUE;
    }
    for (i = 0; i < PN_TUPLE_LEN(b); i++)
      if (PN_TEST(p5_smartmatch(P, cl, self, a, PN_TUPLE_AT(b, i)))) return PN_TRUE;
    return PN_FALSE;
  }
  if (PN_IS_TABLE(b)) {
    if (PN_IS_TABLE(a)) { /* %a ~~ %b: the same keys */
      PN ka = potion_send(a, PN_STR("keys"));
      if (potion_send(b, PN_STR("length")) != PN_NUM(PN_TUPLE_LEN(ka))) return PN_FALSE;
      for (i = 0; i < PN_TUPLE_LEN(ka); i++) if (!PN_TEST(potion_send(b, PN_STR("p5exists"), PN_TUPLE_AT(ka, i)))) return PN_FALSE;
      return PN_TRUE;
    }
    if (PN_IS_TUPLE(a)) {
      for (i = 0; i < PN_TUPLE_LEN(a); i++)
        if (PN_TEST(potion_send(b, PN_STR("p5exists"), p5_tostr(P, PN_TUPLE_AT(a, i))))) return PN_TRUE;
      return PN_FALSE;
    }
    return a == PN_NIL ? PN_FALSE : PN_BOOL(PN_TEST(potion_send(b, PN_STR("p5exists"), p5_tostr(P, a))));
  }
  if (a == PN_NIL) return PN_FALSE;
  if (PN_IS_STR(b) && PN_STR_LEN(b) >= 5 && !strncmp(PN_STR_PTR(b), "(?^", 3) && PN_STR_PTR(b)[PN_STR_LEN(b) - 1] == ')') /* a qr// */
    return PN_BOOL(PN_TEST(potion_send(p5_tostr(P, a), PN_STR("p5match"), b)));
  if ((PN_IS_INT(b) || PN_IS_DBL(b) || PN_IS_BIG(b)) || (p5_sm_numish(b) && (PN_IS_INT(a) || PN_IS_DBL(a) || PN_IS_BIG(a))))
    return p5_sm_numish(a) ? PN_BOOL(PN_TEST(potion_send(P->lobby, PN_STR("p5numeq"), a, b))) : PN_FALSE;
  { PN sa = p5_tostr(P, a), sb = p5_tostr(P, b);
    return PN_BOOL(PN_STR_LEN(sa) == PN_STR_LEN(sb) && !memcmp(PN_STR_PTR(sa), PN_STR_PTR(sb), PN_STR_LEN(sa))); }
}

/* p5begcopy(CUR, BEG): the value a BEGIN block gave a file lexical (syn/syntax-p5.y p5_begin_lexicals), unless the
   run time declaration gave one: an undef scalar, an empty array or hash takes the BEGIN value */
static PN p5_begcopy(Potion *P, PN cl, PN self, PN cur, PN beg) {
  if (cur == PN_NIL || (PN_IS_TUPLE(cur) && !PN_TUPLE_LEN(cur))) return beg;
  if (PN_IS_TABLE(cur) && potion_send(cur, PN_STR("length")) == PN_ZERO) return beg;
  return cur;
}
/* %h = LIST (p5table) / {LIST} (p5anontable): the table of the pairs; with warnings on, an odd list warns "Odd number
   of elements in hash assignment" (anonymous hash), a lone reference "Reference found where even-sized list expected" */
static int p5_tbl_warn(Potion *P) {
  PN w;
  if (potion_send(P->lobby, PN_STR("p5warnon")) == PN_TRUE) return 1;
  w = potion_send(P->lobby, PN_STR("$^W"));
  return w != PN_NIL && w != PN_ZERO && w != PN_FALSE;
}
static PN p5_tbl_of(Potion *P, PN self, int anon) {
  PN l = self;
  if (!PN_IS_TUPLE(l)) {
    int ref = PN_IS_PTR(l) && !PN_IS_STR(l) && !PN_IS_DBL(l) && !PN_IS_BIG(l) && l != PN_TRUE && l != PN_FALSE;
    if (l == PN_NIL) return potion_send(l, PN_STR("table")); /* unchanged */
    if (ref && p5_tbl_warn(P)) /* a plain value may be a list result of p2 that is no tuple: no odd warning */
      potion_send(P->lobby, PN_STR("warn"), PN_STR("Reference found where even-sized list expected"));
    /* the value itself (as before: a list result of p2 may arrive as a plain value) */
  } else if ((l = p5_flatlist(P, l)), PN_TUPLE_LEN(l) % 2 && !(PN_TUPLE_LEN(l) == 1 && (PN_IS_TUPLE(PN_TUPLE_AT(l, 0)) || PN_TUPLE_AT(l, 0) == PN_NIL)) &&
             p5_tbl_warn(P)) { /* (f(), k => v): a list result counts by its elements; a lone list value is one */
    PN a = PN_TUPLE_AT(l, 0);
    int ref = PN_TUPLE_LEN(l) == 1 && PN_IS_PTR(a) && !PN_IS_STR(a) && !PN_IS_DBL(a) && !PN_IS_BIG(a) && a != PN_TRUE && a != PN_FALSE;
    potion_send(P->lobby, PN_STR("warn"), PN_STR(ref ? "Reference found where even-sized list expected"
                                                     : anon ? "Odd number of elements in anonymous hash" : "Odd number of elements in hash assignment"));
  }
  return potion_send(l, PN_STR("table"));
}
/* %h in a condition: the number of keys (0 for an undef hash) */
static PN p5_hlen(Potion *P, PN cl, PN self) {
  if (PN_IS_PTR(self) && PN_TYPE(self) == PN_TTABLE) return potion_send(self, PN_STR("length"));
  if (PN_IS_TUPLE(self)) return PN_NUM(PN_TUPLE_LEN(self) / 2);
  return self == PN_NIL ? PN_ZERO : self;
}
static PN p5_tablef(Potion *P, PN cl, PN self) { return p5_tbl_of(P, self, 0); }
/* %h = %other / %$ref: a copy of the hash (a list of pairs, or undef: as %h = LIST) */
static PN p5_hcopy(Potion *P, PN cl, PN self) {
  if (PN_IS_PTR(self) && PN_TYPE(self) == PN_TTABLE) return potion_send(self, PN_STR("clone"));
  return p5_tbl_of(P, self, 0);
}
static PN p5_anontablef(Potion *P, PN cl, PN self) { return p5_tbl_of(P, self, 1); }
void p5_table_init(Potion *P) {
  p5_tblP = P;
  potion_method(P->lobby, "p5lpush", p5_lpush, "cont=o,key=o");
  potion_method(P->lobby, "p5lmark", p5_lmark_n, 0);
  potion_method(P->lobby, "p5lpop", p5_lpop_n, "mark=o");
  potion_method(P->lobby, "p5begcopy", p5_begcopy, "cur=o,beg=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "p5exists", p5_aexists, "key=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "p5delete", p5_adelete, "key=o");
  potion_method(P->lobby, "p5smartmatch", p5_smartmatch, "a=o,b=o");
  potion_method(PN_VTABLE(PN_TTABLE), "p5exists", p5_texists, "key=o");
  potion_method(PN_VTABLE(PN_TTABLE), "p5delete", p5_tdelete, "key=o");
  potion_method(PN_VTABLE(PN_TTABLE), "p5chopsl", p5_chop_slice, "keys=o,chomp=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "p5chopsl", p5_chop_slice, "keys=o,chomp=o");
  potion_method(PN_VTABLE(PN_TOBJECT), "p5rest", p5_rest, "from=o");
  potion_method(PN_VTABLE(PN_TCLOSURE), "p5callv", p5_callv, "args=o");
  PN tpl_vt = PN_VTABLE(PN_TTUPLE);
  potion_method(P->lobby, "p5args", p5_args, "a0=o,a1=o,a2=o,a3=o,a4=o,a5=o,a6=o,a7=o,a8=o,a9=o,a10=o,a11=o");
  potion_method(P->lobby, "p5range", p5_range, "lo=o,hi=o");
  potion_method(P->lobby, "p5flip", p5_flip, "id=N,three=o,a=o,b=o,ka=o,kb=o");
  potion_method(tpl_vt, "p5slice", p5_slice, "cont=o");
  potion_method(tpl_vt, "p5lsave", p5_lsave, "key=o");
  potion_method(PN_VTABLE(PN_TTABLE), "p5lsave", p5_lsave, "key=o");
  potion_method(tpl_vt, "p5lrestore", p5_lrestore, "key=o,saved=o");
  potion_method(PN_VTABLE(PN_TTABLE), "p5lrestore", p5_lrestore, "key=o,saved=o");
  potion_method(tpl_vt, "p5sliceof", p5_sliceof, "idx=o");
  potion_method(PN_VTABLE(PN_TTABLE), "p5sliceof", p5_sliceof, "idx=o");
  potion_method(PN_VTABLE(PN_TTABLE), "p5href", p5_href, 0);
  potion_method(tpl_vt, "p5lastidx", p5_lastidx, 0);
  potion_method(tpl_vt, "p5sliceset", p5_sliceset, "cont=o,vals=o");
  potion_method(tpl_vt, "p5ext", p5_ext, "other=o");
  potion_method(tpl_vt, "p5setlast", p5_setlast, "len=o");
  potion_method(tpl_vt, "p5splice", p5_splice, "off=o,len=o,items=o");
  potion_method(tpl_vt, "p5splice_shape", p5_splice_shape, "off=o,len=o,items=o");
  potion_method(tpl_vt, "p5lrepeat", potion_tuple_repeat, "count=o");
  potion_method(P->lobby, "p5aslist", p5_aslist, "v=o");
  potion_method(P->lobby, "p5listret", p5_listret, "v=o,comma=o");
  potion_method(P->lobby, "p5listretk", p5_listretk, "head=o,last=o,rep=o");
  potion_method(P->lobby, "p5listlen", p5listlen, "v=o");
  potion_method(P->lobby, "p5listof", p5_listof, "v=o");
  potion_method(P->lobby, "p5first2", p5_first2, "a=o,b=o");
  potion_method(tpl_vt, "p5aref", p5_aref, 0);
  potion_method(tpl_vt, "p5refid", p5_aref, 0); /* \\@a: the array itself, but not spread as a call argument */
  potion_method(tpl_vt, "p5lastel", p5_lastel, 0);
  potion_method(P->lobby, "p5firstel", p5_firstel, "v=o");
  potion_gc_root(P, &p5_lastargs);
  potion_method(P->lobby, "p5argpub", p5_argpub, "v=o,a=o");
  potion_method(P->lobby, "p5argsave", p5_argsave, 0);
  potion_method(P->lobby, "p5argwb", p5_argwb, "s=o,r=o,t=o");
  potion_method(tpl_vt, "p5slicedel", p5_slicedel, "cont=o");
  potion_method(tpl_vt, "p5pushall", p5_pushall, "l=o");
  { PN tv[9] = { tpl_vt, PN_VTABLE(PN_TNIL), PN_VTABLE(PN_TNUMBER), PN_VTABLE(PN_TINTEGER), PN_VTABLE(PN_TDOUBLE), PN_VTABLE(PN_TSTRING), PN_VTABLE(PN_TOBJECT),
                  PN_VTABLE(PN_TTABLE), PN_VTABLE(PN_TCLOSURE) };
    int ti;
    for (ti = 0; ti < 9; ti++) { potion_method(tv[ti], "p5table", p5_tablef, 0); potion_method(tv[ti], "p5hcopy", p5_hcopy, 0); potion_method(tv[ti], "p5anontable", p5_anontablef, 0); potion_method(tv[ti], "p5hlen", p5_hlen, 0); } }
  potion_method(tpl_vt, "p5asetall", p5_asetall, "l=o");
  potion_method(PN_VTABLE(PN_TTABLE), "p5hassign", p5_hassign, "l=o");
  potion_method(PN_VTABLE(PN_TTABLE), "p5hsetall", p5_hsetall, "t=o");
  potion_method(tpl_vt, "table", p5_tuple_table, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "table", p5_table_table, 0);
  potion_method(PN_VTABLE(PN_TNIL), "p5viv", p5_viv_nil, 0); /* push @$undef, ..: the array springs to life */
  potion_method(tpl_vt, "p5viv", p5_viv_self, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "reverse", p5_table_reverse, 0); /* reverse %h: the key/value list backwards (swaps keys and values in %i = reverse %h) */
  /* reverse LIST in list context (p5_listctx): a list backwards; a single scalar is a one element
     list (not the string reversed: `my @a = reverse 9` is (9)) */
  potion_method(PN_VTABLE(PN_TOBJECT), "p5lreverse", p5_lreverse_one, 0);
  potion_method(PN_VTABLE(PN_TNIL), "p5lreverse", p5_viv_self, 0); /* nil: the empty list of p2 (a tied empty array), stays empty */
  potion_method(tpl_vt, "p5lreverse", p5_lreverse_list, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "p5lreverse", p5_table_reverse, 0);
  potion_method(PN_VTABLE(PN_TOBJECT), "p5sreverse", p5_sreverse, 0);
  potion_method(PN_VTABLE(PN_TOBJECT), "p5creverse", p5_creverse, 0);
  potion_method(PN_VTABLE(PN_TNIL), "p5creverse", p5_creverse, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "p5viv", p5_viv_self, 0);
  potion_method(PN_VTABLE(PN_TOBJECT), "p5viv", p5_viv_self, 0);
  potion_method(tpl_vt, "p5unshiftall", p5_unshiftall, "l=o");
  potion_method(PN_VTABLE(PN_TNIL), "p5aref", p5_aref, 0);
  potion_method(PN_VTABLE(PN_TNIL), "p5href", p5_href, 0);
  potion_method(PN_VTABLE(PN_TNIL), "p5hlen", p5_hlen, 0);
  potion_method(tpl_vt, "p5href", p5_href, 0);
  potion_method(PN_VTABLE(PN_TNIL), "p5alen", p5_alen, 0);
  potion_method(tpl_vt, "p5alen", p5_alen, 0);
  potion_method(tpl_vt, "p5each", p5_each, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "p5each", p5_each, 0);
  potion_method(tpl_vt, "p5eachk", p5_eachk, 0);
  potion_method(tpl_vt, "p5put", p5aput, "key=o,value=o");
  potion_method(PN_VTABLE(PN_TTABLE), "p5put", p5tput, "key=o,value=o");
  /* `$w{k} = v` / `$a[i] = v` on a plain variable: the compiler emits OP_CALLSET on the
   * container; the core callset is the put that returns the container, perl wants the
   * value. (No test in any mode uses the set callset's return as the container, and the
   * p2/p6/potion element forms send "put" as a message, not through the callset.) */
  potion_type_callset_is(P, tpl_vt, PN_FUNC(p5aput, "key=o,value=o"));
  potion_type_callset_is(P, PN_VTABLE(PN_TTABLE), PN_FUNC(p5tput, "key=o,value=o"));
  potion_type_call_is(P, PN_VTABLE(PN_TTABLE), PN_FUNC(p5_tat, "key=o")); /* $h{1}: the key "1" */
  potion_method(PN_VTABLE(PN_TTABLE), "at", p5_tat, "key=o"); /* $r->{1} */
  potion_method(PN_VTABLE(PN_TTABLE), "delete", p5_tdelete, "key=o");
  potion_method(PN_VTABLE(PN_TTABLE), "exists", p5_texists, "key=o");
  potion_method(PN_VTABLE(PN_TTABLE), "put", p5_tput_t, "key=o,value=o"); /* the core put: the table is the value */
  potion_method(PN_VTABLE(PN_TTABLE), "keys", p5_keys, 0);   /* also resets the each iterator */
  potion_method(PN_VTABLE(PN_TTABLE), "values", p5_values, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "keys", p5_akeys, 0);   /* keys @a: the indices */
  potion_method(PN_VTABLE(PN_TTUPLE), "values", p5_avalues, 0);
  potion_method(tpl_vt, "p5map", p5_map, "block=&");
  potion_method(tpl_vt, "p5mapr", p5_mapr, "block=&");
  potion_method(tpl_vt, "p5grep", p5_grep, "block=&");
  potion_method(tpl_vt, "p5sort", p5_sort, "block=o");
  potion_define_global(P, PN_STR("$_"), PN_NIL);
  potion_define_global(P, PN_STR("$a"), PN_NIL);
  potion_define_global(P, PN_STR("$b"), PN_NIL);
}
