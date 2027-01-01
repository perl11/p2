/* p6exc.c - Raku exceptions and failures (included by libp6.c)
 *
 * p2 dies with a string or an object. What $! holds is always an object: a string becomes an X::.. of p6ty (X::AdHoc, or the
 * type its text stands for), with two ivars: the message and a hash of the named arguments of .new. A class of the program
 * `is Exception` has only its own attributes; the methods of Exception work on both.
 * A Failure is an object of two ivars, the exception and the handled flag: undefined and false, any other use throws. */
#define P6E_MSG 0
#define P6E_ATTR 1
static PN p6e_ivar(PN o, int i) { return ((struct PNObject *)potion_fwd(o))->ivars[i]; }
static void p6e_ivset(Potion *P, PN o, int i, PN v) { ((struct PNObject *)potion_fwd(o))->ivars[i] = v; PN_TOUCH(o); }
static int p6e_family(const char *n) { return !strcmp(n, "Exception") || !strcmp(n, "Failure") || !strncmp(n, "X::", 3) || !strncmp(n, "CX::", 4); }
/* an object of a core exception class (it has the two ivars) */
static int p6e_core(Potion *P, PN v) {
  PN vt, n;
  if (!PN_IS_PTR(v) || PN_TYPE(v) < PN_TUSER || !PN_TYPECHECK(PN_TYPE(v))) return 0;
  vt = PN_VTABLE(PN_TYPE(v)); n = ((struct PNVtable *)potion_fwd(vt))->name;
  return PN_IS_STR(n) && p6e_family(PN_STR_PTR(n)) && potion_fwd(potion_table_at(P, PN_NIL, p6ty_tab, n)) == potion_fwd(vt);
}
static int p6e_isa(Potion *P, PN v, const char *cls) { /* V is an object of the class CLS or of a subclass */
  PNType t;
  int d;
  if (!PN_IS_PTR(v) || PN_TYPE(v) < PN_TUSER) return 0;
  for (d = 0, t = PN_TYPE(v); d < 32 && t >= PN_TUSER; d++) {
    PN n = ((struct PNVtable *)potion_fwd(PN_VTABLE(t)))->name;
    if (PN_IS_STR(n) && !strcmp(PN_STR_PTR(n), cls)) return 1;
    t = ((struct PNVtable *)potion_fwd(PN_VTABLE(t)))->parent;
  }
  return 0;
}
static int p6f_is(Potion *P, PN v) { return PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER && p6e_core(P, v) && p6e_isa(P, v, "Failure"); }
static PN p6e_new(Potion *P, const char *type, PN msg, PN attrs) {
  PN vt = p6ty(P, type), o = potion_object_new(P, PN_NIL, vt);
  p6e_ivset(P, o, P6E_MSG, msg);
  p6e_ivset(P, o, P6E_ATTR, attrs);
  return o;
}
/* the type of an error p2 reports as text */
static const char *p6e_typeof(const char *m) {
  static const struct { const char *s, *t; } tab[] = {
    { "Cannot convert string to number", "X::Str::Numeric" }, { "No such method", "X::Method::NotFound" }, { "Cannot resolve caller", "X::Multi::NoMatch" },
    { "Type check failed in binding", "X::TypeCheck::Binding::Parameter" }, { "Type check failed in assignment", "X::TypeCheck::Assignment" }, { "Type check failed for return", "X::TypeCheck::Return" },
    { "Attempt to divide", "X::Numeric::DivideByZero" }, { "Illegal division by zero", "X::Numeric::DivideByZero" }, { "Division by zero", "X::Numeric::DivideByZero" }, { "Modulus by zero", "X::Numeric::DivideByZero" },
    { "Cannot convert NaN", "X::Numeric::CannotConvert" }, { "Cannot convert Inf", "X::Numeric::CannotConvert" }, { "Cannot convert -Inf", "X::Numeric::CannotConvert" }, { "Cannot convert ", "X::Numeric::Real" },
    { "Cannot modify an immutable", "X::Assignment::RO" }, { "Cannot assign to", "X::Assignment::RO" }, { "Effective index out of range", "X::OutOfRange" }, { "Stub code", "X::StubCode" },
    { "p6 parse error", "X::Syntax::Confused" }, { "parse error", "X::Syntax::Confused" }, { "Too many positionals", "X::AdHoc" }, { "out of range. Is:", "X::OutOfRange" },
    { "Invalid Date", "X::Temporal::InvalidFormat" }, { 0, 0 } };
  int i;
  for (i = 0; tab[i].s; i++) if (strstr(m, tab[i].s) && (i >= 18 || !strncmp(m, tab[i].s, strlen(tab[i].s)))) return tab[i].t;
  return "X::AdHoc";
}
/* the exception object of what was thrown */
static PN p6e_from(Potion *P, PN err) {
  PN m;
  char t[64];
  if (!PN_IS_STR(err)) return p6f_is(P, err) ? p6e_ivar(err, 0) : err;
  m = p6_exc_msg(P, err);
  snprintf(t, sizeof t, "%s", p6e_typeof(PN_STR_PTR(m)));
  return p6e_new(P, t, m, PN_NIL);
}
/* does $@ hold an error */
static int p6e_any(PN err) { return PN_IS_STR(err) ? PN_STR_LEN(err) > 0 : err != PN_NIL && PN_IS_PTR(err); }
static PN p6e_attr(Potion *P, PN self, const char *k) {
  PN t = p6e_core(P, self) ? p6e_ivar(self, P6E_ATTR) : PN_NIL;
  return PN_IS_TABLE(t) ? potion_table_at(P, PN_NIL, t, potion_str(P, k)) : PN_NIL;
}
static PN p6e_message(Potion *P, PN cl, PN self) {
  PN m = PN_NIL;
  char b[200];
  if (p6e_core(P, self)) {
    m = p6e_ivar(self, P6E_MSG);
    if (m == PN_NIL) m = p6e_attr(P, self, "message");
    if (m == PN_NIL) m = p6e_attr(P, self, "payload");
    if (m != PN_NIL) return p6_strval(P, m);
  }
  m = ((struct PNVtable *)potion_fwd(PN_VTABLE(PN_TYPE(self))))->name;
  snprintf(b, sizeof b, "Died with %.150s", PN_IS_STR(m) ? PN_STR_PTR(m) : "Exception");
  return potion_str(P, b);
}
static PN p6e_str(Potion *P, PN cl, PN self) { /* the message, also of a class with a message method of its own */
  PN m = p6_ownmeth(P, self, "message");
  m = m != PN_NIL ? p6_invoke(P, m, self, PN_TUP0()) : p6e_message(P, cl, self);
  return p6_strval(P, m);
}
static PN p6e_payload(Potion *P, PN cl, PN self) { PN p = p6e_attr(P, self, "payload"); return p != PN_NIL ? p : p6e_core(P, self) && p6e_ivar(self, P6E_MSG) != PN_NIL ? p6e_ivar(self, P6E_MSG) : PN_NIL; }
static PN p6e_throw(Potion *P, PN cl, PN self) { return potion_send(P->lobby, PN_STR("die"), self); }
static PN p6e_getattr(Potion *P, PN cl, PN self) { return p6e_attr(P, self, PN_STR_PTR(PN_CLOSURE(cl)->data[0])); }
static PN p6e_empty(Potion *P, PN cl, PN self) { return PN_STR(""); }

