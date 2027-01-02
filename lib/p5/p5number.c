/**\file lib/p5/p5number.c
  p5 number semantics on top of the core PNNumber (Potion keeps C integer
  division/remainder and integer-only pow): exact integer quotients stay
  integers, else a double (7/2 = 3.5); % has the sign of the right operand;
  ** gives a double for negative or huge exponents; doubles print with %.15g.
  The p2 VM and JIT always dispatch / % ** to these methods.

  (c) 2026 perl11.com */
#include <errno.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>
#include <time.h>
#include <sys/time.h>
#include <unistd.h>
#ifndef _WIN32
# include <sys/times.h>
#endif
#include "p5.h"

/* $^H, perl's compile time hints (HINT_INTEGER = 0x1, see perl.h). The p5 parser
 * maps reads of $^H to p5hints(-1) and assignments to p5hints(VALUE), and
 * 'use integer' / 'no integer' to $^H |= 1 / $^H &= ~1, which the enclosing
 * block restores at its end. The number methods test the integer bit. */
#define P5_HINT_INTEGER 0x1
static intptr_t p5_hints;
#define p5_use_integer (p5_hints & P5_HINT_INTEGER)

static PN p5_hints_native(Potion *P, PN cl, PN self, PN v) {
  if (PN_IS_INT(v) && PN_INT(v) >= 0) p5_hints = PN_INT(v);
  return PN_NUM(p5_hints);
}

/* %^H, the compile time hints hash, is block scoped like $^H: the parser (p5_hh_save/restore in
 * syn/syntax-p5.y) calls p5hhpush at the start of every block and file and p5hhpop at its end, which
 * bring back the table and the $^H value of the enclosing scope. A file (require) starts clear. */
static PN p5_hh_stack;
static PN p5_hh_snaps; /* (table, hints) of the `eval STRING` sites that see compile time hints */
static int p5_hh_keep; /* the next file/eval parse keeps the hints instead of starting clear */
static PN p5_hh_push(Potion *P, PN cl, PN self, PN clear) {
  PN snap, item;
  if (p5_hh_stack == 0 || p5_hh_stack == PN_NIL) { p5_hh_stack = PN_TUP0(); potion_gc_root(P, &p5_hh_stack); }
  snap = potion_send(potion_send(P->lobby, PN_STR("%^H")), PN_STR("clone"));
  item = PN_PUSH(PN_TUP(snap), PN_NUM(p5_hints));
  p5_hh_stack = PN_PUSH(p5_hh_stack, item);
  if (clear == PN_TRUE && p5_hh_keep) p5_hh_keep = 0;
  else if (clear == PN_TRUE) {
    potion_define_global(P, PN_STR("%^H"), potion_send(PN_TUP0(), PN_STR("table")));
    p5_hints = 0;
  }
  return PN_NIL;
}
static PN p5_hh_pop(Potion *P, PN cl, PN self) {
  PN item, rest = PN_TUP0();
  long i, n;
  if (p5_hh_stack == 0 || p5_hh_stack == PN_NIL || !(n = PN_TUPLE_LEN(p5_hh_stack))) return PN_NIL;
  item = PN_TUPLE_AT(p5_hh_stack, n - 1);
  for (i = 0; i < n - 1; i++) rest = PN_PUSH(rest, PN_TUPLE_AT(p5_hh_stack, i));
  p5_hh_stack = rest;
  potion_define_global(P, PN_STR("%^H"), PN_TUPLE_AT(item, 0));
  p5_hints = PN_INT(PN_TUPLE_AT(item, 1));
  return PN_NIL;
}

/* the parser calls p5hhsnap at an `eval STRING`: when hints are active the eval site gets the index of
 * a snapshot (nil: nothing to keep); p5evalstrh (lib/p5/p5eval.c) enters it around the eval */
static PN p5_hh_snap(Potion *P, PN cl, PN self) {
  PN tbl = potion_send(potion_send(P->lobby, PN_STR("%^H")), PN_STR("clone"));
  if (PN_INT(potion_send(tbl, PN_STR("length"))) == 0 && p5_hints == 0) return PN_NIL;
  if (p5_hh_snaps == 0 || p5_hh_snaps == PN_NIL) { p5_hh_snaps = PN_TUP0(); potion_gc_root(P, &p5_hh_snaps); }
  p5_hh_snaps = PN_PUSH(p5_hh_snaps, PN_PUSH(PN_TUP(tbl), PN_NUM(p5_hints)));
  return PN_NUM(PN_TUPLE_LEN(p5_hh_snaps) - 1);
}
void p5_hh_enter(Potion *P, PN idx) {
  PN item;
  p5_hh_push(P, PN_NIL, PN_NIL, PN_FALSE);
  if (!PN_IS_INT(idx) || !p5_hh_snaps || p5_hh_snaps == PN_NIL || PN_INT(idx) >= (long)PN_TUPLE_LEN(p5_hh_snaps)) return;
  item = PN_TUPLE_AT(p5_hh_snaps, PN_INT(idx));
  potion_define_global(P, PN_STR("%^H"), potion_send(PN_TUPLE_AT(item, 0), PN_STR("clone")));
  p5_hints = PN_INT(PN_TUPLE_AT(item, 1));
  p5_hh_keep = 1;
}
void p5_hh_leave(Potion *P) { p5_hh_keep = 0; p5_hh_pop(P, PN_NIL, PN_NIL); }

/* operand as a double: undef/false are 0, true 1, strings are parsed like perl */
/* $! + 0 / $! == ENOENT: $! holds the message, its number is the errno with that text (only for the text $! has now) */
static Potion *p5_errP;
static int p5_errstr_num(const char *str, size_t len) {
  Potion *P = p5_errP;
  PN cur;
  int en;
  if (!P || !isupper((unsigned char)*str) || potion_bind(p5_errP, p5_errP->lobby, PN_STR("$!")) == PN_NIL) return 0;
  cur = potion_send(p5_errP->lobby, PN_STR("$!"));
  if (!PN_IS_STR(cur) || PN_STR_LEN(cur) != len || memcmp(PN_STR_PTR(cur), str, len)) return 0;
  for (en = 1; en < 256; en++) if (!strcmp(strerror(en), str)) return en;
  return 0;
}
static double p5_nv(PN n) {
  if (PN_IS_INT(n)) return (double)PN_INT(n);
  if (n == PN_NIL || n == PN_FALSE) return 0.0;
  if (n == PN_TRUE) return 1.0;
  if (PN_IS_PTR(n)) {
    if (PN_IS_STR(n)) {
      char *e;
      double d = strtod(PN_STR_PTR(n), &e);
      if (e == PN_STR_PTR(n)) { int en = p5_errstr_num(PN_STR_PTR(n), PN_STR_LEN(n)); if (en) return (double)en; }
      return d;
    }
    if (PN_IS_NUM(n)) return PN_DBL(n);
  }
  return 0.0;
}

/* A == B for the cases the identity compare misses: numbers (boxed doubles) and
 * numeric strings. References and other objects are only equal if identical. */
static int p5_numlike(PN n) {
  return !PN_IS_PTR(n) || PN_IS_STR(n) || PN_IS_NUM(n);
}
static PN p5_objnum(Potion *P, PN v);
static PN p5_numeq(Potion *P, PN cl, PN self, PN a, PN b) {
  if (a == b) return PN_BOOL(!((PN_IS_PTR(a) && PN_IS_NUM(a) && !PN_IS_INT(a) && isnan(PN_DBL(a))) || (PN_IS_STR(a) && isnan(p5_nv(a))))); /* NaN != NaN, also the string "NaN" */
  if (PN_IS_PTR(a) && !p5_numlike(a)) { int h; PN r = p5_ovl_numeq(P, a, b, &h); if (h) return r; }
  if (!p5_numlike(a)) a = p5_objnum(P, a); /* $obj == hex($addr): a reference is its address */
  if (!p5_numlike(b)) b = p5_objnum(P, b);
  if (!p5_numlike(a) || !p5_numlike(b)) return PN_FALSE;
  if ((PN_IS_BIG(a) || PN_IS_BIG(b)) && (PN_IS_INT(a) || PN_IS_BIG(a)) && (PN_IS_INT(b) || PN_IS_BIG(b)))
    return PN_BOOL(potion_big_cmp(a, b) == 0); /* integers beyond the tagged range: exact */
  return PN_BOOL(p5_nv(a) == p5_nv(b));
}

/* operand as an integer: doubles truncate (use integer) */
static intptr_t p5_iv(PN n) {
  uint64_t u;
  double d;
  if (PN_IS_INT(n)) return PN_INT(n);
  if (PN_IS_BIG(n) && potion_big_to_u64(n, &u)) return (intptr_t)(int64_t)u; /* an UV beyond IV_MAX: its bits */
  d = p5_nv(n);
  if (d != d) return 0;
  if (d >= 9223372036854775808.0) return d >= 18446744073709551616.0 ? -1 : (intptr_t)(int64_t)(uint64_t)d; /* perl: (IV)(UV)nv */
  if (d < -9223372036854775808.0) return INTPTR_MIN;
  return (intptr_t)d;
}
/* a 64 bit integer result (use integer): tagged when it fits, else a bigint */
static PN p5_ivres(Potion *P, int64_t v) {
  return (v >= -((int64_t)1 << 62) && v < ((int64_t)1 << 62)) ? PN_NUM(v) : potion_big_from_i64(P, v);
}

