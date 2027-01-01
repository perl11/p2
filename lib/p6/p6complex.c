/* p6complex.c - Raku Complex numbers (included by libp6.c)
 *
 * A Complex is an object of the class p6x_vt with two ivars, the real and the imaginary part (Nums). The methods + - * / **
 * of the numbers and strings (p6core.c) come here when the other operand is one; the functions of one number (sqrt, sin ..)
 * through P6C_NUM1. */
#include <complex.h>
static PN p6x_vt;
typedef double complex p6x;

static int p6x_is(Potion *P, PN v) { return p6x_vt && PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER && PN_TYPE(v) == potion_class_type(P, p6x_vt); }
static double p6x_re(PN v) { return PN_DBL(((struct PNObject *)potion_fwd(v))->ivars[0]); }
static double p6x_im(PN v) { return PN_DBL(((struct PNObject *)potion_fwd(v))->ivars[1]); }
static PN p6x_num(Potion *P, double d) { return p6c_num(P, d); }
static PN p6x_mk(Potion *P, double re, double im) {
  PN a = p6x_num(P, re), b = p6x_num(P, im), o = potion_object_new(P, PN_NIL, p6x_vt); /* (nothing allocates between the stores and PN_TOUCH) */
  ((struct PNObject *)potion_fwd(o))->ivars[0] = a;
  ((struct PNObject *)potion_fwd(o))->ivars[1] = b;
  PN_TOUCH(o);
  return o;
}
static PN p6x_new(Potion *P, p6x z) { return p6x_mk(P, creal(z), cimag(z)); }
static p6x p6x_c(double re, double im) { double complex z; double *p = (double *)&z; p[0] = re; p[1] = im; return z; }
/* "1+2i", "-3.5i", "1e3-Inf\i" */
static int p6x_parse(const char *s, double *re, double *im) {
  char *e;
  double a, b;
  while (isspace((unsigned char)*s)) s++;
  a = strtod(s, &e);
  if (e == s) return 0;
  *re = a; *im = 0;
  if (*e == '\\') e++;
  if (*e == 'i') { *im = a; *re = 0; e++; }
  else if (*e == '+' || *e == '-') {
    s = e; b = strtod(s, &e);
    if (e == s) return 0;
    if (*e == '\\') e++;
    if (*e != 'i') return 0;
    *im = b; e++;
  }
  while (isspace((unsigned char)*e)) e++;
  return !*e;
}
static p6x p6x_get(Potion *P, PN v) {
  double a, b;
  if (p6x_is(P, v)) return p6x_c(p6x_re(v), p6x_im(v));
  if (PN_IS_STR(v) && p6x_parse(PN_STR_PTR(v), &a, &b)) return p6x_c(a, b);
  return p6x_c(p6c_dbl(v), 0);
}
static p6x p6x_divc(p6x a, p6x b) { /* by a real number each part, like Raku */
  if (cimag(b) == 0) return p6x_c(creal(a) / creal(b), cimag(a) / creal(b));
  return a / b;
}
static p6x p6x_powc(p6x a, p6x b) {
  if (a == 0) return b == 0 ? 1 : 0;
  if (cimag(a) == 0 && cimag(b) == 0 && creal(a) > 0) return pow(creal(a), creal(b));
  if (cimag(b) == 0 && creal(b) == 1) return a;
  if (cimag(b) == 0 && creal(b) == 0) return 1;
  return cexp(b * clog(a));
}
static PN p6x_op(Potion *P, char op, PN a, PN b) {
  p6x x = p6x_get(P, a), y = p6x_get(P, b);
  if (op == '/' && y == 0) return p6_die(P, PN_NIL, PN_NIL, PN_STR("Attempt to divide by zero when coercing Complex to Str"));
  return p6x_new(P, op == '+' ? x + y : op == '-' ? p6x_c(creal(x) - creal(y), cimag(x) - cimag(y)) : op == '*' ? x * y : op == '/' ? p6x_divc(x, y) : p6x_powc(x, y));
}
static PN p6x_add(Potion *P, PN cl, PN self, PN o) { return p6x_op(P, '+', self, o); }
static PN p6x_sub(Potion *P, PN cl, PN self, PN o) { return p6x_op(P, '-', self, o); }
static PN p6x_mul(Potion *P, PN cl, PN self, PN o) { return p6x_op(P, '*', self, o); }
static PN p6x_div(Potion *P, PN cl, PN self, PN o) { return p6x_op(P, '/', self, o); }
static PN p6x_pow(Potion *P, PN cl, PN self, PN o) { return p6x_op(P, '^', self, o); }
static PN p6x_mod(Potion *P, PN cl, PN self, PN o) { return p6_die(P, cl, self, PN_STR("Cannot use % with a Complex number")); }

