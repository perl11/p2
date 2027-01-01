/* p6core.c - Raku core methods and functions on numbers, strings and lists (included by libp6.c) */

static PN p6c_num(Potion *P, double d) {
  if (d == floor(d) && fabs(d) < 9007199254740992.0) return PN_NUM((int64_t)d);
  return potion_double(P, d);
}
static double p6c_dbl_(Potion *P, PN v) {
  if (PN_IS_PTR(v) && !PN_IS_NUM(v) && !PN_IS_STR(v)) v = p6_nv(P, v);
  if (p6x_is(P, v)) { v = p6x_m_real(P, PN_NIL, v); }
  return PN_IS_NUM(v) ? PN_DBL(v) : (PN_IS_STR(v) ? atof(PN_STR_PTR(v)) : 0);
}

static PN p6c_strnum_(Potion *P, PN s, int fail);
#define P6C_STRARGS if (PN_IS_STR(self)) self = p6c_strnum(P, self); if (PN_IS_STR(x)) x = p6c_strnum(P, x);
/* Raku + - *: integer operands stay integers of arbitrary size (never a UV
 * clamp, never a silent double); a Num operand makes it a Num. The VM/JIT
 * handle int/int inline and only dispatch here on overflow or a non-int
 * operand, so the tagged fast path is unchanged. */
static PN p6c_add(Potion *P, PN cl, PN self, PN x) {
  P6C_STRARGS
  if (PN_IS_INT(self) && PN_IS_INT(x)) {
    intptr_t r;
    if (!__builtin_add_overflow(PN_INT(self), PN_INT(x), &r) && r >= -(INTPTR_MAX >> 1) - 1 && r <= (INTPTR_MAX >> 1)) return PN_NUM(r);
    return potion_big_add(P, self, x);
  }
  if ((PN_IS_INT(self) || PN_IS_BIG(self)) && (PN_IS_INT(x) || PN_IS_BIG(x))) return potion_big_add(P, self, x);
  if (p6d_kind(P, x)) { PN r = p6d_op(P, '+', self, x); if (r != PN_P5NOARG) return r; }
  x = p6_nv(P, x);
  if (p6x_is(P, x)) return p6x_op(P, '+', self, x);
  return p6c_num(P, p6c_dbl(self) + p6c_dbl(x));
}
static PN p6c_sub(Potion *P, PN cl, PN self, PN x) {
  P6C_STRARGS
  if (PN_IS_INT(self) && PN_IS_INT(x)) {
    intptr_t r;
    if (!__builtin_sub_overflow(PN_INT(self), PN_INT(x), &r) && r >= -(INTPTR_MAX >> 1) - 1 && r <= (INTPTR_MAX >> 1)) return PN_NUM(r);
    return potion_big_sub(P, self, x);
  }
  if ((PN_IS_INT(self) || PN_IS_BIG(self)) && (PN_IS_INT(x) || PN_IS_BIG(x))) return potion_big_sub(P, self, x);
  if (p6d_kind(P, x)) { PN r = p6d_op(P, '-', self, x); if (r != PN_P5NOARG) return r; }
  x = p6_nv(P, x);
  if (p6x_is(P, x)) return p6x_op(P, '-', self, x);
  return p6c_num(P, p6c_dbl(self) - p6c_dbl(x));
}
static PN p6c_mul(Potion *P, PN cl, PN self, PN x) {
  P6C_STRARGS
  if (PN_IS_INT(self) && PN_IS_INT(x)) {
    intptr_t r;
    if (!__builtin_mul_overflow(PN_INT(self), PN_INT(x), &r) && r >= -(INTPTR_MAX >> 1) - 1 && r <= (INTPTR_MAX >> 1)) return PN_NUM(r);
    return potion_big_mul(P, self, x);
  }
  if ((PN_IS_INT(self) || PN_IS_BIG(self)) && (PN_IS_INT(x) || PN_IS_BIG(x))) return potion_big_mul(P, self, x);
  x = p6_nv(P, x);
  if (p6x_is(P, x)) return p6x_op(P, '*', self, x);
  return p6c_num(P, p6c_dbl(self) * p6c_dbl(x));
}
/* x % y: the remainder has the sign of y */
static PN p6c_mod(Potion *P, PN cl, PN self, PN x) {
  double a, b;
  if (!PN_IS_INT(x) && !PN_IS_BIG(x)) x = p6_nv(P, x);
  if (PN_IS_INT(self) && PN_IS_INT(x) && x != PN_ZERO) {
    intptr_t n = PN_INT(self), d = PN_INT(x), m = n % d;
    return PN_NUM(m && (m < 0) != (d < 0) ? m + d : m);
  }
  if ((PN_IS_INT(self) || PN_IS_BIG(self)) && (PN_IS_INT(x) || PN_IS_BIG(x)) && x != PN_ZERO) {
    PN m = potion_big_mod(P, self, x);
    return potion_big_cmp(m, PN_ZERO) && (potion_big_cmp(m, PN_ZERO) < 0) != (potion_big_cmp(x, PN_ZERO) < 0) ? potion_big_add(P, m, x) : m;
  }
  if (p6x_is(P, x)) return p6_die(P, cl, self, PN_STR("Cannot use % with a Complex number"));
  a = p6c_dbl(self); b = p6c_dbl(x);
  if (b == 0) return p6_die(P, cl, self, PN_STR("Modulus by zero"));
  return p6c_num(P, a - b * floor(a / b));
}
static PN p6c_num0(PN v) { return v == PN_TRUE ? PN_NUM(1) : PN_ZERO; }
static PN p6c_add0(Potion *P, PN cl, PN self, PN x) { return p6c_add(P, cl, p6c_num0(self), x); }
static PN p6c_sub0(Potion *P, PN cl, PN self, PN x) { return p6c_sub(P, cl, p6c_num0(self), x); }
static PN p6c_mul0(Potion *P, PN cl, PN self, PN x) { return p6c_mul(P, cl, p6c_num0(self), x); }
/* raku **: integer base and non-negative integer exponent give an exact
 * integer of any size; anything else is a Num */
static PN p6c_pow(Potion *P, PN cl, PN self, PN x) {
  P6C_STRARGS
  if ((PN_IS_INT(self) || PN_IS_BIG(self)) && PN_IS_INT(x) && PN_INT(x) >= 0)
    return potion_big_pow(P, self, (unsigned long)PN_INT(x));
  x = p6_nv(P, x);
  if (p6x_is(P, x)) return p6x_op(P, '^', self, x);
  return p6c_num(P, pow(p6c_dbl(self), p6c_dbl(x)));
}
static PN p6c_str(Potion *P, PN v) {
  char b[64];
  if (PN_IS_STR(v)) return v;
  if (PN_IS_TUPLE(v) || p6_is_enum(P, v)) { PN s = potion_send(v, PN_string); if (PN_IS_STR(s)) return s; }
  return potion_str(P, p6_coerce_str(P, v, b, sizeof b));
}

