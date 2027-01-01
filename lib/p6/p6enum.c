/* p6enum.c - Raku enumerations (included by libp6.c)
 *
 * enum Day <Mon Tue>: Day is a class whose parent is the class Enumeration (p6_en_base), Day::Mon an object of it with
 * three ivars: the key, the value (an Int or a Str) and the position in the declaration. The objects are made once, so
 * === is the identity; the list of them is kept in the method p6_envals of the class. An operator or native that wants
 * a number or a string gets it with p6_ev / p6_strval. */
#define P6_EN_KEY 0
#define P6_EN_VAL 1
#define P6_EN_POS 2
static PNType p6_en_base;
static PN p6_gist_say(Potion *P, PN cl, PN self);

static PN p6_en_iv(PN v, int i) { return ((struct PNObject *)potion_fwd(v))->ivars[i]; }
static struct PNVtable *p6_vt(PN vt) { return (struct PNVtable *)potion_fwd(vt); }
/* VT is an enum type (or the class of `VALUE but ROLE`) */
static int p6_en_isvt(Potion *P, PN vt) {
  int d;
  for (d = 0; d < 8 && vt; d++) {
    PNType p = p6_vt(vt)->parent;
    if (p == p6_en_base) return 1;
    if (p < PN_TUSER) return 0;
    vt = PN_VTABLE(p);
  }
  return 0;
}
static int p6_is_enum(Potion *P, PN v) {
  return p6_en_base && PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER && PN_TYPE(v) != p6_en_base && p6_en_isvt(P, PN_VTABLE(PN_TYPE(v)));
}
static int p6_is_enumtype(Potion *P, PN v) {
  return p6_en_base && PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE && p6_vt(v)->type != p6_en_base && p6_en_isvt(P, v);
}
/* the value of an enum value, any other value as it is */
static PN p6_ev(Potion *P, PN v) { return p6_is_enum(P, v) ? p6_en_iv(v, P6_EN_VAL) : v; }

/* V as an operand of a numeric operator: the value of an enum, the number of elements of a list or hash, of a match its text */
static PN p6_nv(Potion *P, PN v) {
  if (PN_IS_INT(v) || !PN_IS_PTR(v)) return v;
  if (PN_IS_TUPLE(v)) return p6_jkind(v) ? v : p6_is_lazy(v) ? PN_TUPLE_AT(v, 2) : PN_NUM(PN_TUPLE_LEN(v));
  if (PN_IS_TABLE(v)) {
    PN t = potion_table_at(P, PN_NIL, v, potion_str(P, "$text"));
    if (PN_IS_STR(t)) return p6c_num(P, atof(PN_STR_PTR(t)));
    t = potion_send(v, potion_str(P, "keys"));
    return PN_NUM(PN_IS_TUPLE(t) ? PN_TUPLE_LEN(t) : 0);
  }
  if (p6x_is(P, v)) return v;
  if (p6d_kind(P, v)) return p6d_num(P, v);
  if (p6f_is(P, v)) return p6f_throw(P, PN_NIL, v);
  if (p6n_isbuf(P, v)) return potion_send(v, potion_str(P, "elems"));
  if (p6s_kind(v) >= 0) return potion_send(v, potion_str(P, "total"));
  if (PN_TYPE(v) >= PN_TUSER && !p6_is_enum(P, v)) { /* an object that is Cool or Real */
    static const char *m[] = { "Numeric", "Bridge", 0 };
    int i;
    for (i = 0; m[i]; i++) {
      PN f = p6_ownmeth(P, v, m[i]);
      if (f != PN_NIL) { PN r = potion_send(v, potion_str(P, m[i])); return PN_IS_NUM(r) || PN_IS_BIG(r) || p6x_is(P, r) ? r : PN_IS_STR(r) ? p6c_num(P, p6c_dbl(r)) : v; }
    }
    return v;
  }
  return p6_ev(P, v);
}

static PN p6_en_const(Potion *P, PN cl, PN self) { return PN_CLOSURE(cl)->data[0]; }
static PN p6_en_vals(Potion *P, PN vt) {
  PN c = potion_lookup(P, PN_NIL, vt, potion_str(P, "p6_envals"));
  return PN_IS_CLOSURE(c) ? PN_CLOSURE(c)->data[0] : PN_TUP0();
}
static PN p6_en_byidx(Potion *P, PN self, long i) {
  PN vals = p6_en_vals(P, PN_VTABLE(PN_TYPE(self)));
  long n = (long)PN_TUPLE_LEN(vals);
  return n ? PN_TUPLE_AT(vals, i < 0 ? 0 : i >= n ? n - 1 : i) : self;
}
static int p6_str_same(PN a, PN b) {
  return PN_IS_STR(a) && PN_IS_STR(b) && PN_STR_LEN(a) == PN_STR_LEN(b) && !memcmp(PN_STR_PTR(a), PN_STR_PTR(b), PN_STR_LEN(a));
}

