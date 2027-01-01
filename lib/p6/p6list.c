/* p6list.c - list methods with adverbs (included by libp6.c): max min minmax unique repeated squish, :by :as :with */

static int p6l_pair(PN v, const char *key, PN *val) { /* the named argument KEY => value */
  if (!PN_IS_TUPLE(v) || PN_TUPLE_LEN(v) != 2 || ((struct PNObject *)potion_fwd(v))->uniq != P6_PAIRUNIQ) return 0;
  if (!PN_IS_STR(PN_TUPLE_AT(v, 0)) || strcmp(PN_STR_PTR(PN_TUPLE_AT(v, 0)), key)) return 0;
  *val = PN_TUPLE_AT(v, 1);
  return 1;
}
static PN p6l_call1(Potion *P, PN f, PN a) { return p6_invoke(P, f, P->lobby, PN_TUP(a)); }
static int p6l_arity(PN f) {
  PN sig = PN_CLOSURE(f)->sig;
  int np = 0;
  PN_SIZE k;
  if (PN_IS_TUPLE(sig)) for (k = 0; k < PN_TUPLE_LEN(sig); k++) if (PN_IS_STR(PN_TUPLE_AT(sig, k))) np++;
  return np;
}
/* -1 0 1 of A and B: cmp, by the key BY(x), or as the comparison BY(a, b) says */
static int p6l_cmp(Potion *P, PN by, PN a, PN b) {
  PN r;
  if (by == PN_NIL) r = p6_cmp(P, PN_NIL, PN_NIL, a, b);
  else if (p6l_arity(by) >= 2) r = p6_ev(P, p6_invoke(P, by, P->lobby, PN_PUSH(PN_TUP(a), b)));
  else { PN x = p6l_call1(P, by, a), y = p6l_call1(P, by, b); r = p6_cmp(P, PN_NIL, PN_NIL, x, y); }
  return PN_IS_INT(r) ? (PN_INT(r) > 0) - (PN_INT(r) < 0) : r == PN_TRUE ? 1 : 0;
}
static PN p6l_by(PN a) {
  PN v;
  return PN_IS_CLOSURE(a) ? a : p6l_pair(a, "by", &v) && PN_IS_CLOSURE(v) ? v : PN_NIL;
}
static PN p6_list_best(Potion *P, PN self, PN by, int want_max) {
  PN best = PN_NIL;
  PN_SIZE i, n;
  if (p6_isrng(self) && !PN_IS_CLOSURE(by)) return p6_rng_end(self, want_max);
  if (p6_is_lazy(self)) return want_max ? potion_big_add(P, PN_TUPLE_AT(self, 1), potion_big_sub(P, PN_TUPLE_AT(self, 2), PN_NUM(1))) : PN_TUPLE_AT(self, 1);
  n = PN_TUPLE_LEN(self);
  if (!n) return potion_double(P, want_max ? -HUGE_VAL : HUGE_VAL);
  by = p6l_by(by);
  for (i = 0; i < n; i++) {
    PN v = PN_TUPLE_AT(self, i);
    if (v == PN_NIL) continue;
    if (best == PN_NIL || p6l_cmp(P, by, want_max ? best : v, want_max ? v : best) < 0) best = v;
  }
  return best;
}
static PN p6_list_max(Potion *P, PN cl, PN self, PN by) { return p6_list_best(P, self, by, 1); }
static PN p6_list_min(Potion *P, PN cl, PN self, PN by) { return p6_list_best(P, self, by, 0); }
static PN p6_list_minmax(Potion *P, PN cl, PN self, PN by) {
  PN lo = p6_list_best(P, self, by, 0), hi = p6_list_best(P, self, by, 1);
  { PN a, b; int f; if (by == PN_NIL && p6_rng(self, &a, &b, &f)) return PN_PUSH(PN_TUP(a), b); }
  return p6_range(P, cl, self, lo, hi);
}