/* ---- numbers ---- */
#define P6C_NUM1(name, expr) static PN name(Potion *P, PN cl, PN self) { double x; self = p6_nv(P, self); if (p6x_is(P, self)) return p6x_math(P, #name, self); x = p6c_dbl(self); return p6c_num(P, (expr)); }
static PN p6c_abs(Potion *P, PN cl, PN self) { /* of the type of its argument: 100e0.abs is a Num */
  double x;
  if (p6x_is(P, self)) return p6x_m_abs(P, cl, self);
  x = p6c_dbl(self);
  return PN_IS_DBL(self) ? potion_double(P, fabs(x)) : p6c_num(P, fabs(x));
}
P6C_NUM1(p6c_floor, floor(x))
P6C_NUM1(p6c_ceiling, ceil(x))
P6C_NUM1(p6c_round, floor(x + 0.5))
P6C_NUM1(p6c_truncate, trunc(x))
P6C_NUM1(p6c_succ, x + 1)
P6C_NUM1(p6c_pred, x - 1)
P6C_NUM1(p6c_sqrt_, sqrt(x))
P6C_NUM1(p6c_exp_, exp(x))
P6C_NUM1(p6c_sin_, sin(x))
P6C_NUM1(p6c_cos_, cos(x))
P6C_NUM1(p6c_sign, x > 0 ? 1 : x < 0 ? -1 : 0)
P6C_NUM1(p6c_tan_, tan(x))
static PN p6c_f_tan(Potion *P, PN cl, PN self, PN a) { return p6c_tan_(P, cl, a); }
P6C_NUM1(p6c_asin_, asin(x))
static PN p6c_f_asin(Potion *P, PN cl, PN self, PN a) { return p6c_asin_(P, cl, a); }
P6C_NUM1(p6c_acos_, acos(x))
static PN p6c_f_acos(Potion *P, PN cl, PN self, PN a) { return p6c_acos_(P, cl, a); }
P6C_NUM1(p6c_atan_, atan(x))
static PN p6c_f_atan(Potion *P, PN cl, PN self, PN a) { return p6c_atan_(P, cl, a); }
P6C_NUM1(p6c_sinh_, sinh(x))
static PN p6c_f_sinh(Potion *P, PN cl, PN self, PN a) { return p6c_sinh_(P, cl, a); }
P6C_NUM1(p6c_cosh_, cosh(x))
static PN p6c_f_cosh(Potion *P, PN cl, PN self, PN a) { return p6c_cosh_(P, cl, a); }
P6C_NUM1(p6c_tanh_, tanh(x))
static PN p6c_f_tanh(Potion *P, PN cl, PN self, PN a) { return p6c_tanh_(P, cl, a); }
P6C_NUM1(p6c_asinh_, asinh(x))
static PN p6c_f_asinh(Potion *P, PN cl, PN self, PN a) { return p6c_asinh_(P, cl, a); }
P6C_NUM1(p6c_acosh_, acosh(x))
static PN p6c_f_acosh(Potion *P, PN cl, PN self, PN a) { return p6c_acosh_(P, cl, a); }
P6C_NUM1(p6c_atanh_, atanh(x))
static PN p6c_f_atanh(Potion *P, PN cl, PN self, PN a) { return p6c_atanh_(P, cl, a); }
P6C_NUM1(p6c_log10_, log10(x))
static PN p6c_f_log10(Potion *P, PN cl, PN self, PN a) { return p6c_log10_(P, cl, a); }
P6C_NUM1(p6c_log2_, log2(x))
static PN p6c_f_log2(Potion *P, PN cl, PN self, PN a) { return p6c_log2_(P, cl, a); }
P6C_NUM1(p6c_cotan_, 1/tan(x))
static PN p6c_f_cotan(Potion *P, PN cl, PN self, PN a) { return p6c_cotan_(P, cl, a); }
P6C_NUM1(p6c_sec_, 1/cos(x))
static PN p6c_f_sec(Potion *P, PN cl, PN self, PN a) { return p6c_sec_(P, cl, a); }
P6C_NUM1(p6c_cosec_, 1/sin(x))
static PN p6c_f_cosec(Potion *P, PN cl, PN self, PN a) { return p6c_cosec_(P, cl, a); }
#define P6C_TRIG(n, expr) P6C_NUM1(p6c_##n##_, expr) static PN p6c_f_##n(Potion *P, PN cl, PN self, PN a) { return p6c_##n##_(P, cl, a); }
P6C_TRIG(sech, 1 / cosh(x)) P6C_TRIG(cosech, 1 / sinh(x)) P6C_TRIG(cotanh, 1 / tanh(x)) P6C_TRIG(asec, acos(1 / x)) P6C_TRIG(acosec, asin(1 / x)) P6C_TRIG(acotan, atan(1 / x))
P6C_TRIG(asech, acosh(1 / x)) P6C_TRIG(acosech, asinh(1 / x)) P6C_TRIG(acotanh, atanh(1 / x))
/* Hash (a table) methods */
static PN p6c_tbl_elems(Potion *P, PN cl, PN self) { PN k = potion_send(self, potion_str(P, "keys")); return PN_IS_TUPLE(k) ? PN_NUM(PN_TUPLE_LEN(k)) : PN_NUM(0); }
static PN p6c_tbl_kv(Potion *P, PN cl, PN self) {
  PN keys = potion_send(self, potion_str(P, "keys")), out = PN_TUP0();
  PN_SIZE i;
  for (i = 0; PN_IS_TUPLE(keys) && i < PN_TUPLE_LEN(keys); i++) {
    PN k = PN_TUPLE_AT(keys, i);
    out = PN_PUSH(out, k);
    out = PN_PUSH(out, potion_table_at(P, PN_NIL, self, k));
  }
  return out;
}
#define P6_PAIRUNIQ 0xFFFFFFFCu /* the uniq of a Pair tuple, as p6_pair (lib/p6/libp6.c) marks it */
static PN p6c_pair(Potion *P, PN k, PN v) {
  PN t = PN_PUSH(PN_PUSH(PN_TUP0(), k), v);
  ((struct PNObject *)potion_fwd(t))->uniq = P6_PAIRUNIQ;
  return t;
}
static PN p6c_tbl_pairs(Potion *P, PN cl, PN self) {
  PN keys = potion_send(self, potion_str(P, "keys")), out = PN_TUP0();
  PN_SIZE i;
  for (i = 0; PN_IS_TUPLE(keys) && i < PN_TUPLE_LEN(keys); i++) {
    PN k = PN_TUPLE_AT(keys, i);
    out = PN_PUSH(out, p6c_pair(P, k, potion_table_at(P, PN_NIL, self, k)));
  }
  return out;
}
static PN p6c_tbl_list(Potion *P, PN cl, PN self, PN a, PN b) {
  PN l = p6c_tbl_pairs(P, PN_NIL, self), m = PN_CLOSURE(cl)->data[0];
  if (a == PN_NIL || a == PN_P5NOARG) return potion_send(l, m);
  return b == PN_NIL || b == PN_P5NOARG ? potion_send(l, m, a) : potion_send(l, m, a, b);
}
/* LIST.pairs: index => value; LIST.kv: index, value, .. */
static PN p6c_list_pairs(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0();
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) out = PN_PUSH(out, p6c_pair(P, PN_NUM(i), PN_TUPLE_AT(self, i)));
  return out;
}
static PN p6c_list_kv(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0();
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) { out = PN_PUSH(out, PN_NUM(i)); out = PN_PUSH(out, PN_TUPLE_AT(self, i)); }
  return out;
}
static PN p6c_f_atan2(Potion *P, PN cl, PN self, PN a, PN b) { return p6c_num(P, atan2(p6c_dbl(a), b == PN_NIL || b == PN_P5NOARG ? 1 : p6c_dbl(b))); }
static PN p6c_f_truncate(Potion *P, PN cl, PN self, PN a) { return p6c_truncate(P, cl, a); }
static PN p6c_rat(Potion *P, PN cl, PN self) { return PN_IS_STR(self) ? p6c_num(P, p6c_dbl(self)) : self; } /* there is no Rat type */
static PN p6c_atan2_(Potion *P, PN cl, PN self, PN b) { return p6c_num(P, atan2(p6c_dbl(self), b == PN_NIL || b == PN_P5NOARG ? 1 : p6c_dbl(b))); }
/* the number in a string: an integer of any size, a Num, a Complex; not one: dies */
static PN p6c_strnum(Potion *P, PN s) { return p6c_strnum_(P, s, 0); }
static PN p6c_strnum_(Potion *P, PN s, int fail) { /* FAIL: a Failure instead of dying */
  const char *p = PN_STR_PTR(s), *q;
  double re, im;
  char e[200], ub[128];
  if (strchr(p, '_') && PN_STR_LEN(s) < sizeof ub) { /* 1_000: single ones between digits */
    size_t k = 0;
    for (q = p; *q; q++) { if (*q == '_' && q > p && isxdigit((unsigned char)q[-1]) && isxdigit((unsigned char)q[1])) continue; ub[k++] = *q; }
    ub[k] = 0;
    p = ub;
  }
  while (isspace((unsigned char)*p)) p++;
  if (!*p) return PN_ZERO;
  q = p + (*p == '-' || *p == '+');
  while (isdigit((unsigned char)*q)) q++;
  if (!*q && q - p > 17) return potion_big_from_str(P, *p == '+' ? p + 1 : p, 10);
  { int neg = *p == '-'; /* 0x1F, :16<1F>, 1/3 */
    const char *z = p + (*p == '-' || *p == '+'), *sl = strchr(z, '/');
    char *e1, *e2;
    if ((z[0] == '0' && z[1] && strchr("xobd", z[1])) || z[0] == ':') {
      int b = z[0] == ':' ? atoi(z + 1) : z[1] == 'x' ? 16 : z[1] == 'o' ? 8 : z[1] == 'b' ? 2 : 10, any = 0;
      for (q = z[0] == ':' ? strchr(z, '<') ? strchr(z, '<') + 1 : "" : z + 2; *q && *q != '>'; q++, any = 1) {
        int d = isdigit((unsigned char)*q) ? *q - '0' : isalpha((unsigned char)*q) ? tolower((unsigned char)*q) - 'a' + 10 : *q == '.' || *q == '_' ? 0 : 99;
        if (d >= b) break;
      }
      if (!any || (z[0] == ':' ? *q != '>' || q[1] : *q)) {
        snprintf(e, sizeof e, "Cannot convert string to number: malformed base-%d number in '%.100s'", b, PN_STR_PTR(s));
        return fail ? p6f_msg(P, e) : p6_die(P, PN_NIL, PN_NIL, potion_str(P, e));
      }
      PN r = z[0] == ':' ? p6_radix(P, PN_NIL, PN_NIL, PN_NUM(10), potion_str(P, z)) : p6_radix(P, PN_NIL, PN_NIL, PN_NUM(10), potion_str(P, z));
      return neg ? potion_big_sub(P, PN_ZERO, r) : r;
    }
    if (sl) {
      double a = strtod(z, &e1), b = strtod(sl + 1, &e2);
      if (e1 == sl && e2 > sl + 1 && !*e2) return p6c_num(P, (neg ? -a : a) / b);
    } }
  if (!strchr(p, 'i') && strpbrk(p, "eE") && p6x_parse(p, &re, &im)) return potion_double(P, re); /* 123e0 is a Num */
  if (p6x_parse(p, &re, &im)) return strchr(p, 'i') && !strstr(p, "Inf") ? p6x_mk(P, re, im) : p6c_num(P, re);
  snprintf(e, sizeof e, "Cannot convert string to number: base-10 number must begin with valid digits or '.' in '%.100s'", PN_STR_PTR(s));
  return fail ? p6f_msg(P, e) : p6_die(P, PN_NIL, PN_NIL, potion_str(P, e));
}
/* METHOD of an object: of its number */
static PN p6c_cool(Potion *P, PN cl, PN self, PN a, PN b) {
  PN m = PN_CLOSURE(cl)->data[0], v = PN_IS_STR(self) ? p6c_strnum(P, self) : p6_nv(P, self);
  const char *n;
  char e[200];
  if (v != self) return a == PN_NIL || a == PN_P5NOARG ? potion_send(v, m) : b == PN_NIL || b == PN_P5NOARG ? potion_send(v, m, a) : potion_send(v, m, a, b);
  n = PN_STR_PTR(m);
  if (isupper((unsigned char)*n)) return self == P->lobby ? p6ty(P, n) : potion_send(P->lobby, m); /* the type Int mentioned in a method */
  if (!isalpha((unsigned char)*n)) { /* + - ..: a user operator */
    snprintf(e, sizeof e, "infix:<%s>", n);
    v = potion_send(P->lobby, potion_str(P, e));
    if (PN_IS_CLOSURE(v)) return p6_invoke(P, v, P->lobby, PN_PUSH(PN_TUP(self), a));
  }
  return PN_NIL; /* as for any other method the object does not have */
}
/* log(X, BASE), exp(X, BASE) */
static PN p6c_expb(Potion *P, PN cl, PN self, PN b) {
  if (b != PN_NIL && b != PN_P5NOARG) b = PN_IS_STR(b) ? p6c_strnum(P, b) : p6_nv(P, b);
  if (p6x_is(P, self) || p6x_is(P, b)) return p6x_expb(P, cl, self, b);
  return b == PN_NIL || b == PN_P5NOARG ? p6c_exp_(P, cl, self) : p6c_num(P, pow(p6c_dbl(b), p6c_dbl(self)));
}
static PN p6c_log_(Potion *P, PN cl, PN self);
static PN p6c_logb(Potion *P, PN cl, PN self, PN b) {
  double x;
  if (b != PN_NIL && b != PN_P5NOARG) b = PN_IS_STR(b) ? p6c_strnum(P, b) : p6_nv(P, b);
  if (p6x_is(P, self) || p6x_is(P, b)) return p6x_logb(P, cl, self, b);
  if (b == PN_NIL || b == PN_P5NOARG) return p6c_log_(P, cl, self);
  x = p6c_dbl(self);
  return x > 0 ? p6c_num(P, p6c_dbl(b) == 10 ? log10(x) : p6c_dbl(b) == 2 ? log2(x) : log(x) / log(p6c_dbl(b))) : p6c_num(P, log(x));
}
static PN p6c_log_(Potion *P, PN cl, PN self) { double x; if (p6x_is(P, self)) return p6x_logb(P, cl, self, PN_NIL); x = p6c_dbl(self); return x == 0 ? potion_double(P, -HUGE_VAL) : x > 0 ? p6c_num(P, log(x)) : potion_double(P, NAN); }
static int64_t p6c_absint(Potion *P, PN v) { int64_t a = PN_IS_INT(v) ? (int64_t)PN_INT(v) : (int64_t)p6c_dbl(v); return a < 0 ? -a : a; }
static PN p6c_gcd_(Potion *P, PN cl, PN self, PN o) { int64_t a = p6c_absint(P, self), b = p6c_absint(P, o); while (b) { int64_t t = a % b; a = b; b = t; } return PN_NUM(a); }
static PN p6c_lcm_(Potion *P, PN cl, PN self, PN o) { int64_t a = p6c_absint(P, self), b = p6c_absint(P, o), g = a, h = b; while (h) { int64_t t = g % h; g = h; h = t; } return PN_NUM(g ? a / g * b : 0); }
static PN p6c_chr_(Potion *P, PN cl, PN self) {
  long c = (long)p6c_dbl(self);
  char b[8]; int n = 0;
  if (c < 0x80) b[n++] = (char)c;
  else if (c < 0x800) { b[n++] = 0xC0 | (c >> 6); b[n++] = 0x80 | (c & 0x3F); }
  else if (c < 0x10000) { b[n++] = 0xE0 | (c >> 12); b[n++] = 0x80 | ((c >> 6) & 0x3F); b[n++] = 0x80 | (c & 0x3F); }
  else { b[n++] = 0xF0 | (c >> 18); b[n++] = 0x80 | ((c >> 12) & 0x3F); b[n++] = 0x80 | ((c >> 6) & 0x3F); b[n++] = 0x80 | (c & 0x3F); }
  return potion_str2(P, b, n);
}
static PN p6c_is_prime(Potion *P, PN cl, PN self) { int64_t n = PN_IS_INT(self) ? (int64_t)PN_INT(self) : (int64_t)p6c_dbl(self), i; if (n < 2) return PN_FALSE; for (i = 2; i * i <= n; i++) if (n % i == 0) return PN_FALSE; return PN_TRUE; }