/* ---- the methods of a value ---- */
static PN p6_en_key(Potion *P, PN cl, PN self) { return p6_en_iv(self, P6_EN_KEY); }
static PN p6_en_value(Potion *P, PN cl, PN self) { return p6_en_iv(self, P6_EN_VAL); }
/* the Str of a numeric enum value is its key, of a string one its value */
static PN p6_en_str(Potion *P, PN cl, PN self) {
  PN v = p6_en_iv(self, P6_EN_VAL);
  return PN_IS_STR(v) ? v : p6_en_iv(self, P6_EN_KEY);
}
static PN p6_en_kv(Potion *P, PN cl, PN self) {
  PN t = PN_PUSH(PN_TUP0(), p6_en_iv(self, P6_EN_KEY));
  return PN_PUSH(t, p6_en_iv(self, P6_EN_VAL));
}
static PN p6_en_pair(Potion *P, PN cl, PN self) {
  return p6_pair(P, PN_NIL, PN_NIL, p6_en_iv(self, P6_EN_KEY), p6_en_iv(self, P6_EN_VAL));
}
static PN p6_en_raku(Potion *P, PN cl, PN self) {
  PN r, n = p6_vt(PN_VTABLE(PN_TYPE(self)))->name;
  r = potion_strcat(P, PN_IS_STR(n) ? PN_STR_PTR(n) : "", "::");
  return potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(p6_en_iv(self, P6_EN_KEY)));
}
static PN p6_en_num(Potion *P, PN cl, PN self) {
  PN v = p6_en_iv(self, P6_EN_VAL);
  return PN_IS_STR(v) ? p6c_num(P, p6c_dbl(v)) : v;
}
static PN p6_en_succ(Potion *P, PN cl, PN self) { return p6_en_byidx(P, self, PN_INT(p6_en_iv(self, P6_EN_POS)) + 1); }
static PN p6_en_pred(Potion *P, PN cl, PN self) { return p6_en_byidx(P, self, PN_INT(p6_en_iv(self, P6_EN_POS)) - 1); }
static PN p6_en_bool(Potion *P, PN cl, PN self) { return p6_bool(P, PN_NIL, PN_NIL, p6_en_iv(self, P6_EN_VAL)); }
static PN p6_en_not(Potion *P, PN cl, PN self) { return p6_en_bool(P, cl, self) == PN_TRUE ? PN_FALSE : PN_TRUE; }
static PN p6_en_print(Potion *P, PN cl, PN self) {
  PN s = p6_en_str(P, PN_NIL, self);
  fwrite(PN_STR_PTR(s), 1, PN_STR_LEN(s), stdout);
  return PN_TRUE;
}
/* Mon.abs, Mon.uc: the method of the value (data[1]: of the Str) */
static PN p6_en_fwd(Potion *P, PN cl, PN self, PN a, PN b) {
  PN v = PN_CLOSURE(cl)->data[1] == PN_TRUE ? p6_en_str(P, PN_NIL, self) : p6_en_iv(self, P6_EN_VAL);
  return potion_send(v, PN_CLOSURE(cl)->data[0], a, b);
}
static PN p6_en_fmt(Potion *P, PN cl, PN self, PN f) {
  PN v = PN_IS_STR(f) && !strchr(PN_STR_PTR(f), 's') ? p6_en_iv(self, P6_EN_VAL) : p6_en_str(P, PN_NIL, self);
  return potion_send(v, potion_str(P, "fmt"), f);
}
/* Mon OP x: the operator of the value */
static PN p6_en_op(Potion *P, PN cl, PN self, PN x) {
  PN v = p6_en_num(P, PN_NIL, self), name = PN_CLOSURE(cl)->data[0];
  x = p6_nv(P, x);
  return potion_send(v, name, x);
}
/* @a OP x, %h OP x: the number of elements */
static PN p6_ls_op(Potion *P, PN cl, PN self, PN x) {
  PN v = p6_nv(P, self), name = PN_CLOSURE(cl)->data[0];
  if (PN_IS_TUPLE(v)) return PN_NIL; /* a junction does not get here (p6_jt2) */
  x = p6_nv(P, x);
  return potion_send(v, name, x);
}
/* x OP Mon for the operators of numbers that libp5 / core implement: they take the value */
static PN_F p6_numop_core[3][3], p6_numeq_core; /* [/ % cmp][Int, Num, bigint] */
#define P6_NUMARG(x) (PN_IS_PTR(x) && !PN_IS_NUM(x) && !PN_IS_STR(x) ? p6_nv(P, (x)) : (x))
static int p6_numkind(PN v) { return PN_IS_INT(v) ? 0 : PN_TYPE(v) == PN_TBIGINT ? 2 : PN_TYPE(v) == PN_TDOUBLE ? 1 : 0; }
#define P6_NUMOP(name, k) static PN name(Potion *P, PN cl, PN self, PN x) { \
  return ((PN (*)(Potion *, PN, PN, PN))p6_numop_core[k][p6_numkind(self)])(P, cl, self, P6_NUMARG(x)); }