static PN p5_die(Potion *P, const char *msg) {
  potion_send(P->lobby, PN_STR("die"), PN_STR(msg));
  return PN_NIL;
}

/* NUM op OBJ: the overloaded operator of the right operand's class, called swapped (obj, num, 1) */
static int p5_ovl_swap(Potion *P, PN self, PN num, const char *op, PN *r) {
  PN m;
  if (!PN_IS_PTR(num) || PN_IS_STR(num) || PN_IS_NUM(num)) return 0;
  m = p5_overload_find(P, num, op);
  if (m == PN_NIL) return 0;
  *r = potion_send(m, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(num), self), PN_NUM(1)));
  return 1;
}
static PN p5_div(Potion *P, PN cl, PN self, PN num) {
  PN sw;
  if (p5_ovl_swap(P, self, num, "/", &sw)) return sw;
  if (p5_use_integer) {
    intptr_t a = p5_iv(self), b = p5_iv(num);
    if (b == 0) return p5_die(P, "Illegal division by zero");
    return PN_NUM(a / b);
  }
  if (PN_IS_INT(self) && PN_IS_INT(num)) {
    intptr_t a = PN_INT(self), b = PN_INT(num);
    if (b == 0) return p5_die(P, "Illegal division by zero");
    if (a % b == 0) return PN_NUM(a / b);
    return potion_double(P, (double)a / (double)b);
  }
  if ((PN_IS_BIG(self) || PN_IS_BIG(num)) && (PN_IS_INT(self) || PN_IS_BIG(self)) && (PN_IS_INT(num) || PN_IS_BIG(num))) {
    PN m = potion_big_mod(P, self, num), q;
    if (m == PN_NIL) return p5_die(P, "Illegal division by zero");
    if (m == PN_ZERO && (q = potion_big_div(P, self, num)) != PN_NIL) return q; /* exact: stays an integer */
  }
  if (p5_nv(num) == 0.0) return p5_die(P, "Illegal division by zero");
  return potion_double(P, p5_nv(self) / p5_nv(num));
}

/* operands are truncated to integers, the result has the sign of the right operand */
static PN p5_rem(Potion *P, PN cl, PN self, PN num) {
  intptr_t a, b, r;
  PN sw;
  if (p5_ovl_swap(P, self, num, "%", &sw)) return sw;
  if (!p5_use_integer && (PN_IS_BIG(self) || PN_IS_BIG(num)) && (PN_IS_INT(self) || PN_IS_BIG(self)) && (PN_IS_INT(num) || PN_IS_BIG(num))) {
    PN m = potion_big_mod(P, self, num); /* the sign of the right operand */
    if (m == PN_NIL) return p5_die(P, "Illegal modulus zero");
    return m;
  }
  if (!p5_use_integer) { /* an operand beyond the UV range: perl's fmod path on rounded absolute values */
    double dl = p5_nv(self), dr = p5_nv(num);
    if (fabs(dl) >= 18446744073709551616.0 || fabs(dr) >= 18446744073709551616.0) {
      int lneg = dl < 0, rneg = dr < 0;
      double ans;
      dl = floor(fabs(dl) + 0.5); dr = floor(fabs(dr) + 0.5);
      if (dr == 0.0) return p5_die(P, "Illegal modulus zero");
      ans = fmod(dl, dr);
      if (lneg != rneg && ans != 0.0) ans = dr - ans;
      if (rneg) ans = -ans;
      return potion_double(P, ans);
    }
  }
  a = p5_iv(self); b = p5_iv(num);
  if (b == 0) return p5_die(P, "Illegal modulus zero");
  r = a % b;
  if (p5_use_integer) return PN_NUM(r); /* C remainder: the sign of the left operand */
  if (r != 0 && ((r < 0) != (b < 0))) r += b;
  return PN_NUM(r);
}

/* perl's pp_pow: integer ** non-negative integer is an integer when it surely fits (power * bits(|base|) < 64), but a
   power of two base gives a double (2**53 prints 9.00719925474099e+15, 10**16 prints 10000000000000000) */
static PN p5_pow(Potion *P, PN cl, PN self, PN sup) {
  PN sw;
  if (p5_ovl_swap(P, self, sup, "**", &sw)) return sw;
  double z = pow(p5_nv(self), p5_nv(sup));
  if (PN_IS_INT(self) && PN_IS_INT(sup) && PN_INT(sup) >= 0) {
    intptr_t base = PN_INT(self), e = PN_INT(sup), r = 1;
    uintptr_t ub = base < 0 ? (uintptr_t)-base : (uintptr_t)base;
    int bits = 0;
    if (!(ub & (ub - 1))) return potion_double(P, z); /* 0, 1, 2, 4, ..: a double, exact */
    while (ub >> bits) bits++;
    if ((double)e * bits <= 64) { /* fits in a UV; an IV result, a double beyond IV_MAX (perl) */
      uint64_t ur = 1, b = ub;
      int neg = base < 0 && (e & 1);
      intptr_t ee = e;
      while (ee) { if (ee & 1) ur *= b; ee >>= 1; if (ee) b *= b; }
      if (ur <= (uint64_t)INT64_MAX) {
        int64_t v = neg ? -(int64_t)ur : (int64_t)ur;
        (void)r;
        return v >= -((int64_t)1 << 62) && v < ((int64_t)1 << 62) ? PN_NUM((intptr_t)v) : potion_big_from_i64(P, v);
      }
    }
  }
  return potion_double(P, z);
}

/* + - *: the VM/JIT handle int/int inline; a double operand ends up here. Under
 * 'use integer' the operands are truncated, else the result is a double */
/* perl's integers are 64 bit (IV/UV): a bigger result is a double */
static PN p5_bigres(Potion *P, PN r) {
  if (PN_IS_BIG(r) && !potion_big_in64(r)) return potion_double(P, PN_DBL(r));
  return r;
}
/* an object in numeric context: its overloaded 0+ (or "" as a number), else itself */
static PN p5_numify(Potion *P, PN n);
static PN p5_objnum(Potion *P, PN v) {
  PN m, r;
  if (!PN_IS_PTR(v) || PN_IS_STR(v) || PN_IS_NUM(v)) return v;
  m = p5_overload_find(P, v, "0+");
  if (m != PN_NIL) {
    r = potion_send(m, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(v), PN_NIL), PN_STR0)); /* ($obj, undef, "") */
    return r == v ? PN_ZERO : p5_objnum(P, r);
  }
  r = p5_overload_str(P, v);
  if (r == PN_NIL) return p5_numify(P, v); /* \$x + 0, [] + 0: the address */
  return p5_numify(P, r);
}
#define P5_ARITH(name, op, builtin, bigfn) \
static PN name(Potion *P, PN cl, PN self, PN num) { \
  PN sw; \
  if (p5_ovl_swap(P, self, num, #op, &sw)) return sw; \
  if (PN_IS_PTR(self) && !PN_IS_STR(self) && !PN_IS_NUM(self)) self = p5_objnum(P, self); \
  if (PN_IS_PTR(num) && !PN_IS_STR(num) && !PN_IS_NUM(num)) num = p5_objnum(P, num); \
  if (PN_IS_INT(self) && PN_IS_INT(num)) { \
    intptr_t r; \
    if (!builtin(PN_INT(self), PN_INT(num), &r) && r >= -(INTPTR_MAX >> 1) - 1 && r <= (INTPTR_MAX >> 1)) return PN_NUM(r); \
    if (!p5_use_integer) return p5_bigres(P, bigfn(P, self, num)); /* an integer overflow: a bigint */ \
  } \
  if (!p5_use_integer && (PN_IS_INT(self) || PN_IS_BIG(self)) && (PN_IS_INT(num) || PN_IS_BIG(num))) return p5_bigres(P, bigfn(P, self, num)); \
  if (p5_use_integer) { /* 64 bit, wrapping */ \
    if (PN_IS_STR(self)) self = p5_numify(P, self); \
    if (PN_IS_STR(num)) num = p5_numify(P, num); \
    return p5_ivres(P, (int64_t)((uint64_t)p5_iv(self) op (uint64_t)p5_iv(num))); } \
  return potion_double(P, p5_nv(self) op p5_nv(num)); \
}
P5_ARITH(p5_add, +, __builtin_add_overflow, potion_big_add)
P5_ARITH(p5_sub, -, __builtin_sub_overflow, potion_big_sub)
P5_ARITH(p5_mult, *, __builtin_mul_overflow, potion_big_mul)

/* LIST.p5join: the p5 '.' operator, all items stringified and concatenated */
static PN p5_join_items(Potion *P, PN cl, PN self) {
  PN_SIZE i, n, len = 0;
  char *buf, *q;
  PN r;
  if (PN_IS_PTR(self) && PN_TYPE(self) == PN_TTABLE) self = p5_table_pairs(P, self);
  if (!PN_IS_TUPLE(self)) self = PN_TUP(self);
  self = p5_flatlist(P, self); /* print f(), "\n" */
  n = PN_TUPLE_LEN(self);
  /* stringify first into a GC tuple (the sends may allocate and move strings) */
  {
    PN res = potion_tuple_with_size(P, n);
    for (i = 0; i < n; i++) {
      PN x = PN_TUPLE_AT(self, i);
      x = p5_tostr(P, x);
      if (!PN_IS_STR(x)) x = PN_STR("");
      PN_TUPLE_AT(res, i) = x;
      PN_TOUCH(res); /* res may have been promoted by the allocations above */
    }
    for (i = 0; i < n; i++) len += PN_STR_LEN(PN_TUPLE_AT(res, i));
    buf = q = malloc(len + 1);
    if (!buf) potion_allocation_error();
    for (i = 0; i < n; i++) {
      memcpy(q, PN_STR_PTR(PN_TUPLE_AT(res, i)), PN_STR_LEN(PN_TUPLE_AT(res, i)));
      q += PN_STR_LEN(PN_TUPLE_AT(res, i));
    }
  }
  r = potion_str2(P, buf, len);
  free(buf);
  return r;
}
/* is X an object whose class overloads OP */
static PN p5_ovl_of(Potion *P, PN x, const char *op) {
  if (!PN_IS_PTR(x) || PN_IS_STR(x) || PN_IS_NUM(x)) return PN_NIL;
  return p5_overload_find(P, x, op);
}
/* a . b . c: (a, b, c).p5concat is p5join, unless an item overloads '.': then pairwise from the left,
   a code of the left operand (acc, x, 0), else of the right one (x, acc, 1) */
static PN p5_concat(Potion *P, PN cl, PN self) {
  PN_SIZE i, n;
  PN acc;
  if (!PN_IS_TUPLE(self)) return p5_join_items(P, cl, self);
  n = PN_TUPLE_LEN(self);
  for (i = 0; i < n && p5_ovl_of(P, PN_TUPLE_AT(self, i), ".") == PN_NIL; i++) ;
  if (i == n) return p5_join_items(P, cl, self);
  acc = PN_TUPLE_AT(self, 0);
  for (i = 1; i < n; i++) {
    PN x = PN_TUPLE_AT(self, i), m;
    if ((m = p5_ovl_of(P, acc, ".")) != PN_NIL)
      acc = potion_send(m, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(acc), x), PN_STR0));
    else if ((m = p5_ovl_of(P, x, ".")) != PN_NIL)
      acc = potion_send(m, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(x), acc), PN_NUM(1)));
    else
      acc = p5_join_items(P, cl, PN_PUSH(PN_TUP(acc), x));
  }
  return n == 1 ? p5_join_items(P, cl, self) : acc;
}