/* ---- strings ---- */
static size_t p6u_gnext(const unsigned char *s, size_t n);
static long p6c_u8off(PN s, long charidx) { /* byte offset of the CHARIDX-th character (grapheme) */
  size_t i = 0, n = PN_STR_LEN(s);
  long c = 0;
  while (i < n && c < charidx) { i += p6u_gnext((const unsigned char *)PN_STR_PTR(s) + i, n - i); c++; }
  return (long)i;
}
static long p6c_charidx(PN s, long byteoff) { size_t i = 0; long c = 0; while (i < (size_t)byteoff) { i += p6u_gnext((const unsigned char *)PN_STR_PTR(s) + i, PN_STR_LEN(s) - i); c++; } return c; }
static long p6c_nchars(PN s) { return p6c_charidx(s, (long)PN_STR_LEN(s)); }
static PN p6c_substr(Potion *P, PN cl, PN self, PN from, PN len) {
  long n = p6c_nchars(self), f, l;
  if (PN_IS_CLOSURE(from)) from = p6_call1(P, from, PN_NUM(n)); /* *-3 */
  if (PN_IS_TUPLE(from) && len == PN_NIL) { /* substr(2..4), substr(^3) */
    if (!p6_is_lazy(from)) { len = PN_NUM(PN_TUPLE_LEN(from)); from = PN_TUPLE_LEN(from) ? PN_TUPLE_AT(from, 0) : PN_ZERO; }
    else from = p6_lazyat(P, from, 0);
  }
  f = (long)p6c_dbl(from);
  if (PN_IS_CLOSURE(len)) len = p6_call1(P, len, PN_NUM(n - f));
  if (f < 0) f += n;
  if (f < 0 || f > n) return PN_NIL;
  l = len == PN_NIL ? n - f : (long)p6c_dbl(len);
  if (l < 0) l = 0;
  if (f + l > n) l = n - f;
  { long a = p6c_u8off(self, f), b = p6c_u8off(self, f + l);
    return potion_str2(P, PN_STR_PTR(self) + a, b - a); }
}
static long p6c_find(PN h, PN needle, long startbyte) {
  const char *p = PN_STR_PTR(h), *q = PN_STR_PTR(needle);
  long hl = (long)PN_STR_LEN(h), nl = (long)PN_STR_LEN(needle), i;
  for (i = startbyte; i + nl <= hl; i++) if (!memcmp(p + i, q, nl)) return i;
  return -1;
}
static PN p6c_index(Potion *P, PN cl, PN self, PN needle, PN pos) {
  long st = pos == PN_NIL ? 0 : p6c_u8off(self, (long)p6c_dbl(pos)), r;
  needle = p6c_str(P, needle);
  r = p6c_find(self, needle, st);
  return r < 0 ? PN_NIL : PN_NUM(p6c_charidx(self, r));
}
static PN p6c_rindex(Potion *P, PN cl, PN self, PN needle) {
  long r = -1, i = 0;
  needle = p6c_str(P, needle);
  while ((i = p6c_find(self, needle, i)) >= 0) { r = i; i++; }
  return r < 0 ? PN_NIL : PN_NUM(p6c_charidx(self, r));
}
static PN p6c_contains(Potion *P, PN cl, PN self, PN needle) { return p6c_find(self, p6c_str(P, needle), 0) >= 0 ? PN_TRUE : PN_FALSE; }
static PN p6c_starts_with(Potion *P, PN cl, PN self, PN n) { n = p6c_str(P, n); return PN_STR_LEN(n) <= PN_STR_LEN(self) && !memcmp(PN_STR_PTR(self), PN_STR_PTR(n), PN_STR_LEN(n)) ? PN_TRUE : PN_FALSE; }
static PN p6c_ends_with(Potion *P, PN cl, PN self, PN n) { n = p6c_str(P, n); return PN_STR_LEN(n) <= PN_STR_LEN(self) && !memcmp(PN_STR_PTR(self) + PN_STR_LEN(self) - PN_STR_LEN(n), PN_STR_PTR(n), PN_STR_LEN(n)) ? PN_TRUE : PN_FALSE; }
static PN p6c_map_chars(Potion *P, PN self, int (*f)(int), int first_only) {
  long i, n = (long)PN_STR_LEN(self);
  char *b = malloc(n + 1);
  PN r;
  if (!b) potion_allocation_error();
  for (i = 0; i < n; i++) { unsigned char c = (unsigned char)PN_STR_PTR(self)[i]; b[i] = (first_only && i) ? (char)c : (c < 0x80 ? (char)f(c) : (char)c); }
  r = potion_str2(P, b, n); free(b); return r;
}
static PN p6c_uc(Potion *P, PN cl, PN self) { return p6c_map_chars(P, p6c_str(P, self), toupper, 0); }
static PN p6c_lc(Potion *P, PN cl, PN self) { return p6c_map_chars(P, p6c_str(P, self), tolower, 0); }
static PN p6c_ucfirst(Potion *P, PN cl, PN self) { return p6c_map_chars(P, p6c_str(P, self), toupper, 1); }
static PN p6c_lcfirst(Potion *P, PN cl, PN self) { return p6c_map_chars(P, p6c_str(P, self), tolower, 1); }
static PN p6c_flip(Potion *P, PN cl, PN self) {
  long n = (long)PN_STR_LEN(self), i = n, o = 0;
  char *b = malloc(n + 1);
  PN r;
  if (!b) potion_allocation_error();
  while (i > 0) { long e = i; i--; while (i > 0 && (((unsigned char)PN_STR_PTR(self)[i]) & 0xC0) == 0x80) i--; memcpy(b + o, PN_STR_PTR(self) + i, e - i); o += e - i; }
  r = potion_str2(P, b, n); free(b); return r;
}
static PN p6c_trim_impl(Potion *P, PN self, int l, int r) {
  long a = 0, e = (long)PN_STR_LEN(self);
  while (l && a < e && isspace((unsigned char)PN_STR_PTR(self)[a])) a++;
  while (r && e > a && isspace((unsigned char)PN_STR_PTR(self)[e - 1])) e--;
  return potion_str2(P, PN_STR_PTR(self) + a, e - a);
}
static PN p6c_trim(Potion *P, PN cl, PN self) { return p6c_trim_impl(P, self, 1, 1); }
static PN p6c_trim_leading(Potion *P, PN cl, PN self) { return p6c_trim_impl(P, self, 1, 0); }
static PN p6c_trim_trailing(Potion *P, PN cl, PN self) { return p6c_trim_impl(P, self, 0, 1); }
static PN p6c_ord_(Potion *P, PN cl, PN self) {
  const unsigned char *s = (const unsigned char *)PN_STR_PTR(self);
  if (!PN_STR_LEN(self)) return PN_NIL;
  if (s[0] < 0x80) return PN_NUM(s[0]);
  if (s[0] < 0xE0) return PN_NUM(((s[0] & 0x1F) << 6) | (s[1] & 0x3F));
  if (s[0] < 0xF0) return PN_NUM(((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F));
  return PN_NUM(((s[0] & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F));
}
static PN p6c_split(Potion *P, PN cl, PN self, PN sep, PN limit) {
  PN out = PN_TUP0();
  long i = 0, n = (long)PN_STR_LEN(self), lim = PN_IS_NUM(limit) ? (long)p6c_dbl(limit) : -1, cnt = 0; /* at most LIMIT parts */
  sep = p6c_str(P, sep);
  if (!PN_STR_LEN(sep)) { /* every character */
    while (i < n) { long e = i + 1; while (e < n && (((unsigned char)PN_STR_PTR(self)[e]) & 0xC0) == 0x80) e++; out = PN_PUSH(out, potion_str2(P, PN_STR_PTR(self) + i, e - i)); i = e; }
    return out;
  }
  for (;;) {
    long r = p6c_find(self, sep, i);
    if (r < 0 || (lim > 0 && ++cnt >= lim)) { out = PN_PUSH(out, potion_str2(P, PN_STR_PTR(self) + i, n - i)); break; }
    out = PN_PUSH(out, potion_str2(P, PN_STR_PTR(self) + i, r - i));
    i = r + (long)PN_STR_LEN(sep);
  }
  return out;
}
static PN p6c_lines(Potion *P, PN cl, PN self, PN limit) {
  size_t n = PN_STR_LEN(self), i, st = 0;
  long lim = PN_IS_NUM(limit) ? (long)p6c_dbl(limit) : -1, cnt = 0;
  char *b = malloc(n + 1);
  PN out = PN_TUP0();
  if (!b) potion_allocation_error();
  memcpy(b, PN_STR_PTR(self), n);
  for (i = 0; i <= n; i++) {
    if (i == n ? st < n : b[i] == '\n') {
      size_t e = i;
      if (lim >= 0 && cnt >= lim) break;
      if (e > st && b[e - 1] == '\r') e--;
      out = PN_PUSH(out, potion_str2(P, b + st, e - st));
      cnt++; st = i + 1;
    }
  }
  free(b);
  return out;
}
static PN p6c_f_lines(Potion *P, PN cl, PN self, PN s, PN limit) { return p6c_lines(P, cl, p6c_str(P, s), limit); }
static PN p6c_comb(Potion *P, PN cl, PN self) { return p6c_split(P, cl, self, PN_STR0, PN_NIL); }
static PN p6c_chop(Potion *P, PN cl, PN self) { long n = p6c_nchars(self); return n ? p6c_substr(P, cl, self, PN_NUM(0), PN_NUM(n - 1)) : self; }
static PN p6c_chomp(Potion *P, PN cl, PN self) { long n = (long)PN_STR_LEN(self); return n && PN_STR_PTR(self)[n - 1] == '\n' ? potion_str2(P, PN_STR_PTR(self), n - 1) : self; }
static PN p6c_repeat(Potion *P, PN cl, PN self, PN count) {
  long k = (long)p6c_dbl(count), i; PN r = PN_STR("");
  for (i = 0; i < k; i++) r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(self));
  return r;
}

/* ---- lists ---- */
static PN p6c_join(Potion *P, PN cl, PN self, PN sep) {
  PN s = potion_str(P, ""), sp = sep == PN_NIL ? PN_STR("") : p6c_str(P, sep);
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) {
    PN el = PN_TUPLE_AT(self, i), item = PN_IS_TUPLE(el) ? p6_strval(P, el) : p6c_str(P, el); /* allocates: before the raw pointers are taken */
    sp = sep == PN_NIL ? PN_STR("") : p6c_str(P, sep);
    if (i) s = potion_strcat(P, PN_STR_PTR(s), PN_STR_PTR(sp));
    s = potion_strcat(P, PN_STR_PTR(s), PN_STR_PTR(item));
  }
  return s;
}
static PN p6c_tail(Potion *P, PN cl, PN self, PN n) {
  PN out = PN_TUP0(); long k = n == PN_NIL ? 1 : (long)p6c_dbl(n), len = (long)PN_TUPLE_LEN(self), i;
  if (n == PN_NIL) return len ? PN_TUPLE_AT(self, len - 1) : PN_NIL;
  for (i = len - k < 0 ? 0 : len - k; i < len; i++) out = PN_PUSH(out, PN_TUPLE_AT(self, i));
  return out;
}
static PN p6c_head(Potion *P, PN cl, PN self, PN n) {
  PN out = PN_TUP0(); long k = n == PN_NIL ? 1 : (long)p6c_dbl(n), len = (long)PN_TUPLE_LEN(self), i;
  if (p6_is_lazy(self)) return n == PN_NIL ? p6_lazyat(P, self, 0) : p6_firstn(P, self, k);
  if (n == PN_NIL) return len ? PN_TUPLE_AT(self, 0) : PN_NIL;
  for (i = 0; i < k && i < len; i++) out = PN_PUSH(out, PN_TUPLE_AT(self, i));
  return out;
}
/* @a.skip / @a.skip(n): the list without its first n (default 1) elements */
static PN p6c_skip(Potion *P, PN cl, PN self, PN n) {
  PN out = PN_TUP0(); long k = n == PN_NIL ? 1 : (long)p6c_dbl(n), len = (long)PN_TUPLE_LEN(self), i;
  for (i = k < 0 ? 0 : k; i < len; i++) out = PN_PUSH(out, PN_TUPLE_AT(self, i));
  return out;
}
static PN p6c_last(Potion *P, PN cl, PN self) { return PN_TUPLE_LEN(self) ? PN_TUPLE_AT(self, PN_TUPLE_LEN(self) - 1) : PN_NIL; }
static PN p6c_rotate(Potion *P, PN cl, PN self, PN n) {
  PN out = PN_TUP0(); long len = (long)PN_TUPLE_LEN(self), k = n == PN_NIL ? 1 : (long)p6c_dbl(n), i;
  if (!len) return out;
  k = ((k % len) + len) % len;
  for (i = 0; i < len; i++) out = PN_PUSH(out, PN_TUPLE_AT(self, (i + k) % len));
  return out;
}
static PN p6c_reduce(Potion *P, PN cl, PN self, PN block) {
  PN acc; PN_SIZE i;
  if (!PN_TUPLE_LEN(self)) return PN_NIL;
  acc = PN_TUPLE_AT(self, 0);
  for (i = 1; i < PN_TUPLE_LEN(self); i++) { PN argv[3] = { P->lobby, acc, PN_TUPLE_AT(self, i) }; acc = potion_call(P, block, 3, argv); }
  return acc;
}
/* sort: without a block the elements compare as numbers when both are numbers, else as strings; a block of two
 * parameters is a comparator (<0 0 >0), a block of one parameter maps the element to the sort key */