P6_NUMOP(p6_num_div, 0)
P6_NUMOP(p6_num_rem, 1)
P6_NUMOP(p6_num_cmp, 2)
static PN p6_num_eq(Potion *P, PN cl, PN self, PN a, PN b) {
  if (p6v_order(P, &a, &b)) return PN_BOOL(a == b);
  if (PN_IS_PTR(a) && PN_TYPE(a) >= PN_TUSER) a = p6_nv(P, a);
  if (PN_IS_PTR(b) && PN_TYPE(b) >= PN_TUSER) b = p6_nv(P, b);
  if (p6x_is(P, a) || p6x_is(P, b)) return PN_BOOL(p6x_eq(P, a, b));
  return ((PN (*)(Potion *, PN, PN, PN, PN))p6_numeq_core)(P, cl, self, P6_NUMARG(a), P6_NUMARG(b));
}
static PN (*p6_numcmp_prev)(Potion *P, PN a, PN b, const char *op, int *handled);
static PN p6_numcmp_hook(Potion *P, PN a, PN b, const char *op, int *handled) {
  if (p6_is_enum(P, a) || p6_is_enum(P, b) || PN_IS_TUPLE(a) || PN_IS_TUPLE(b) || PN_IS_TABLE(a) || PN_IS_TABLE(b) || (PN_IS_PTR(a) && PN_TYPE(a) >= PN_TUSER) || (PN_IS_PTR(b) && PN_TYPE(b) >= PN_TUSER)) {
    if (!p6v_order(P, &a, &b)) { a = p6_nv(P, a); b = p6_nv(P, b); }
    if ((PN_IS_PTR(a) && PN_TYPE(a) >= PN_TUSER && !p6x_is(P, a)) || (PN_IS_PTR(b) && PN_TYPE(b) >= PN_TUSER && !p6x_is(P, b))) /* no number: it would come back here */
      return p6_numcmp_prev ? p6_numcmp_prev(P, a, b, op, handled) : PN_NIL;
    if (p6x_is(P, a)) a = p6x_m_real(P, PN_NIL, a);
    if (p6x_is(P, b)) b = p6x_m_real(P, PN_NIL, b);
    a = p6_nv(P, a); b = p6_nv(P, b);
    *handled = 1;
    if (op[0] == '<') return op[1] == '=' ? potion_vm_lte(P, a, b) : potion_vm_lt(P, a, b);
    return op[1] == '=' ? potion_vm_gte(P, a, b) : potion_vm_gt(P, a, b);
  }
  return p6_numcmp_prev ? p6_numcmp_prev(P, a, b, op, handled) : PN_NIL;
}

/* ---- the methods of the type ---- */
static PN p6_ent_enums(Potion *P, PN cl, PN self) {
  PN vals = p6_en_vals(P, self), t = potion_table_empty(P);
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(vals); i++) {
    PN e = PN_TUPLE_AT(vals, i);
    potion_table_put(P, PN_NIL, t, p6_en_iv(e, P6_EN_KEY), p6_en_iv(e, P6_EN_VAL));
  }
  return t;
}
static PN p6_ent_list(Potion *P, PN self, int what) {
  PN vals = p6_en_vals(P, self), t = PN_TUP0();
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(vals); i++) {
    PN e = PN_TUPLE_AT(vals, i);
    if (what != P6_EN_VAL) t = PN_PUSH(t, p6_en_iv(e, P6_EN_KEY));
    if (what != P6_EN_KEY) { e = PN_TUPLE_AT(vals, i); t = PN_PUSH(t, p6_en_iv(e, P6_EN_VAL)); }
  }
  return t;
}
static PN p6_ent_keys(Potion *P, PN cl, PN self) { return p6_ent_list(P, self, P6_EN_KEY); }
static PN p6_ent_values(Potion *P, PN cl, PN self) { return p6_ent_list(P, self, P6_EN_VAL); }
static PN p6_ent_kv(Potion *P, PN cl, PN self) { return p6_ent_list(P, self, -1); }
static PN p6_ent_pairs(Potion *P, PN cl, PN self) {
  PN vals = p6_en_vals(P, self), t = PN_TUP0();
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(vals); i++) { PN p = p6_en_pair(P, PN_NIL, PN_TUPLE_AT(vals, i)); t = PN_PUSH(t, p); }
  return t;
}
static PN p6_ent_pick(Potion *P, PN cl, PN self, PN n) { return potion_send(p6_en_vals(P, self), potion_str(P, "pick"), n); }
static PN p6_ent_roll(Potion *P, PN cl, PN self, PN n) { return potion_send(p6_en_vals(P, self), potion_str(P, "roll"), n); }
static PN p6_ent_new(Potion *P, PN cl, PN self, PN a) { return p6_die(P, cl, self, PN_STR("Enum cannot be constructed using new")); }
static PN p6_ent_raku(Potion *P, PN cl, PN self) { PN n = p6_vt(self)->name; return PN_IS_STR(n) ? n : PN_STR(""); }

/* Day:: - the hash of the symbols of the enum; of another package empty (its names are not recorded) */
static PN p6_stash(Potion *P, PN cl, PN self, PN type) {
  PN vals, t = potion_table_empty(P);
  PN_SIZE i;
  if (!p6_is_enumtype(P, type)) return t;
  vals = p6_en_vals(P, type);
  for (i = 0; i < PN_TUPLE_LEN(vals); i++)
    potion_table_put(P, PN_NIL, t, p6_en_iv(PN_TUPLE_AT(vals, i), P6_EN_KEY), PN_TUPLE_AT(vals, i));
  return t;
}
/* Day::Mon: the value of the key, undef if there is none */
static PN p6_enumat(Potion *P, PN cl, PN self, PN type, PN key) {
  PN vals;
  PN_SIZE i;
  if (!p6_is_enumtype(P, type)) return PN_NIL;
  vals = p6_en_vals(P, type);
  for (i = 0; i < PN_TUPLE_LEN(vals); i++)
    if (p6_str_same(p6_en_iv(PN_TUPLE_AT(vals, i), P6_EN_KEY), key)) return PN_TUPLE_AT(vals, i);
  return PN_NIL;
}
/* Day(1), Day(Tue): the first value that equals it, undef if there is none */
static PN p6_enumco(Potion *P, PN cl, PN self, PN type, PN x) {
  PN vals, v;
  PN_SIZE i;
  if (!p6_is_enumtype(P, type)) return PN_NIL;
  if (p6_is_enum(P, x) && PN_TYPE(x) == p6_vt(type)->type) return x;
  vals = p6_en_vals(P, type);
  v = p6_ev(P, x);
  for (i = 0; i < PN_TUPLE_LEN(vals); i++) {
    PN w = p6_en_iv(PN_TUPLE_AT(vals, i), P6_EN_VAL);
    if (PN_IS_STR(w) ? p6_str_same(w, v) : (PN_IS_NUM(v) || PN_IS_STR(v)) && p6c_dbl(w) == p6c_dbl(v)
                                             && !(PN_IS_STR(v) && p6_smartmatch(P, PN_NIL, PN_NIL, v, w) != PN_TRUE))
      return PN_TUPLE_AT(vals, i);
  }
  return PN_NIL;
}