/* A <=> B: an overloaded <=> of the left object, else of the right one (swapped); else the numbers: -1, 0, 1,
   undef when one is NaN */
static PN p5_numify(Potion *P, PN n);
static PN p5_ncmp(Potion *P, PN cl, PN self, PN a, PN b) {
  PN m;
  double x, y;
  if ((m = p5_ovl_of(P, a, "<=>")) != PN_NIL) return potion_send(m, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(a), b), PN_STR0));
  if ((m = p5_ovl_of(P, b, "<=>")) != PN_NIL) return potion_send(m, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(b), a), PN_NUM(1)));
  if (PN_IS_INT(a) && PN_IS_INT(b)) return PN_NUM(PN_INT(a) < PN_INT(b) ? -1 : PN_INT(a) > PN_INT(b));
  a = p5_numify(P, p5_objnum(P, a)); b = p5_numify(P, p5_objnum(P, b));
  if ((PN_IS_INT(a) || PN_IS_BIG(a)) && (PN_IS_INT(b) || PN_IS_BIG(b))) {
    if (PN_IS_INT(a) && PN_IS_INT(b)) return PN_NUM(PN_INT(a) < PN_INT(b) ? -1 : PN_INT(a) > PN_INT(b));
    return PN_NUM(potion_big_cmp(a, b));
  }
  x = p5_nv(a); y = p5_nv(b);
  if (isnan(x) || isnan(y)) return PN_NIL;
  return PN_NUM(x < y ? -1 : x > y);
}
/* a string/undef/bool receiver in numeric context: parse its numeric prefix */
static PN p5_numify(Potion *P, PN n) {
  if (PN_IS_INT(n)) return n;
  if (p5_is_listret(n)) return p5_numify(P, p5_listret_scalar(n)); /* f() + 1: a sub's list result in scalar context */
  if (PN_IS_PTR(n) && PN_IS_STR(n)) {
    char *e;
    const char *str = PN_STR_PTR(n);
    intptr_t v;
    const char *h = str;
    while (*h == ' ' || *h == '\t' || *h == '\n') h++;
    if (*h == '-' || *h == '+') h++;
    if (h[0] == '0' && (h[1] == 'x' || h[1] == 'X') && isxdigit((unsigned char)h[2])) { /* cperl: "0x100" + 1 is 257 */
      v = strtoll(h + 2, &e, 16);
      return PN_NUM(str[h - str - 1] == '-' && h > str ? -v : v);
    }
    if (h[0] == '0' && (h[1] == 'b' || h[1] == 'B') && (h[2] == '0' || h[2] == '1')) { /* cperl: "0b100" + 1 is 5 */
      v = strtoll(h + 2, &e, 2);
      return PN_NUM(h > str && h[-1] == '-' ? -v : v);
    }
    errno = 0;
    v = strtoll(str, &e, 10);
    if (e != str && *e != '.' && *e != 'e' && *e != 'E') {
      if (errno == ERANGE && *str != '-') { /* up to 2**64-1 an integer like perl's UV, else a double */
        unsigned long long u;
        errno = 0; /* (still ERANGE from strtoll) */
        u = strtoull(str, NULL, 10);
        if (errno != ERANGE) return potion_big_from_u64(P, (uint64_t)u);
      } else if (errno != ERANGE) return potion_big_from_i64(P, (int64_t)v);
      return potion_double(P, strtod(str, NULL));
    }
    if (e == str) { int en = p5_errstr_num(str, PN_STR_LEN(n)); if (en) return PN_NUM(en); }
    return potion_double(P, strtod(PN_STR_PTR(n), NULL));
  }
  if (PN_IS_PTR(n) && PN_IS_NUM(n)) return n;
  if (p5_is_sref(P, n)) return PN_NUM((intptr_t)((struct PNObject *)potion_fwd(n))->uniq); /* \$x + 0: its address, as in SCALAR(0x..) */
  if (PN_IS_PTR(n) && (PN_TYPE(n) == PN_TTUPLE || PN_TYPE(n) == PN_TTABLE || PN_TYPE(n) == PN_TCLOSURE))
    return PN_NUM((intptr_t)P5_UNIQ(n)); /* [] + 0, {} == $h, \&f: the address of ARRAY(0x..), HASH(0x..), CODE(0x..) */
  return PN_NUM(n == PN_TRUE ? 1 : 0);
}

/* the integer value of V in numeric context (the exit code of an uncaught die: $! and $?) */
long p5_ival(Potion *P, PN v) {
  if (v == PN_NIL) return 0;
  v = p5_numify(P, v);
  if (PN_IS_INT(v)) return (long)PN_INT(v);
  if (PN_IS_DBL(v)) return (long)PN_DBL(v);
  return 0;
}
/* -X (perl's pp_negate): a number negated; a string that starts like an identifier gets a "-" in front, a
   leading "+" or (if it is no number) "-" is swapped; any other string is negated as a number */
static int p5_looks_num(const char *s) { /* perl's looks_like_number, roughly */
  char *e;
  strtod(s, &e);
  if (e == s) return 0;
  while (*e == ' ' || *e == '\t' || *e == '\n' || *e == '\r') e++;
  return *e == 0;
}
static PN p5_neg(Potion *P, PN cl, PN self, PN v) {
  PN m = p5_ovl_of(P, v, "neg"); /* -$obj: its overloaded neg, else 0 - $obj (a '-' overload swapped) */
  if (m != PN_NIL) return potion_send(m, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(v), PN_NIL), PN_STR0));
  if (PN_IS_STR(v) && PN_STR_LEN(v) > 0) {
    const char *s = PN_STR_PTR(v);
    long n = PN_STR_LEN(v);
    if (isalpha((unsigned char)s[0]) || s[0] == '_' || (unsigned char)s[0] >= 0x80) {
      char *b = malloc(n + 2); PN r;
      if (!b) potion_allocation_error();
      b[0] = '-'; memcpy(b + 1, s, n);
      r = potion_str2(P, b, n + 1); free(b); return r;
    }
    if (s[0] == '+' || (s[0] == '-' && !p5_looks_num(s))) {
      char *b = malloc(n + 1); PN r;
      if (!b) potion_allocation_error();
      memcpy(b, s, n); b[0] = s[0] == '+' ? '-' : '+';
      r = potion_str2(P, b, n); free(b); return r;
    }
  }
  return p5_sub(P, cl, PN_ZERO, v);
}
/* rand([MAX]): a double in [0, MAX), MAX 1 when it is missing or 0 (perl) */
static PN p5_rand(Potion *P, PN cl, PN self, PN max) {
  double m = 1.0;
  if (max != PN_NIL && max != PN_P5NOARG) {
    PN n = p5_numify(P, max);
    m = PN_IS_INT(n) ? (double)PN_INT(n) : PN_IS_DBL(n) ? PN_DBL(n) : 0.0;
    if (m == 0.0) m = 1.0;
  }
  return potion_double(P, m * potion_rand_double());
}
/* srand([SEED]): seeds rand, returns the seed (a new one without an argument) */
static PN p5_srand(Potion *P, PN cl, PN self, PN seed) {
  unsigned long s;
  if (seed == PN_NIL || seed == PN_P5NOARG) s = (unsigned long)time(NULL) ^ ((unsigned long)getpid() << 8);
  else { PN n = p5_numify(P, seed); s = PN_IS_INT(n) ? (unsigned long)PN_INT(n) : PN_IS_DBL(n) ? (unsigned long)PN_DBL(n) : 0; }
  potion_srand(P, cl, self, PN_NUM((long)(s & 0x7fffffff)));
  return s == 0 ? PN_STR("0 but true") : PN_NUM((long)(s & 0x7fffffff));
}
/* chr of a string, undef or boolean: chr of its number */
static PN p5_str_chr(Potion *P, PN cl, PN self) {
  PN n = p5_numify(P, self);
  if (!PN_IS_INT(n) && !PN_IS_DBL(n)) n = PN_ZERO;
  return potion_send(n, PN_STR("chr"));
}