/* === as a hash key: the type and the text of a value, the identity of an object */
static PN p6l_key(Potion *P, PN v) {
  char b[48];
  if (PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER) { snprintf(b, sizeof b, "\001%lx", (unsigned long)((struct PNObject *)potion_fwd(v))->uniq); return potion_str(P, b); }
  return p6_raku(P, v, 0);
}
typedef struct { char **k; size_t n, cap; } p6l_set; /* open addressing, malloc'ed copies of the keys */
static size_t p6l_hash(const char *s) { size_t h = 1469598103934665603ULL; while (*s) h = (h ^ (unsigned char)*s++) * 1099511628211ULL; return h; }
static int p6l_add(p6l_set *t, const char *s) { /* 1: it was there */
  size_t i;
  if (t->n * 2 >= t->cap) {
    size_t nc = t->cap ? t->cap * 2 : 64, j;
    char **nk = calloc(nc, sizeof *nk);
    if (!nk) potion_allocation_error();
    for (j = 0; j < t->cap; j++) if (t->k[j]) { for (i = p6l_hash(t->k[j]) & (nc - 1); nk[i]; i = (i + 1) & (nc - 1)) { } nk[i] = t->k[j]; }
    free(t->k);
    t->k = nk; t->cap = nc;
  }
  for (i = p6l_hash(s) & (t->cap - 1); t->k[i]; i = (i + 1) & (t->cap - 1)) if (!strcmp(t->k[i], s)) return 1;
  t->k[i] = strdup(s);
  t->n++;
  return 0;
}
static void p6l_free(p6l_set *t) { size_t i; for (i = 0; i < t->cap; i++) free(t->k[i]); free(t->k); }

/* unique (the first ones), repeated (the later ones), squish (runs); :as the key, :with the equality */
static PN p6l_uniq(Potion *P, PN self, PN a, PN b, int what) {
  PN out = PN_TUP0(), as = PN_NIL, with = PN_NIL, keys = PN_TUP0(), v, k;
  p6l_set t = { 0, 0, 0 };
  long i, j, n = (long)PN_TUPLE_LEN(self);
  if (p6l_pair(a, "as", &v) || p6l_pair(b, "as", &v)) as = v;
  if (p6l_pair(a, "with", &v) || p6l_pair(b, "with", &v)) with = v;
  if (!PN_IS_CLOSURE(as)) as = PN_NIL;
  if (!PN_IS_CLOSURE(with)) with = PN_NIL;
  for (i = 0; i < n; i++) {
    int seen = 0;
    v = PN_TUPLE_AT(self, i);
    k = as == PN_NIL ? v : p6l_call1(P, as, v);
    if (with == PN_NIL && what != 's') seen = p6l_add(&t, PN_STR_PTR(p6l_key(P, k)));
    else {
      for (j = what == 's' ? (long)PN_TUPLE_LEN(keys) - 1 : 0; j >= 0 && j < (long)PN_TUPLE_LEN(keys) && !seen; j++)
        seen = with == PN_NIL ? p6_val_eq(P, PN_NIL, PN_NIL, PN_TUPLE_AT(keys, j), k) == PN_TRUE
                              : p6_sm_true(p6_invoke(P, with, P->lobby, PN_PUSH(PN_TUP(PN_TUPLE_AT(keys, j)), k)));
      if (!seen || what == 's') keys = PN_PUSH(keys, k);
    }
    v = PN_TUPLE_AT(self, i);
    if (seen == (what == 'r')) out = PN_PUSH(out, v);
  }
  p6l_free(&t);
  return out;
}
static PN p6_list_unique(Potion *P, PN cl, PN self, PN a, PN b) { return p6l_uniq(P, self, a, b, 'u'); }
static PN p6_list_repeated(Potion *P, PN cl, PN self, PN a, PN b) { return p6l_uniq(P, self, a, b, 'r'); }
static PN p6_list_squish(Potion *P, PN cl, PN self, PN a, PN b) { return p6l_uniq(P, self, a, b, 's'); }

/* unique LIST, :as(..) / max :by(..), LIST: the method with its named arguments */
static PN p6l_fn(Potion *P, PN name, PN items) {
  PN l = PN_TUP0(), ad[2] = { PN_NIL, PN_NIL }, v;
  PN_SIZE i, j;
  int na = 0;
  for (i = 0; i < PN_TUPLE_LEN(items); i++) {
    PN it = PN_TUPLE_AT(items, i);
    if (na < 2 && (p6l_pair(it, "as", &v) || p6l_pair(it, "with", &v) || p6l_pair(it, "by", &v))) ad[na++] = it;
    else if (PN_IS_TUPLE(it) && ((struct PNObject *)potion_fwd(it))->uniq < 0xFFFFFFF0u && !p6_is_lazy(it)) for (j = 0; j < PN_TUPLE_LEN(it); j++) l = PN_PUSH(l, PN_TUPLE_AT(it, j));
    else l = PN_PUSH(l, it);
  }
  return potion_send(l, potion_str(P, PN_STR_PTR(name)), ad[0], ad[1]);
}
static void p6_list_init(Potion *P) {
  PN tv = PN_VTABLE(PN_TTUPLE);
  potion_method(tv, "max", p6_list_max, "|by=o");
  potion_method(tv, "min", p6_list_min, "|by=o");
  potion_method(tv, "minmax", p6_list_minmax, "|by=o");
  potion_method(tv, "unique", p6_list_unique, "|a=o,b=o");
  potion_method(tv, "repeated", p6_list_repeated, "|a=o,b=o");
  potion_method(tv, "squish", p6_list_squish, "|a=o,b=o");
}