static void p6_en_meth(Potion *P, PN vt, const char *name, PN_F f, PN d0, PN d1, const char *sig) {
  PN c = potion_closure_new(P, f, potion_sig(P, sig && *sig ? (char *)sig : 0), 2);
  PN_CLOSURE(c)->data[0] = d0;
  PN_CLOSURE(c)->data[1] = d1;
  PN_TOUCH(c);
  potion_def_method(P, PN_NIL, potion_fwd(vt), potion_str(P, name), c);
}

/* one item of the list: "key", key => value, a hash, a nested list */
static PN p6_en_items(Potion *P, PN out, PN list, int depth) {
  PN_SIZE i;
  if (PN_IS_TABLE(list)) {
    PN ks = p6_sorted_keys(P, list);
    for (i = 0; i + 1 < PN_TUPLE_LEN(ks); i += 2) {
      PN p = p6_pair(P, PN_NIL, PN_NIL, PN_TUPLE_AT(ks, i), potion_table_at(P, PN_NIL, list, PN_TUPLE_AT(ks, i + 1)));
      out = PN_PUSH(out, p);
    }
    return out;
  }
  if (!PN_IS_TUPLE(list) || ((struct PNObject *)potion_fwd(list))->uniq == P6_PAIRUNIQ) return PN_PUSH(out, list);
  for (i = 0; depth < 16 && i < PN_TUPLE_LEN(list); i++) out = p6_en_items(P, out, PN_TUPLE_AT(list, i), depth + 1);
  return out;
}
/* p6_enum(NAME, LIST, GLOBAL): the enum type; without a name (`enum <a b>`) the Map of its keys and values. GLOBAL: the
 * translator does not know the keys (a computed list): each one becomes a lobby global */
static PN p6_enum(Potion *P, PN cl, PN self, PN name, PN list, PN global) {
  PN items = p6_en_items(P, PN_TUP0(), list, 0), vt, vals = PN_TUP0(), next = PN_ZERO;
  int strs = 0, nums = 0;
  PN_SIZE i;
  vt = potion_class(P, PN_NIL, PN_VTABLE(p6_en_base), PN_NIL);
  p6_vt(vt)->name = PN_IS_STR(name) ? name : PN_STR("");
  PN_TOUCH(vt);
  for (i = 0; i < PN_TUPLE_LEN(items); i++) {
    PN it = PN_TUPLE_AT(items, i), key = it, val = next, o;
    if (PN_IS_TUPLE(it)) { key = PN_TUPLE_AT(it, 0); val = PN_TUPLE_AT(it, 1); }
    key = p6_strval(P, key);
    if (val == PN_TRUE || val == PN_FALSE) val = PN_NUM(val == PN_TRUE);
    val = p6_ev(P, val);
    if (PN_IS_STR(val)) strs++;
    else if (PN_IS_NUM(val) || PN_IS_BIG(val)) nums++;
    if (strs && nums) return p6_die(P, cl, self, PN_STR("Type error in enum: its values are Int and Str"));
    o = potion_object_new(P, PN_NIL, potion_fwd(vt));
    ((struct PNObject *)o)->ivars[P6_EN_KEY] = key;
    ((struct PNObject *)o)->ivars[P6_EN_VAL] = val;
    ((struct PNObject *)o)->ivars[P6_EN_POS] = PN_NUM(i);
    PN_TOUCH(o);
    vals = PN_PUSH(vals, o);
    next = PN_IS_STR(val) ? potion_send(val, potion_str(P, "succ")) : !PN_IS_NUM(val) && !PN_IS_BIG(val) ? val : p6c_add(P, PN_NIL, val, PN_NUM(1));
    if (global == PN_TRUE) potion_define_global(P, potion_str2(P, PN_STR_PTR(key), PN_STR_LEN(key)), o);
  }
  p6_en_meth(P, vt, "p6_envals", (PN_F)p6_en_const, vals, PN_NIL, "");
  { PN m = (PN)p6_vt(vt)->meta;
    p6_en_meth(P, m, "enums", (PN_F)p6_ent_enums, PN_NIL, PN_NIL, "");
    m = (PN)p6_vt(vt)->meta; p6_en_meth(P, m, "keys", (PN_F)p6_ent_keys, PN_NIL, PN_NIL, "");
    m = (PN)p6_vt(vt)->meta; p6_en_meth(P, m, "values", (PN_F)p6_ent_values, PN_NIL, PN_NIL, "");
    m = (PN)p6_vt(vt)->meta; p6_en_meth(P, m, "kv", (PN_F)p6_ent_kv, PN_NIL, PN_NIL, "");
    m = (PN)p6_vt(vt)->meta; p6_en_meth(P, m, "pairs", (PN_F)p6_ent_pairs, PN_NIL, PN_NIL, "");
    m = (PN)p6_vt(vt)->meta; p6_en_meth(P, m, "raku", (PN_F)p6_ent_raku, PN_NIL, PN_NIL, "");
    m = (PN)p6_vt(vt)->meta; p6_en_meth(P, m, "pick", (PN_F)p6_ent_pick, PN_NIL, PN_NIL, "|n=o");
    m = (PN)p6_vt(vt)->meta; p6_en_meth(P, m, "p6_ennew", (PN_F)p6_ent_new, PN_NIL, PN_NIL, "|a=o");
    m = (PN)p6_vt(vt)->meta; p6_en_meth(P, m, "roll", (PN_F)p6_ent_roll, PN_NIL, PN_NIL, "|n=o"); }
  return PN_IS_STR(name) ? vt : p6_ent_enums(P, PN_NIL, vt);
}