/* ---- Failure ---- */
static PN p6f_new(Potion *P, PN exc) { return p6e_new(P, "Failure", p6e_from(P, exc), PN_FALSE); }
static PN p6f_msg(Potion *P, const char *m) { return p6f_new(P, potion_str(P, m)); }
static PN p6f_exception(Potion *P, PN cl, PN self) { return p6e_ivar(self, 0); }
static PN p6f_false(Potion *P, PN cl, PN self) { p6e_ivset(P, self, 1, PN_TRUE); return PN_FALSE; }
static PN p6f_true(Potion *P, PN cl, PN self) { p6e_ivset(P, self, 1, PN_TRUE); return PN_TRUE; }
static PN p6f_handled(Potion *P, PN cl, PN self) { return p6e_ivar(self, 1); }
static PN p6f_throw(Potion *P, PN cl, PN self) { return potion_send(P->lobby, PN_STR("die"), p6e_ivar(self, 0)); }
/* the value of `fail LIST`: of a string, an exception, nothing ($! or "Failed") */
static PN p6_failure(Potion *P, PN cl, PN self, PN args) {
  PN v = PN_NIL;
  if (PN_IS_TUPLE(args) && PN_TUPLE_LEN(args) == 1) v = PN_TUPLE_AT(args, 0);
  else if (PN_IS_TUPLE(args) && PN_TUPLE_LEN(args)) { PN s = PN_STR(""); PN_SIZE i; for (i = 0; i < PN_TUPLE_LEN(args); i++) { PN g = p6_strval(P, PN_TUPLE_AT(args, i)); s = potion_strcat(P, PN_STR_PTR(s), PN_STR_PTR(g)); } v = s; }
  if (v == PN_NIL) { v = potion_send(P->lobby, PN_STR("$!")); if (!PN_IS_PTR(v) || PN_IS_STR(v) || PN_TYPE(v) < PN_TUSER) v = PN_STR("Failed"); }
  if (p6f_is(P, v)) return v;
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE) v = p6e_new(P, "X::AdHoc", p6_gist(P, v, 0), PN_NIL);
  if (!PN_IS_STR(v) && !(PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER)) { PN a = potion_table_empty(P); potion_table_put(P, PN_NIL, a, PN_STR("payload"), v); return p6e_new(P, "Failure", p6e_new(P, "X::AdHoc", p6_strval(P, v), a), PN_FALSE); }
  return p6f_new(P, v);
}
/* X::Foo.new(:message<..>, :what<..>), Failure.new(EXC) */
static PN p6e_create(Potion *P, const char *type, PN l) {
  PN a, v;
  PN_SIZE i;
  char t[100];
  snprintf(t, sizeof t, "%s", type); /* before any allocation: TYPE points into a GC string */
  a = potion_table_empty(P);
  if (!strcmp(t, "Failure")) return p6_failure(P, PN_NIL, P->lobby, l);
  for (i = 0; i < PN_TUPLE_LEN(l); i++) {
    v = PN_TUPLE_AT(l, i);
    if (p6l_ispair(v)) potion_table_put(P, PN_NIL, a, PN_TUPLE_AT(v, 0), PN_TUPLE_AT(v, 1));
  }
  return p6e_new(P, t, PN_NIL, a);
}
/* die LIST */
static PN p6_dief(Potion *P, PN cl, PN self, PN args) {
  PN v = PN_TUPLE_LEN(args) == 1 ? PN_TUPLE_AT(args, 0) : PN_NIL;
  if (!PN_TUPLE_LEN(args)) { v = potion_send(P->lobby, PN_STR("$!")); if (!p6e_any(v) || PN_IS_TUPLE(v)) v = PN_STR("Died"); } /* nothing in $! */
  if (v != PN_NIL && p6f_is(P, v)) v = p6e_ivar(v, 0);
  if (PN_IS_STR(v)) { PN s = potion_strcat(P, PN_STR_PTR(v), "\n"); return potion_send(P->lobby, PN_STR("die"), s); }
  if (!PN_IS_PTR(v) || !p6e_isa(P, v, "Exception")) { /* die 42, die $a, $b: the payload */
    PN a = potion_table_empty(P), s = PN_STR("");
    PN_SIZE i;
    potion_table_put(P, PN_NIL, a, PN_STR("payload"), PN_TUPLE_LEN(args) == 1 ? v : args);
    for (i = 0; i < PN_TUPLE_LEN(args); i++) { PN g = p6_strval(P, PN_TUPLE_AT(args, i)); s = potion_strcat(P, PN_STR_PTR(s), PN_STR_PTR(g)); }
    v = p6e_new(P, "X::AdHoc", s, a);
  }
  return potion_send(P->lobby, PN_STR("die"), v);
}
static PN p6_throwf(Potion *P, PN cl, PN self, PN f) { return p6f_throw(P, cl, f); }
static void p6e_init(Potion *P) {
  static const struct { const char *n; PN_F f; } m[] = { { "message", (PN_F)p6e_message }, { "Str", (PN_F)p6e_str }, { "gist", (PN_F)p6e_str }, { "string", (PN_F)p6e_str }, { "payload", (PN_F)p6e_payload },
    { "throw", (PN_F)p6e_throw }, { "rethrow", (PN_F)p6e_throw }, { "die", (PN_F)p6e_throw }, { "backtrace", (PN_F)p6e_empty }, { "full", (PN_F)p6e_empty }, { 0, 0 } },
    f[] = { { "exception", (PN_F)p6f_exception }, { "handled", (PN_F)p6f_handled }, { "defined", (PN_F)p6f_false }, { "Bool", (PN_F)p6f_false }, { "so", (PN_F)p6f_false }, { "not", (PN_F)p6f_true },
    { "Str", (PN_F)p6f_throw }, { "gist", (PN_F)p6f_throw }, { "string", (PN_F)p6f_throw }, { "Numeric", (PN_F)p6f_throw }, { "sink", (PN_F)p6f_throw }, { 0, 0 } };
  static const char *at[] = { "line", "file", "pos", "pre", "post", "type", "got", "expected", "symbol", "name", "reason", "what", "range", "typename", "value", "operation", "source", "target", "package", "path", "variable", "sorrows",
    "panic", "worries", "column", "modules", "highexpect", "original", "parameter", "method", "invocant", "action", "target-name", "source-package", "old", "replacement", "index", 0 };
  PN e = p6ty(P, "Exception"), fv;
  int i;
  for (i = 0; m[i].n; i++) potion_send(p6ty(P, "Exception"), PN_def, potion_str(P, m[i].n), PN_FUNC(m[i].f, 0));
  for (i = 0; at[i]; i++) {
    PN c = potion_closure_new(P, (PN_F)p6e_getattr, PN_NIL, 1);
    PN_CLOSURE(c)->data[0] = potion_str(P, at[i]);
    PN_TOUCH(c);
    e = p6ty(P, "Exception");
    potion_def_method(P, PN_NIL, e, potion_str(P, at[i]), c);
  }
  fv = p6ty(P, "Failure");
  for (i = 0; f[i].n; i++) { fv = p6ty(P, "Failure"); potion_send(fv, PN_def, potion_str(P, f[i].n), PN_FUNC(f[i].f, 0)); }
  potion_method(P->lobby, "p6_failure", p6_failure, "a=o");
  potion_method(P->lobby, "p6_dief", p6_dief, "a=o");
  potion_method(P->lobby, "p6_throwf", p6_throwf, "a=o");
}