/* the functions of one number, by the name of the native: p6c_sin_ .. */
static PN p6x_math(Potion *P, const char *nm, PN v) {
  static const struct { const char *n; p6x (*f)(p6x); } t[] = {
    { "sqrt", csqrt }, { "exp", cexp }, { "sin", csin }, { "cos", ccos }, { "tan", ctan }, { "asin", casin }, { "acos", cacos }, { "atan", catan },
    { "sinh", csinh }, { "cosh", ccosh }, { "tanh", ctanh }, { "asinh", casinh }, { "acosh", cacosh }, { "atanh", catanh }, { "log", clog }, { 0, 0 } };
  p6x z = p6x_get(P, v), r;
  char b[24];
  size_t n;
  int i;
  if (!strncmp(nm, "p6c_", 4)) nm += 4;
  snprintf(b, sizeof b, "%s", nm);
  n = strlen(b);
  if (n && b[n - 1] == '_') b[n - 1] = 0;
  for (i = 0; t[i].n; i++) if (!strcmp(t[i].n, b)) return p6x_new(P, t[i].f(z));
  if (!strcmp(b, "floor")) return p6x_mk(P, floor(creal(z)), floor(cimag(z)));
  if (!strcmp(b, "ceiling")) return p6x_mk(P, ceil(creal(z)), ceil(cimag(z)));
  if (!strcmp(b, "round")) return p6x_mk(P, floor(creal(z) + 0.5), floor(cimag(z) + 0.5));
  if (!strcmp(b, "truncate")) return p6x_mk(P, trunc(creal(z)), trunc(cimag(z)));
  if (!strcmp(b, "succ")) return p6x_new(P, z + 1);
  if (!strcmp(b, "pred")) return p6x_new(P, z - 1);
  r = !strcmp(b, "log10") ? clog(z) / log(10) : !strcmp(b, "log2") ? clog(z) / log(2) : !strcmp(b, "sec") ? 1 / ccos(z) : !strcmp(b, "cosec") ? 1 / csin(z)
    : !strcmp(b, "cotan") ? ccos(z) / csin(z) : !strcmp(b, "sech") ? 1 / ccosh(z) : !strcmp(b, "cosech") ? 1 / csinh(z) : !strcmp(b, "cotanh") ? 1 / ctanh(z)
    : !strcmp(b, "asec") ? cacos(1 / z) : !strcmp(b, "acosec") ? casin(1 / z) : !strcmp(b, "acotan") ? catan(1 / z) : !strcmp(b, "asech") ? cacosh(1 / z)
    : !strcmp(b, "acosech") ? casinh(1 / z) : !strcmp(b, "acotanh") ? catanh(1 / z) : p6x_c(NAN, 0);
  if (isnan(creal(r)) && !isnan(creal(z))) {
    char m[80];
    snprintf(m, sizeof m, "Cannot use %s with a Complex number", b);
    return p6_die(P, PN_NIL, PN_NIL, potion_str(P, m));
  }
  return p6x_new(P, r);
}
#define P6X_METH(n) static PN p6x_m_##n(Potion *P, PN cl, PN self) { return p6x_math(P, #n, self); }
P6X_METH(sqrt) P6X_METH(sin) P6X_METH(cos) P6X_METH(tan) P6X_METH(asin) P6X_METH(acos) P6X_METH(atan) P6X_METH(sinh) P6X_METH(cosh) P6X_METH(tanh)
P6X_METH(asinh) P6X_METH(acosh) P6X_METH(atanh) P6X_METH(log10) P6X_METH(log2) P6X_METH(sec) P6X_METH(cosec) P6X_METH(cotan) P6X_METH(sech) P6X_METH(cosech) P6X_METH(cotanh)
P6X_METH(asec) P6X_METH(acosec) P6X_METH(acotan) P6X_METH(asech) P6X_METH(acosech) P6X_METH(acotanh) P6X_METH(floor) P6X_METH(ceiling) P6X_METH(truncate) P6X_METH(succ) P6X_METH(pred)