/* ---- conversions and regrouping ---- */
static PN p6l_slice(Potion *P, PN self, long from, long n);
static PN p6l_self(Potion *P, PN cl, PN self) { return p6_isrng(self) && !p6_is_lazy(self) ? p6l_slice(P, self, 0, (long)PN_TUPLE_LEN(self)) : self; } /* a Range becomes a List */
static PN p6l_copy(Potion *P, PN cl, PN self) { return p6_aslist(P, cl, self, self); }
static PN p6l_mkpair(Potion *P, PN k, PN v) { return p6_pair(P, PN_NIL, P->lobby, k, v); }
static int p6l_ispair(PN v) { return PN_IS_TUPLE(v) && PN_TUPLE_LEN(v) == 2 && ((struct PNObject *)potion_fwd(v))->uniq == P6_PAIRUNIQ; }
static PN p6l_count(Potion *P, PN cl, PN self) { return p6_nv(P, self); }
/* (a => 1, 'b', 2).Hash: pairs, or keys and values in turn */
static PN p6l_tohash(Potion *P, PN cl, PN self) {
  PN t = potion_table_empty(P), k, v, it;
  long i, n = (long)PN_TUPLE_LEN(self);
  for (i = 0; i < n; i++) {
    it = PN_TUPLE_AT(self, i);
    if (p6l_ispair(it)) { k = p6_strval(P, PN_TUPLE_AT(it, 0)); it = PN_TUPLE_AT(self, i); v = PN_TUPLE_AT(it, 1); }
    else if (PN_IS_TABLE(it)) {
      PN ks = p6_sorted_keys(P, it);
      PN_SIZE j;
      for (j = 0; PN_IS_TUPLE(ks) && j < PN_TUPLE_LEN(ks); j++) potion_table_put(P, PN_NIL, t, PN_TUPLE_AT(ks, j), potion_table_at(P, PN_NIL, PN_TUPLE_AT(self, i), PN_TUPLE_AT(ks, j)));
      continue;
    } else {
      if (i + 1 >= n) return p6_die(P, cl, self, PN_STR("Odd number of elements found where hash initializer expected"));
      k = p6_strval(P, it);
      v = PN_TUPLE_AT(self, ++i);
    }
    potion_table_put(P, PN_NIL, t, k, v);
  }
  return t;
}
static PN p6l_slice(Potion *P, PN self, long from, long n) {
  PN r = PN_TUP0();
  long i, len = (long)PN_TUPLE_LEN(self);
  for (i = from; i < from + n && i < len; i++) if (i >= 0) r = PN_PUSH(r, PN_TUPLE_AT(self, i));
  return r;
}
/* rotor(3), rotor(2 => 1), rotor(2, 3 => -1, :partial): the sizes in turn, N => GAP */
static PN p6_list_rotor(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d) {
  PN in[4] = { a, b, c, d }, spec = PN_TUP0(), out = PN_TUP0(), v;
  long pos = 0, n = (long)PN_TUPLE_LEN(self), k = 0;
  int i, partial = 0;
  for (i = 0; i < 4; i++) {
    if (in[i] == PN_NIL || in[i] == PN_P5NOARG) continue;
    if (p6l_pair(in[i], "partial", &v)) partial = p6_sm_true(v);
    else if (PN_IS_TUPLE(in[i]) && !p6l_ispair(in[i])) { PN_SIZE j; for (j = 0; j < PN_TUPLE_LEN(in[i]); j++) spec = PN_PUSH(spec, PN_TUPLE_AT(in[i], j)); }
    else spec = PN_PUSH(spec, in[i]);
  }
  if (!PN_TUPLE_LEN(spec)) return self;
  while (pos < n) {
    PN s = PN_TUPLE_AT(spec, k++ % (long)PN_TUPLE_LEN(spec));
    long sz = (long)p6c_dbl(p6_nv(P, p6l_ispair(s) ? PN_TUPLE_AT(s, 0) : s)), gap = p6l_ispair(s) ? (long)p6c_dbl(p6_nv(P, PN_TUPLE_AT(s, 1))) : 0;
    if (sz < 0 || sz + gap < 0 || (!sz && !gap)) return p6_die(P, cl, self, PN_STR("Rotorizing sublist length is out of range"));
    if (pos + sz > n && !partial) break;
    v = p6l_slice(P, self, pos, sz);
    out = PN_PUSH(out, v);
    pos += sz + gap;
  }
  return out;
}
static PN p6_list_batch(Potion *P, PN cl, PN self, PN n) {
  PN out = PN_TUP0(), v;
  long i, k;
  if (!p6l_pair(n, "elems", &v)) v = n;
  k = (long)p6c_dbl(p6_nv(P, v));
  if (k < 1) return p6_die(P, cl, self, PN_STR("Batching sublist length is out of range"));
  for (i = 0; i < (long)PN_TUPLE_LEN(self); i += k) { v = p6l_slice(P, self, i, k); out = PN_PUSH(out, v); }
  return out;
}
static PN p6l_comb_k(Potion *P, PN self, long n, long k, PN out) {
  long *ix, i;
  PN c;
  if (k > n || k < 0) return out;
  ix = malloc((size_t)(k + 1) * sizeof *ix);
  if (!ix) potion_allocation_error();
  for (i = 0; i < k; i++) ix[i] = i;
  while (1) {
    c = PN_TUP0();
    for (i = 0; i < k; i++) c = PN_PUSH(c, self == PN_NIL ? PN_NUM(ix[i]) : PN_TUPLE_AT(self, ix[i]));
    out = PN_PUSH(out, c);
    for (i = k - 1; i >= 0 && ix[i] == n - k + i; i--) { }
    if (i < 0) break;
    for (ix[i]++, i++; i < k; i++) ix[i] = ix[i - 1] + 1;
  }
  free(ix);
  return out;
}
/* combinations(2), combinations(1..2), combinations (of every size) */
static PN p6_list_combinations(Potion *P, PN cl, PN self, PN k) {
  long n = (long)PN_TUPLE_LEN(self), i;
  PN out = PN_TUP0();
  if (PN_IS_TUPLE(k)) { PN_SIZE j; for (j = 0; j < PN_TUPLE_LEN(k); j++) out = p6l_comb_k(P, self, n, (long)p6c_dbl(PN_TUPLE_AT(k, j)), out); return out; }
  if (k != PN_NIL && k != PN_P5NOARG) return p6l_comb_k(P, self, n, (long)p6c_dbl(p6_nv(P, k)), out);
  for (i = 0; i <= n; i++) out = p6l_comb_k(P, self, n, i, out);
  return out;
}
static PN p6_int_combinations(Potion *P, PN cl, PN self, PN k) { return p6_list_combinations(P, cl, p6_upto(P, cl, self, self), k); }
static PN p6_list_antipairs(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0(), p;
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) { p = p6l_mkpair(P, PN_TUPLE_AT(self, i), PN_NUM((long)i)); out = PN_PUSH(out, p); }
  return out;
}
static PN p6_list_invert(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0(), p;
  PN_SIZE i, j;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) {
    PN it = PN_TUPLE_AT(self, i);
    if (!p6l_ispair(it)) return p6_die(P, cl, self, PN_STR("Type check failed in invert; expected Pair"));
    if (PN_IS_TUPLE(PN_TUPLE_AT(it, 1)) && !p6l_ispair(PN_TUPLE_AT(it, 1)))
      for (j = 0; j < PN_TUPLE_LEN(PN_TUPLE_AT(it, 1)); j++) { p = p6l_mkpair(P, PN_TUPLE_AT(PN_TUPLE_AT(it, 1), j), PN_TUPLE_AT(it, 0)); out = PN_PUSH(out, p); it = PN_TUPLE_AT(self, i); }
    else { p = p6l_mkpair(P, PN_TUPLE_AT(it, 1), PN_TUPLE_AT(it, 0)); out = PN_PUSH(out, p); }
  }
  return out;
}
static PN p6_list_pairup(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0(), p;
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) {
    PN it = PN_TUPLE_AT(self, i);
    if (p6l_ispair(it)) { out = PN_PUSH(out, it); continue; }
    if (i + 1 >= PN_TUPLE_LEN(self)) return p6_die(P, cl, self, PN_STR("Odd number of elements found for .pairup()"));
    p = p6l_mkpair(P, it, PN_TUPLE_AT(self, i + 1));
    i++;
    out = PN_PUSH(out, p);
  }
  return out;
}
/* produce(&[+]): the partial results of reduce */
static PN p6_list_produce(Potion *P, PN cl, PN self, PN f) {
  PN out = PN_TUP0(), acc;
  PN_SIZE i;
  if (!PN_TUPLE_LEN(self)) return out;
  acc = PN_TUPLE_AT(self, 0);
  out = PN_PUSH(out, acc);
  for (i = 1; i < PN_TUPLE_LEN(self); i++) { acc = p6_invoke(P, f, P->lobby, PN_PUSH(PN_TUP(acc), PN_TUPLE_AT(self, i))); out = PN_PUSH(out, acc); }
  return out;
}
/* toggle(* < 3, * > 5): each predicate switches on or off; :off starts with off */
static PN p6_list_toggle(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d) {
  PN in[4] = { a, b, c, d }, f[4], out = PN_TUP0(), v;
  int i, n = 0, cur = 0, on = 1;
  PN_SIZE k;
  for (i = 0; i < 4; i++) { if (PN_IS_CLOSURE(in[i])) f[n++] = in[i]; else if (p6l_pair(in[i], "off", &v) && p6_sm_true(v)) on = 0; }
  for (k = 0; k < PN_TUPLE_LEN(self); k++) {
    if (cur < n) {
      int r = p6_sm_true(p6l_call1(P, f[cur], PN_TUPLE_AT(self, k)));
      if (on != r) { on = r; cur++; }
    }
    if (on) out = PN_PUSH(out, PN_TUPLE_AT(self, k));
  }
  return out;
}
/* classify(MAP): key => list of the elements; MAP a closure, hash or list; categorize: several keys; :as */
static PN p6l_classify(Potion *P, PN self, PN f, PN as, int cat, PN into) {
  PN t = PN_IS_TABLE(into) ? into : potion_table_empty(P), v, k, old, ks;
  PN_SIZE i, j;
  if (p6l_pair(f, "as", &v)) { PN s = f; f = as; as = s; }
  if (p6l_pair(as, "as", &v)) as = v; else if (!PN_IS_CLOSURE(as)) as = PN_NIL;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) {
    v = PN_TUPLE_AT(self, i);
    k = PN_IS_CLOSURE(f) ? p6l_call1(P, f, v) : PN_IS_TABLE(f) ? potion_table_at(P, PN_NIL, f, p6_strval(P, v)) : PN_IS_TUPLE(f) ? p6_atpos(P, PN_NIL, PN_NIL, f, v) : PN_NIL;
    if (as != PN_NIL) v = p6l_call1(P, as, PN_TUPLE_AT(self, i)); else v = PN_TUPLE_AT(self, i);
    ks = cat && PN_IS_TUPLE(k) && !p6l_ispair(k) ? k : PN_TUP(k);
    for (j = 0; j < PN_TUPLE_LEN(ks); j++) {
      PN kk = PN_TUPLE_AT(ks, j);
      if (!cat && PN_IS_TUPLE(kk) && !p6l_ispair(kk)) { /* a list as the key: nested hashes */
        PN cur = t;
        PN_SIZE q, nk = PN_TUPLE_LEN(kk);
        for (q = 0; q + 1 < nk; q++) {
          PN kq = p6_strval(P, PN_TUPLE_AT(kk, q)), sub = potion_table_at(P, PN_NIL, cur, kq);
          if (!PN_IS_TABLE(sub)) { sub = potion_table_empty(P); potion_table_put(P, PN_NIL, cur, kq, sub); }
          cur = sub;
        }
        kk = p6_strval(P, PN_TUPLE_AT(kk, nk - 1));
        old = potion_table_at(P, PN_NIL, cur, kk);
        old = PN_IS_TUPLE(old) ? PN_PUSH(old, v) : p6_mkarr(PN_TUP(v));
        potion_table_put(P, PN_NIL, cur, kk, old);
        continue;
      }
      kk = p6_strval(P, kk);
      old = potion_table_at(P, PN_NIL, t, kk);
      old = PN_IS_TUPLE(old) ? PN_PUSH(old, v) : p6_mkarr(PN_TUP(v));
      potion_table_put(P, PN_NIL, t, kk, old);
    }
  }
  return t;
}
static PN p6_list_classify(Potion *P, PN cl, PN self, PN f, PN as) { return p6l_classify(P, self, f, as, 0, PN_NIL); }
static PN p6_list_categorize(Potion *P, PN cl, PN self, PN f, PN as) { return p6l_classify(P, self, f, as, 1, PN_NIL); }
/* classify F, LIST; combinations(5, 3); produce F, LIST */
static PN p6_f_classify(Potion *P, PN cl, PN self, PN f, PN l, PN as) { return p6l_classify(P, PN_IS_TUPLE(l) ? l : PN_TUP(l), f, as, 0, PN_NIL); }
static PN p6_f_categorize(Potion *P, PN cl, PN self, PN f, PN l, PN as) { return p6l_classify(P, PN_IS_TUPLE(l) ? l : PN_TUP(l), f, as, 1, PN_NIL); }
static PN p6_f_combinations(Potion *P, PN cl, PN self, PN l, PN k) { return PN_IS_TUPLE(l) ? p6_list_combinations(P, cl, l, k) : p6_int_combinations(P, cl, l, k); }
static PN p6_f_permutations(Potion *P, PN cl, PN self, PN l) {
  if (!PN_IS_TUPLE(l)) { l = p6_nv(P, l); l = p6_upto(P, cl, self, PN_IS_INT(l) && PN_INT(l) > 0 ? l : PN_ZERO); }
  return potion_send(l, PN_STR("permutations"));
}
/* 5.minpairs: (0 => 5) */
static PN p6_one_pairs(Potion *P, PN cl, PN self) { return self == PN_NIL ? PN_TUP0() : PN_TUP(p6l_mkpair(P, PN_ZERO, self)); }
static PN p6l_ends(Potion *P, PN self, int max) { /* the pairs index => value of the smallest / largest elements */
  PN b = p6_list_best(P, self, PN_NIL, max), out = PN_TUP0(), p;
  PN_SIZE i;
  if (!PN_TUPLE_LEN(self)) return out;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) if (PN_TUPLE_AT(self, i) != PN_NIL && p6_cmp(P, PN_NIL, PN_NIL, PN_TUPLE_AT(self, i), b) == PN_ZERO) { p = p6l_mkpair(P, PN_NUM((long)i), PN_TUPLE_AT(self, i)); out = PN_PUSH(out, p); }
  return out;
}
static PN p6_list_minpairs(Potion *P, PN cl, PN self) { return p6l_ends(P, self, 0); }
static PN p6_list_maxpairs(Potion *P, PN cl, PN self) { return p6l_ends(P, self, 1); }
static PN p6_f_produce(Potion *P, PN cl, PN self, PN f, PN l) { return p6_list_produce(P, cl, PN_IS_TUPLE(l) ? l : PN_TUP(l), f); }
static PN p6_scalar_list(Potion *P, PN cl, PN self) { return self == PN_NIL ? PN_TUP0() : PN_TUP(self); }

