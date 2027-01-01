/* p6set.c - Set SetHash Bag BagHash Mix MixHash and the set operators (included by libp6.c)
 * An object has the keys, the weights (True counts as 1) and an index: the text of a key (p6l_key: as ===) => its position. */
static PN p6s_vt[6];
static const char *p6s_names[6] = { "Set", "SetHash", "Bag", "BagHash", "Mix", "MixHash" };
enum { S_KEYS, S_VALS, S_IDX };
#define P6S(o, i) (((struct PNObject *)potion_fwd(o))->ivars[i])
#define P6S_N(o) ((long)PN_TUPLE_LEN(P6S(o, S_KEYS)))

static int p6s_kindname(const char *s) { int i; for (i = 0; i < 6; i++) if (!strcmp(p6s_names[i], s)) return i; return -1; }
static int p6s_kind(PN v) { int i; if (PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER) for (i = 0; i < 6; i++) if (p6s_vt[i] && PN_TYPE(v) == ((struct PNVtable *)potion_fwd(p6s_vt[i]))->type) return i; return -1; }
static int p6s_tkind(PN v) { int i; if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE) for (i = 0; i < 6; i++) if (p6s_vt[i] == v || potion_fwd(p6s_vt[i]) == potion_fwd(v)) return i; return -1; }
static PN p6s_make(Potion *P, int kind) {
  PN k = PN_TUP0(), v = PN_TUP0(), t = potion_table_empty(P), o = potion_object_new(P, PN_NIL, p6s_vt[kind]);
  P6S(o, S_KEYS) = k; P6S(o, S_VALS) = v; P6S(o, S_IDX) = t;
  PN_TOUCH(o);
  return o;
}
static long p6s_find(Potion *P, PN o, PN key) {
  PN r = potion_table_at(P, PN_NIL, P6S(o, S_IDX), p6l_key(P, key));
  return PN_IS_INT(r) ? PN_INT(r) : -1;
}
static PN p6s_weight(Potion *P, PN o, PN key) { long i = p6s_find(P, o, key); return i < 0 ? PN_ZERO : PN_TUPLE_AT(P6S(o, S_VALS), i); }
static void p6s_set(Potion *P, PN o, PN key, PN w) { /* a weight of 0 removes the key */
  long i = p6s_find(P, o, key), n;
  PN t;
  if (p6c_dbl(w) == 0) {
    if (i < 0) return;
    n = P6S_N(o) - 1;
    potion_send(P6S(o, S_IDX), PN_STR("remove"), p6l_key(P, key));
    if (i < n) {
      PN last = PN_TUPLE_AT(P6S(o, S_KEYS), n);
      PN_TUPLE_AT(P6S(o, S_KEYS), i) = last;
      PN_TUPLE_AT(P6S(o, S_VALS), i) = PN_TUPLE_AT(P6S(o, S_VALS), n);
      PN_TOUCH(P6S(o, S_KEYS)); PN_TOUCH(P6S(o, S_VALS));
      potion_table_put(P, PN_NIL, P6S(o, S_IDX), p6l_key(P, last), PN_NUM(i));
    }
    PN_GET_TUPLE(P6S(o, S_KEYS))->len = (PN_SIZE)n;
    PN_GET_TUPLE(P6S(o, S_VALS))->len = (PN_SIZE)n;
    return;
  }
  if (i >= 0) { PN_TUPLE_AT(P6S(o, S_VALS), i) = w; PN_TOUCH(P6S(o, S_VALS)); return; }
  n = P6S_N(o);
  t = P6S(o, S_KEYS); t = PN_PUSH(t, key); P6S(o, S_KEYS) = t; PN_TOUCH(o);
  t = P6S(o, S_VALS); t = PN_PUSH(t, w); P6S(o, S_VALS) = t; PN_TOUCH(o);
  potion_table_put(P, PN_NIL, P6S(o, S_IDX), p6l_key(P, key), PN_NUM(n));
}
static PN p6s_num(Potion *P, PN v) { /* a weight: True 1, a string its number */
  v = p6_ev(P, v);
  if (v == PN_TRUE) return PN_NUM(1);
  if (v == PN_FALSE || v == PN_NIL) return PN_ZERO;
  if (PN_IS_NUM(v) || PN_IS_BIG(v)) return v;
  if (PN_IS_STR(v)) return p6c_num(P, p6c_dbl(v));
  return p6_nv(P, v);
}
/* K with the weight W to O: a Set takes the truth, a Bag integers, a Mix any number */
static void p6s_add(Potion *P, PN o, int level, PN k, PN w) {
  if (!level) { if (p6_sm_true(p6_bool(P, PN_NIL, PN_NIL, w))) p6s_set(P, o, k, PN_NUM(1)); return; }
  w = p6s_num(P, w);
  if (level == 1 && PN_IS_DBL(w)) w = PN_NUM((int64_t)PN_DBL(w));
  w = potion_send(p6s_weight(P, o, k), PN_STR("+"), w);
  if (level == 1 && p6c_dbl(w) < 0) w = PN_ZERO;
  p6s_set(P, o, k, w);
}
/* the items of V to O; PAIRS: a Pair is key => weight (.Bag), else an item (bag(..)) */
static void p6s_fill(Potion *P, PN o, int level, PN v, int pairs) {
  long i;
  int k;
  if ((k = p6s_kind(v)) >= 0) { for (i = 0; i < P6S_N(v); i++) p6s_add(P, o, level, PN_TUPLE_AT(P6S(v, S_KEYS), i), level ? PN_TUPLE_AT(P6S(v, S_VALS), i) : PN_TRUE); return; }
  if (p6l_ispair(v) && pairs) { p6s_add(P, o, level, PN_TUPLE_AT(v, 0), PN_TUPLE_AT(v, 1)); return; }
  if (PN_IS_TABLE(v)) {
    PN ks = p6_sorted_keys(P, v);
    for (i = 0; i < (long)PN_TUPLE_LEN(ks); i += 2) {
      PN key = PN_TUPLE_AT(ks, i + 1), w = potion_table_at(P, PN_NIL, v, key);
      if (pairs) p6s_add(P, o, level, key, w); else p6s_add(P, o, level, p6l_mkpair(P, key, w), PN_TRUE);
    }
    return;
  }
  if (p6_is_lazy(v)) { p6_die(P, PN_NIL, PN_NIL, PN_STR("Cannot coerce a lazy list onto a QuantHash")); return; }
  if (PN_IS_TUPLE(v) && !p6l_ispair(v)) {
    for (i = 0; i < (long)PN_TUPLE_LEN(v); i++) {
      PN x = PN_TUPLE_AT(v, i);
      if (pairs && (p6l_ispair(x) || PN_IS_TABLE(x))) p6s_fill(P, o, level, x, 1);
      else p6s_add(P, o, level, x, PN_TRUE);
    }
    return;
  }
  if (v != PN_NIL) p6s_add(P, o, level, v, PN_TRUE);
}
/* set(..), Bag.new(..): LIST are the arguments; a single list is the list of the items */
static PN p6s_new(Potion *P, int kind, PN list) {
  PN o = p6s_make(P, kind), v;
  PN_SIZE i;
  if (PN_TUPLE_LEN(list) == 1 && p6s_kind(v = PN_TUPLE_AT(list, 0)) < 0 && !p6l_ispair(v)) { p6s_fill(P, o, kind / 2, v, 0); return o; }
  for (i = 0; i < PN_TUPLE_LEN(list); i++) p6s_add(P, o, kind / 2, PN_TUPLE_AT(list, i), PN_TRUE);
  return o;
}
static PN p6_setnew(Potion *P, PN cl, PN self, PN name, PN list) { int k = p6s_kindname(PN_STR_PTR(name)); return p6s_new(P, k < 0 ? 0 : k, list); }
static PN p6_settype(Potion *P, PN cl, PN self, PN name) { int k = p6s_kindname(PN_STR_PTR(name)); return p6s_vt[k < 0 ? 0 : k]; }
static PN p6s_conv(Potion *P, PN v, int kind) { /* V.Bag */
  PN o;
  if (p6s_kind(v) == kind && !(kind & 1)) return v;
  o = p6s_make(P, kind);
  p6s_fill(P, o, kind / 2, v, 1);
  return o;
}
static PN p6s_coerce(Potion *P, PN cl, PN self) { return p6s_conv(P, self, (int)PN_INT(PN_CLOSURE(cl)->data[0])); }
#define P6S_OBJ() if (p6s_kind(self) < 0) return PN_NIL
static PN p6s_wval(PN o, long i) { return p6s_kind(o) < 2 ? PN_TRUE : PN_TUPLE_AT(P6S(o, S_VALS), i); }
static PN p6s_keys(Potion *P, PN cl, PN self) { P6S_OBJ(); return p6l_slice(P, P6S(self, S_KEYS), 0, P6S_N(self)); }
static PN p6s_list(Potion *P, PN self, int what) { /* 'p' pairs 'v' values 'K' kv 'x' every key as often as its weight, 'i' inverted */
  PN out = PN_TUP0(), p;
  long i, j;
  for (i = 0; i < P6S_N(self); i++) {
    PN k = PN_TUPLE_AT(P6S(self, S_KEYS), i);
    if (what == 'p') { p = p6l_mkpair(P, k, p6s_wval(self, i)); out = PN_PUSH(out, p); }
    else if (what == 'i') { p = p6l_mkpair(P, p6s_wval(self, i), k); out = PN_PUSH(out, p); }
    else if (what == 'v') out = PN_PUSH(out, p6s_wval(self, i));
    else if (what == 'K') { out = PN_PUSH(out, k); out = PN_PUSH(out, p6s_wval(self, i)); }
    else for (j = (long)p6c_dbl(PN_TUPLE_AT(P6S(self, S_VALS), i)); j > 0; j--) out = PN_PUSH(out, PN_TUPLE_AT(P6S(self, S_KEYS), i));
  }
  return out;
}
static PN p6s_values(Potion *P, PN cl, PN self) { P6S_OBJ(); return p6s_list(P, self, 'v'); }
static PN p6s_pairs(Potion *P, PN cl, PN self) { P6S_OBJ(); return p6s_list(P, self, 'p'); }
static PN p6s_kv(Potion *P, PN cl, PN self) { P6S_OBJ(); return p6s_list(P, self, 'K'); }
static PN p6s_kxxv(Potion *P, PN cl, PN self) { P6S_OBJ(); return p6s_list(P, self, 'x'); }
static PN p6s_invert(Potion *P, PN cl, PN self) { P6S_OBJ(); return p6s_list(P, self, 'i'); }
static PN p6s_elems(Potion *P, PN cl, PN self) { return p6s_kind(self) < 0 ? PN_NUM(1) : PN_NUM(P6S_N(self)); }
static PN p6s_total(Potion *P, PN cl, PN self) {
  PN t = PN_ZERO;
  long i;
  P6S_OBJ();
  for (i = 0; i < P6S_N(self); i++) t = potion_send(t, PN_STR("+"), PN_TUPLE_AT(P6S(self, S_VALS), i));
  return t;
}
static PN p6s_bool(Potion *P, PN cl, PN self) { return PN_BOOL(p6s_kind(self) >= 0 && P6S_N(self) > 0); }
static PN p6s_default(Potion *P, PN cl, PN self) { return (p6s_kind(self) < 0 ? p6s_tkind(self) : p6s_kind(self)) < 2 ? PN_FALSE : PN_ZERO; }
static PN p6s_at(Potion *P, PN cl, PN self, PN key) {
  PN w;
  P6S_OBJ();
  if (PN_IS_TUPLE(key) && !p6l_ispair(key)) { PN out = PN_TUP0(); PN_SIZE i; for (i = 0; i < PN_TUPLE_LEN(key); i++) { w = p6s_at(P, cl, self, PN_TUPLE_AT(key, i)); out = PN_PUSH(out, w); } return out; }
  w = p6s_weight(P, self, key);
  return p6s_kind(self) < 2 ? PN_BOOL(w != PN_ZERO) : w;
}
static PN p6s_exists(Potion *P, PN cl, PN self, PN key) { P6S_OBJ(); return PN_BOOL(p6s_find(P, self, key) >= 0); }
static PN p6s_immut(Potion *P, PN self) {
  char b[120];
  snprintf(b, sizeof b, "Cannot modify an immutable %s", p6s_names[p6s_kind(self)]);
  return p6_die(P, PN_NIL, self, potion_str(P, b));
}
static PN p6s_put(Potion *P, PN cl, PN self, PN key, PN w) {
  int k = p6s_kind(self);
  P6S_OBJ();
  if (!(k & 1)) return p6s_immut(P, self);
  if (k == 1) { p6s_set(P, self, key, p6_sm_true(p6_bool(P, cl, self, w)) ? PN_NUM(1) : PN_ZERO); return w; }
  w = p6s_num(P, w);
  if (k == 3) { if (PN_IS_DBL(w)) w = PN_NUM((int64_t)PN_DBL(w)); if (p6c_dbl(w) < 0) { p6s_set(P, self, key, PN_ZERO); return w; } }
  p6s_set(P, self, key, w);
  return w;
}
static PN p6s_delete(Potion *P, PN cl, PN self, PN key) {
  PN w;
  P6S_OBJ();
  if (!(p6s_kind(self) & 1)) return p6s_immut(P, self);
  w = p6s_at(P, cl, self, key);
  p6s_set(P, self, key, PN_ZERO);
  return w;
}
static void p6s_sorted(Potion *P, PN o, long *ix) { /* the positions, by the key text */
  long n = P6S_N(o), i, j;
  for (i = 0; i < n; i++) {
    for (j = i; j > 0 && PN_INT(p6_cmp(P, PN_NIL, PN_NIL, PN_TUPLE_AT(P6S(o, S_KEYS), ix[j - 1]), PN_TUPLE_AT(P6S(o, S_KEYS), i))) > 0; j--) ix[j] = ix[j - 1];
    ix[j] = i;
  }
}
/* Set(a b), Bag(a(2) b); .raku: Set.new("a","b"), ("a"=>2,"b"=>1).Bag */
static PN p6s_text(Potion *P, PN self, int raku) {
  int k = p6s_kind(self), t = p6s_tkind(self);
  long n, i, *ix;
  PN r, s;
  if (k < 0) { if (raku) return potion_str(P, p6s_names[t < 0 ? 0 : t]); r = potion_strcat(P, "(", p6s_names[t < 0 ? 0 : t]); return potion_strcat(P, PN_STR_PTR(r), ")"); }
  n = P6S_N(self);
  ix = malloc((size_t)(n + 1) * sizeof *ix);
  if (!ix) potion_allocation_error();
  p6s_sorted(P, self, ix);
  if (raku && !n) { free(ix); if (k & 1) { r = potion_strcat(P, p6s_names[k], ".new"); return potion_strcat(P, PN_STR_PTR(r), "()"); } return PN_STR(k == 0 ? "set()" : k == 2 ? "bag()" : "mix()"); }
  r = raku ? k < 2 || !n ? potion_strcat(P, p6s_names[k], n || k < 2 ? ".new(" : ".new(") : PN_STR("(") : potion_strcat(P, p6s_names[k], "(");
  for (i = 0; i < n; i++) {
    PN key = PN_TUPLE_AT(P6S(self, S_KEYS), ix[i]), w = PN_TUPLE_AT(P6S(self, S_VALS), ix[i]);
    if (i) r = potion_strcat(P, PN_STR_PTR(r), raku ? "," : " ");
    s = raku ? p6_raku(P, key, 0) : p6_gist(P, key, 0);
    if (raku && p6l_ispair(key)) { s = potion_strcat(P, "(", PN_STR_PTR(s)); s = potion_strcat(P, PN_STR_PTR(s), ")"); }
    r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(s));
    w = PN_TUPLE_AT(P6S(self, S_VALS), ix[i]);
    if (k < 2 || (!raku && w == PN_NUM(1))) continue;
    s = p6c_str(P, w);
    if (!raku) { s = potion_strcat(P, "(", PN_STR_PTR(s)); s = potion_strcat(P, PN_STR_PTR(s), ")"); } else s = potion_strcat(P, "=>", PN_STR_PTR(s));
    r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(s));
  }
  free(ix);
  r = potion_strcat(P, PN_STR_PTR(r), ")");
  if (raku && k >= 2 && n) { r = potion_strcat(P, PN_STR_PTR(r), "."); r = potion_strcat(P, PN_STR_PTR(r), p6s_names[k]); }
  return r;
}
static PN p6s_gist(Potion *P, PN cl, PN self) { return p6s_text(P, self, 0); }
static PN p6s_raku(Potion *P, PN cl, PN self) { return p6s_text(P, self, 1); }
static PN p6s_str(Potion *P, PN cl, PN self) { /* a b(2) */
  PN r, s;
  const char *p;
  if (p6s_kind(self) < 0) return PN_STR("");
  s = p6s_text(P, self, 0);
  p = strchr(PN_STR_PTR(s), '(') + 1;
  r = PN_STRN(p, strlen(p) - 1);
  return r;
}
static int p6s_same(Potion *P, PN a, PN b) { /* the same keys and weights */
  long i;
  if (P6S_N(a) != P6S_N(b)) return 0;
  for (i = 0; i < P6S_N(a); i++) if (p6c_dbl(PN_TUPLE_AT(P6S(a, S_VALS), i)) != p6c_dbl(p6s_weight(P, b, PN_TUPLE_AT(P6S(a, S_KEYS), i)))) return 0;
  return 1;
}
/* the operators: 'u' union 'i' intersection 'd' difference 's' symmetric difference 'a' addition 'm' multiplication;
 * predicates: 'e' elem 'c' cont '<' '{' (<=) '>' '}' (>=) '=' ; a capital X in *NEG for the negated signs */