/* the core enum Order: what cmp, leg and <=> give (the natives p6_cmp and p6_leg themselves: -1, 0, 1) */
static PN p6_order_vt;
static PN p6_order(Potion *P, PN cl, PN self, PN n) {
  return PN_IS_INT(n) && PN_INT(n) >= -1 && PN_INT(n) <= 1 ? PN_TUPLE_AT(p6_en_vals(P, p6_order_vt), PN_INT(n) + 1) : n;
}
static PN p6_ocmp(Potion *P, PN cl, PN self, PN a, PN b) { return p6_order(P, cl, self, p6_cmp(P, cl, self, a, b)); }
static PN p6_oleg(Potion *P, PN cl, PN self, PN a, PN b) { return p6_order(P, cl, self, p6_leg(P, cl, self, a, b)); }
/* a <=> b: by number; Nil when one is NaN */
static PN p6_ncmp(Potion *P, PN cl, PN self, PN a, PN b) {
  double x, y;
  if (p6v_order(P, &a, &b)) return p6_order(P, cl, self, a);
  if (PN_IS_STR(a)) a = p6c_strnum(P, a);
  if (PN_IS_STR(b)) b = p6c_strnum(P, b);
  a = p6_nv(P, a); b = p6_nv(P, b);
  if (p6x_is(P, a) || p6x_is(P, b)) { a = p6x_is(P, a) ? p6x_m_real(P, cl, a) : a; b = p6x_is(P, b) ? p6x_m_real(P, cl, b) : b; }
  if (!(PN_IS_INT(a) || PN_IS_BIG(a)) || !(PN_IS_INT(b) || PN_IS_BIG(b))) {
    x = p6c_dbl(a); y = p6c_dbl(b);
    if (isnan(x) || isnan(y)) return PN_NIL;
    return p6_order(P, cl, self, PN_NUM(x < y ? -1 : x > y));
  }
  return p6_order(P, cl, self, PN_NUM(potion_big_cmp(a, b)));
}
/* +$x: the number of a value, the elements of a list, hash or Buf */
static PN p6_plus(Potion *P, PN cl, PN self, PN a) {
  PN v = p6_nv(P, p6_matchstr(P, cl, self, a));
  if (PN_IS_STR(v)) return p6c_strnum_(P, v, 1);
  return PN_IS_NUM(v) || PN_IS_BIG(v) ? v : potion_send(v, PN_STR("+"), PN_ZERO);
}

/* $x++, $x--: the next value: of a string the magic increment, of an object or enum its .succ / .pred */
static PN p6_step(Potion *P, PN v, int up) {
  const char *m = up ? "succ" : "pred";
  if (PN_IS_INT(v)) return up ? potion_big_add(P, v, PN_NUM(1)) : potion_big_sub(P, v, PN_NUM(1));
  if (v == PN_NIL || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE)) return PN_NUM(up ? 1 : -1);
  if (v == PN_TRUE || v == PN_FALSE) return PN_BOOL(up);
  if (PN_IS_STR(v)) {
    char *e;
    (void)strtod(PN_STR_PTR(v), &e);
    if (!PN_STR_LEN(v) || *e) return potion_send(v, potion_str(P, m));
    v = p6c_num(P, p6c_dbl(v));
  } else if (p6_is_enum(P, v) || (PN_TYPE(v) >= PN_TUSER && p6_ownmeth(P, v, m) != PN_NIL)) return potion_send(v, potion_str(P, m));
  return potion_send(p6_nv(P, v), up ? PN_STR("+") : PN_STR("-"), PN_NUM(1));
}
static PN p6_succ(Potion *P, PN cl, PN self, PN v) { return p6_step(P, v, 1); }
static PN p6_pred(Potion *P, PN cl, PN self, PN v) { return p6_step(P, v, 0); }
/* the value of $x++: what $x was, 0 if it was undefined (the assignment is the second argument) */
static PN p6_wasval(Potion *P, PN cl, PN self, PN old, PN nw) { return old == PN_NIL || (PN_IS_PTR(old) && PN_TYPE(old) == PN_TVTABLE) ? PN_ZERO : old; }

static PN p6_second(Potion *P, PN cl, PN self, PN a, PN b) { return b; }
/* Kernel.endian */
static PN p6_endian(Potion *P, PN cl, PN self, PN x) {
  static const unsigned short one = 1;
  return potion_send(P->lobby, potion_str(P, *(const unsigned char *)&one ? "LittleEndian" : "BigEndian"));
}
/* ---- subset NAME of BASE where VALUE ---- NAME -> (base name or undef, value or undef). The names are global (the last
 * declaration that ran wins), so that EVAL and the type names in signatures find them */