#define P5_NUMRCV(name, fn) \
static PN name(Potion *P, PN cl, PN self, PN num) { return fn(P, cl, p5_numify(P, self), num); }
P5_NUMRCV(p5_str_add, p5_add)
P5_NUMRCV(p5_str_sub, p5_sub)
P5_NUMRCV(p5_str_mult, p5_mult)
P5_NUMRCV(p5_str_div, p5_div)
P5_NUMRCV(p5_str_rem, p5_rem)
P5_NUMRCV(p5_str_pow, p5_pow)

/* perl's $s++ (sv_inc): a string made of ASCII letters followed by ASCII digits
 * is incremented as a string ("az" → "ba", "007" → "008", "9" → "10"), everything
 * else numerically (numeric prefix + 1: "123abc" → 124, ".5" → 1.5, "" → 1).
 * $s-- is always numeric (the "-" method), so only ++ has the magic. The string
 * form takes precedence over the numeric one, which is what makes "007" → "008"
 * and "99999999999999999999" exact (no double rounding). */
static PN p5inc(Potion *P, PN cl, PN self) {
  if (!PN_IS_PTR(self) || !PN_IS_STR(self))
    return p5_add(P, cl, p5_numify(P, self), PN_NUM(1));
  {
    const char *s = PN_STR_PTR(self);
    size_t len = PN_STR_LEN(self), i;
    int digit = 0, ok = len > 0;
    char *buf;
    for (i = 0; i < len; i++) {
      char c = s[i];
      if (!digit && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) continue;
      if (c >= '0' && c <= '9') { digit = 1; continue; }
      ok = 0;
      break;
    }
    if (!ok) return p5_add(P, cl, p5_numify(P, self), PN_NUM(1));
    /* string increment: carry from the last char leftwards (perl's sv_inc loop) */
    buf = (char *)malloc(len + 2);
    memmove(buf + 1, s, len);
    {
      char *d = buf + len;
      int done = 0;
      while (d > buf) {
        if (*d >= '0' && *d <= '9') {
          if (++*d <= '9') { done = 1; break; }
          *d-- = '0';
        } else {
          ++*d;
          if ((*d >= 'a' && *d <= 'z') || (*d >= 'A' && *d <= 'Z')) { done = 1; break; }
          *d -= 'z' - 'a' + 1; /* '{' → 'a', '[' → 'A' (26, perl's sv_inc constant) */
          d--;
        }
      }
      if (!done) { /* carry out: insert '1' (digit) or a copy of the first char (letter) */
        *buf = (buf[1] >= '0' && buf[1] <= '9') ? '1' : buf[1];
        len++;
      }
      {
        PN r = potion_str2(P, buf + (done ? 1 : 0), len);
        free(buf);
        return r;
      }
    }
  }
}

/* | & ^ on integers (perl: unsigned, signed under use integer) */
static PN p5_bitres(Potion *P, uintptr_t r) {
  if (p5_use_integer) return potion_big_from_i64(P, (int64_t)r);
  return potion_big_from_u64(P, (uint64_t)r); /* an integer, or a bigint beyond the tagged range */
}
static PN p5_numify(Potion *P, PN n);
PN p5_bytesem(Potion *P, PN s) {
  size_t n;
  int wide;
  char *o;
  if (!(p5_hints & 8)) return s;
  o = p5_octets(P, s, &n, &wide);
  if (wide) s = p5_chars(P, o, n);
  free(o);
  return s;
}
static PN (*p5_core_len)(Potion *, PN, PN), (*p5_core_ord)(Potion *, PN, PN, PN);
static PN p5_str_length(Potion *P, PN cl, PN self) { return p5_core_len(P, cl, p5_hints & 8 ? p5_bytesem(P, self) : self); }
static PN p5_str_ord(Potion *P, PN cl, PN self, PN idx) { return p5_core_ord(P, cl, p5_hints & 8 ? p5_bytesem(P, self) : self, idx); }
PN p5_tonum(Potion *P, PN v) { return p5_numify(P, p5_objnum(P, v)); }
static Potion *p5_uv_P; /* (p5_uv has no interpreter argument: the one of p5_number_init) */
static uintptr_t p5_uv(PN n) {
  double d;
  if (PN_IS_STR(n) && p5_uv_P) n = p5_numify(p5_uv_P, n); /* "9797979797979797979": exact, an UV */
  if (PN_IS_INT(n)) return (uintptr_t)PN_INT(n);
  if (PN_IS_BIG(n)) { uint64_t u; if (potion_big_to_u64(n, &u)) return (uintptr_t)u; return UINTPTR_MAX; }
  d = p5_nv(n);
  if (d >= 18446744073709551615.0) return UINTPTR_MAX;
  if (d >= 18446744073709551615.0) return UINTPTR_MAX; /* ~0 is the double 2**64: all ones */
  if (d != d) return 0;
  if (d < -9223372036854775808.0) return (uintptr_t)INTPTR_MIN; /* perl: (UV)(IV)nv, IV_MIN */
  return d < 0 ? (uintptr_t)(intptr_t)d : (uintptr_t)d;
}
/* perl's string bitwise ops (both operands strings, else the numeric path): byte-wise,
 * & over the MINIMUM length, | and ^ over the MAXIMUM, the shorter operand NUL-padded
 * (perl quirk: "abc"&"x" is 1 byte, "ab"|"xyz" is 3). */
/* the characters of S: a valid UTF-8 string decodes (*wide 1 if it has a byte >= 0x80), else one per byte
   (*wide 2: raw bytes, such as pack's results) */
static unsigned long *p5_sb_chars(const unsigned char *s, size_t n, size_t *cn, int *wide) {
  unsigned long *c = malloc((n + 1) * sizeof *c);
  size_t i = 0, k = 0;
  int hi = 0, ok = 1;
  if (!c) potion_allocation_error();
  while (i < n) {
    unsigned char b = s[i];
    int len = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b & 0xF8) == 0xF0 ? 4 : 0;
    unsigned long v;
    int j;
    if (!len || i + len > n) { ok = 0; break; }
    v = len == 1 ? b : b & (0x7F >> len);
    for (j = 1; j < len; j++) { if ((s[i + j] & 0xC0) != 0x80) { ok = 0; break; } v = (v << 6) | (s[i + j] & 0x3F); }
    if (!ok) break;
    if (len > 1) hi = 1;
    c[k++] = v; i += len;
  }
  if (!ok || !hi) { for (k = 0; k < n; k++) c[k] = s[k]; hi = ok ? 0 : 2; }
  *cn = k;
  *wide = hi;
  return c;
}
/* string & | ^: character by character ("\xFF" is one character U+FF, UTF-8 encoded); & is as long as the
 * shorter string, | and ^ as the longer one (the shorter is padded with NUL) */
static PN p5_strbit(Potion *P, char op, PN a, PN b) {
  size_t la, lb, n, i, k = 0;
  int wa, wb;
  unsigned long *ca = p5_sb_chars((const unsigned char *)PN_STR_PTR(a), PN_STR_LEN(a), &la, &wa);
  unsigned long *cb = p5_sb_chars((const unsigned char *)PN_STR_PTR(b), PN_STR_LEN(b), &lb, &wb);
  char *buf;
  PN r;
  n = op == '&' ? (la < lb ? la : lb) : (la > lb ? la : lb);
  buf = (char *)malloc(n * 4 + 1);
  if (!buf) potion_allocation_error();
  for (i = 0; i < n; i++) {
    unsigned long x = i < la ? ca[i] : 0, y = i < lb ? cb[i] : 0;
    unsigned long v = op == '&' ? (x & y) : op == '|' ? (x | y) : (x ^ y);
    if (v < 0x80 || ((wa == 2 || wb == 2) && v < 0x100)) buf[k++] = (char)v; /* raw bytes stay bytes */
    else if (v < 0x800) { buf[k++] = (char)(0xC0 | (v >> 6)); buf[k++] = (char)(0x80 | (v & 0x3F)); }
    else if (v < 0x10000) { buf[k++] = (char)(0xE0 | (v >> 12)); buf[k++] = (char)(0x80 | ((v >> 6) & 0x3F)); buf[k++] = (char)(0x80 | (v & 0x3F)); }
    else { buf[k++] = (char)(0xF0 | (v >> 18)); buf[k++] = (char)(0x80 | ((v >> 12) & 0x3F)); buf[k++] = (char)(0x80 | ((v >> 6) & 0x3F)); buf[k++] = (char)(0x80 | (v & 0x3F)); }
  }
  free(ca); free(cb);
  r = potion_str2(P, buf, k);
  free(buf);
  return r;
}
/* perl's pp_bit_*: numeric when an operand is a number (or a boolean), else string-wise; undef is "" there and a
 * reference its stringification (undef | "x" is "x", [] | "x" starts with "A") */