static int p6s_op(const char *s, int *neg) {
  static const struct { const char *s; char op, neg; } t[] = {
    { "(|)", 'u', 0 }, { "∪", 'u', 0 }, { "(&)", 'i', 0 }, { "∩", 'i', 0 }, { "(-)", 'd', 0 }, { "∖", 'd', 0 }, { "(^)", 's', 0 }, { "⊖", 's', 0 },
    { "(+)", 'a', 0 }, { "⊎", 'a', 0 }, { "(.)", 'm', 0 }, { "⊍", 'm', 0 }, { "(elem)", 'e', 0 }, { "∈", 'e', 0 }, { "∉", 'e', 1 }, { "(cont)", 'c', 0 },
    { "∋", 'c', 0 }, { "∌", 'c', 1 }, { "(<)", '<', 0 }, { "⊂", '<', 0 }, { "⊄", '<', 1 }, { "(>)", '>', 0 }, { "⊃", '>', 0 }, { "⊅", '>', 1 },
    { "(<=)", '{', 0 }, { "⊆", '{', 0 }, { "⊈", '{', 1 }, { "(>=)", '}', 0 }, { "⊇", '}', 0 }, { "⊉", '}', 1 }, { "(==)", '=', 0 }, { "≡", '=', 0 }, { "≢", '=', 1 }, { 0, 0, 0 } };
  int i, n = 0;
  if (*s == '!') { n = 1; s++; }
  for (i = 0; t[i].s; i++) if (!strcmp(t[i].s, s)) { *neg = n ^ t[i].neg; return t[i].op; }
  return 0;
}
static int p6s_level(PN v) { int k = p6s_kind(v); if (k < 0) k = -1; return k < 0 ? 0 : k / 2; }
static int p6s_subset(Potion *P, PN a, PN b) { /* a <= b */
  long i;
  for (i = 0; i < P6S_N(a); i++) { PN k = PN_TUPLE_AT(P6S(a, S_KEYS), i); if (p6c_dbl(PN_TUPLE_AT(P6S(a, S_VALS), i)) > p6c_dbl(p6s_weight(P, b, k))) return 0; }
  for (i = 0; i < P6S_N(b); i++) { PN k = PN_TUPLE_AT(P6S(b, S_KEYS), i); if (p6c_dbl(p6s_weight(P, a, k)) > p6c_dbl(PN_TUPLE_AT(P6S(b, S_VALS), i))) return 0; }
  return 1;
}
static PN p6s_apply(Potion *P, int op, PN l) {
  long n = (long)PN_TUPLE_LEN(l), i, j;
  int level = 0, mut = 0, k, neg = 0;
  PN r, sets = PN_TUP0();
  (void)neg;
  for (i = 0; i < n; i++) { k = p6s_level(PN_TUPLE_AT(l, i)); if (k > level) level = k; }
  if (strchr("ec", op)) { /* membership */
    PN x = PN_TUPLE_AT(l, op == 'c'), s = PN_TUPLE_AT(l, op == 'e');
    if (p6_is_lazy(s)) { /* an endless list: looked through up to the value */
      long q;
      PN v;
      if (p6_isrng(s)) return PN_BOOL(p6_rng_has(P, x, s));
      for (q = 0; (v = p6_lazyat(P, s, q)) != PN_NIL; q++) if (p6_val_eq(P, PN_NIL, PN_NIL, v, x) == PN_TRUE) return PN_TRUE;
      return PN_FALSE;
    }
    if (PN_IS_TABLE(s)) { PN v = p6_atkey(P, PN_NIL, PN_NIL, s, x); return PN_BOOL(p6_sm_true(p6_bool(P, PN_NIL, PN_NIL, v))); }
    return PN_BOOL(p6s_find(P, p6s_conv(P, s, p6s_level(s) * 2), x) >= 0);
  }
  if (strchr("<>{}=", op)) {
    PN a = p6s_conv(P, PN_TUPLE_AT(l, 0), level * 2), b = p6s_conv(P, PN_TUPLE_AT(l, 1), level * 2);
    if (op == '=') return PN_BOOL(p6s_same(P, a, b));
    if (op == '>' || op == '}') { PN t = a; a = b; b = t; }
    return PN_BOOL(p6s_subset(P, a, b) && ((op == '{' || op == '}') || !p6s_same(P, a, b)));
  }
  if (strchr("am", op) && !level) level = 1;
  if (n) { k = p6s_kind(PN_TUPLE_AT(l, 0)); mut = k >= 0 && (k & 1); }
  r = p6s_make(P, level * 2 + mut);
  if (!n) return r;
  for (i = 0; i < n; i++) { PN s = p6s_conv(P, PN_TUPLE_AT(l, i), level * 2); sets = PN_PUSH(sets, s); }
  if (op == 's' && n > 2) { /* each key: the highest weight less the second one */
    for (i = 0; i < n; i++) {
      PN s = PN_TUPLE_AT(sets, i);
      for (j = 0; j < P6S_N(s); j++) {
        PN key = PN_TUPLE_AT(P6S(s, S_KEYS), j);
        double a = -HUGE_VAL, b = -HUGE_VAL;
        long q;
        for (q = 0; q < n; q++) { double w = p6c_dbl(p6s_weight(P, PN_TUPLE_AT(sets, q), key)); if (w > a) { b = a; a = w; } else if (w > b) b = w; }
        p6s_set(P, r, key, p6c_num(P, a - b));
      }
    }
    return r;
  }
  p6s_fill(P, r, level, PN_TUPLE_AT(sets, 0), 1);
  for (i = 1; i < n; i++) {
    PN s = PN_TUPLE_AT(sets, i), ks;
    if (op == 'i' || op == 'm') { /* the keys of both */
      ks = p6s_keys(P, PN_NIL, r);
      for (j = 0; j < (long)PN_TUPLE_LEN(ks); j++) {
        PN key = PN_TUPLE_AT(ks, j), w = p6s_weight(P, r, key), x = p6s_weight(P, s, key);
        if (p6s_find(P, s, key) < 0) w = PN_ZERO;
        else if (op == 'm') w = level ? potion_send(w, PN_STR("*"), x) : w;
        else if (p6c_dbl(x) < p6c_dbl(w)) w = x;
        p6s_set(P, r, key, w);
      }
      continue;
    }
    for (j = 0; j < P6S_N(s); j++) {
      PN key = PN_TUPLE_AT(P6S(s, S_KEYS), j), x = PN_TUPLE_AT(P6S(s, S_VALS), j), w = p6s_weight(P, r, key);
      int has = p6s_find(P, r, key) >= 0;
      if (op == 'u') { if (!has || p6c_dbl(x) > p6c_dbl(w)) p6s_set(P, r, key, x); }
      else if (op == 'a') p6s_set(P, r, key, potion_send(w, PN_STR("+"), x));
      else if (op == 'd') { w = potion_send(w, PN_STR("-"), x); p6s_set(P, r, key, level < 2 && p6c_dbl(w) < 0 ? PN_ZERO : w); }
      else { w = potion_send(w, PN_STR("-"), x); if (p6c_dbl(w) < 0) w = potion_send(PN_ZERO, PN_STR("-"), w); p6s_set(P, r, key, w); }
    }
  }
  return r;
}
static PN p6_setop(Potion *P, PN cl, PN self, PN op, PN l) {
  int neg = 0, o = p6s_op(PN_STR_PTR(op), &neg);
  PN r = p6s_apply(P, o, l);
  return neg ? PN_BOOL(r != PN_TRUE) : r;
}
/* &infix:<(|)>: any number of operands; one is coerced, none gives the empty one (the predicates: True) */
static PN p6s_fncall(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d, PN e, PN f, PN g) { /* 10 C arguments: as many as a call site pads */
  PN in[7] = { a, b, c, d, e, f, g }, l = PN_TUP0();
  int i, n, neg = 0, o = p6s_op(PN_STR_PTR(PN_CLOSURE(cl)->data[0]), &neg);
  for (n = 7; n > 0 && (in[n - 1] == PN_P5NOARG || in[n - 1] == PN_NIL); n--) { }
  for (i = 0; i < n; i++) l = PN_PUSH(l, in[i]);
  if (n < 2 && strchr("ec<>{}=", o)) return PN_TRUE;
  return p6_setop(P, PN_NIL, PN_NIL, PN_CLOSURE(cl)->data[0], l);
}
static PN p6_setfn(Potion *P, PN cl, PN self, PN op) {
  PN c = potion_closure_new(P, (PN_F)p6s_fncall, potion_sig(P, "|a=o,b=o,c=o,d=o,e=o,f=o,g=o"), 1);
  PN_CLOSURE(c)->data[0] = op;
  PN_TOUCH(c);
  return c;
}
/* pick, roll, grab: by the weights */
static long p6s_rnd(Potion *P, PN o) {
  double t = 0, x;
  long i, n = P6S_N(o);
  for (i = 0; i < n; i++) { double w = p6c_dbl(PN_TUPLE_AT(P6S(o, S_VALS), i)); if (w > 0) t += w; }
  if (t <= 0) return -1;
  x = t * ((double)(potion_rand_int() & 0x7fffffff) / 2147483648.0);
  for (i = 0; i < n; i++) { double w = p6c_dbl(PN_TUPLE_AT(P6S(o, S_VALS), i)); if (w <= 0) continue; if (x < w) return i; x -= w; }
  return n - 1;
}
static PN p6s_draw(Potion *P, PN self, PN cnt, int roll, int grab, int pairs) {
  PN o = self, out = PN_TUP0(), x;
  long i, n, k = p6s_kind(self);
  int one = cnt == PN_NIL || cnt == PN_P5NOARG;
  if (k < 0) return PN_NIL;
  if (grab && !(k & 1)) return p6s_immut(P, self);
  if (!roll && !grab && k >= 4) return p6_die(P, PN_NIL, self, PN_STR(".pick is not supported on a Mix, maybe use .roll instead?"));
  if (!roll && !grab) { o = p6s_make(P, k | 1); p6s_fill(P, o, k / 2, self, 1); }
  if (PN_IS_CLOSURE(cnt)) cnt = p6_invoke(P, cnt, P->lobby, PN_TUP(pairs ? PN_NUM(P6S_N(self)) : p6s_total(P, PN_NIL, self)));
  n = one ? 1 : p6_is_whatever(cnt) || p6_isinf(cnt) ? LONG_MAX : (long)p6c_dbl(p6_nv(P, cnt));
  if (roll && n == LONG_MAX) return p6_lazyfn(P, self, 'r', PN_NIL);
  for (i = 0; i < n; i++) {
    long j = pairs ? (P6S_N(o) ? potion_rand_int() % P6S_N(o) : -1) : p6s_rnd(P, o);
    if (j < 0) break;
    x = PN_TUPLE_AT(P6S(o, S_KEYS), j);
    if (pairs) { PN p = p6l_mkpair(P, x, p6s_wval(o, j)); p6s_set(P, o, PN_TUPLE_AT(P6S(o, S_KEYS), j), PN_ZERO); x = p; }
    else if (!roll) { PN w = potion_send(PN_TUPLE_AT(P6S(o, S_VALS), j), PN_STR("-"), PN_NUM(1)); p6s_set(P, o, x, w); }
    if (one) return x;
    out = PN_PUSH(out, x);
  }
  return one ? PN_NIL : out;
}
static PN p6s_pick(Potion *P, PN cl, PN self, PN n) { return p6s_draw(P, self, n, 0, 0, 0); }
static PN p6s_roll(Potion *P, PN cl, PN self, PN n) { return p6s_draw(P, self, n, 1, 0, 0); }
static PN p6s_grab(Potion *P, PN cl, PN self, PN n) { return p6s_draw(P, self, n, 0, 1, 0); }
static PN p6s_grabpairs(Potion *P, PN cl, PN self, PN n) { return p6s_draw(P, self, n, 0, 1, 1); }
static PN p6s_pickpairs(Potion *P, PN cl, PN self, PN n) { return p6s_draw(P, self, n, 0, 0, 1); }
static PN p6s_extreme(Potion *P, PN self, int max) {
  PN out = PN_TUP0(), p;
  long i, n;
  double b = 0;
  P6S_OBJ();
  n = P6S_N(self);
  for (i = 0; i < n; i++) { double w = p6c_dbl(PN_TUPLE_AT(P6S(self, S_VALS), i)); if (!i || (max ? w > b : w < b)) b = w; }
  for (i = 0; i < n; i++) if (p6c_dbl(PN_TUPLE_AT(P6S(self, S_VALS), i)) == b) { p = p6l_mkpair(P, PN_TUPLE_AT(P6S(self, S_KEYS), i), p6s_wval(self, i)); out = PN_PUSH(out, p); }
  return out;
}
static PN p6s_minpairs(Potion *P, PN cl, PN self) { return p6s_extreme(P, self, 0); }
static PN p6s_maxpairs(Potion *P, PN cl, PN self) { return p6s_extreme(P, self, 1); }
static PN p6s_tohash(Potion *P, PN cl, PN self) {
  PN t = potion_table_empty(P);
  long i;
  P6S_OBJ();
  for (i = 0; i < P6S_N(self); i++) { PN k = p6_strval(P, PN_TUPLE_AT(P6S(self, S_KEYS), i)); potion_table_put(P, PN_NIL, t, k, p6s_wval(self, i)); }
  return t;
}
static PN p6s_clone(Potion *P, PN cl, PN self) { PN o; int k = p6s_kind(self); if (k < 0 || !(k & 1)) return self; o = p6s_make(P, k); p6s_fill(P, o, k / 2, self, 1); return o; }
static PN p6s_fwd(Potion *P, PN cl, PN self, PN a, PN b) { /* a list method over the pairs */
  PN l;
  P6S_OBJ();
  l = p6s_list(P, self, 'p');
  return potion_send(l, PN_CLOSURE(cl)->data[0], a, b);
}
static PN p6s_tnew(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d, PN e, PN f, PN g) { /* $type.new(..) */
  PN in[7] = { a, b, c, d, e, f, g }, l = PN_TUP0();
  int i, n, k = p6s_tkind(self);
  if (k < 0) k = p6s_kind(self);
  for (n = 7; n > 0 && (in[n - 1] == PN_P5NOARG || in[n - 1] == PN_NIL); n--) { }
  for (i = 0; i < n; i++) l = PN_PUSH(l, in[i]);
  return p6s_new(P, k, l);
}
static PN p6s_frompairs(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d, PN e, PN f, PN g) {
  PN in[7] = { a, b, c, d, e, f, g }, o;
  int i, k = p6s_tkind(self);
  if (k < 0) k = p6s_kind(self);
  o = p6s_make(P, k);
  for (i = 0; i < 7; i++) if (in[i] != PN_P5NOARG && in[i] != PN_NIL) p6s_fill(P, o, k / 2, in[i], 1);
  return o;
}
static PN p6s_eq(Potion *P, PN a, PN b) { return PN_BOOL(p6s_kind(a) == p6s_kind(b) && p6s_same(P, a, b)); } /* eqv */
/* X ~~ $set: the same elements; of a Bag also the weights */
static PN p6s_accepts(Potion *P, PN a, PN s) { return PN_BOOL(p6s_same(P, p6s_conv(P, a, p6s_kind(s) & ~1), s)); }
static int p6s_isa(PN v, const char *t) { /* 1 yes, 0 no, -1 no QuantHash name */
  int k = p6s_kind(v), q = p6s_kindname(t);
  if (k < 0) k = p6s_tkind(v);
  if (q >= 0) return k == q;
  if (!strcmp(t, "Setty")) return k == 0 || k == 1;
  if (!strcmp(t, "Baggy")) return k >= 2;
  if (!strcmp(t, "Mixy")) return k >= 4;
  if (!strcmp(t, "QuantHash")) return k >= 0;
  if (k >= 0 && (!strcmp(t, "Associative") || !strcmp(t, "Any") || !strcmp(t, "Mu"))) return 1;
  return -1;
}
static PN p6s_sm(Potion *P, PN cl, PN self, PN o) { return p6s_kind(o) < 0 ? PN_NUM(-1) : PN_NUM(p6s_same(P, self, o) ? 0 : -1); }