static PN p6_subset_tab;
static PN p6_subset_rec(Potion *P, const char *t) {
  PN r;
  const char *c;
  if (!p6_subset_tab) return PN_NIL;
  r = potion_table_at(P, PN_NIL, p6_subset_tab, potion_str(P, t));
  if (r == PN_NIL && (c = strrchr(t, ':')) && c > t && c[-1] == ':') r = potion_table_at(P, PN_NIL, p6_subset_tab, potion_str(P, c + 1)); /* Module::NAME */
  return PN_IS_TUPLE(r) ? r : PN_NIL;
}
/* V fits the subset REC: its base type and the where value */
static int p6_subset_ok(Potion *P, PN v, PN rec) {
  PN base = PN_TUPLE_AT(rec, 0), w = PN_TUPLE_AT(rec, 1);
  if (PN_IS_STR(base) && p6_isa(P, PN_NIL, PN_NIL, v, base) != PN_TRUE) return 0;
  if (w == PN_FALSE) return 1;
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE) return 0; /* a type object has no value to test */
  return p6_sm_true(p6_smartmatch(P, PN_NIL, PN_NIL, v, w));
}
static PN p6_subset(Potion *P, PN cl, PN self, PN name, PN base, PN where) {
  PN rec = PN_PUSH(PN_PUSH(PN_TUP0(), base), where), vt; /* false: none (a list literal drops undef) */
  if (!p6_subset_tab) { p6_subset_tab = potion_table_empty(P); potion_gc_root(P, &p6_subset_tab); }
  potion_table_put(P, PN_NIL, p6_subset_tab, potion_str(P, PN_STR_PTR(name)), rec);
  vt = potion_class(P, PN_NIL, PN_NIL, PN_NIL);
  p6_vt(vt)->name = name;
  PN_TOUCH(vt);
  return vt;
}
/* the value V fits a variable or parameter of type T. Only what is certain: the subsets, the enums, Int and Str (a number
 * computed as Num may be an Int here), T:D; any other type is taken. 0: no */