static int p6c_cmp_default(Potion *P, PN a, PN b) {
  PN sa, sb;
  a = p6_ev(P, a); b = p6_ev(P, b);
  if ((PN_IS_PTR(a) && PN_TYPE(a) >= PN_TUSER) || (PN_IS_PTR(b) && PN_TYPE(b) >= PN_TUSER)) return (int)PN_INT(p6_cmp(P, PN_NIL, P->lobby, a, b)); /* Date, Version .. */
  if (PN_IS_NUM(a) && PN_IS_NUM(b)) { double x = PN_DBL(a), y = PN_DBL(b); return x < y ? -1 : x > y ? 1 : 0; }
  if (p6_mop_islist(a) && (PN_IS_NUM(b) || PN_IS_STR(b))) b = PN_TUP(b);
  else if (p6_mop_islist(b) && (PN_IS_NUM(a) || PN_IS_STR(a))) a = PN_TUP(a);
  if (PN_IS_TUPLE(a) && PN_IS_TUPLE(b)) { /* a Pair (the key, then the value) or a list: element by element */
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(a) && i < PN_TUPLE_LEN(b); i++) {
      int c = p6c_cmp_default(P, PN_TUPLE_AT(a, i), PN_TUPLE_AT(b, i));
      if (c) return c;
    }
    return PN_TUPLE_LEN(a) < PN_TUPLE_LEN(b) ? -1 : PN_TUPLE_LEN(a) > PN_TUPLE_LEN(b);
  }
  sa = p6c_str(P, a); sb = p6c_str(P, b); /* strings, not char pointers: the second conversion may move the first */
  { int c = strcmp(PN_STR_PTR(sa), PN_STR_PTR(sb)); return c < 0 ? -1 : c > 0 ? 1 : 0; }
}
static int p6c_sort_cmp(Potion *P, PN block, int nparams, PN a, PN b) {
  if (block == PN_NIL) return p6c_cmp_default(P, a, b);
  if (nparams >= 2) { PN argv[3] = { P->lobby, a, b }; PN r = potion_call(P, block, 3, argv); return p6c_dbl(r) < 0 ? -1 : p6c_dbl(r) > 0 ? 1 : 0; }
  { PN ka = p6_call1(P, block, a), kb = p6_call1(P, block, b); return p6c_cmp_default(P, ka, kb); }
}
static PN p6c_sort(Potion *P, PN cl, PN self, PN block) {
  long n = (long)PN_TUPLE_LEN(self), i, j;
  int np = 0;
  PN out = PN_TUP0();
  if (block != PN_NIL && PN_IS_CLOSURE(block)) {
    PN sig = PN_CLOSURE(block)->sig;
    if (PN_IS_TUPLE(sig)) { PN_SIZE k; for (k = 0; k < PN_TUPLE_LEN(sig); k++) if (PN_IS_STR(PN_TUPLE_AT(sig, k))) np++; }
    if (np == 0) np = 2; /* a block without a signature compares with $a and $b */
  }
  for (i = 0; i < n; i++) out = PN_PUSH(out, PN_TUPLE_AT(self, i));
  { /* a stable bottom up merge sort between two lists (a comparison can move them: indices, no pointers) */
    PN tmp = PN_TUP0(), sw;
    long w, lo, mid, hi, k;
    for (i = 0; i < n; i++) tmp = PN_PUSH(tmp, PN_TUPLE_AT(out, i));
    for (w = 1; w < n; w *= 2) {
      for (lo = 0; lo < n; lo += 2 * w) {
        mid = lo + w < n ? lo + w : n; hi = lo + 2 * w < n ? lo + 2 * w : n;
        for (i = lo, j = mid, k = lo; k < hi; k++) {
          int right = i >= mid || (j < hi && p6c_sort_cmp(P, block, np, PN_TUPLE_AT(out, i), PN_TUPLE_AT(out, j)) > 0);
          PN v = right ? PN_TUPLE_AT(out, j) : PN_TUPLE_AT(out, i);
          PN_TUPLE_AT(tmp, k) = v;
          PN_TOUCH(tmp);
          if (right) j++; else i++;
        }
      }
      sw = out; out = tmp; tmp = sw;
    }
  }
  return out;
}
static PN p6c_list_reverse(Potion *P, PN cl, PN self) { PN out = PN_TUP0(); long i; for (i = (long)PN_TUPLE_LEN(self) - 1; i >= 0; i--) out = PN_PUSH(out, PN_TUPLE_AT(self, i)); return out; }
static PN p6c_list_item(Potion *P, PN cl, PN self) { return self; }
static PN p6c_list_bool(Potion *P, PN cl, PN self) { return PN_TUPLE_LEN(self) ? PN_TRUE : PN_FALSE; }

