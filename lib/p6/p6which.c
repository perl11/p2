/* p6which.c - .WHICH: an ObjAt (ValueObjAt for a value type), one ivar: the identity as a string (included by libp6.c)
 * The identity of an Array is its address: it changes when the collector moves it. */
static PN p6w_vt[2];
static int p6w_is(Potion *P, PN v) { return p6w_vt[1] && PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER && (PN_TYPE(v) == potion_class_type(P, p6w_vt[0]) || PN_TYPE(v) == potion_class_type(P, p6w_vt[1])); }
static PN p6w_str(Potion *P, PN cl, PN self) { return ((struct PNObject *)potion_fwd(self))->ivars[0]; }
static int p6w_same(Potion *P, PN a, PN b) { return p6w_vt[0] && p6w_is(P, a) && p6w_is(P, b) && !strcmp(PN_STR_PTR(p6w_str(P, 0, a)), PN_STR_PTR(p6w_str(P, 0, b))); }
static PN p6w_raku(Potion *P, PN cl, PN self) {
  PN s = p6_raku(P, p6w_str(P, cl, self), 0);
  s = potion_strcat(P, PN_TYPE(self) == potion_class_type(P, p6w_vt[1]) ? "ValueObjAt.new(" : "ObjAt.new(", PN_STR_PTR(s));
  return potion_strcat(P, PN_STR_PTR(s), ")");
}
static PN p6w_mk(Potion *P, int value, PN s) {
  PN o = potion_object_new(P, PN_NIL, p6w_vt[value]);
  ((struct PNObject *)potion_fwd(o))->ivars[0] = s;
  PN_TOUCH(o);
  return o;
}
static PN p6_which(Potion *P, PN cl, PN self, PN v) {
  char b[200];
  PN s, n;
  if (p6w_is(P, v)) return v;
  if (v == PN_NIL) return p6w_mk(P, 1, PN_STR("Nil"));
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE) { /* a type object */
    n = ((struct PNVtable *)potion_fwd(v))->name;
    snprintf(b, sizeof b, "%.150s|U%lu", PN_IS_STR(n) ? PN_STR_PTR(n) : "Any", (unsigned long)((struct PNVtable *)potion_fwd(v))->type);
    return p6w_mk(P, 1, potion_str(P, b));
  }
  n = p6_meta(P, cl, self, v, PN_STR("name"));
  if (PN_IS_NUM(v) || PN_IS_BIG(v) || PN_IS_STR(v) || v == PN_TRUE || v == PN_FALSE || p6x_is(P, v) || p6v_is(P, v) || p6d_kind(P, v) || p6l_ispair(v) || p6_isrng(v)) { /* the value */
    s = v == PN_TRUE || v == PN_FALSE ? PN_STR(v == PN_TRUE ? "1" : "0") : p6l_ispair(v) || p6_isrng(v) ? p6_raku(P, v, 0) : p6_strval(P, v);
    n = potion_strcat(P, PN_STR_PTR(n), "|");
    return p6w_mk(P, 1, potion_strcat(P, PN_STR_PTR(n), PN_STR_PTR(s)));
  }
  if (p6s_kind(v) >= 0 && PN_IS_STR(n) && !strstr(PN_STR_PTR(n), "Hash")) { /* Set, Bag, Mix: the elements in order */
    PN ks = potion_send(potion_send(v, PN_STR("pairs")), PN_STR("sort"));
    PN_SIZE i;
    s = potion_strcat(P, PN_STR_PTR(n), "|");
    for (i = 0; i < PN_TUPLE_LEN(ks); i++) { PN x = p6_raku(P, PN_TUPLE_AT(ks, i), 0); s = potion_strcat(P, PN_STR_PTR(s), PN_STR_PTR(x)); s = potion_strcat(P, PN_STR_PTR(s), ";"); }
    return p6w_mk(P, 1, s);
  }
  snprintf(b, sizeof b, "%.150s|%lu", PN_IS_STR(n) ? PN_STR_PTR(n) : "Any", PN_IS_PTR(v) && ((struct PNObject *)potion_fwd(v))->uniq < 0xD0000000u ? (unsigned long)((struct PNObject *)potion_fwd(v))->uniq : (unsigned long)potion_fwd(v)); /* the uniq of a marked list (P6_ARRUNIQ ..) says nothing */
  return p6w_mk(P, 0, potion_str(P, b));
}
static void p6w_init(Potion *P) {
  int k;
  for (k = 0; k < 2; k++) {
    PN par = k ? p6w_vt[0] : p6ty(P, "Any"), iv = PN_TUP(PN_STR("which")), nm;
    potion_gc_root(P, &p6w_vt[k]);
    p6w_vt[k] = potion_class(P, 0, par, iv);
    nm = potion_str(P, k ? "ValueObjAt" : "ObjAt");
    ((struct PNVtable *)potion_fwd(p6w_vt[k]))->name = nm;
    PN_TOUCH(p6w_vt[k]);
    potion_table_set(P, p6ty_tab, nm, p6w_vt[k]);
    p6d_def(P, p6w_vt[k], "string", (PN_F)p6w_str, 0); p6d_def(P, p6w_vt[k], "Str", (PN_F)p6w_str, 0); p6d_def(P, p6w_vt[k], "gist", (PN_F)p6w_str, 0);
    p6d_def(P, p6w_vt[k], "raku", (PN_F)p6w_raku, 0);
  }
}