/* the Str of a part: 15 digits, Inf and NaN by name */
static void p6x_part(Potion *P, double d, char *b, size_t n) { PN s = p6c_str(P, p6c_num(P, d)); snprintf(b, n, "%s%s", d == 0 && signbit(d) ? "-" : "", PN_STR_PTR(s)); }
static PN p6x_str(Potion *P, PN cl, PN self) {
  char a[40], b[40], r[100];
  double im = p6x_im(self);
  p6x_part(P, p6x_re(self), a, sizeof a); p6x_part(P, p6x_im(self), b, sizeof b);
  if (a[0] == '-' && a[1] == '0' && !a[2]) memcpy(a, "0", 2);
  snprintf(r, sizeof r, "%s%s%s%si", a, b[0] == '-' ? "" : "+", b, isfinite(im) ? "" : "\\");
  return potion_str(P, r);
}
static PN p6x_raku(Potion *P, PN cl, PN self) {
  char r[120];
  snprintf(r, sizeof r, "<%s>", PN_STR_PTR(p6x_str(P, cl, self)));
  return potion_str(P, r);
}
static PN p6x_m_re(Potion *P, PN cl, PN self) { return ((struct PNObject *)potion_fwd(self))->ivars[0]; }
static PN p6x_m_im(Potion *P, PN cl, PN self) { return ((struct PNObject *)potion_fwd(self))->ivars[1]; }
static PN p6x_m_abs(Potion *P, PN cl, PN self) { return p6c_num(P, hypot(p6x_re(self), p6x_im(self))); }
static PN p6x_m_conj(Potion *P, PN cl, PN self) { return p6x_mk(P, p6x_re(self), -p6x_im(self)); }
static PN p6x_m_self(Potion *P, PN cl, PN self) { return self; }
static PN p6x_m_bool(Potion *P, PN cl, PN self) { return PN_BOOL(p6x_re(self) != 0 || p6x_im(self) != 0); }
static PN p6x_m_reals(Potion *P, PN cl, PN self) { PN r = PN_TUP(p6x_m_re(P, cl, self)); return PN_PUSH(r, p6x_m_im(P, cl, self)); }
static PN p6x_m_isnan(Potion *P, PN cl, PN self) { return PN_BOOL(isnan(p6x_re(self)) || isnan(p6x_im(self))); }
/* polar: (abs, arg) of any number */
static PN p6x_polar(Potion *P, PN cl, PN self) { p6x z = p6x_get(P, self); PN r = PN_TUP(p6c_num(P, cabs(z))), a = p6c_num(P, carg(z)); return PN_PUSH(r, a); }
static PN p6x_unpolar(Potion *P, PN cl, PN self, PN a) { double r = p6c_dbl(self), t = p6c_dbl(a); return p6x_mk(P, r * cos(t), r * sin(t)); }
static PN p6x_cis(Potion *P, PN cl, PN self) { double t = p6c_dbl(self); return p6x_mk(P, cos(t), sin(t)); }
/* the N N-th roots of a number */
static PN p6x_roots(Potion *P, PN cl, PN self, PN n) {
  long k = (long)p6c_dbl(n), i;
  p6x z = p6x_get(P, self);
  double m, t;
  PN out = PN_TUP0();
  if (k <= 0) return PN_TUP(potion_double(P, NAN));
  if (isnan(creal(z)) || isnan(cimag(z))) { for (i = 0; i < k; i++) { PN v = potion_double(P, NAN); out = PN_PUSH(out, v); } return out; }
  if (isinf(creal(z)) || isinf(cimag(z))) { for (i = 0; i < k; i++) { PN v = potion_double(P, cimag(z) == 0 && creal(z) > 0 ? HUGE_VAL : NAN); out = PN_PUSH(out, v); } return out; }
  m = pow(cabs(z), 1.0 / (double)k); t = carg(z);
  for (i = 0; i < k; i++) { double a = (t + 2 * M_PI * (double)i) / (double)k; PN v = p6x_mk(P, m * cos(a), m * sin(a)); out = PN_PUSH(out, v); }
  return out;
}
/* a real number of it: only without an imaginary part */
static PN p6x_m_real(Potion *P, PN cl, PN self) {
  char b[200];
  if (fabs(p6x_im(self)) <= 1e-15 * fmax(fabs(p6x_re(self)), 1)) return p6x_m_re(P, cl, self);
  snprintf(b, sizeof b, "Cannot convert %s to Num: imaginary part not zero", PN_STR_PTR(p6x_str(P, cl, self)));
  return p6_die(P, cl, self, potion_str(P, b));
}
static PN p6x_m_num(Potion *P, PN cl, PN self) { PN r = p6x_m_real(P, cl, self); return potion_double(P, p6c_dbl(r)); }
static PN p6x_m_int(Potion *P, PN cl, PN self) { PN r = p6x_m_real(P, cl, self); return p6c_num(P, trunc(p6c_dbl(r))); }
static PN p6x_m_round(Potion *P, PN cl, PN self, PN s) {
  double u = s == PN_NIL || s == PN_P5NOARG ? 1 : p6c_dbl(s);
  return p6x_mk(P, floor(p6x_re(self) / u + 0.5) * u, floor(p6x_im(self) / u + 0.5) * u);
}
/* log(Z, BASE), exp(Z, BASE) */
static PN p6x_logb(Potion *P, PN cl, PN self, PN b) {
  p6x z = p6x_get(P, self);
  if (b == PN_NIL || b == PN_P5NOARG) return p6x_new(P, clog(z));
  return p6x_new(P, clog(z) / clog(p6x_get(P, b)));
}
static PN p6x_expb(Potion *P, PN cl, PN self, PN b) { return b == PN_NIL || b == PN_P5NOARG ? p6x_new(P, cexp(p6x_get(P, self))) : p6x_new(P, p6x_powc(p6x_get(P, b), p6x_get(P, self))); }
static PN p6x_complex(Potion *P, PN cl, PN self) { /* 3.Complex, "1+2i".Complex */
  double a, b;
  if (p6x_is(P, self)) return self;
  if (PN_IS_STR(self) && !p6x_parse(PN_STR_PTR(self), &a, &b)) return p6_die(P, cl, self, PN_STR("Cannot convert string to number"));
  return p6x_new(P, p6x_get(P, self));
}
static int p6x_eq(Potion *P, PN a, PN b) { p6x x = p6x_get(P, a), y = p6x_get(P, b); return creal(x) == creal(y) && cimag(x) == cimag(y); }
/* a ≅ b: within $*TOLERANCE (1e-15) of the larger one */
static PN p6x_approx(Potion *P, PN cl, PN self, PN a, PN b) {
  p6x x = p6x_get(P, p6_nv(P, a)), y = p6x_get(P, p6_nv(P, b));
  double m = fmax(cabs(x), cabs(y));
  if (x == y) return PN_TRUE;
  return PN_BOOL(x == 0 || y == 0 ? m <= 1e-15 : cabs(x - y) < 1e-15 * m);
}
static double p6x_dist(Potion *P, PN a, PN b, double *mag) { p6x x = p6x_get(P, a), y = p6x_get(P, b); *mag = cabs(y); return cabs(x - y); }
/* cmp: by the real part, then the imaginary one */
static PN p6x_m_cmp(Potion *P, PN cl, PN self, PN o) {
  p6x x, y;
  double d;
  if (!p6x_is(P, o) && !PN_IS_NUM(o)) return PN_NUM(-1);
  x = p6x_get(P, self); y = p6x_get(P, o);
  d = creal(x) != creal(y) ? creal(x) - creal(y) : cimag(x) - cimag(y);
  return PN_NUM(d < 0 ? -1 : d > 0);
}
/* the lobby natives: 2i, (EXPR)i, <1+2i> */
PN p6_complex(Potion *P, PN cl, PN self, PN re, PN im) { return p6x_mk(P, p6c_dbl(re), p6c_dbl(im)); }
static PN p6x_ipost(Potion *P, PN cl, PN self, PN v) {
  p6x z;
  if (!p6x_is(P, v)) return p6x_mk(P, 0, p6c_dbl(v));
  z = p6x_get(P, v);
  return p6x_mk(P, -cimag(z), creal(z));
}
static PN p6x_lit(Potion *P, PN cl, PN self, PN s) { return p6x_complex(P, cl, s); }
static PN p6x_f_cis(Potion *P, PN cl, PN self, PN a) { return p6x_cis(P, cl, a); }
static PN p6x_f_unpolar(Potion *P, PN cl, PN self, PN a, PN b) { return p6x_unpolar(P, cl, a, b); }
static PN p6x_f_polar(Potion *P, PN cl, PN self, PN a) { return p6x_polar(P, cl, a); }
static PN p6x_f_roots(Potion *P, PN cl, PN self, PN a, PN b) { return p6x_roots(P, cl, a, b); }