static int p5_bit_str(PN a, PN b) {
  return !(PN_IS_NUM(a) || PN_IS_NUM(b) || PN_IS_BOOL(a) || PN_IS_BOOL(b)) && (PN_IS_STR(a) || PN_IS_STR(b) || PN_IS_PTR(a) || PN_IS_PTR(b));
}
static PN p5_bitstr(Potion *P, char op, PN a, PN b) {
  a = a == PN_NIL ? PN_STR("") : PN_IS_STR(a) ? a : p5_tostr(P, a);
  b = b == PN_NIL ? PN_STR("") : PN_IS_STR(b) ? b : p5_tostr(P, b);
  return p5_strbit(P, op, a, b);
}
static PN p5_bor(Potion *P, PN cl, PN self, PN a, PN b) {
  if (p5_bit_str(a, b)) return p5_bitstr(P, '|', a, b);
  return p5_bitres(P, p5_uv(a) | p5_uv(b));
}
static PN p5_band(Potion *P, PN cl, PN self, PN a, PN b) {
  if (p5_bit_str(a, b)) return p5_bitstr(P, '&', a, b);
  return p5_bitres(P, p5_uv(a) & p5_uv(b));
}
static PN p5_bxor(Potion *P, PN cl, PN self, PN a, PN b) {
  if (p5_bit_str(a, b)) return p5_bitstr(P, '^', a, b);
  return p5_bitres(P, p5_uv(a) ^ p5_uv(b));
}

/* ~ << >> with perl's unsigned 64 bit semantics (signed under use integer) */
static PN p5_bnot(Potion *P, PN cl, PN self) { return p5_bitres(P, ~p5_uv(self)); }
/* ~STRING: every character complemented in 8 bits (perl dies for characters over 0xFF; here they keep their
   upper bits) */
static PN p5_strnot(Potion *P, PN cl, PN self) {
  size_t n, i, k = 0;
  int w;
  unsigned long *c = p5_sb_chars((const unsigned char *)PN_STR_PTR(self), PN_STR_LEN(self), &n, &w);
  char *buf = malloc(n * 4 + 1);
  PN r;
  if (!buf) potion_allocation_error();
  for (i = 0; i < n; i++) {
    unsigned long v = c[i] > 0xFF ? (c[i] ^ 0xFF) : (0xFF & ~c[i]);
    if (v < 0x80 || (w == 2 && v < 0x100)) buf[k++] = (char)v; /* raw bytes stay bytes */
    else if (v < 0x800) { buf[k++] = (char)(0xC0 | (v >> 6)); buf[k++] = (char)(0x80 | (v & 0x3F)); }
    else if (v < 0x10000) { buf[k++] = (char)(0xE0 | (v >> 12)); buf[k++] = (char)(0x80 | ((v >> 6) & 0x3F)); buf[k++] = (char)(0x80 | (v & 0x3F)); }
    else { buf[k++] = (char)(0xF0 | (v >> 18)); buf[k++] = (char)(0x80 | ((v >> 12) & 0x3F)); buf[k++] = (char)(0x80 | ((v >> 6) & 0x3F)); buf[k++] = (char)(0x80 | (v & 0x3F)); }
  }
  free(c);
  r = potion_str2(P, buf, k);
  free(buf);
  return r;
}
static PN p5_bshl(Potion *P, PN cl, PN self, PN n) {
  long c = PN_IS_NUM(n) ? (long)PN_DBL(n) : 0;
  if (c < 0) return p5_bitres(P, c <= -64 ? 0 : p5_uv(self) >> -c);
  return p5_bitres(P, c >= 64 ? 0 : p5_uv(self) << c);
}
static PN p5_bshr(Potion *P, PN cl, PN self, PN n) {
  long c = PN_IS_NUM(n) ? (long)PN_DBL(n) : 0;
  if (c < 0) return p5_bitres(P, c <= -64 ? 0 : p5_uv(self) << -c);
  if (p5_use_integer) return PN_NUM(c >= 64 ? ((intptr_t)p5_uv(self) < 0 ? -1 : 0) : (intptr_t)p5_uv(self) >> c);
  return p5_bitres(P, c >= 64 ? 0 : p5_uv(self) >> c);
}

/* a xor b: logical, both operands evaluated */
static PN p5_lxor(Potion *P, PN cl, PN self, PN a, PN b) {
  int ta = PN_TEST(a) && a != PN_ZERO && a != PN_STR0, tb = PN_TEST(b) && b != PN_ZERO && b != PN_STR0;
  return ta != tb ? PN_TRUE : PN_FALSE;
}

/* perl's numeric builtins, receiver style like 'int $x' / 'sqrt(2)': the receiver
 * is numified (strings, undef and booleans too) */
static PN p5_rnum(Potion *P, PN self) { return p5_numify(P, self); }

static PN p5_int(Potion *P, PN cl, PN self) {
  PN n = p5_rnum(P, self);
  double d;
  if (PN_IS_INT(n) || PN_IS_BIG(n)) return n;
  d = trunc(PN_DBL(n));
  if (fabs(d) < 4.0e18) return PN_NUM((intptr_t)d);
  return potion_double(P, d);
}
/* abs: -2**62 and bigints may need a bigint result */
static PN p5_abs(Potion *P, PN cl, PN self) {
  PN n, m = p5_ovl_of(P, self, "abs"); /* abs($obj): its overloaded abs, else the abs of its number */
  if (m != PN_NIL) return potion_send(m, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(self), PN_NIL), PN_STR0));
  if (p5_ovl_of(P, self, "0+") != PN_NIL || p5_ovl_of(P, self, "\"\"") != PN_NIL) self = p5_objnum(P, self);
  n = p5_rnum(P, self);
  if (PN_IS_INT(n)) return PN_INT(n) < 0 ? potion_big_neg(P, n) : n;
  if (PN_IS_BIG(n)) return PN_DBL(n) < 0 ? potion_big_neg(P, n) : n;
  return potion_double(P, fabs(PN_DBL(n)));
}
#define P5_MATH1(name, expr) \
static PN name(Potion *P, PN cl, PN self) { double x = PN_DBL(p5_rnum(P, self)); return potion_double(P, expr); }
P5_MATH1(p5_sqrt, sqrt(x))
P5_MATH1(p5_sin, sin(x))
P5_MATH1(p5_cos, cos(x))
/* atan2(Y, X) */
static PN p5_atan2(Potion *P, PN cl, PN self, PN y, PN x) { return potion_double(P, atan2(p5_nv(y), p5_nv(x))); }
P5_MATH1(p5_exp, exp(x))

static PN p5_log(Potion *P, PN cl, PN self) {
  double x = PN_DBL(p5_rnum(P, self));
  if (x <= 0.0) return p5_die(P, "Can't take log of 0");
  return potion_double(P, log(x));
}

/* hex: base 16, optional 0x / bare x prefix, underscores ignored (perl) */
static PN p5_hex(Potion *P, PN cl, PN self) {
  const char *str;
  char *end;
  char buf[256];
  int n = 0;
  unsigned long long v;
  if (!PN_IS_PTR(self) || !PN_IS_STR(self)) return PN_NUM(0);
  str = PN_STR_PTR(self);
  while (*str == ' ') str++;
  if (str[0] == '0' && (str[1] == 'x' || str[1] == 'X')) str += 2;
  else if (str[0] == 'x' || str[0] == 'X') str++;
  if (str[0] == '0' && (str[1] == 'x' || str[1] == 'X')) return PN_NUM(0); /* doubled prefix */
  while (*str && n < 255) { if (*str != '_') buf[n++] = *str; str++; }
  buf[n] = 0;
  if (n == 0) return PN_NUM(0);
  v = strtoull(buf, &end, 16);
  return potion_big_from_u64(P, (uint64_t)v);
}
/* oct: 0b/0x/0o/0 prefix picks the base, underscores are ignored (perl) */
static PN p5_oct(Potion *P, PN cl, PN self) {
  const char *str;
  char *end;
  char buf[256];
  int n = 0;
  unsigned long long v;
  if (!PN_IS_PTR(self) || !PN_IS_STR(self)) return PN_NUM(0);
  str = PN_STR_PTR(self);
  while (*str == ' ') str++;
  int base = 8;
  if (str[0] == '0' && (str[1] == 'x' || str[1] == 'X')) { base = 16; str += 2; }
  else if (str[0] == '0' && (str[1] == 'b' || str[1] == 'B')) { base = 2; str += 2; }
  else if (str[0] == '0' && (str[1] == 'o' || str[1] == 'O')) { base = 8; str += 2; }
  else if (str[0] == 'x' || str[0] == 'X') { base = 16; str++; }
  else if (str[0] == 'b' || str[0] == 'B') { base = 2; str++; }
  else if (str[0] == 'o' || str[0] == 'O') str++; /* oct("o17") */
  /* a second prefix (0x0x, 0b0b) is invalid: perl gives 0 (strtoull would re-skip it) */
  if (str[0] == '0' && (str[1] == 'x' || str[1] == 'X' || str[1] == 'b' || str[1] == 'B' || str[1] == 'o' || str[1] == 'O'))
    return PN_NUM(0);
  while (*str && n < 255) { if (*str != '_') buf[n++] = *str; str++; }
  buf[n] = 0;
  if (n == 0) return PN_NUM(0);
  v = strtoull(buf, &end, base);
  return potion_big_from_u64(P, (uint64_t)v);
}