/* ---- functions ---- */
static PN p6c_f_defined(Potion *P, PN cl, PN self, PN a) { return p6_isdef(P, cl, self, a); }
static PN p6c_f_abs(Potion *P, PN cl, PN self, PN a) { return p6c_abs(P, cl, a); }
static PN p6c_f_floor(Potion *P, PN cl, PN self, PN a) { return p6c_floor(P, cl, a); }
static PN p6c_f_ceiling(Potion *P, PN cl, PN self, PN a) { return p6c_ceiling(P, cl, a); }
static PN p6c_f_round(Potion *P, PN cl, PN self, PN a) { return p6c_round(P, cl, a); }
static PN p6c_f_chr(Potion *P, PN cl, PN self, PN a) { return p6c_chr_(P, cl, a); }
static PN p6c_ords(Potion *P, PN cl, PN self) { /* the code points */
  PN out = PN_TUP0();
  long i, n;
  unsigned long *cp = p6_cps(self, &n);
  for (i = 0; i < n; i++) out = PN_PUSH(out, PN_NUM((int64_t)cp[i]));
  free(cp);
  return out;
}
static PN p6c_f_ords(Potion *P, PN cl, PN self, PN a) { return p6c_ords(P, cl, p6c_str(P, a)); }
static PN p6c_f_ord(Potion *P, PN cl, PN self, PN a) { return p6c_ord_(P, cl, p6c_str(P, a)); }
static PN p6c_f_uc(Potion *P, PN cl, PN self, PN a) { return p6c_uc(P, cl, a); }
static PN p6c_f_lc(Potion *P, PN cl, PN self, PN a) { return p6c_lc(P, cl, a); }
static PN p6c_f_ucfirst(Potion *P, PN cl, PN self, PN a) { return p6c_ucfirst(P, cl, a); }
static PN p6c_f_lcfirst(Potion *P, PN cl, PN self, PN a) { return p6c_lcfirst(P, cl, a); }
static PN p6c_f_chars(Potion *P, PN cl, PN self, PN a) { return PN_NUM(p6c_nchars(p6c_str(P, a))); }
static PN p6c_f_flip(Potion *P, PN cl, PN self, PN a) { return p6c_flip(P, cl, p6c_str(P, a)); }
static PN p6c_f_substr(Potion *P, PN cl, PN self, PN a, PN f, PN l) { return p6c_substr(P, cl, p6c_str(P, a), f, l); }
static PN p6c_f_index(Potion *P, PN cl, PN self, PN a, PN n, PN pos) { return p6c_index(P, cl, p6c_str(P, a), n, pos); }
static PN p6c_flatin(Potion *P, PN out, PN v) { /* the items of nested lists; an Array in a list is one item */
  PN_SIZE j;
  for (j = 0; j < PN_TUPLE_LEN(v); j++) {
    PN x = PN_TUPLE_AT(v, j);
    out = PN_IS_TUPLE(x) && !p6_isarr(x) && !p6l_ispair(x) && !p6_is_lazy(x) ? p6c_flatin(P, out, x) : PN_PUSH(out, x);
  }
  return out;
}
static PN p6c_f_join(Potion *P, PN cl, PN self, PN sep, PN a, PN b, PN c, PN d, PN e) {
  PN all = PN_TUP0(), xs[5] = { a, b, c, d, e }; int i;
  for (i = 0; i < 5; i++) {
    if (xs[i] == PN_P5NOARG) break;
    if (PN_IS_TUPLE(xs[i]) && !p6l_ispair(xs[i])) all = p6c_flatin(P, all, xs[i]);
    else if (i == 0 || xs[i] != PN_NIL) all = PN_PUSH(all, xs[i]);
  }
  return p6c_join(P, cl, all, sep);
}
/* min and max compare as cmp does: numbers by value, strings as strings */
static int p6c_less(Potion *P, PN a, PN b) { PN r = p6_cmp(P, PN_NIL, PN_NIL, a, b); return PN_IS_INT(r) && PN_INT(r) < 0; }
static PN p6c_f_minmax(Potion *P, int want_max, PN a, PN b, PN c) {
  PN l = PN_TUP0();
  if (a != PN_NIL) l = PN_PUSH(l, a);
  if (b != PN_NIL && b != PN_P5NOARG) l = PN_PUSH(l, b);
  if (c != PN_NIL && c != PN_P5NOARG) l = PN_PUSH(l, c);
  return p6l_fn(P, potion_str(P, want_max ? "max" : "min"), l);
}
static PN p6c_f_min(Potion *P, PN cl, PN self, PN a, PN b, PN c) { return p6c_f_minmax(P, 0, a, b, c); }
static PN p6c_f_max(Potion *P, PN cl, PN self, PN a, PN b, PN c) { return p6c_f_minmax(P, 1, a, b, c); }
/* A min B, A max B: the left one of two equal ones */
static PN p6_imin(Potion *P, PN cl, PN self, PN a, PN b) { return p6c_less(P, b, a) ? b : a; }
static PN p6_imax(Potion *P, PN cl, PN self, PN a, PN b) { return p6c_less(P, a, b) ? b : a; }
static PN p6c_f_gcd(Potion *P, PN cl, PN self, PN a, PN b) { return p6c_gcd_(P, cl, a, b); }
static PN p6c_f_lcm(Potion *P, PN cl, PN self, PN a, PN b) { return p6c_lcm_(P, cl, a, b); }
static PN p6c_f_sqrt(Potion *P, PN cl, PN self, PN a) { return p6c_sqrt_(P, cl, a); }
static PN p6c_f_exp(Potion *P, PN cl, PN self, PN a, PN b) { return p6c_expb(P, cl, a, b); }
static PN p6c_f_log(Potion *P, PN cl, PN self, PN a, PN b) { return p6c_logb(P, cl, a, b); }
static PN p6c_f_sin(Potion *P, PN cl, PN self, PN a) { return p6c_sin_(P, cl, a); }
static PN p6c_f_cos(Potion *P, PN cl, PN self, PN a) { return p6c_cos_(P, cl, a); }
static PN p6c_f_time(Potion *P, PN cl, PN self) { return PN_NUM((int64_t)time(NULL)); }
/* rand, 10.rand, .pick, .roll and srand share potion's generator, which libp5 seeds at startup (random() and rand()
 * never were: the same "random" values in every run) */