/* the / of numbers and strings: a Complex on the right */
static PN_F p6x_div0[4];
#define P6X_DIV(i) static PN p6x_ndiv##i(Potion *P, PN cl, PN self, PN o) { o = p6_nv(P, o); return p6x_is(P, o) ? p6x_op(P, '/', self, o) : p6x_div0[i](P, cl, self, o); }
P6X_DIV(0) P6X_DIV(1) P6X_DIV(2) P6X_DIV(3)

static void p6x_init(Potion *P) {
  static const struct { const char *n; PN_F f; const char *sig; } m[] = {
    { "+", (PN_F)p6x_add, "o=o" }, { "-", (PN_F)p6x_sub, "o=o" }, { "*", (PN_F)p6x_mul, "o=o" }, { "/", (PN_F)p6x_div, "o=o" }, { "**", (PN_F)p6x_pow, "o=o" }, { "%", (PN_F)p6x_mod, "o=o" },
    { "cmp", (PN_F)p6x_m_cmp, "o=o" }, { "string", (PN_F)p6x_str, 0 }, { "Str", (PN_F)p6x_str, 0 }, { "gist", (PN_F)p6x_str, 0 }, { "raku", (PN_F)p6x_raku, 0 }, { "perl", (PN_F)p6x_raku, 0 },
    { "re", (PN_F)p6x_m_re, 0 }, { "im", (PN_F)p6x_m_im, 0 }, { "abs", (PN_F)p6x_m_abs, 0 }, { "conj", (PN_F)p6x_m_conj, 0 }, { "reals", (PN_F)p6x_m_reals, 0 }, { "Bool", (PN_F)p6x_m_bool, 0 },
    { "Numeric", (PN_F)p6x_m_self, 0 }, { "Complex", (PN_F)p6x_m_self, 0 }, { "isNaN", (PN_F)p6x_m_isnan, 0 }, { "polar", (PN_F)p6x_polar, 0 }, { "roots", (PN_F)p6x_roots, "n=o" },
    { "Real", (PN_F)p6x_m_real, 0 }, { "Num", (PN_F)p6x_m_num, 0 }, { "Rat", (PN_F)p6x_m_real, 0 }, { "FatRat", (PN_F)p6x_m_real, 0 }, { "Int", (PN_F)p6x_m_int, 0 }, { "round", (PN_F)p6x_m_round, "|u=o" },
    { "log", (PN_F)p6x_logb, "|b=o" }, { "exp", (PN_F)p6x_expb, "|b=o" },
#define M(n) { #n, (PN_F)p6x_m_##n, 0 }
    M(sqrt), M(sin), M(cos), M(tan), M(asin), M(acos), M(atan), M(sinh), M(cosh), M(tanh), M(asinh), M(acosh), M(atanh), M(log10), M(log2), M(sec), M(cosec), M(cotan), M(sech), M(cosech), M(cotanh),
    M(asec), M(acosec), M(acotan), M(asech), M(acosech), M(acotanh), M(floor), M(ceiling), M(truncate), M(succ), M(pred),
#undef M
    { 0, 0, 0 } };
  PN nm, iv = PN_PUSH(PN_TUP(PN_STR("re")), PN_STR("im")), par = p6ty(P, "Cool"), nv[4] = { PN_VTABLE(PN_TNUMBER), PN_VTABLE(PN_TDOUBLE), PN_VTABLE(PN_TBIGINT), PN_VTABLE(PN_TSTRING) };
  PN_F dv[4] = { (PN_F)p6x_ndiv0, (PN_F)p6x_ndiv1, (PN_F)p6x_ndiv2, (PN_F)p6x_ndiv3 };
  int i;
  potion_gc_root(P, &p6x_vt);
  p6x_vt = potion_class(P, 0, par, iv);
  nm = potion_str(P, "Complex");
  ((struct PNVtable *)potion_fwd(p6x_vt))->name = nm;
  PN_TOUCH(p6x_vt);
  potion_table_set(P, p6ty_tab, nm, p6x_vt);
  for (i = 0; m[i].n; i++) potion_send(p6x_vt, PN_def, potion_str(P, m[i].n), PN_FUNC(m[i].f, (char *)m[i].sig));
  for (i = 0; i < 4; i++) {
    PN c = potion_lookup(P, 0, nv[i], potion_str(P, "/"));
    if (!PN_IS_CLOSURE(c)) continue;
    p6x_div0[i] = PN_CLOSURE(c)->method;
    potion_method(nv[i], "/", dv[i], "value=o");
    potion_method(nv[i], "polar", p6x_polar, 0);
    potion_method(nv[i], "unpolar", p6x_unpolar, "a=o");
    potion_method(nv[i], "cis", p6x_cis, 0);
    potion_method(nv[i], "roots", p6x_roots, "n=o");
    potion_method(nv[i], "Complex", p6x_complex, 0);
  }
  potion_method(P->lobby, "p6x_ipost", p6x_ipost, "v=o");
  potion_method(P->lobby, "p6x_approx", p6x_approx, "a=o,b=o");
  potion_method(P->lobby, "p6x_lit", p6x_lit, "s=o");
  potion_method(P->lobby, "cis", p6x_f_cis, "a=o");
  potion_method(P->lobby, "unpolar", p6x_f_unpolar, "a=o,b=o");
  potion_method(P->lobby, "polar", p6x_f_polar, "a=o");
  potion_method(P->lobby, "roots", p6x_f_roots, "a=o,b=o");
}