/* [Z] LISTS: the tuples of the first, second .. elements; [X] LISTS: every combination */
static PN p6l_zipn(Potion *P, PN ls) {
  long n = (long)PN_TUPLE_LEN(ls), i, k, len = LONG_MAX;
  PN out = PN_TUP0(), row;
  for (k = 0; k < n; k++) {
    PN l = PN_TUPLE_AT(ls, k);
    long q = !PN_IS_TUPLE(l) || p6l_ispair(l) ? 1 : p6_is_lazy(l) ? LONG_MAX : (long)PN_TUPLE_LEN(l);
    if (q < len) len = q;
  }
  if (len == LONG_MAX) return p6_die(P, PN_NIL, PN_NIL, PN_STR("p2 cannot zip endless lists only"));
  for (i = 0; n && i < len; i++) {
    row = PN_TUP0();
    for (k = 0; k < n; k++) { PN l = PN_TUPLE_AT(ls, k); l = !PN_IS_TUPLE(l) || p6l_ispair(l) ? l : p6_is_lazy(l) ? p6_lazyat(P, l, i) : PN_TUPLE_AT(l, i); row = PN_PUSH(row, l); }
    out = PN_PUSH(out, row);
  }
  return out;
}
static PN p6l_crossn(Potion *P, PN ls) {
  long n = (long)PN_TUPLE_LEN(ls), i, k;
  PN out = PN_TUP(PN_TUP0()), next, row;
  if (!n) return PN_TUP0();
  for (k = 0; k < n; k++) {
    next = PN_TUP0();
    for (i = 0; i < (long)PN_TUPLE_LEN(out); i++) {
      PN l = PN_TUPLE_AT(ls, k);
      long j, m = !PN_IS_TUPLE(l) || p6l_ispair(l) ? -1 : (long)PN_TUPLE_LEN(l);
      for (j = 0; j < (m < 0 ? 1 : m); j++) {
        row = p6l_slice(P, PN_TUPLE_AT(out, i), 0, k);
        row = PN_PUSH(row, (m < 0 ? l : PN_TUPLE_AT(PN_TUPLE_AT(ls, k), j)));
        next = PN_PUSH(next, row);
      }
    }
    out = next;
  }
  return out;
}
/* zip(A, B, :with(&op)), cross(..) */
static PN p6l_zc(Potion *P, PN items, int cross) {
  PN ls = PN_TUP0(), with = PN_NIL, v, r, out;
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(items); i++) { if (p6l_pair(PN_TUPLE_AT(items, i), "with", &v)) with = v; else ls = PN_PUSH(ls, PN_TUPLE_AT(items, i)); }
  if (PN_TUPLE_LEN(ls) == 1 && PN_IS_TUPLE(PN_TUPLE_AT(ls, 0))) ls = PN_TUPLE_AT(ls, 0);
  r = cross ? p6l_crossn(P, ls) : p6l_zipn(P, ls);
  if (!PN_IS_CLOSURE(with)) return r;
  out = PN_TUP0();
  for (i = 0; i < PN_TUPLE_LEN(r); i++) {
    PN t = PN_TUPLE_AT(r, i), acc = PN_TUPLE_AT(t, 0);
    PN_SIZE j;
    if (p6l_arity(with) > 2 || PN_TUPLE_LEN(t) == 1) acc = p6_invoke(P, with, P->lobby, t);
    else for (j = 1; j < PN_TUPLE_LEN(t); j++) acc = p6_invoke(P, with, P->lobby, PN_PUSH(PN_TUP(acc), PN_TUPLE_AT(PN_TUPLE_AT(r, i), j)));
    out = PN_PUSH(out, acc);
  }
  return out;
}