static PN p6c_f_rand(Potion *P, PN cl, PN self) { return potion_double(P, potion_rand_double()); }
static PN p6c_rand_(Potion *P, PN cl, PN self) { return potion_double(P, p6c_dbl(self) * potion_rand_double()); }
static PN p6c_f_reverse(Potion *P, PN cl, PN self, PN a) { return PN_IS_TUPLE(a) ? p6c_list_reverse(P, cl, a) : p6c_flip(P, cl, p6c_str(P, a)); }

/* ---- zprintf: Raku's C-printf. The integer specifiers (%d %i %u %o %x %X)
 * are bigint-aware and apply flags/width/precision by hand (vsprintf's %d only
 * takes an int and would truncate the big integers the S32-str/sprintf tests
 * exercise, e.g. 453973694165307953197296969697410619233826 and 42**20); %s %c
 * %f %F %g %G %e %E go through vsnprintf with the arg coerced to the C type. ---- */
typedef struct { char *b; size_t n, c; } p6c_sb;
static void p6c_sb_init(p6c_sb *s) { s->c = 128; s->n = 0; s->b = malloc(s->c); s->b[0] = 0; }
static void p6c_sb_add(p6c_sb *s, const char *t, size_t l) {
  if (s->n + l + 1 > s->c) { while (s->n + l + 1 > s->c) s->c *= 2; s->b = realloc(s->b, s->c); }
  memcpy(s->b + s->n, t, l); s->n += l; s->b[s->n] = 0;
}
static void p6c_sb_adds(p6c_sb *s, const char *t) { p6c_sb_add(s, t, strlen(t)); }
static void p6c_sb_spaces(p6c_sb *s, int n) { for (int i = 0; i < n; i++) p6c_sb_add(s, " ", 1); }
static void p6c_sb_zeros(p6c_sb *s, int n) { for (int i = 0; i < n; i++) p6c_sb_add(s, "0", 1); }
/* %c / %s: a codepoint as UTF-8; the characters of a UTF-8 string; the bytes of its first N characters */
static int p6c_utf8_enc(unsigned long c, char *u) {
  if (c < 0x80) { u[0] = (char)c; return 1; }
  if (c < 0x800) { u[0] = (char)(0xc0 | (c >> 6)); u[1] = (char)(0x80 | (c & 0x3f)); return 2; }
  if (c < 0x10000) { u[0] = (char)(0xe0 | (c >> 12)); u[1] = (char)(0x80 | ((c >> 6) & 0x3f)); u[2] = (char)(0x80 | (c & 0x3f)); return 3; }
  u[0] = (char)(0xf0 | ((c >> 18) & 7)); u[1] = (char)(0x80 | ((c >> 12) & 0x3f)); u[2] = (char)(0x80 | ((c >> 6) & 0x3f)); u[3] = (char)(0x80 | (c & 0x3f));
  return 4;
}
static int p6c_utf8_chars(const char *s, int n) {
  int c = 0;
  for (int i = 0; i < n; i++) if (((unsigned char)s[i] & 0xc0) != 0x80) c++;
  return c;
}
static int p6c_utf8_prefix(const char *s, int n, int chars) {
  int i, c = 0;
  for (i = 0; i < n; i++) {
    if (((unsigned char)s[i] & 0xc0) != 0x80) { if (c == chars) break; c++; }
  }
  return i;
}

static int p6c_is_zero_int(Potion *P, PN v) {
  if (PN_IS_INT(v)) return PN_INT(v) == 0;
  if (PN_IS_BIG(v)) return potion_big_cmp(v, PN_NUM(0)) == 0;
  return p6c_dbl(v) == 0.0;
}
/* absolute digit string of a non-negative integer PN in a base; malloc'd.
 * upper: use A-F (not a-f) for base 16. */
static char *p6c_abs_digits(Potion *P, PN v, int base, int upper) {
  char b[72];
  if (PN_IS_INT(v)) {
    unsigned long long n = (unsigned long long)(PN_INT(v) < 0 ? -(long)PN_INT(v) : PN_INT(v));
    if (base == 2) { /* no %b in C */
      int k = 0;
      char r[66];
      do { r[k++] = (char)('0' + (n & 1)); n >>= 1; } while (n);
      for (int j = 0; j < k; j++) b[j] = r[k - 1 - j];
      b[k] = 0;
    }
    else if (base == 16) snprintf(b, sizeof b, upper ? "%llX" : "%llx", n);
    else if (base == 8) snprintf(b, sizeof b, "%llo", n);
    else snprintf(b, sizeof b, "%llu", n);
    return strdup(b);
  }
  if (PN_IS_BIG(v)) {
    PN s = potion_big_string(P, v, base);
    if (PN_IS_STR(s)) { char *d = strdup(PN_STR_PTR(s)); PN_TOUCH(s); if (upper && base == 16) for (char *p = d; *p; p++) *p = (char)toupper((unsigned char)*p); return d; }
  }
  snprintf(b, sizeof b, "%d", (int)p6c_dbl(v));
  return strdup(b);
}
/* flags: 1 '+', 2 ' ', 4 '-', 8 '0', 16 '#'. kind: 0 %d %i, 1 %u, 2 %o %x %X, 3 %b %B. Rakudo's rules
 * (cross-checked): '+' / ' ' apply to %d and %b only, an empty %b (%.0b of 0) gets no sign and no
 * prefix; '#' puts 0 / 0x / 0X before the sign of %o %x %X (0x-40) but 0b after it (-0b100), octal
 * only when the digits do not start with 0, the others for a nonzero value; a precision turns '0' off */