/* time and sleep */
static PN p5_time(Potion *P, PN cl, PN self) { p5_sig_dispatch(P); return PN_NUM((intptr_t)time(NULL)); } /* a busy loop polls time: a pending alarm runs */
/* Time::HiRes: time() with microseconds, sleep(SECS) with fractions (the seconds slept) */
static PN p5_hirestime(Potion *P, PN cl, PN self, PN x) {
  struct timeval tv;
  p5_sig_dispatch(P);
  gettimeofday(&tv, NULL);
  return potion_double(P, (double)tv.tv_sec + tv.tv_usec / 1e6);
}
static PN p5_hiressleep(Potion *P, PN cl, PN self, PN secs) {
  struct timeval a, b;
  double s = PN_IS_INT(secs) ? (double)PN_INT(secs) : PN_IS_DBL(secs) ? PN_DBL(secs) : 0;
  gettimeofday(&a, NULL);
  if (s > 0) {
    struct timespec ts;
    ts.tv_sec = (time_t)s;
    ts.tv_nsec = (long)((s - (double)ts.tv_sec) * 1e9);
    nanosleep(&ts, NULL);
    p5_sig_dispatch(P);
  }
  gettimeofday(&b, NULL);
  return potion_double(P, (double)(b.tv_sec - a.tv_sec) + (b.tv_usec - a.tv_usec) / 1e6);
}
/* times: (user, system, child user, child system) CPU seconds */
static PN p5_times(Potion *P, PN cl, PN self, PN x) {
  double u, s, cu = 0, cs = 0;
#ifdef _WIN32
  u = (double)clock() / CLOCKS_PER_SEC; s = 0;
#else
  struct tms t;
  double tck = (double)sysconf(_SC_CLK_TCK);
  times(&t);
  u = t.tms_utime / tck; s = t.tms_stime / tck; cu = t.tms_cutime / tck; cs = t.tms_cstime / tck;
#endif
  return PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(potion_double(P, u)), potion_double(P, s)), potion_double(P, cu)), potion_double(P, cs));
}
/* localtime(T) / gmtime(T): the 9 element list (sec min hour mday mon year wday yday isdst) in list context
 * (the p5..l names, picked by p5_listctx), else the ctime-like string "Thu Jan  1 00:00:00 1970" */
/* UTC broken-down time of any 64 bit time (the days-to-civil algorithm of H. Hinnant): the
   C library's gmtime is limited on some platforms (msvcrt: no times before 1970 or after 3000) */