/* ---- numbers ---- */
static PN p6n_narrow(Potion *P, PN cl, PN self) { double d; return PN_IS_DBL(self) && (d = PN_DBL(self)) == floor(d) && fabs(d) < 1e15 ? PN_NUM((long)d) : self; }
static PN p6n_msb(Potion *P, PN cl, PN self) {
  long k = 0;
  PN v = p6_bigint(P, self);
  if (v == PN_ZERO) return PN_NIL;
  if (p6_negint(v)) { v = p6_compl(P, v); if (v == PN_ZERO) return PN_ZERO; k = 1; }
  while (!PN_IS_INT(v)) { v = potion_big_shr(P, v, 32); k += 32; }
  { intptr_t x = PN_INT(v); while (x >>= 1) k++; }
  return PN_NUM(k);
}
static PN p6n_lsb(Potion *P, PN cl, PN self) {
  long k = 0;
  PN v = p6_bigint(P, self);
  if (v == PN_ZERO) return PN_NIL;
  if (p6_negint(v)) v = potion_big_neg(P, v);
  while (!(PN_IS_INT(v) ? PN_INT(v) & 1 : potion_big_and(P, v, PN_NUM(1)) != PN_ZERO)) { v = p6_shift(P, v, -1); k++; }
  return PN_NUM(k);
}
/* B.expmod(E, M): square and multiply */
static PN p6n_expmod(Potion *P, PN cl, PN self, PN e, PN m) {
  PN r = PN_NUM(1), b;
  m = p6_bigint(P, m); e = p6_bigint(P, e);
  if (m == PN_ZERO) return p6_die(P, cl, self, PN_STR("Attempt to divide by zero using expmod"));
  b = potion_big_mod(P, p6_bigint(P, self), m);
  if (p6_negint(e)) { /* the inverse of B modulo M */
    PN r0 = m, r1 = b, t0 = PN_ZERO, t1 = PN_NUM(1), q, t;
    while (r1 != PN_ZERO) {
      q = potion_big_div(P, r0, r1);
      t = potion_big_sub(P, r0, potion_big_mul(P, q, r1)); r0 = r1; r1 = t;
      t = potion_big_sub(P, t0, potion_big_mul(P, q, t1)); t0 = t1; t1 = t;
    }
    b = potion_big_mod(P, t0, m);
    e = potion_big_neg(P, e);
  }
  while (potion_big_cmp(e, PN_ZERO) > 0) {
    if (PN_IS_INT(e) ? PN_INT(e) & 1 : potion_big_and(P, e, PN_NUM(1)) != PN_ZERO) r = potion_big_mod(P, potion_big_mul(P, r, b), m);
    e = p6_shift(P, e, -1);
    b = potion_big_mod(P, potion_big_mul(P, b, b), m);
  }
  return potion_big_mod(P, r, m);
}
/* 120.polymod(60, 24): the remainders, the last quotient */
static PN p6n_polymod(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d, PN e, PN f) {
  PN in[6] = { a, b, c, d, e, f }, ms = PN_TUP0(), out = PN_TUP0(), v = self;
  PN_SIZE i;
  int k;
  for (k = 0; k < 6; k++) {
    if (in[k] == PN_NIL || in[k] == PN_P5NOARG) continue;
    if (PN_IS_TUPLE(in[k])) for (i = 0; i < PN_TUPLE_LEN(in[k]); i++) ms = PN_PUSH(ms, PN_TUPLE_AT(in[k], i));
    else ms = PN_PUSH(ms, in[k]);
  }
  for (i = 0; i < PN_TUPLE_LEN(ms); i++) {
    PN m = p6_nv(P, PN_TUPLE_AT(ms, i)), r;
    if (p6c_dbl(m) == 0) return p6_die(P, cl, self, PN_STR("Attempt to divide by zero using polymod"));
    if (PN_IS_DBL(v) || PN_IS_DBL(m)) { double x = p6c_dbl(v), y = p6c_dbl(m), q = floor(x / y); r = p6c_num(P, x - q * y); v = p6c_num(P, q); }
    else { r = potion_big_mod(P, v, m); v = potion_big_div(P, potion_big_sub(P, v, r), m); }
    out = PN_PUSH(out, r);
  }
  return PN_PUSH(out, v);
}
static PN p6n_isnan(Potion *P, PN cl, PN self) { return PN_BOOL(PN_IS_DBL(self) && isnan(PN_DBL(self))); }