static void p6c_fmt_int(Potion *P, p6c_sb *sb, PN v, int flags, int width, int prec, int hprec, int base, int kind, int upper) {
  int neg = 0;
  PN abs;
  if (kind != 1) {
    if (PN_IS_INT(v)) neg = PN_INT(v) < 0;
    else if (PN_IS_BIG(v)) neg = potion_big_cmp(v, PN_NUM(0)) < 0;
  }
  if (PN_IS_INT(v)) abs = neg ? PN_NUM(-(long)PN_INT(v)) : v;
  else if (PN_IS_BIG(v)) abs = neg ? potion_big_neg(P, v) : v;
  else abs = v;
  char *digits = p6c_abs_digits(P, abs, base, upper);
  int dlen = (int)strlen(digits), zeros = 0;
  if (hprec && prec == 0 && p6c_is_zero_int(P, v)) { digits[0] = 0; dlen = 0; }
  const char *sign = "";
  if (dlen || kind == 0) { /* %.0d of 0 keeps a '+' / ' ' sign, %.0b of 0 is empty */
    if (neg) sign = "-";
    else if ((kind == 0 || kind == 3) && (flags & 1)) sign = "+";
    else if ((kind == 0 || kind == 3) && (flags & 2)) sign = " ";
  }
  /* the precision counts a '-' but not a '+' / ' ' (%+.3d of 4 is +004, of -4 is -04); %b counts no sign */
  int scount = neg && kind != 3 ? 1 : 0;
  if (hprec && scount + dlen < prec) zeros = prec - scount - dlen;
  const char *pfx = "";
  if ((flags & 16) && dlen) {
    if (base == 8) { if (zeros == 0 && digits[0] != '0') pfx = "0"; }
    else if (!p6c_is_zero_int(P, v)) pfx = base == 16 ? (upper ? "0X" : "0x") : base == 2 ? (upper ? "0B" : "0b") : "";
  }
  int used = (int)strlen(sign) + (int)strlen(pfx) + zeros + dlen;
  int padlen = width > used ? width - used : 0;
  int zpad = (flags & 8) && !hprec && !(flags & 4);
  if (!(flags & 4) && !zpad) p6c_sb_spaces(sb, padlen);
  if (zpad && kind == 2) p6c_sb_zeros(sb, padlen); /* %#08x of 4 is 000000x4: the whole text is zero padded */
  if (kind == 2) { /* %.3x of -4 is 0-4: the precision pads the signed text too */
    p6c_sb_adds(sb, pfx); p6c_sb_zeros(sb, zeros); p6c_sb_adds(sb, sign);
  } else {
    p6c_sb_adds(sb, sign); p6c_sb_adds(sb, pfx);
    if (zpad) p6c_sb_zeros(sb, padlen); /* %08d of -4 is -0000004 */
    p6c_sb_zeros(sb, zeros);
  }
  p6c_sb_add(sb, digits, (size_t)dlen);
  if (flags & 4) p6c_sb_spaces(sb, padlen);
  free(digits);
}
static PN p6c_f_zprintf(Potion *P, PN cl, PN self, PN format, PN a, PN b, PN c, PN d, PN e, PN f, PN g) {
  (void)cl; (void)self;
  if (!PN_IS_STR(format)) return PN_NIL;
  size_t flen = PN_STR_LEN(format);
  char *fmt = malloc(flen + 1);
  memcpy(fmt, PN_STR_PTR(format), flen); fmt[flen] = 0; /* C copy: safe across the allocations below */
  PN argv[7] = { a, b, c, d, e, f, g };
  int nargs = 0;
  for (int i = 0; i < 7; i++) { if (argv[i] == PN_NIL || argv[i] == PN_P5NOARG) break; argv[nargs++] = argv[i]; }
  int ai = 0;
  p6c_sb sb; p6c_sb_init(&sb);
  size_t i = 0;
  while (i < flen) {
    if (fmt[i] != '%') { p6c_sb_add(&sb, &fmt[i], 1); i++; continue; }
    size_t spec_start = i;
    i++;
    int flags = 0;
    while (i < flen && (fmt[i] == '-' || fmt[i] == '0' || fmt[i] == ' ' || fmt[i] == '+' || fmt[i] == '#')) {
      if (fmt[i] == '-') flags |= 4; else if (fmt[i] == '0') flags |= 8; else if (fmt[i] == ' ') flags |= 2; else if (fmt[i] == '#') flags |= 16; else flags |= 1;
      i++;
    }
    int width = 0;
    if (i < flen && fmt[i] == '*') { if (ai < nargs) width = (int)p6c_dbl(argv[ai++]); i++; }
    else while (i < flen && fmt[i] >= '0' && fmt[i] <= '9') { width = width * 10 + (fmt[i] - '0'); i++; }
    int prec = 0, hprec = 0;
    if (i < flen && fmt[i] == '.') {
      i++; hprec = 1;
      if (i < flen && fmt[i] == '*') { if (ai < nargs) prec = (int)p6c_dbl(argv[ai++]); i++; }
      else while (i < flen && fmt[i] >= '0' && fmt[i] <= '9') { prec = prec * 10 + (fmt[i] - '0'); i++; }
    }
    while (i < flen && (fmt[i] == 'h' || fmt[i] == 'l' || fmt[i] == 'z' || fmt[i] == 'j' || fmt[i] == 't')) i++;
    if (i >= flen) { p6c_sb_add(&sb, &fmt[spec_start], flen - spec_start); break; }
    char conv = fmt[i]; i++;
    if (conv == '%') { p6c_sb_adds(&sb, "%"); continue; }
    PN v = (ai < nargs) ? argv[ai++] : PN_NIL;
    if (conv == 'd' || conv == 'i') p6c_fmt_int(P, &sb, v, flags, width, prec, hprec, 10, 0, 0);
    else if (conv == 'u' || conv == 'o' || conv == 'x' || conv == 'X' || conv == 'b' || conv == 'B')
      p6c_fmt_int(P, &sb, v, flags, width, prec, hprec, conv == 'o' ? 8 : (conv == 'x' || conv == 'X') ? 16 : (conv == 'b' || conv == 'B') ? 2 : 10,
                  conv == 'u' ? 1 : (conv == 'b' || conv == 'B') ? 3 : 2, conv == 'X' || conv == 'B');
    else if (conv == 's' || conv == 'c') {
      /* width and precision count characters (UTF-8), the '0' flag pads with zeros unless a precision is given (raku) */
      char cb[8];
      const char *sp;
      int sl, chars;
      if (conv == 'c') {
        long cc = (v == PN_NIL) ? 0 : PN_IS_STR(v) ? (long)(unsigned char)PN_STR_PTR(v)[0] : (long)p6c_dbl(v);
        sl = p6c_utf8_enc((unsigned long)cc, cb);
        sp = cb; chars = 1;
      } else {
        PN s = (v == PN_NIL) ? PN_NIL : p6c_str(P, v);
        sl = (s == PN_NIL || !PN_IS_STR(s)) ? 0 : (int)PN_STR_LEN(s);
        sp = (sl > 0) ? PN_STR_PTR(s) : "";
        chars = p6c_utf8_chars(sp, sl);
        if (hprec && chars > prec) { sl = p6c_utf8_prefix(sp, sl, prec); chars = prec; }
      }
      int pad = (width > chars) ? width - chars : 0;
      if (flags & 4) { p6c_sb_add(&sb, sp, (size_t)sl); p6c_sb_spaces(&sb, pad); }
      else if ((flags & 8) && !hprec) { p6c_sb_zeros(&sb, pad); p6c_sb_add(&sb, sp, (size_t)sl); }
      else { p6c_sb_spaces(&sb, pad); p6c_sb_add(&sb, sp, (size_t)sl); }
    }
    else if (conv == 'f' || conv == 'F' || conv == 'g' || conv == 'G' || conv == 'e' || conv == 'E') {
      /* rebuilt from the parsed parts: raku ignores '#' for floats (%#.0f of 0 is 0, not 0.) and a
       * '*' width / precision comes from the arguments. With both '-' and '0' the '0' wins; without a
       * sign rakudo then pads one zero less in front and appends a 0 (%-08.2f of 1 is 0001.000; the
       * roast data calls it bogus but pins it) */
      char spec[64];
      double dv = (v == PN_NIL) ? 0.0 : p6c_dbl(v);
      int zeroleft = (flags & 4) && (flags & 8), shift = 0;
      if (zeroleft) flags &= ~4;
      if (zeroleft && !(flags & 3) && !(dv < 0) && width > 0) {
        snprintf(spec, sizeof spec, "%%%s%.0d%c", hprec ? "." : "", prec, conv);
        if (snprintf(NULL, 0, spec, dv) < width) { shift = 1; width--; }
      }
      snprintf(spec, sizeof spec, "%%%s%s%s%s%.0d%s%.0d%c", (flags & 4) ? "-" : "", (flags & 1) ? "+" : "",
               (flags & 2) ? " " : "", (flags & 8) ? "0" : "", width, hprec ? "." : "", prec, conv);
      int need = snprintf(NULL, 0, spec, dv);
      char *buf = malloc((size_t)need + 1);
      snprintf(buf, (size_t)need + 1, spec, dv);
      p6c_sb_add(&sb, buf, (size_t)need);
      if (shift) p6c_sb_add(&sb, "0", 1);
      free(buf);
    }
    else { /* unknown conversion: copy the spec literally */
      p6c_sb_add(&sb, &fmt[spec_start], i - spec_start);
    }
  }
  free(fmt);
  PN res = potion_str2(P, sb.b, sb.n); /* %c of 0 is a NUL inside the string */
  free(sb.b);
  return res;
}

