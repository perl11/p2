/* p6version.c - Raku Version objects: v1.2.3, Version.new("1.2.3a+") (included by libp6.c)
 * Two ivars: the parts (integers, words, "*" is Whatever) and whether a + ends it. */
static PN p6v_vt;
static int p6v_is(Potion *P, PN v) { return p6v_vt && PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER && PN_TYPE(v) == potion_class_type(P, p6v_vt); }
static PN p6v_parts(PN v) { return ((struct PNObject *)potion_fwd(v))->ivars[0]; }
static PN p6v_plus(PN v) { return ((struct PNObject *)potion_fwd(v))->ivars[1]; }
static PN p6v_new(Potion *P, const char *s0, size_t n) {
  char *s = malloc(n + 1);
  PN parts, o, x;
  size_t i = 0, k;
  int plus = n > 0 && s0[n - 1] == '+';
  memcpy(s, s0, n); s[n] = 0; /* before any allocation: S0 points into a GC string */
  parts = PN_TUP0();
  while (i < n) { /* digits, a word or * ; anything else separates */
    unsigned char c = (unsigned char)s[i];
    if (isdigit(c)) {
      for (k = i; isdigit((unsigned char)s[k]); k++) ;
      x = k - i < 18 ? PN_NUM(strtoll(s + i, NULL, 10)) : p6_bigint(P, potion_str2(P, s + i, k - i));
    } else if (c == '*') { k = i + 1; x = PN_STR("*"); }
    else if (isalpha(c) || c == '_' || c >= 0x80) {
      for (k = i; isalpha((unsigned char)s[k]) || s[k] == '_' || (unsigned char)s[k] >= 0x80; k++) ;
      x = potion_str2(P, s + i, k - i);
    } else { i++; continue; }
    parts = PN_PUSH(parts, x);
    i = k;
  }
  free(s);
  o = potion_object_new(P, PN_NIL, p6v_vt);
  ((struct PNObject *)potion_fwd(o))->ivars[0] = parts;
  ((struct PNObject *)potion_fwd(o))->ivars[1] = PN_BOOL(plus);
  PN_TOUCH(o);
  return o;
}
/* a word is less than a number, a missing part is 0: 1.2.1a < 1.2.1 == 1.2.1.0 */
static int p6v_cmp_n(Potion *P, PN a, PN b, long n) {
  PN x = p6v_parts(a), y = p6v_parts(b);
  long i, la = (long)PN_TUPLE_LEN(x), lb = (long)PN_TUPLE_LEN(y);
  if (n < 0) n = la > lb ? la : lb;
  for (i = 0; i < n; i++) {
    PN p = i < la ? PN_TUPLE_AT(x, i) : PN_ZERO, q = i < lb ? PN_TUPLE_AT(y, i) : PN_ZERO;
    int c;
    if (p6_is_whatever(p) || p6_is_whatever(q)) continue;
    if (PN_IS_STR(p) != PN_IS_STR(q)) return PN_IS_STR(p) ? -1 : 1;
    c = PN_IS_STR(p) ? strcmp(PN_STR_PTR(p), PN_STR_PTR(q)) : potion_big_cmp(p, q);
    if (c) return c < 0 ? -1 : 1;
  }
  return 0;
}
static int p6v_cmp(Potion *P, PN a, PN b) {
  int c = p6v_cmp_n(P, a, b, -1);
  return c ? c : (p6v_plus(a) == PN_TRUE) - (p6v_plus(b) == PN_TRUE);
}
/* two Versions in a comparison: A is their order (-1, 0, 1) and B 0 */
static int p6v_order(Potion *P, PN *a, PN *b) {
  int c;
  if (!p6v_is(P, *a) || !p6v_is(P, *b)) return 0;
  c = p6v_cmp(P, *a, *b);
  *a = PN_NUM(c); *b = PN_ZERO;
  return 1;
}
static PN p6v_accepts(Potion *P, PN a, PN v) { /* a ~~ v1.2: the parts v has; v1.2+: or later */
  int c;
  if (!p6v_is(P, a)) return PN_FALSE;
  c = p6v_cmp_n(P, a, v, (long)PN_TUPLE_LEN(p6v_parts(v)));
  return PN_BOOL(c == 0 || (c > 0 && p6v_plus(v) == PN_TRUE));
}
static PN p6v_str(Potion *P, PN cl, PN self) {
  PN s = potion_str(P, "");
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(p6v_parts(self)); i++) {
    PN p = p6_strval(P, PN_TUPLE_AT(p6v_parts(self), i));
    if (i) s = potion_strcat(P, PN_STR_PTR(s), ".");
    s = potion_strcat(P, PN_STR_PTR(s), PN_STR_PTR(p));
  }
  return p6v_plus(self) == PN_TRUE ? potion_strcat(P, PN_STR_PTR(s), "+") : s;
}
static PN p6v_gist(Potion *P, PN cl, PN self) { PN s = p6v_str(P, cl, self); return potion_strcat(P, "v", PN_STR_PTR(s)); }
static PN p6v_raku(Potion *P, PN cl, PN self) { return PN_TUPLE_LEN(p6v_parts(self)) ? p6v_gist(P, cl, self) : PN_STR("Version.new"); }
static PN p6v_m_parts(Potion *P, PN cl, PN self) { return p6v_parts(self); }
static PN p6v_m_plus(Potion *P, PN cl, PN self) { return p6v_plus(self); }
static PN p6v_m_whatever(Potion *P, PN cl, PN self) {
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(p6v_parts(self)); i++) if (p6_is_whatever(PN_TUPLE_AT(p6v_parts(self), i))) return PN_TRUE;
  return PN_FALSE;
}
static PN p6v_m_cmp(Potion *P, PN cl, PN self, PN o) { return p6v_is(P, o) ? PN_NUM(p6v_cmp(P, self, o)) : PN_NUM(-1); }
static PN p6_version(Potion *P, PN cl, PN self, PN s) { s = p6_strval(P, s); return p6v_new(P, PN_STR_PTR(s), PN_STR_LEN(s)); }
static void p6v_init(Potion *P) {
  static const struct { const char *n; PN_F f; const char *sig; } m[] = {
    { "string", (PN_F)p6v_str, 0 }, { "Str", (PN_F)p6v_str, 0 }, { "gist", (PN_F)p6v_gist, 0 }, { "raku", (PN_F)p6v_raku, 0 }, { "perl", (PN_F)p6v_raku, 0 },
    { "parts", (PN_F)p6v_m_parts, 0 }, { "plus", (PN_F)p6v_m_plus, 0 }, { "whatever", (PN_F)p6v_m_whatever, 0 }, { "cmp", (PN_F)p6v_m_cmp, "o=o" }, { 0, 0, 0 } };
  PN iv = PN_PUSH(PN_TUP(PN_STR("parts")), PN_STR("plus")), par = p6ty(P, "Any"), nm;
  int i;
  potion_gc_root(P, &p6v_vt);
  p6v_vt = potion_class(P, 0, par, iv);
  nm = potion_str(P, "Version");
  ((struct PNVtable *)potion_fwd(p6v_vt))->name = nm;
  PN_TOUCH(p6v_vt);
  potion_table_set(P, p6ty_tab, nm, p6v_vt);
  for (i = 0; m[i].n; i++) potion_send(p6v_vt, PN_def, potion_str(P, m[i].n), PN_FUNC(m[i].f, (char *)m[i].sig));
  potion_method(P->lobby, "p6_version", p6_version, "s=o");
}