static void p5_gmtime64(int64_t t, struct tm *tm) {
  int64_t days = t / 86400, secs = t % 86400;
  if (secs < 0) { secs += 86400; days--; }
  tm->tm_hour = (int)(secs / 3600); tm->tm_min = (int)(secs / 60 % 60); tm->tm_sec = (int)(secs % 60);
  tm->tm_wday = (int)((days % 7 + 11) % 7); /* 1970-01-01 was a Thursday */
  {
    int64_t z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    int leap;
    if (m <= 2) y++;
    leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    tm->tm_year = (int)(y - 1900); tm->tm_mon = (int)(m - 1); tm->tm_mday = (int)d;
    { static const int cum[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
      tm->tm_yday = cum[m - 1] + (int)d - 1 + (leap && m > 2); }
  }
  tm->tm_isdst = 0;
}
static int p5_tm(PN t, int local, struct tm *tm) {
  time_t tt;
  int64_t t64;
  if (PN_IS_BIG(t)) return 0; /* beyond 64 bit: no such time */
  if (PN_IS_DBL(t) && !(PN_DBL(t) > -9.2e18 && PN_DBL(t) < 9.2e18)) return 0; /* 2**69, inf, nan: undef like perl */
  t64 = PN_IS_INT(t) ? (int64_t)PN_INT(t) : PN_IS_DBL(t) ? (int64_t)PN_DBL(t) : (int64_t)time(NULL);
  if (!local) { p5_gmtime64(t64, tm); return 1; }
  tt = (time_t)t64;
#ifdef _WIN32
  {
    struct tm *r = (int64_t)tt == t64 ? localtime(&tt) : NULL;
    long tz = 0;
    if (r) { *tm = *r; return 1; }
    _get_timezone(&tz); /* outside msvcrt's range: the standard time offset, no DST */
    p5_gmtime64(t64 - tz, tm);
    return 1;
  }
#else
  if ((int64_t)tt != t64) return 0;
  return localtime_r(&tt, tm) != NULL;
#endif
}
/* gmtime/localtime of a time beyond perl's TIME_UPPER_BOUND / TIME_LOWER_BOUND: the "too large" / "too small"
   warning, then undef. localtime sees changes to $ENV{TZ} (%ENV -> environ, tzset) */
static int p5_tmprep(Potion *P, PN t, int local) {
  double d = PN_IS_INT(t) ? (double)PN_INT(t) : PN_IS_DBL(t) ? PN_DBL(t) : PN_IS_BIG(t) ? strtod(PN_STR_PTR(potion_big_string(P, t, 10)), NULL) : 0;
  const char *how = d > 67767976233316800.0 ? "large" : d < -67768100567755200.0 ? "small" : NULL;
  if (how) { /* the warning only under -w / $^W = 1 (use warnings is not tracked) */
    PN w = potion_send(P->lobby, PN_STR("$^W"));
    if (w != PN_NIL && w != PN_ZERO && w != PN_FALSE)
      potion_send(P->lobby, PN_STR("warn"), potion_str_format(P, "%s(%.0f) too %s", local ? "localtime" : "gmtime", d, how));
    return 0;
  }
  if (local) {
    p5_env_sync(P);
#ifndef _WIN32
    tzset();
#else
    _tzset();
#endif
  }
  return 1;
}
static PN p5_tmstr(Potion *P, PN t, int local) {
  static const char *wd[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
  static const char *mn[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
  struct tm tm;
  char buf[64];
  if (!p5_tmprep(P, t, local) || !p5_tm(t, local, &tm)) return PN_NIL;
  snprintf(buf, sizeof buf, "%s %s %2d %02d:%02d:%02d %lld", wd[tm.tm_wday], mn[tm.tm_mon], tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, (long long)tm.tm_year + 1900);
  return potion_str(P, buf);
}
static PN p5_tmlist(Potion *P, PN t, int local) {
  struct tm tm;
  PN out = PN_TUP0();
  if (!p5_tmprep(P, t, local) || !p5_tm(t, local, &tm)) return PN_NIL; /* out of range: undef (an empty list in perl, which is(.., undef) cannot tell apart here) */
  out = PN_PUSH(out, PN_NUM(tm.tm_sec)); out = PN_PUSH(out, PN_NUM(tm.tm_min)); out = PN_PUSH(out, PN_NUM(tm.tm_hour));
  out = PN_PUSH(out, PN_NUM(tm.tm_mday)); out = PN_PUSH(out, PN_NUM(tm.tm_mon)); out = PN_PUSH(out, PN_NUM(tm.tm_year));
  out = PN_PUSH(out, PN_NUM(tm.tm_wday)); out = PN_PUSH(out, PN_NUM(tm.tm_yday)); out = PN_PUSH(out, PN_NUM(tm.tm_isdst > 0 ? 1 : 0));
  return out;
}
#define P5_TNUM(t) (PN_IS_STR(t) ? p5_numify(P, t) : (t)) /* gmtime("-1"): a hash key */
static PN p5_localtime(Potion *P, PN cl, PN self, PN t) { return p5_tmstr(P, P5_TNUM(t), 1); }
static PN p5_gmtime(Potion *P, PN cl, PN self, PN t) { return p5_tmstr(P, P5_TNUM(t), 0); }
static PN p5_localtimel(Potion *P, PN cl, PN self, PN t) { return p5_tmlist(P, P5_TNUM(t), 1); }
static PN p5_gmtimel(Potion *P, PN cl, PN self, PN t) { return p5_tmlist(P, P5_TNUM(t), 0); }
/* POSIX::strftime(FMT, [sec, min, hour, mday, mon, year, ..]) and POSIX::mktime: the fields are normalized, as perl does */
static void p5_tmfields(PN a, struct tm *tm) {
  int f[6] = { 0, 0, 0, 0, 0, 0 }, i;
  for (i = 0; i < 6; i++)
    if (PN_IS_TUPLE(a) && i < (int)PN_TUPLE_LEN(a) && PN_TUPLE_AT(a, i) != PN_NIL && PN_TUPLE_AT(a, i) != PN_P5NOARG) f[i] = (int)p5_iv(PN_TUPLE_AT(a, i));
  memset(tm, 0, sizeof *tm);
  tm->tm_sec = f[0]; tm->tm_min = f[1]; tm->tm_hour = f[2]; tm->tm_mday = f[3]; tm->tm_mon = f[4]; tm->tm_year = f[5]; tm->tm_isdst = -1;
}
static PN p5_mktime(Potion *P, PN cl, PN self, PN a) {
  struct tm tm;
  time_t t;
  p5_env_sync(P);
  p5_tmfields(a, &tm);
  t = mktime(&tm);
  return t == (time_t)-1 ? PN_NIL : PN_NUM(t);
}
static PN p5_strftime(Potion *P, PN cl, PN self, PN fmt, PN a) {
  struct tm tm, t2;
  char buf[4096], *f;
  size_t n;
  p5_env_sync(P);
  p5_tmfields(a, &tm);
  t2 = tm;
  mktime(&t2);
  tm.tm_isdst = 0;
  if (t2.tm_mday != tm.tm_mday || t2.tm_mon != tm.tm_mon || t2.tm_year != tm.tm_year || tm.tm_sec > 60 || tm.tm_min > 59 || tm.tm_hour > 23) tm = t2;
  else { int h = tm.tm_hour, m = tm.tm_min, s = tm.tm_sec; tm = t2; tm.tm_hour = h; tm.tm_min = m; tm.tm_sec = s; }
  f = strdup(PN_STR_PTR(p5_tostr(P, fmt)));
  n = *f ? strftime(buf, sizeof buf, f, &tm) : 0;
  free(f);
  return potion_str2(P, buf, n);
}
static PN p5_sleep(Potion *P, PN cl, PN self) {
  intptr_t n = p5_iv(self);
  if (n > 0) { unsigned left = sleep((unsigned)n); p5_sig_dispatch(P); n -= left; } /* an alarm ends the sleep */
  return PN_NUM(n);
}

static PN p5_num_string(Potion *P, PN cl, PN self) {
  char buf[40];
  if (PN_IS_INT(self)) sprintf(buf, "%lld", (long long)PN_INT(self));
  else if (PN_IS_BIG(self)) return potion_big_string(P, self, 10);
  else if (((struct PNDouble *)self)->value == 0) strcpy(buf, "0"); /* -0.0 prints 0 */
  else if (isnan(((struct PNDouble *)self)->value)) strcpy(buf, "NaN"); /* perl's names, not printf's inf/nan */
  else if (isinf(((struct PNDouble *)self)->value)) strcpy(buf, ((struct PNDouble *)self)->value < 0 ? "-Inf" : "Inf");
  else sprintf(buf, "%.15g", ((struct PNDouble *)self)->value);
  return potion_str(P, buf);
}

static PN p5_undef0(Potion *P, PN cl, PN self) { return self == PN_NIL ? PN_ZERO : self; }

/* ---- cperl native types: my int $x / my uint $x / my num $x / my str $x (the parser wraps the assignments to them and the int
 * arithmetic, p5_native_walk in syn/syntax-p5.y). int is 62 bits wide and wraps there, % is C's (the sign of the dividend). */
static PN p5_i64(Potion *P, int64_t v) { /* p2's native int is 62 bits (-2**61 .. 2**61-1): wrap there */
  v = (int64_t)((uint64_t)v << 2) >> 2;
  return PN_NUM(v);
}
static int64_t p5_wrap64(Potion *P, PN v) { /* the low 64 bits as a signed integer */
  uint64_t u;
  if (PN_IS_INT(v)) return (int64_t)PN_INT(v);
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TBIGINT) {
    if (!potion_big_to_u64(v, &u)) {
      PN two64 = potion_big_from_str(P, "18446744073709551616", 10), m = potion_big_mod(P, v, two64);
      if (!potion_big_to_u64(m, &u)) return 0;
    }
    return (int64_t)u;
  }
  if (PN_IS_DBL(v)) {
    double d = PN_DBL(v);
    if (d != d) return 0;
    if (d >= 9223372036854775807.0) return INT64_MAX;
    if (d <= -9223372036854775808.0) return INT64_MIN;
    return (int64_t)d;
  }
  return 0;
}
/* p5nint(V): the value of a `my int` lexical (undef stays undef) */
static PN p5_nint(Potion *P, PN cl, PN self, PN v) {
  if (v == PN_NIL) return v;
  if (!PN_IS_INT(v)) v = p5_numify(P, v);
  return p5_i64(P, p5_wrap64(P, v));
}
static PN p5_nuint(Potion *P, PN cl, PN self, PN v) {
  int64_t i;
  if (v == PN_NIL) return v;
  if (!PN_IS_INT(v)) v = p5_numify(P, v);
  i = p5_wrap64(P, v);
  return PN_NUM((int64_t)((uint64_t)i & (((uint64_t)1 << 62) - 1))); /* 62 bits, 0 .. 2**62-1 */
}
static PN p5_nnum(Potion *P, PN cl, PN self, PN v) {
  if (v == PN_NIL) return v;
  v = p5_numify(P, v);
  return PN_IS_DBL(v) ? v : potion_double(P, PN_IS_INT(v) ? (double)PN_INT(v) : PN_DBL(potion_send(v, PN_STR("number"))));
}
static PN p5_nstr(Potion *P, PN cl, PN self, PN v) { return v == PN_NIL ? PN_STR("") : p5_tostr(P, v); } /* (my str $x; stays undef) */
/* p5iwrap(V): an int expression wraps */
static PN p5_iwrap(Potion *P, PN cl, PN self, PN v) {
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TBIGINT) return p5_i64(P, p5_wrap64(P, v));
  return v;
}
/* p5imod(A, B): C's % of two ints */
static PN p5_imod(Potion *P, PN cl, PN self, PN a, PN b) {
  int64_t x = p5_wrap64(P, PN_IS_INT(a) || (PN_IS_PTR(a) && PN_TYPE(a) == PN_TBIGINT) ? a : p5_numify(P, a));
  int64_t y = p5_wrap64(P, PN_IS_INT(b) || (PN_IS_PTR(b) && PN_TYPE(b) == PN_TBIGINT) ? b : p5_numify(P, b));
  if (y == 0) return potion_send(P->lobby, PN_STR("die"), PN_STR("Illegal modulus zero"));
  if (y == -1) return PN_ZERO;
  return p5_i64(P, x % y);
}

/* native arrays (my int @a, my uint @a, my num @a): p5nalist(LIST, KIND) converts the elements (undef is 0),
 * p5nafill(V, @a, KIND) fills the undef gap a store past the end left with zeros and returns V */
static PN p5_nconv(Potion *P, PN v, char k) {
  if (v == PN_NIL) return k == 'n' ? potion_double(P, 0.0) : PN_ZERO;
  return k == 'i' ? p5_nint(P, PN_NIL, PN_NIL, v) : k == 'u' ? p5_nuint(P, PN_NIL, PN_NIL, v) : p5_nnum(P, PN_NIL, PN_NIL, v);
}
static PN p5_nalist(Potion *P, PN cl, PN self, PN l, PN kind) {
  char k = PN_IS_STR(kind) ? PN_STR_PTR(kind)[0] : 'i';
  PN r = PN_TUP0();
  PN_SIZE i;
  if (!PN_IS_TUPLE(l)) return PN_PUSH(r, p5_nconv(P, l, k));
  for (i = 0; i < PN_TUPLE_LEN(l); i++) r = PN_PUSH(r, p5_nconv(P, PN_TUPLE_AT(l, i), k));
  return r;
}
static PN p5_nafill(Potion *P, PN cl, PN self, PN v, PN a, PN kind) {
  char k = PN_IS_STR(kind) ? PN_STR_PTR(kind)[0] : 'i';
  PN_SIZE i;
  if (PN_IS_TUPLE(a))
    for (i = 0; i < PN_TUPLE_LEN(a); i++)
      if (PN_TUPLE_AT(a, i) == PN_NIL) { PN z = p5_nconv(P, PN_NIL, k); PN_TUPLE_AT(a, i) = z; PN_TOUCH(a); }
  return v;
}

/* p5nshape(N, TYPE): the elements of a shaped array my TYPE @a[N] */
static PN p5_nshape(Potion *P, PN cl, PN self, PN n, PN type) {
  const char *t = PN_IS_STR(type) ? PN_STR_PTR(type) : "";
  PN r = PN_TUP0(), v = PN_NIL;
  long i, c = PN_IS_INT(n) ? PN_INT(n) : 0;
  if (!strcmp(t, "int") || !strcmp(t, "uint") || !strcmp(t, "Int") || !strcmp(t, "UInt")) v = PN_ZERO;
  else if (!strcmp(t, "num") || !strcmp(t, "Num")) v = potion_double(P, 0.0);
  else if (!strcmp(t, "str") || !strcmp(t, "Str")) v = PN_STR("");
  for (i = 0; i < c; i++) r = PN_PUSH(r, v);
  return r;
}

static PN p5_numlength(Potion *P, PN cl, PN self) { return potion_send(p5_tostr(P, self), PN_STR("length")); }
void p5_number_init(Potion *P) {
  { PN sv = PN_VTABLE(PN_TSTRING), m = potion_bind(P, PN_STR("a"), PN_STR("length"));
    p5_core_len = (PN (*)(Potion *, PN, PN))PN_CLOSURE(m)->method;
    m = potion_bind(P, PN_STR("a"), PN_STR("ord"));
    p5_core_ord = (PN (*)(Potion *, PN, PN, PN))PN_CLOSURE(m)->method;
    potion_method(sv, "length", p5_str_length, 0);
    potion_method(sv, "ord", p5_str_ord, "|index=N"); }
  p5_uv_P = P;
  potion_method(P->lobby, "p5nshape", p5_nshape, "n=o,t=o");
  potion_method(P->lobby, "p5nalist", p5_nalist, "l=o,k=o");
  potion_method(P->lobby, "p5nafill", p5_nafill, "v=o,a=o,k=o");
  potion_method(P->lobby, "p5nint", p5_nint, "v=o");
  potion_method(P->lobby, "p5nuint", p5_nuint, "v=o");
  potion_method(P->lobby, "p5nnum", p5_nnum, "v=o");
  potion_method(P->lobby, "p5nstr", p5_nstr, "v=o");
  potion_method(P->lobby, "p5iwrap", p5_iwrap, "v=o");
  potion_method(P->lobby, "p5imod", p5_imod, "a=o,b=o");
  PN vts[4];
  int i;
  p5_errP = P;
  vts[0] = PN_VTABLE(PN_TNUMBER);
  vts[1] = PN_VTABLE(PN_TINTEGER);
  vts[2] = PN_VTABLE(PN_TDOUBLE);
  vts[3] = PN_VTABLE(PN_TBIGINT);
  for (i = 0; i < 4; i++) {
    potion_method(vts[i], "%", p5_rem, "value=N");
    potion_method(vts[i], "/", p5_div, "value=N");
    potion_method(vts[i], "**", p5_pow, "value=N");
    potion_method(vts[i], "+", p5_add, "value=N");
    potion_method(vts[i], "-", p5_sub, "value=N");
    potion_method(vts[i], "*", p5_mult, "value=N");
    potion_method(vts[i], "p5inc", p5inc, 0);
    potion_method(vts[i], "string", p5_num_string, 0);
  }
  /* $x++ returns the old value, undef as 0 (core/compile.c AST_INC: called only for a false old value) */
  potion_method(PN_VTABLE(PN_TOBJECT), "p5undef0", p5_undef0, 0);
  potion_method(PN_VTABLE(PN_TNIL), "p5undef0", p5_undef0, 0);
  potion_method(P->lobby, "time", p5_time, 0);
  potion_method(P->lobby, "p5hirestime", p5_hirestime, "x=o");
  potion_method(P->lobby, "p5hiressleep", p5_hiressleep, "secs=o");
  /* an (unused) parameter: a lobby method with a nil signature is a getter, the message send then calls its
     value (the tuple) with the padded arguments of a program with @_ subs, which indexes it (undef) */
  potion_method(P->lobby, "p5times", p5_times, "x=o");
  potion_method(P->lobby, "localtime", p5_localtime, "t=o");
  potion_method(P->lobby, "p5mktime", p5_mktime, "fields=o");
  potion_method(P->lobby, "p5strftime", p5_strftime, "fmt=o,fields=o");
  potion_method(P->lobby, "gmtime", p5_gmtime, "t=o");
  potion_method(P->lobby, "p5localtimes", p5_localtime, "t=o"); /* scalar(localtime(..)): shielded from the list context rename */
  potion_method(P->lobby, "p5gmtimes", p5_gmtime, "t=o");
  potion_method(P->lobby, "p5localtimel", p5_localtimel, "t=o");
  potion_method(P->lobby, "p5gmtimel", p5_gmtimel, "t=o");
  potion_method(P->lobby, "p5numeq", p5_numeq, "a=o,b=o");
  potion_method(P->lobby, "atan2", p5_atan2, "y=o,x=o");
  potion_method(P->lobby, "p5ncmp", p5_ncmp, "a=o,b=o");
  {
    PN rv[7] = { PN_VTABLE(PN_TNUMBER), PN_VTABLE(PN_TINTEGER), PN_VTABLE(PN_TDOUBLE),
                 PN_VTABLE(PN_TSTRING), PN_VTABLE(PN_TNIL), PN_VTABLE(PN_TBOOLEAN), PN_VTABLE(PN_TBIGINT) };
    for (i = 0; i < 7; i++) {
      potion_method(rv[i], "int", p5_int, 0);
      potion_method(rv[i], "abs", p5_abs, 0);
      potion_method(rv[i], "sqrt", p5_sqrt, 0);
      potion_method(rv[i], "sin", p5_sin, 0);
      potion_method(rv[i], "cos", p5_cos, 0);
      potion_method(rv[i], "exp", p5_exp, 0);
      potion_method(rv[i], "log", p5_log, 0);
      potion_method(rv[i], "sleep", p5_sleep, 0);
      potion_method(rv[i], "hex", p5_hex, 0);
      potion_method(rv[i], "oct", p5_oct, 0);
    }
  }
  {
    PN bv[4] = { PN_VTABLE(PN_TNUMBER), PN_VTABLE(PN_TINTEGER), PN_VTABLE(PN_TDOUBLE), PN_VTABLE(PN_TBIGINT) };
    int bi;
    for (bi = 0; bi < 4; bi++) {
      potion_method(bv[bi], "length", p5_numlength, 0); /* length(12345) is 5: the length of the string */
      potion_method(bv[bi], "~", p5_bnot, 0);
      potion_method(bv[bi], "<<", p5_bshl, "value=o");
      potion_method(bv[bi], ">>", p5_bshr, "value=o");
    }
    potion_method(PN_VTABLE(PN_TSTRING), "~", p5_strnot, 0);
  }
  potion_method(P->lobby, "p5bor", p5_bor, "a=o,b=o");
  potion_method(P->lobby, "p5band", p5_band, "a=o,b=o");
  potion_method(P->lobby, "p5lxor", p5_lxor, "a=o,b=o");
  potion_method(P->lobby, "p5bxor", p5_bxor, "a=o,b=o");
  potion_method(P->lobby, "p5hints", p5_hints_native, "value=o");
  potion_method(P->lobby, "p5hhpush", p5_hh_push, "clear=o");
  potion_method(P->lobby, "p5hhpop", p5_hh_pop, 0);
  potion_method(P->lobby, "p5hhsnap", p5_hh_snap, 0);
  potion_define_global(P, PN_STR("%^H"), potion_send(PN_TUP0(), PN_STR("table")));
  potion_method(PN_VTABLE(PN_TTUPLE), "p5join", p5_join_items, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "p5concat", p5_concat, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "abs", p5_abs, 0); /* abs($obj): use overload */
  potion_method(PN_VTABLE(PN_TTUPLE), "abs", p5_abs, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "p5join", p5_join_items, 0);
  potion_method(PN_VTABLE(PN_TSTRING), "p5join", p5_join_items, 0); /* print reverse("abc"): one item */
  { /* chr "-1" / chr undef: the numeric value of the string */
    PN cv[3] = { PN_VTABLE(PN_TSTRING), PN_VTABLE(PN_TNIL), PN_VTABLE(PN_TBOOLEAN) };
    for (i = 0; i < 3; i++) potion_method(cv[i], "chr", p5_str_chr, 0);
  }
  /* '+' is numeric in p5, strings concatenate with '.': string, undef and bool
   * receivers numify */
  {
    PN rv[3] = { PN_VTABLE(PN_TSTRING), PN_VTABLE(PN_TNIL), PN_VTABLE(PN_TBOOLEAN) };
    for (i = 0; i < 3; i++) {
      potion_method(rv[i], "p5inc", p5inc, 0);
      potion_method(rv[i], "+", p5_str_add, "value=o");
      potion_method(rv[i], "-", p5_str_sub, "value=o");
      potion_method(rv[i], "*", p5_str_mult, "value=o");
      potion_method(rv[i], "/", p5_str_div, "value=o");
      potion_method(rv[i], "%", p5_str_rem, "value=o");
      potion_method(rv[i], "**", p5_str_pow, "value=o");
    }
  }
  potion_srand(P, PN_NIL, P->lobby, PN_NUM((long)(((unsigned long)time(NULL) ^ ((unsigned long)getpid() << 8)) & 0x7fffffff))); /* perl seeds rand at startup */
  potion_method(P->lobby, "p5neg", p5_neg, "v=o");
  potion_method(P->lobby, "rand", p5_rand, "|max=o");
  potion_method(P->lobby, "srand", p5_srand, "|seed=o");
  { /* \&f + 0: a code reference is its address (p5_numify) */
    PN rv[1] = { PN_VTABLE(PN_TCLOSURE) }; /* tuples and tables: p5_ovl_binop */
    for (i = 0; i < 1; i++) {
      potion_method(rv[i], "+", p5_str_add, "value=o");
      potion_method(rv[i], "-", p5_str_sub, "value=o");
      potion_method(rv[i], "*", p5_str_mult, "value=o");
      potion_method(rv[i], "/", p5_str_div, "value=o");
    }
  }
}