static PN p6_item(Potion *P, PN cl, PN self) { return self; }
static void p6_more_init(Potion *P) {
  PN tv = PN_VTABLE(PN_TTUPLE);
  static const PNType nt[] = { PN_TNUMBER, PN_TDOUBLE, PN_TBIGINT };
  static const char *same[] = { "Seq", "List", "Slip", "cache", "sink", "values", "list", "eager", NULL };
  int i;
  for (i = 0; same[i]; i++) potion_method(tv, same[i], p6l_self, 0);
  potion_method(tv, "Array", p6l_copy, 0);
  potion_method(PN_VTABLE(PN_TOBJECT), "item", p6_item, 0);
  potion_method(tv, "Int", p6l_count, 0);
  potion_method(tv, "Num", p6l_count, 0);
  potion_method(tv, "Numeric", p6l_count, 0);
  potion_method(tv, "hash", p6l_tohash, 0);
  potion_method(tv, "Hash", p6l_tohash, 0);
  potion_method(tv, "Map", p6l_tohash, 0);
  potion_method(tv, "rotor", p6_list_rotor, "a=o|b=o,c=o,d=o");
  potion_method(tv, "batch", p6_list_batch, "n=o");
  potion_method(tv, "combinations", p6_list_combinations, "|k=o");
  potion_method(tv, "antipairs", p6_list_antipairs, 0);
  potion_method(tv, "invert", p6_list_invert, 0);
  potion_method(tv, "pairup", p6_list_pairup, 0);
  potion_method(tv, "produce", p6_list_produce, "f=o");
  potion_method(tv, "toggle", p6_list_toggle, "|a=o,b=o,c=o,d=o");
  potion_method(tv, "classify", p6_list_classify, "f=o|as=o");
  potion_method(tv, "categorize", p6_list_categorize, "f=o|as=o");
  potion_method(P->lobby, "classify", p6_f_classify, "f=o,l=o|as=o");
  potion_method(P->lobby, "categorize", p6_f_categorize, "f=o,l=o|as=o");
  potion_method(P->lobby, "combinations", p6_f_combinations, "l=o|k=o");
  potion_method(P->lobby, "permutations", p6_f_permutations, "l=o");
  potion_method(tv, "minpairs", p6_list_minpairs, 0);
  potion_method(tv, "maxpairs", p6_list_maxpairs, 0);
  potion_method(P->lobby, "produce", p6_f_produce, "f=o,l=o");
  for (i = 0; i < 3; i++) {
    PN v = PN_VTABLE(nt[i]);
    potion_method(v, "narrow", p6n_narrow, 0);
    potion_method(v, "msb", p6n_msb, 0);
    potion_method(v, "lsb", p6n_lsb, 0);
    potion_method(v, "expmod", p6n_expmod, "e=o,m=o");
    potion_method(v, "polymod", p6n_polymod, "a=o|b=o,c=o,d=o,e=o,f=o");
    potion_method(v, "isNaN", p6n_isnan, 0);
    potion_method(v, "combinations", p6_int_combinations, "|k=o");
  }
  { static const PNType st[] = { PN_TNUMBER, PN_TDOUBLE, PN_TBIGINT, PN_TSTRING, PN_TBOOLEAN, PN_TNIL };
    static const char *ln[] = { "list", "List", "Seq", "Array", "flat", "cache", "squish", "unique", NULL };
    int k;
    for (i = 0; i < 6; i++) for (k = 0; ln[k]; k++) potion_method(PN_VTABLE(st[i]), ln[k], p6_scalar_list, 0);
    for (i = 0; i < 6; i++) { potion_method(PN_VTABLE(st[i]), "minpairs", p6_one_pairs, 0); potion_method(PN_VTABLE(st[i]), "maxpairs", p6_one_pairs, 0); potion_method(PN_VTABLE(st[i]), "pairs", p6_one_pairs, 0); } }
}