static void p6c_init(Potion *P) {
  PN nv[4] = { PN_VTABLE(PN_TNUMBER), PN_VTABLE(PN_TINTEGER), PN_VTABLE(PN_TDOUBLE), PN_VTABLE(PN_TSTRING) };
  PN av[4] = { nv[0], nv[1], nv[2], PN_VTABLE(PN_TBIGINT) };
  int i;
  for (i = 0; i < 4; i++) { /* raku arithmetic overrides the p5 ones (libp6 loads only in p6 mode) */
    potion_method(av[i], "+", p6c_add, "value=o");
    potion_method(av[i], "-", p6c_sub, "value=o");
    potion_method(av[i], "*", p6c_mul, "value=o");
    potion_method(av[i], "**", p6c_pow, "value=o");
    potion_method(av[i], "%", p6c_mod, "value=o");
  }
  { /* an object with a Numeric or Bridge method: the methods and operators of its number */
    static const char *m[] = { "+", "-", "*", "/", "%", "**", "sqrt", "exp", "log", "log10", "log2", "sin", "cos", "tan", "asin", "acos", "atan", "sinh", "cosh", "tanh", "asinh", "acosh", "atanh", "sec", "cosec", "cotan",
      "sech", "cosech", "cotanh", "asec", "acosec", "acotan", "asech", "acosech", "acotanh", "abs", "floor", "ceiling", "round", "truncate", "sign", "succ", "pred", "cis", "unpolar", "polar", "roots", "Complex",
      "atan2", "rand", "conj", "re", "im", "reals", "isNaN", "Int", "Num", "Rat", "FatRat", "chr", "base", 0 };
    int k;
    for (k = 0; m[k]; k++) {
      PN c = potion_closure_new(P, (PN_F)p6c_cool, potion_sig(P, "|a=o,b=o"), 1);
      PN_CLOSURE(c)->data[0] = potion_str(P, m[k]);
      PN_TOUCH(c);
      potion_def_method(P, PN_NIL, PN_VTABLE(PN_TOBJECT), potion_str(P, m[k]), c);
      if (k >= 6 && strcmp(m[k], "succ") && strcmp(m[k], "pred") && strcmp(m[k], "Int") && strcmp(m[k], "Num") && strcmp(m[k], "chr")) /* "0.5".sin */
        potion_def_method(P, PN_NIL, nv[3], potion_str(P, m[k]), c);
      else if (k < 6 && k != 4) { static const PN_F f[] = { (PN_F)p6c_add, (PN_F)p6c_sub, (PN_F)p6c_mul, 0, 0, (PN_F)p6c_pow }; if (f[k]) potion_method(nv[3], m[k], f[k], "value=o"); }
    } }
  { PN vt0[2] = { PN_VTABLE(PN_TNIL), PN_VTABLE(PN_TBOOLEAN) }; /* an undefined value is 0 */
    for (i = 0; i < 2; i++) { potion_method(vt0[i], "+", p6c_add0, "value=o"); potion_method(vt0[i], "-", p6c_sub0, "value=o"); potion_method(vt0[i], "*", p6c_mul0, "value=o"); } }
  for (i = 0; i < 4; i++) { potion_method(nv[i], "Rat", p6c_rat, 0); potion_method(nv[i], "FatRat", p6c_rat, 0); potion_method(nv[i], "Bridge", p6c_rat, 0); potion_method(nv[i], "atan2", p6c_atan2_, "|b=o"); }
  for (i = 0; i < 3; i++) {
    potion_method(nv[i], "succ", p6c_succ, 0);
    potion_method(nv[i], "pred", p6c_pred, 0);
    potion_method(nv[i], "abs", p6c_abs, 0);
    potion_method(nv[i], "floor", p6c_floor, 0);
    potion_method(nv[i], "ceiling", p6c_ceiling, 0);
    potion_method(nv[i], "round", p6c_round, 0);
    potion_method(nv[i], "truncate", p6c_truncate, 0);
    potion_method(nv[i], "sqrt", p6c_sqrt_, 0);
    potion_method(nv[i], "exp", p6c_expb, "|b=o");
    potion_method(nv[i], "log", p6c_logb, "|b=o");
    potion_method(nv[i], "sin", p6c_sin_, 0);
    potion_method(nv[i], "cos", p6c_cos_, 0);
    potion_method(nv[i], "tan", p6c_tan_, 0);
    potion_method(nv[i], "asin", p6c_asin_, 0);
    potion_method(nv[i], "acos", p6c_acos_, 0);
    potion_method(nv[i], "atan", p6c_atan_, 0);
    potion_method(nv[i], "sinh", p6c_sinh_, 0);
    potion_method(nv[i], "cosh", p6c_cosh_, 0);
    potion_method(nv[i], "tanh", p6c_tanh_, 0);
    potion_method(nv[i], "asinh", p6c_asinh_, 0);
    potion_method(nv[i], "acosh", p6c_acosh_, 0);
    potion_method(nv[i], "atanh", p6c_atanh_, 0);
    potion_method(nv[i], "log10", p6c_log10_, 0);
    potion_method(nv[i], "sech", p6c_sech_, 0);
    potion_method(nv[i], "cosech", p6c_cosech_, 0);
    potion_method(nv[i], "cotanh", p6c_cotanh_, 0);
    potion_method(nv[i], "asec", p6c_asec_, 0);
    potion_method(nv[i], "acosec", p6c_acosec_, 0);
    potion_method(nv[i], "acotan", p6c_acotan_, 0);
    potion_method(nv[i], "asech", p6c_asech_, 0);
    potion_method(nv[i], "acosech", p6c_acosech_, 0);
    potion_method(nv[i], "acotanh", p6c_acotanh_, 0);
    potion_method(nv[i], "rand", p6c_rand_, 0);
    potion_method(nv[i], "log2", p6c_log2_, 0);
    potion_method(nv[i], "cotan", p6c_cotan_, 0);
    potion_method(nv[i], "sec", p6c_sec_, 0);
    potion_method(nv[i], "cosec", p6c_cosec_, 0);
    potion_method(nv[i], "sign", p6c_sign, 0);
    potion_method(nv[i], "gcd", p6c_gcd_, "o=o");
    potion_method(nv[i], "lcm", p6c_lcm_, "o=o");
    potion_method(nv[i], "chr", p6c_chr_, 0);
    potion_method(nv[i], "is-prime", p6c_is_prime, 0);
  }
  { PN sv = nv[3];
    potion_method(sv, "substr", p6c_substr, "from=o|len=o");
    potion_method(sv, "ucfirst", p6c_ucfirst, 0);
    potion_method(sv, "lcfirst", p6c_lcfirst, 0);
    potion_method(sv, "trim", p6c_trim, 0);
    potion_method(sv, "trim-leading", p6c_trim_leading, 0);
    potion_method(sv, "trim-trailing", p6c_trim_trailing, 0);
    potion_method(sv, "ord", p6c_ord_, 0);
    potion_method(sv, "ords", p6c_ords, 0);
    potion_method(sv, "split", p6c_split, "sep=o|limit=o");
    potion_method(sv, "lines", p6c_lines, "n=o");
    potion_method(sv, "chop", p6c_chop, 0);
    potion_method(sv, "chomp", p6c_chomp, 0);
    potion_method(sv, "succ", p6c_str_succ, 0);
    potion_method(sv, "pred", p6c_str_pred, 0);
  }
  { PN tv = PN_VTABLE(PN_TTUPLE);
    potion_method(tv, "join", p6c_join, "|sep=o");
    potion_method(tv, "tail", p6c_tail, "|n=o");
    potion_method(tv, "head", p6c_head, "|n=o");
    potion_method(tv, "skip", p6c_skip, "|n=o");
    potion_method(tv, "last", p6c_last, 0);
    potion_method(tv, "rotate", p6c_rotate, "|n=o");
    potion_method(tv, "reduce", p6c_reduce, "block=o");
    potion_method(tv, "reverse", p6c_list_reverse, 0);
    potion_method(tv, "sort", p6c_sort, "|block=o");
    potion_method(tv, "item", p6c_list_item, 0);
    potion_method(tv, "list", p6c_list_item, 0);
    potion_method(tv, "Bool", p6c_list_bool, 0);
    potion_method(tv, "pairs", p6c_list_pairs, 0);
    potion_method(tv, "kv", p6c_list_kv, 0);
  }
  potion_method(PN_VTABLE(PN_TTABLE), "elems", p6c_tbl_elems, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "kv", p6c_tbl_kv, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "pairs", p6c_tbl_pairs, 0);
  { static const char *lm[] = { "sort", "map", "grep", "first", NULL }; /* %h.map({ .key }): the list method over the pairs */
    int k;
    for (k = 0; lm[k]; k++) {
      PN c = potion_closure_new(P, (PN_F)p6c_tbl_list, potion_sig(P, "|a=o,b=o"), 1);
      PN_CLOSURE(c)->data[0] = potion_str(P, lm[k]);
      PN_TOUCH(c);
      potion_def_method(P, PN_NIL, PN_VTABLE(PN_TTABLE), potion_str(P, lm[k]), c);
    } }
  potion_method(P->lobby, "defined", p6c_f_defined, "a=o");
  potion_method(P->lobby, "lines", p6c_f_lines, "a=o,n=o");
  potion_method(P->lobby, "abs", p6c_f_abs, "a=o");
  potion_method(P->lobby, "floor", p6c_f_floor, "a=o");
  potion_method(P->lobby, "ceiling", p6c_f_ceiling, "a=o");
  potion_method(P->lobby, "round", p6c_f_round, "a=o");
  potion_method(P->lobby, "chr", p6c_f_chr, "a=o");
  potion_method(P->lobby, "ord", p6c_f_ord, "a=o");
  potion_method(P->lobby, "ords", p6c_f_ords, "a=o");
  potion_method(P->lobby, "ucfirst", p6c_f_ucfirst, "a=o");
  potion_method(P->lobby, "lcfirst", p6c_f_lcfirst, "a=o");
  potion_method(P->lobby, "chars", p6c_f_chars, "a=o");
  potion_method(P->lobby, "substr", p6c_f_substr, "a=o,from=o|len=o");
  potion_method(P->lobby, "join", p6c_f_join, "sep=o|a=o,b=o,c=o,d=o,e=o");
  potion_method(P->lobby, "p6_imin", p6_imin, "a=o,b=o");
  potion_method(P->lobby, "p6_imax", p6_imax, "a=o,b=o");
  potion_method(P->lobby, "min", p6c_f_min, "a=o|b=o,c=o");
  potion_method(P->lobby, "max", p6c_f_max, "a=o|b=o,c=o");
  potion_method(P->lobby, "gcd", p6c_f_gcd, "a=o,b=o");
  potion_method(P->lobby, "lcm", p6c_f_lcm, "a=o,b=o");
  potion_method(P->lobby, "sqrt", p6c_f_sqrt, "a=o");
  potion_method(P->lobby, "exp", p6c_f_exp, "a=o|b=o");
  potion_method(P->lobby, "log", p6c_f_log, "a=o|b=o");
  potion_method(P->lobby, "sin", p6c_f_sin, "a=o");
  potion_method(P->lobby, "tan", p6c_f_tan, "a=o");
  potion_method(P->lobby, "asin", p6c_f_asin, "a=o");
  potion_method(P->lobby, "acos", p6c_f_acos, "a=o");
  potion_method(P->lobby, "atan", p6c_f_atan, "a=o");
  potion_method(P->lobby, "sinh", p6c_f_sinh, "a=o");
  potion_method(P->lobby, "cosh", p6c_f_cosh, "a=o");
  potion_method(P->lobby, "tanh", p6c_f_tanh, "a=o");
  potion_method(P->lobby, "asinh", p6c_f_asinh, "a=o");
  potion_method(P->lobby, "acosh", p6c_f_acosh, "a=o");
  potion_method(P->lobby, "atanh", p6c_f_atanh, "a=o");
  potion_method(P->lobby, "log10", p6c_f_log10, "a=o");
  potion_method(P->lobby, "log2", p6c_f_log2, "a=o");
  potion_method(P->lobby, "cotan", p6c_f_cotan, "a=o");
  potion_method(P->lobby, "sec", p6c_f_sec, "a=o");
  potion_method(P->lobby, "sech", p6c_f_sech, "a=o");
  potion_method(P->lobby, "cosech", p6c_f_cosech, "a=o");
  potion_method(P->lobby, "cotanh", p6c_f_cotanh, "a=o");
  potion_method(P->lobby, "asec", p6c_f_asec, "a=o");
  potion_method(P->lobby, "acosec", p6c_f_acosec, "a=o");
  potion_method(P->lobby, "acotan", p6c_f_acotan, "a=o");
  potion_method(P->lobby, "asech", p6c_f_asech, "a=o");
  potion_method(P->lobby, "acosech", p6c_f_acosech, "a=o");
  potion_method(P->lobby, "acotanh", p6c_f_acotanh, "a=o");
  potion_method(P->lobby, "cosec", p6c_f_cosec, "a=o");
  potion_method(P->lobby, "atan2", p6c_f_atan2, "a=o|b=o");
  potion_method(P->lobby, "truncate", p6c_f_truncate, "a=o");
  potion_method(P->lobby, "cos", p6c_f_cos, "a=o");
  potion_method(P->lobby, "reverse", p6c_f_reverse, "a=o");
  /* zprintf (roast name) and sprintf (current Raku name) are the same native */
  potion_method(P->lobby, "zprintf", p6c_f_zprintf, "format=o|a=o,b=o,c=o,d=o,e=o,f=o,g=o");
  potion_method(P->lobby, "sprintf", p6c_f_zprintf, "format=o|a=o,b=o,c=o,d=o,e=o,f=o,g=o");
  potion_method(P->lobby, "time", p6c_f_time, 0);
  potion_method(P->lobby, "rand", p6c_f_rand, 0);
}