static void p6_set_init(Potion *P) {
  static const struct { const char *n; PN_F f; const char *sig; } m[] = {
    { "keys", (PN_F)p6s_keys, 0 }, { "values", (PN_F)p6s_values, 0 }, { "kv", (PN_F)p6s_kv, 0 }, { "pairs", (PN_F)p6s_pairs, 0 }, { "list", (PN_F)p6s_pairs, 0 }, { "List", (PN_F)p6s_pairs, 0 },
    { "Array", (PN_F)p6s_pairs, 0 }, { "Seq", (PN_F)p6s_pairs, 0 }, { "antipairs", (PN_F)p6s_invert, 0 }, { "invert", (PN_F)p6s_invert, 0 }, { "kxxv", (PN_F)p6s_kxxv, 0 }, { "elems", (PN_F)p6s_elems, 0 },
    { "total", (PN_F)p6s_total, 0 }, { "Numeric", (PN_F)p6s_total, 0 }, { "Int", (PN_F)p6s_total, 0 }, { "Num", (PN_F)p6s_total, 0 }, { "Bool", (PN_F)p6s_bool, 0 }, { "default", (PN_F)p6s_default, 0 },
    { "at", (PN_F)p6s_at, "k=o" }, { "AT-KEY", (PN_F)p6s_at, "k=o" }, { "exists", (PN_F)p6s_exists, "k=o" }, { "EXISTS-KEY", (PN_F)p6s_exists, "k=o" }, { "put", (PN_F)p6s_put, "k=o,v=o" },
    { "ASSIGN-KEY", (PN_F)p6s_put, "k=o,v=o" }, { "delete", (PN_F)p6s_delete, "k=o" }, { "DELETE-KEY", (PN_F)p6s_delete, "k=o" }, { "gist", (PN_F)p6s_gist, 0 }, { "raku", (PN_F)p6s_raku, 0 }, { "perl", (PN_F)p6s_raku, 0 },
    { "Str", (PN_F)p6s_str, 0 }, { "string", (PN_F)p6s_str, 0 }, { "pick", (PN_F)p6s_pick, "|n=o" }, { "roll", (PN_F)p6s_roll, "|n=o" }, { "grab", (PN_F)p6s_grab, "|n=o" },
    { "grabpairs", (PN_F)p6s_grabpairs, "|n=o" }, { "pickpairs", (PN_F)p6s_pickpairs, "|n=o" }, { "minpairs", (PN_F)p6s_minpairs, 0 }, { "maxpairs", (PN_F)p6s_maxpairs, 0 }, { "hash", (PN_F)p6s_tohash, 0 },
    { "Hash", (PN_F)p6s_tohash, 0 }, { "Map", (PN_F)p6s_tohash, 0 }, { "clone", (PN_F)p6s_clone, 0 }, { "cmp", (PN_F)p6s_sm, "o=o" }, { "new", (PN_F)p6s_tnew, "|a=o,b=o,c=o,d=o,e=o,f=o,g=o" },
    { "new-from-pairs", (PN_F)p6s_frompairs, "|a=o,b=o,c=o,d=o,e=o,f=o,g=o" }, { 0, 0, 0 } };
  static const char *fw[] = { "map", "grep", "first", "sort", "join", "head", "tail", "reverse", "min", "max", "classify", "fmt", "flat", 0 };
  static const PN_SIZE st[] = { PN_TNIL, PN_TNUMBER, PN_TBOOLEAN, PN_TDOUBLE, PN_TSTRING, PN_TTUPLE, PN_TTABLE, PN_TBIGINT };
  int i, j;
  for (i = 0; i < 6; i++) potion_gc_root(P, &p6s_vt[i]);
  for (i = 0; i < 6; i++) {
    PN iv = PN_PUSH(PN_PUSH(PN_TUP(PN_STR("__keys")), PN_STR("__vals")), PN_STR("__idx"));
    p6s_vt[i] = potion_class(P, 0, i ? p6s_vt[0] : 0, i ? PN_NIL : iv);
    if (i) ((struct PNVtable *)potion_fwd(p6s_vt[i]))->meta = ((struct PNVtable *)potion_fwd(p6s_vt[0]))->meta; /* the methods of the type objects */
    iv = potion_str(P, p6s_names[i]);
    ((struct PNVtable *)potion_fwd(p6s_vt[i]))->name = iv;
    PN_TOUCH(p6s_vt[i]);
  }
  for (i = 0; m[i].n; i++) for (j = 0; j < 2; j++)
    potion_send(j ? (PN)((struct PNVtable *)potion_fwd(p6s_vt[0]))->meta : p6s_vt[0], PN_def, potion_str(P, m[i].n), PN_FUNC(m[i].f, (char *)m[i].sig));
  for (i = 0; fw[i]; i++) p6_en_meth(P, p6s_vt[0], fw[i], (PN_F)p6s_fwd, potion_str(P, fw[i]), PN_NIL, "|a=o,b=o");
  for (i = 0; i < 6; i++) {
    for (j = 0; j < 8; j++) p6_en_meth(P, PN_VTABLE(st[j]), p6s_names[i], (PN_F)p6s_coerce, PN_NUM(i), PN_NIL, "");
    p6_en_meth(P, p6s_vt[0], p6s_names[i], (PN_F)p6s_coerce, PN_NUM(i), PN_NIL, "");
  }
  potion_method(P->lobby, "p6_setnew", p6_setnew, "name=o,l=o");
  potion_method(P->lobby, "p6_settype", p6_settype, "name=o");
  potion_method(P->lobby, "p6_setop", p6_setop, "op=o,l=o");
  potion_method(P->lobby, "p6_setfn", p6_setfn, "op=o");
}