static int p6_tfits(Potion *P, PN v, PN type) {
  const char *t = PN_STR_PTR(type);
  size_t n = PN_STR_LEN(type);
  char b[128];
  PN rec;
  if (v == PN_P5NOARG) return 1;
  if (n > 2 && t[n - 2] == ':' && n < sizeof b) {
    if (v == PN_NIL) return t[n - 1] != 'D';
    memcpy(b, t, n - 2); b[n - 2] = 0; t = b;
  }
  if (v == PN_NIL || p6_jkind(v) || (PN_IS_TUPLE(v) && ((struct PNObject *)potion_fwd(v))->uniq == P6_PAIRUNIQ)) return 1; /* a named argument in a positional slot */
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE) return 1;
  if (!strcmp(t, "Int")) return PN_IS_NUM(v) || PN_IS_BIG(v) || PN_IS_BOOL(v) || PN_TYPE(v) >= PN_TUSER;
  if (!strcmp(t, "Str")) return PN_IS_STR(v) || PN_IS_TABLE(v) || PN_TYPE(v) >= PN_TUSER; /* a match is a table */
  if ((rec = p6_subset_rec(P, t)) != PN_NIL) return p6_subset_ok(P, v, rec);
  return 1;
}
/* the argument V of a parameter Int(Cool) $x: the coercion method, unless it is an Int already */
static PN p6_coerceto(Potion *P, PN cl, PN self, PN v, PN type) {
  if (v == PN_NIL || v == PN_P5NOARG || p6_isa(P, cl, self, v, type) == PN_TRUE) return v;
  return potion_send(v, potion_str(P, PN_STR_PTR(type)));
}
/* ---- sub-signatures: the parts of the argument V ---- */
static int p6_is_pair(PN v) { return PN_IS_TUPLE(v) && PN_TUPLE_LEN(v) == 2 && ((struct PNObject *)potion_fwd(v))->uniq == P6_PAIRUNIQ; }
/* V has at least MIN positional elements and not more than MAX (-1: any number); STRICT: die if not */
static PN p6_unpackn(Potion *P, PN cl, PN self, PN v, PN min, PN max, PN strict) {
  long n = PN_IS_TUPLE(v) && !p6_is_pair(v) ? (long)PN_TUPLE_LEN(v) : 0, lo = PN_INT(min), hi = PN_INT(max);
  char b[128];
  if (n >= lo && (hi < 0 || n <= hi)) return PN_TRUE;
  if (strict != PN_TRUE) return PN_FALSE;
  snprintf(b, sizeof b, "Too %s positionals passed to sub-signature; expected %ld arguments but got %ld", n < lo ? "few" : "many", n < lo ? lo : hi, n);
  return p6_die(P, PN_NIL, PN_NIL, potion_str(P, b));
}
/* the element number KEY, or the part named KEY: of a Pair its key or value, of a hash the value, of an object the attribute */
static PN p6_unpack(Potion *P, PN cl, PN self, PN v, PN key) {
  if (PN_IS_INT(key)) return PN_IS_TUPLE(v) && PN_INT(key) < (long)PN_TUPLE_LEN(v) ? PN_TUPLE_AT(v, PN_INT(key)) : PN_NIL;
  if (p6_is_pair(v)) return PN_TUPLE_AT(v, strcmp(PN_STR_PTR(key), "key") ? 1 : 0);
  if (PN_IS_TABLE(v) || PN_IS_TUPLE(v)) return p6_atkey(P, PN_NIL, PN_NIL, v, key);
  if (PN_IS_PTR(v) && PN_IS_CLOSURE(potion_bind(P, v, potion_str(P, PN_STR_PTR(key))))) return potion_send(v, potion_str(P, PN_STR_PTR(key)));
  return PN_NIL;
}
/* the elements from number FROM on (*@rest) */
static PN p6_unpackrest(Potion *P, PN cl, PN self, PN v, PN from) {
  PN t = PN_TUP0();
  long i;
  for (i = PN_INT(from); PN_IS_TUPLE(v) && i < (long)PN_TUPLE_LEN(v); i++) t = PN_PUSH(t, PN_TUPLE_AT(v, i));
  return t;
}
static PN p6_tfail(Potion *P, const char *what, PN v, PN type, PN var) {
  PN g = p6_gist(P, v, 0), m = potion_strcat(P, what, PN_IS_STR(var) ? PN_STR_PTR(var) : "");
  m = potion_strcat(P, PN_STR_PTR(m), *what == 'T' && what[21] == 'b' ? "'; expected " : "; expected ");
  m = potion_strcat(P, PN_STR_PTR(m), PN_STR_PTR(type));
  m = potion_strcat(P, PN_STR_PTR(m), " but got ");
  m = potion_strcat(P, PN_STR_PTR(m), PN_STR_PTR(p6_meta(P, PN_NIL, PN_NIL, v, PN_STR("name"))));
  m = potion_strcat(P, PN_STR_PTR(m), " (");
  m = potion_strcat(P, PN_STR_PTR(m), PN_STR_PTR(g));
  return p6_die(P, PN_NIL, PN_NIL, potion_strcat(P, PN_STR_PTR(m), ")"));
}
/* $x = V of a variable declared `my T $x`: V, or it dies */
static PN p6_tcheck(Potion *P, PN cl, PN self, PN v, PN type, PN var) {
  return p6_tfits(P, v, type) ? v : p6_tfail(P, "Type check failed in assignment to ", v, type, var);
}
static PN p6_pcheck(Potion *P, PN cl, PN self, PN v, PN type, PN var) {
  return p6_tfits(P, v, type) ? PN_TRUE : p6_tfail(P, "Type check failed in binding to parameter '", v, type, var);
}
static PN p6_big_self(Potion *P, PN cl, PN self) { return self; }
/* 123.flip, 1.5.chars: a Str method on a number */
static PN p6_num_strfwd(Potion *P, PN cl, PN self, PN a, PN b, PN c) {
  PN s = p6_strval(P, self);
  return potion_send(s, PN_CLOSURE(cl)->data[0], a, b, c);
}
static PN_F p6_core_method(Potion *P, PN vt, const char *name) {
  PN c = potion_lookup(P, PN_NIL, vt, potion_str(P, name));
  return PN_IS_CLOSURE(c) ? PN_CLOSURE(c)->method : NULL;
}
static void p6_enum_init(Potion *P) {
  static const char *num[] = { "abs", "sqrt", "chr", "base", "floor", "ceiling", "round", "truncate", "sign", "exp", "log", "sin",
    "cos", "tan", "is-prime", "polymod", "Rat", NULL };
  static const char *str[] = { "uc", "lc", "tc", "fc", "flip", "chars", "comb", "words", "ords", "ord", "substr", "index", "split",
    "starts-with", "ends-with", "contains", NULL };
  static const char *ops[] = { "+", "-", "*", "/", "%", "**", NULL };
  PN vt, iv = PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(), PN_STR("__enkey")), PN_STR("__enval")), PN_STR("__enpos"));
  int k;
  vt = potion_class(P, PN_NIL, PN_NIL, iv);
  p6_en_base = p6_vt(vt)->type;
  p6_vt(vt)->name = PN_STR("Enumeration");
  PN_TOUCH(vt);
  for (k = 0; num[k]; k++) p6_en_meth(P, vt, num[k], (PN_F)p6_en_fwd, potion_str(P, num[k]), PN_FALSE, "|a=o,b=o");
  for (k = 0; str[k]; k++) p6_en_meth(P, vt, str[k], (PN_F)p6_en_fwd, potion_str(P, str[k]), PN_TRUE, "|a=o,b=o");
  for (k = 0; ops[k]; k++) p6_en_meth(P, vt, ops[k], (PN_F)p6_en_op, potion_str(P, ops[k]), PN_NIL, "value=o");
  p6_en_meth(P, vt, "cmp", (PN_F)p6_en_op, PN_cmp, PN_NIL, "value=o");
  for (k = 0; ops[k]; k++) {
    p6_en_meth(P, PN_VTABLE(PN_TTUPLE), ops[k], (PN_F)p6_ls_op, potion_str(P, ops[k]), PN_NIL, "value=o");
    p6_en_meth(P, PN_VTABLE(PN_TTABLE), ops[k], (PN_F)p6_ls_op, potion_str(P, ops[k]), PN_NIL, "value=o");
  }
  { static const char *ns[] = { "uc", "lc", "tc", "fc", "tclc", "flip", "chars", "codes", "comb", "words", "ords", "ord", "substr", "index", "rindex", "indices", "split", "starts-with",
      "ends-with", "contains", "trim", "trim-leading", "trim-trailing", "encode", "lines", "subst", "match", "trans", "chop", "chomp", "NFC", "NFD", "wordcase", NULL };
    static const PNType nvt[] = { PN_TNUMBER, PN_TDOUBLE, PN_TBIGINT, PN_TBOOLEAN };
    int q;
    for (q = 0; q < 4; q++)
      for (k = 0; ns[k]; k++) p6_en_meth(P, PN_VTABLE(nvt[q]), ns[k], (PN_F)p6_num_strfwd, potion_str(P, ns[k]), PN_NIL, "|a=o,b=o,c=o");
  }
  potion_method(PN_VTABLE(PN_TBIGINT), "Str", p6_conv_str, 0);
  potion_method(PN_VTABLE(PN_TBIGINT), "Int", p6_big_self, 0);
  potion_method(PN_VTABLE(PN_TBIGINT), "Numeric", p6_big_self, 0);
  vt = PN_VTABLE(p6_en_base);
  potion_method(vt, "key", p6_en_key, 0);
  potion_method(vt, "value", p6_en_value, 0);
  potion_method(vt, "kv", p6_en_kv, 0);
  potion_method(vt, "pair", p6_en_pair, 0);
  potion_method(vt, "string", p6_en_str, 0);
  potion_method(vt, "Str", p6_en_str, 0);
  potion_method(vt, "gist", p6_en_key, 0);
  potion_method(vt, "raku", p6_en_raku, 0);
  potion_method(vt, "perl", p6_en_raku, 0);
  potion_method(vt, "Int", p6_en_num, 0);
  potion_method(vt, "Num", p6_en_num, 0);
  potion_method(vt, "Numeric", p6_en_num, 0);
  potion_method(vt, "succ", p6_en_succ, 0);
  potion_method(vt, "pred", p6_en_pred, 0);
  potion_method(vt, "Bool", p6_en_bool, 0);
  potion_method(vt, "so", p6_en_bool, 0);
  potion_method(vt, "not", p6_en_not, 0);
  potion_method(vt, "say", p6_gist_say, 0);
  potion_method(vt, "print", p6_en_print, 0);
  potion_method(vt, "fmt", p6_en_fmt, "f=o");
  /* the right operands: core and libp5 take an object there for its address */
  p6_numeq_core = p6_core_method(P, PN_VTABLE(PN_TLOBBY), "p5numeq");
  { static const PNType nt[] = { PN_TNUMBER, PN_TDOUBLE, PN_TBIGINT };
    static const char *nops[] = { "/", "%", "cmp" };
    static const PN_F nf[] = { (PN_F)p6_num_div, (PN_F)p6_num_rem, (PN_F)p6_num_cmp };
    int o;
    for (o = 0; o < 3; o++)
      for (k = 0; k < 3; k++) {
        p6_numop_core[o][k] = p6_core_method(P, PN_VTABLE(nt[k]), nops[o]);
        if (p6_numop_core[o][k]) potion_method(PN_VTABLE(nt[k]), nops[o], nf[o], "value=o");
      } }
  if (p6_numeq_core) potion_method(P->lobby, "p5numeq", p6_num_eq, "a=o,b=o");
  p6_numcmp_prev = P->numcmp_hook;
  P->numcmp_hook = p6_numcmp_hook;
  potion_method(P->lobby, "p6_enum", p6_enum, "name=o,list=o,global=o");
  { PN keys = PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(), PN_STR("NativeEndian")), PN_STR("LittleEndian")), PN_STR("BigEndian"));
    potion_define_global(P, PN_STR("Endian"), p6_enum(P, PN_NIL, P->lobby, PN_STR("Endian"), keys, PN_TRUE)); }
  { PN keys = PN_TUP0(), pr;
    static const char *on[] = { "Less", "Same", "More" };
    int q;
    for (q = 0; q < 3; q++) { pr = p6_pair(P, PN_NIL, P->lobby, potion_str(P, on[q]), PN_NUM(q - 1)); keys = PN_PUSH(keys, pr); }
    potion_gc_root(P, &p6_order_vt);
    p6_order_vt = p6_enum(P, PN_NIL, P->lobby, PN_STR("Order"), keys, PN_TRUE);
    potion_define_global(P, PN_STR("Order"), p6_order_vt); }
  potion_method(P->lobby, "p6_order", p6_order, "n=o");
  potion_method(P->lobby, "p6_ocmp", p6_ocmp, "a=o,b=o");
  potion_method(P->lobby, "p6_oleg", p6_oleg, "a=o,b=o");
  potion_method(P->lobby, "p6_ncmp", p6_ncmp, "a=o,b=o");
  potion_method(P->lobby, "p6_plus", p6_plus, "a=o");
  potion_method(P->lobby, "p6_second", p6_second, "a=o,b=o");
  potion_method(P->lobby, "p6_succ", p6_succ, "v=o");
  potion_method(P->lobby, "p6_pred", p6_pred, "v=o");
  potion_method(P->lobby, "p6_wasval", p6_wasval, "old=o,nw=o");
  potion_method(P->lobby, "p6_subset", p6_subset, "name=o,base=o,where=o");
  potion_method(P->lobby, "p6_tcheck", p6_tcheck, "v=o,type=o,var=o");
  potion_method(P->lobby, "p6_unpackn", p6_unpackn, "v=o,min=o,max=o,strict=o");
  potion_method(P->lobby, "p6_unpack", p6_unpack, "v=o,key=o");
  potion_method(P->lobby, "p6_unpackrest", p6_unpackrest, "v=o,from=o");
  potion_method(P->lobby, "p6_coerceto", p6_coerceto, "v=o,type=o");
  potion_method(P->lobby, "p6_pcheck", p6_pcheck, "v=o,type=o,var=o");
  potion_method(P->lobby, "p6_endian", p6_endian, "x=o");
  potion_method(P->lobby, "p6_stash", p6_stash, "type=o");
  potion_method(P->lobby, "p6_enumat", p6_enumat, "type=o,key=o");
  potion_method(P->lobby, "p6_enumco", p6_enumco, "type=o,x=o");
}
