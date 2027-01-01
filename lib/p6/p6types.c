/* p6types.c - the type objects of the core classes and roles that have no class of their own in p2: Pair, List, Callable, ..
 * (included by libp6.c). Made when first mentioned; `X ~~ T` goes by the name (p6_isa), T1 ~~ T2 by the parents below. */
static PN p6ty_tab; /* name => class */
static const char *p6ty_parent(const char *n) {
  static const struct { const char *n, *p; } t[] = {
    { "Any", "Mu" }, { "Int", "Cool" }, { "Num", "Cool" }, { "Str", "Cool" }, { "Bool", "Int" }, { "Cool", "Any" }, { "List", "Cool" }, { "Array", "List" }, { "array", "Any" }, { "Seq", "Cool" }, { "Slip", "List" }, { "Map", "Cool" }, { "Hash", "Map" },
    { "Range", "Cool" }, { "Match", "Cool" }, { "Complex", "Cool" }, { "Rat", "Cool" }, { "FatRat", "Cool" }, { "Duration", "Cool" }, { "Instant", "Cool" }, { "Pair", "Any" },
    { "Code", "Any" }, { "Block", "Code" }, { "Routine", "Block" }, { "Sub", "Routine" }, { "Method", "Routine" }, { "Submethod", "Routine" }, { "Macro", "Routine" }, { "WhateverCode", "Code" },
    { "Regex", "Method" }, { "Mu", 0 }, { "Junction", "Mu" }, { "Numeric", "Mu" }, { "Real", "Numeric" }, { "Rational", "Real" }, { "Stringy", "Mu" }, { "Iterable", "Mu" }, { "Positional", "Mu" }, { "Associative", "Mu" },
    { "Callable", "Mu" }, { "IntStr", "Int" }, { "NumStr", "Num" }, { "RatStr", "Rat" }, { "Failure", "Any" }, { "ValueObjAt", "ObjAt" }, { "Exception", "Any" }, { 0, 0 } };
  int i;
  const char *b = strchr(n, '[');
  static char base[64];
  if (b) { snprintf(base, sizeof base, "%.*s", (int)(b - n), n); return base; }
  if (!strncmp(n, "X::", 3) || !strncmp(n, "CX::", 4)) { /* X::TypeCheck::Binding is an X::TypeCheck, X::AdHoc an Exception */
    const char *q = n, *last = 0;
    if (!strcmp(n, "X::Syntax") || !strcmp(n, "X::Undeclared") || !strcmp(n, "X::Redeclaration")) return "X::Comp";
    while ((q = strstr(q, "::"))) { last = q; q += 2; }
    if (!last || last - n < 3) return "Exception";
    snprintf(base, sizeof base, "%.*s", (int)(last - n), n);
    return base;
  }
  for (i = 0; t[i].n; i++) if (!strcmp(t[i].n, n)) return t[i].p;
  return "Any";
}
static int p6ty_does(const char *n, const char *role) { /* the roles of the core types */
  static const struct { const char *n, *r; } t[] = { { "Int", " Real Numeric " }, { "Num", " Real Numeric " }, { "Rat", " Rational Real Numeric " }, { "FatRat", " Rational Real Numeric " }, { "Bool", " " },
    { "Complex", " Numeric " }, { "Duration", " Real Numeric " }, { "Instant", " Real Numeric " }, { "Str", " Stringy " }, { "Date", " Dateish " }, { "DateTime", " Dateish " }, { "List", " Positional Iterable " }, { "Seq", " Positional Iterable Sequence " },
    { "Range", " Positional Iterable " }, { "Map", " Associative Iterable " }, { "Pair", " Associative " }, { "Code", " Callable " }, { "array", " Positional Iterable " }, { 0, 0 } };
  int i;
  char b[70];
  snprintf(b, sizeof b, " %.60s ", role);
  for (i = 0; t[i].n; i++) if (!strcmp(t[i].n, n)) return strstr(t[i].r, b) != NULL;
  return 0;
}
static PN p6ty(Potion *P, const char *name) {
  char nb[128];
  const char *p;
  PN nm, vt, par = PN_NIL;
  snprintf(nb, sizeof nb, "%s", name);
  nm = potion_str(P, nb);
  vt = potion_table_at(P, PN_NIL, p6ty_tab, nm);
  if (vt != PN_NIL) return vt;
  p = p6ty_parent(nb);
  if (p && strcmp(p, "Int") && strcmp(p, "Num")) { char pb[64]; snprintf(pb, sizeof pb, "%s", p); par = p6ty(P, pb); }
  { PN iv = !strcmp(nb, "Exception") || !strcmp(nb, "Failure") ? PN_PUSH(PN_TUP(PN_STR("__exc")), PN_STR("__attr")) : PN_NIL;
    vt = potion_class(P, 0, par == PN_NIL ? 0 : par, iv); }
  nm = potion_str(P, nb);
  ((struct PNVtable *)potion_fwd(vt))->name = nm;
  PN_TOUCH(vt);
  potion_table_set(P, p6ty_tab, nm, vt);
  return vt;
}
static PN p6_coretype(Potion *P, PN cl, PN self, PN name) {
  PN g = potion_send(P->lobby, potion_str(P, PN_STR_PTR(name))); /* a class the program defined under that name */
  if (PN_IS_PTR(g) && !PN_IS_CLOSURE(g) && !PN_IS_STR(g)) return g;
  return p6ty(P, PN_STR_PTR(name));
}
static PN p6ty_named(PN l, const char *k) { /* the value of the named argument K in the list L */
  PN_SIZE i;
  PN v;
  for (i = 0; i < PN_TUPLE_LEN(l); i++) if (p6l_pair(PN_TUPLE_AT(l, i), k, &v)) return v;
  return PN_P5NOARG;
}
/* Array.new(1, 2), Pair.new('a', 1), Range.new(1, 3, :excludes-max) ..: the value of the core type, or an object of the class */
static PN p6_version(Potion *P, PN cl, PN self, PN s);
static PN p6w_mk(Potion *P, int value, PN s);
static PN p6_corenew(Potion *P, PN cl, PN self, PN name, PN l) {
  const char *n = PN_STR_PTR(name);
  size_t k = strcspn(n, "[");
  PN a = PN_TUPLE_LEN(l) > 0 ? PN_TUPLE_AT(l, 0) : PN_NIL, b = PN_TUPLE_LEN(l) > 1 ? PN_TUPLE_AT(l, 1) : PN_NIL, v;
#define P6TY_IS(s) (k == sizeof(s) - 1 && !memcmp(n, s, k))
  if (P6TY_IS("Array") || P6TY_IS("array")) return PN_TUPLE_LEN(l) == 1 ? p6l_newarray(P, cl, self, a) : p6_mkarr(p6l_slice(P, l, 0, (long)PN_TUPLE_LEN(l)));
  if (P6TY_IS("Slip")) return p6_slip(P, cl, self, l);
  if (P6TY_IS("List") || P6TY_IS("Seq")) return l;
  if (P6TY_IS("Hash") || P6TY_IS("Map")) return p6l_tohash(P, cl, PN_TUPLE_LEN(l) == 1 && PN_IS_TUPLE(a) && !p6l_ispair(a) ? a : l);
  if (P6TY_IS("Pair")) {
    if ((v = p6ty_named(l, "key")) != PN_P5NOARG) { PN w = p6ty_named(l, "value"); return p6l_mkpair(P, v, w == PN_P5NOARG ? PN_NIL : w); }
    return p6l_mkpair(P, a, b);
  }
  if (P6TY_IS("Range")) {
    int f = 0;
    if ((v = p6ty_named(l, "excludes-min")) != PN_P5NOARG && v != PN_FALSE) f |= 1;
    if ((v = p6ty_named(l, "excludes-max")) != PN_P5NOARG && v != PN_FALSE) f |= 2;
    return f ? p6_range_x(P, cl, self, a, b, PN_NUM(f)) : p6_range(P, cl, self, a, b);
  }
  if (P6TY_IS("Int")) return a == PN_NIL ? PN_ZERO : p6_bigint(P, a);
  if (P6TY_IS("Complex")) return p6x_mk(P, a == PN_NIL ? 0 : p6c_dbl(a), b == PN_NIL ? 0 : p6c_dbl(b));
  if (P6TY_IS("Num")) return a == PN_NIL ? p6c_num(P, 0) : p6c_num(P, p6c_dbl(a));
  if (P6TY_IS("Str")) return (v = p6ty_named(l, "value")) != PN_P5NOARG ? p6_strval(P, v) : PN_STR("");
  if (P6TY_IS("Rat") || P6TY_IS("FatRat")) return a == PN_NIL ? PN_ZERO : p6c_num(P, p6c_dbl(a) / (b == PN_NIL ? 1 : p6c_dbl(b)));
  { static const char *t[] = { "Date", "DateTime", "Instant", "Duration" };
    int i;
    for (i = 0; i < 4; i++) if (!strcmp(n, t[i])) return p6d_create(P, p6ty(P, t[i]), i + 1, l); }
  if (P6TY_IS("ObjAt") || P6TY_IS("ValueObjAt")) return p6w_mk(P, P6TY_IS("ValueObjAt"), p6_strval(P, a));
  if (P6TY_IS("Version")) return p6_version(P, cl, self, a == PN_NIL ? PN_STR("") : a);
  if (p6e_family(n)) return p6e_create(P, n, l);
  return potion_object_new(P, PN_NIL, p6_coretype(P, cl, self, name));
}
static int p6ty_whatevercode(PN v) { PN s = PN_CLOSURE(v)->sig; return PN_IS_TUPLE(s) && PN_TUPLE_LEN(s) && PN_IS_STR(PN_TUPLE_AT(s, 0)) && !strncmp(PN_STR_PTR(PN_TUPLE_AT(s, 0)), "$__w", 4); }
/* V is a T of these types; -1: T is another one */
static int p6ty_isa(PN v, const char *t) {
  if (!strcmp(t, "Callable") || !strcmp(t, "Code")) return PN_IS_CLOSURE(v);
  if (!strcmp(t, "WhateverCode")) return PN_IS_CLOSURE(v) && p6ty_whatevercode(v);
  if (!strcmp(t, "Block") || !strcmp(t, "Routine") || !strcmp(t, "Sub")) return PN_IS_CLOSURE(v) && !p6ty_whatevercode(v) && PN_CLOSURE(v)->method != (PN_F)p6_regex_apply;
  if (!strcmp(t, "Regex") || !strcmp(t, "Method")) return PN_IS_CLOSURE(v) && PN_CLOSURE(v)->method == (PN_F)p6_regex_apply;
  if (!strcmp(t, "Seq") || !strcmp(t, "Slip")) return PN_IS_TUPLE(v) && !p6_isarr(v) && !p6_isrng(v) && !p6l_ispair(v) && !p6_jkind(v);
  if (!strcmp(t, "Stringy")) return PN_IS_STR(v);
  if (!strcmp(t, "Whatever")) return p6_is_whatever(v);
  if (!strcmp(t, "Rational")) return PN_IS_DBL(v);
  return -1;
}
static void p6_types_init(Potion *P) {
  potion_gc_root(P, &p6ty_tab);
  p6ty_tab = potion_table_empty(P);
  potion_method(P->lobby, "p6_coretype", p6_coretype, "name=o");
  potion_method(P->lobby, "p6_corenew", p6_corenew, "name=o,l=o");
}
