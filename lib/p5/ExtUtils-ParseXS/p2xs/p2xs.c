/**\file p2xs.c
  The runtime of the perl XS API emulation (p2xs.h): compiled into every converted XS module.

  The bridge to p2:
  - p2xs_init(P, boot) is called by XSLoader::load (lib/p5/p5xs.c) with the module's boot function.
  - every XSUB is a native closure with 12 optional parameters (|a0:=SENTINEL,...): a missing
    argument is PN_P5NOARG (the call sites of p5 programs pad with it, p5callv too, the VM fills the
    signature default), more than 12 arguments arrive as the PN_P5REST tuple in the last one (p5args).
    p2xs_tramp converts them to mortal SVs on the perl stack, runs the XSUB and converts the results.
  - a croak longjmps back to the trampoline, which cleans up and dies in p2.
  - p2 values held by SVs (arrays, hashes, code, handles, objects) live in a GC rooted table, the
    SV keeps its slot number: the collector moves objects, a raw PN in malloc'ed memory dangles.
  - libp5 is reached by messages only (it is loaded without RTLD_GLOBAL).

  GC note: no u8/bool/char locals across an allocation in this file (a byte spill beside stale
  pointer bytes can look like an object start to the conservative stack scan, which rewrites it).

  (c) 2026 perl11.com */
#include "potion.h"
#include "khash.h"
#include "table.h"
#include "p2xs.h"

PN potion_table_remove(Potion *, PN, PN, PN);
PN potion_table_exists(Potion *, PN, PN, PN);
PN potion_table_delete(Potion *, PN, PN, PN);
PN p2xs_sv_2pn_pub(SV *sv);

#define P ((Potion *)p2xs_interp)
#define P5NOARG PN_NUM(0x2a5a5a5a) /* PN_P5NOARG */
#define P5REST  PN_NUM(0x2b6b6b6b) /* PN_P5REST of lib/p5/p5.h */
#define BOX_TAG PN_NUM(0x50325853) /* "P2XS": ivar 0 of a box */

PerlInterpreter *p2xs_interp;
SV p2xs_sv_undef_s = { 1000000, SVt_NULL };
SV p2xs_sv_yes_s = { 1000000, SVt_PVNV | SVf_IOK | SVp_IOK | SVf_NOK | SVp_NOK | SVf_POK | SVp_POK | SVf_READONLY, 1, 1.0, (char *)"1", 1, 2 };
SV p2xs_sv_no_s = { 1000000, SVt_PVNV | SVf_IOK | SVp_IOK | SVf_NOK | SVp_NOK | SVf_POK | SVp_POK | SVf_READONLY, 0, 0.0, (char *)"", 0, 1 };
SV p2xs_sv_zero_s = { 1000000, SVt_PVNV | SVf_IOK | SVp_IOK | SVf_NOK | SVp_NOK | SVf_POK | SVp_POK | SVf_READONLY, 0, 0.0, (char *)"0", 1, 2 };
SV p2xs_sv_placeholder_s = { 1000000, SVt_NULL };
SV *p2xs_PL_Sv;
STRLEN p2xs_na;
U8 p2xs_dowarn;
void *p2xs_no_check[1];
SV **PL_stack_base, **PL_stack_sp, **PL_stack_max;
I32 *PL_markstack, *PL_markstack_ptr, *PL_markstack_max;
SV **PL_tmps_stack;
SSize_t PL_tmps_ix = -1, PL_tmps_floor = -1, PL_tmps_max;
U32 PL_p2xs_gimme = G_SCALAR;

static PN p2xs_reg;       /* registry: PN_NUM(slot) => value */
static long p2xs_reg_next;
static PN p2xs_err;       /* the value a croak dies with */
static PN p2xs_names;     /* the subs p2xs_newXS registered during a boot */
static PN p2xs_sig;       /* the signature of every XSUB closure */
static SV p2xs_global_owner, p2xs_sref_owner; /* markers in SV.owner */

static void *xs_die_oom(void) { fputs("p2xs: out of memory\n", stderr); exit(1); }
void *p2xs_malloc(size_t n) { void *p = malloc(n ? n : 1); return p ? p : xs_die_oom(); }
void *p2xs_calloc(size_t n, size_t s) { void *p = calloc(n ? n : 1, s ? s : 1); return p ? p : xs_die_oom(); }
void *p2xs_realloc(void *o, size_t n) { void *p = realloc(o, n ? n : 1); return p ? p : xs_die_oom(); }
char *p2xs_savepvn(const char *s, STRLEN n) {
  char *d;
  if (!s) return NULL;
  d = p2xs_malloc(n + 1);
  memcpy(d, s, n); d[n] = 0;
  return d;
}

/* ---- the registry ---- */
static long reg_put(PN v) {
  long id = ++p2xs_reg_next;
  potion_table_set(P, p2xs_reg, PN_NUM(id), v);
  return id;
}
static PN reg_get(long id) { return id ? potion_table_at(P, PN_NIL, p2xs_reg, PN_NUM(id)) : PN_NIL; }
static void reg_set(long id, PN v) { potion_table_set(P, p2xs_reg, PN_NUM(id), v); }
static void reg_del(long id) { if (id) potion_table_remove(P, PN_NIL, p2xs_reg, PN_NUM(id)); }

/* ---- SV life ---- */
static SV *sv_alloc(svtype t) {
  SV *sv = p2xs_calloc(1, sizeof(SV));
  sv->sv_refcnt = 1;
  sv->sv_flags = (U32)t;
  sv->svp = sv;
  return sv;
}
static void he_free(HE *he) {
  if (!he) return;
  if (he->hent_hek) { free(he->hent_hek->key); free(he->hent_hek); }
  if (he->keysv) p2xs_refcnt_dec(he->keysv);
  if (he->hent_val) p2xs_refcnt_dec(he->hent_val);
  free(he);
}
static void sv_free_body(SV *sv) {
  MAGIC *mg = sv->magic, *next;
  SV *k, *kn;
  sv->magic = NULL;
  for (; mg; mg = next) {
    next = mg->mg_moremagic;
    if (mg->mg_virtual && mg->mg_virtual->svt_free) mg->mg_virtual->svt_free(p2xs_interp, sv, mg);
    if ((mg->mg_flags & MGf_REFCOUNTED) && mg->mg_obj) p2xs_refcnt_dec(mg->mg_obj);
    if (mg->mg_len > 0 && mg->mg_ptr) free(mg->mg_ptr);
    free(mg);
  }
  for (k = sv->kids; k; k = kn) { kn = k->next; k->owner = NULL; k->next = NULL; p2xs_refcnt_dec(k); }
  sv->kids = NULL;
  if (sv->rv) { SV *r = sv->rv; sv->rv = NULL; p2xs_refcnt_dec(r); }
  if (sv->key) { SV *kk = sv->key; sv->key = NULL; p2xs_refcnt_dec(kk); }
  reg_del(sv->root); sv->root = 0;
  reg_del(sv->iter_root); sv->iter_root = 0;
  he_free(sv->iter_he); sv->iter_he = NULL;
  while (sv->he_list) { HE *h = sv->he_list; sv->he_list = h->hent_next; he_free(h); }
  free(sv->avarray); sv->avarray = NULL;
  if (sv->len) free(sv->pv);
  sv->pv = NULL; sv->cur = sv->len = 0;
  free(sv->name); sv->name = NULL;
  free(sv->cvproto); sv->cvproto = NULL;
  if (sv->io && sv->io->fd > 2) free(sv->io);
  sv->io = NULL;
}
SV *p2xs_refcnt_inc(SV *sv) { if (sv) sv->sv_refcnt++; return sv; }
void p2xs_refcnt_dec(SV *sv) {
  if (!sv || SvIMMORTAL(sv) || sv == &PL_sv_placeholder) return;
  if (sv->sv_refcnt > 1) { sv->sv_refcnt--; return; }
  sv->sv_refcnt = 0;
  sv_free_body(sv);
  free(sv);
}
void p2xs_sv_clear(SV *sv) { sv_free_body(sv); sv->sv_flags &= SVTYPEMASK; }

/* the string buffer: SvLEN 0 is a buffer we do not own (an immortal's constant) */
void p2xs_pv_ensure(SV *sv) {
  if (!sv->pv || !sv->len) {
    char *o = sv->pv;
    STRLEN n = o ? sv->cur : 0;
    sv->pv = p2xs_malloc(n + 16);
    if (o) memcpy(sv->pv, o, n);
    sv->pv[n] = 0;
    sv->len = n + 16;
    sv->cur = n;
  }
}
char *p2xs_sv_grow(SV *sv, STRLEN n) {
  p2xs_pv_ensure(sv);
  if (n + 1 > sv->len) {
    STRLEN nl = n + 1 + (n >> 2);
    sv->pv = p2xs_realloc(sv->pv, nl);
    sv->len = nl;
  }
  if (SvTYPE(sv) < SVt_PV) sv->sv_flags = (sv->sv_flags & ~SVTYPEMASK) | SVt_PV;
  return sv->pv;
}
void p2xs_sv_pv_free(SV *sv) {
  if (sv->len) free(sv->pv);
  sv->pv = NULL; sv->cur = sv->len = 0;
  sv->sv_flags &= ~(SVf_POK | SVp_POK | SVp_PVNUM);
}
void p2xs_sv_upgrade(SV *sv, svtype t) {
  if (SvTYPE(sv) < t) sv->sv_flags = (sv->sv_flags & ~SVTYPEMASK) | (U32)t;
}
SV *p2xs_sv_2mortal(SV *sv) {
  if (!sv || SvIMMORTAL(sv)) return sv;
  if (PL_tmps_ix + 1 >= PL_tmps_max) {
    PL_tmps_max = PL_tmps_max * 2 + 64;
    PL_tmps_stack = p2xs_realloc(PL_tmps_stack, PL_tmps_max * sizeof(SV *));
  }
  PL_tmps_stack[++PL_tmps_ix] = sv;
  sv->sv_flags |= SVs_TEMP;
  return sv;
}

/* ---- creating ---- */
SV *p2xs_newSV(STRLEN len) {
  SV *sv = sv_alloc(SVt_NULL);
  if (len) {
    sv->pv = p2xs_malloc(len + 1);
    sv->pv[0] = 0;
    sv->len = len + 1;
    sv->sv_flags = SVt_PV;
  }
  return sv;
}
AV *p2xs_newAV(void);
HV *p2xs_newHV(void);
SV *p2xs_newSV_type(svtype t) {
  if (t == SVt_PVAV) return p2xs_newAV();
  if (t == SVt_PVHV) return p2xs_newHV();
  return sv_alloc(t);
}
SV *p2xs_newSViv(IV i) { SV *sv = sv_alloc(SVt_IV); sv->iv = i; sv->sv_flags |= SVf_IOK | SVp_IOK; return sv; }
SV *p2xs_newSVuv(UV u) {
  SV *sv = sv_alloc(SVt_IV);
  sv->iv = (IV)u;
  sv->sv_flags |= SVf_IOK | SVp_IOK | (u > (UV)IV_MAX ? SVf_IVisUV : 0);
  return sv;
}
SV *p2xs_newSVnv(NV n) { SV *sv = sv_alloc(SVt_NV); sv->nv = n; sv->sv_flags |= SVf_NOK | SVp_NOK; return sv; }
SV *p2xs_newSVpvn(const char *s, STRLEN n, int isnull) {
  SV *sv = sv_alloc(SVt_PV);
  if (isnull) return sv;
  sv->pv = p2xs_malloc(n + 1);
  if (n) memcpy(sv->pv, s, n);
  sv->pv[n] = 0;
  sv->cur = n; sv->len = n + 1;
  sv->sv_flags |= SVf_POK | SVp_POK;
  return sv;
}
SV *p2xs_newSVpvn_flags(const char *s, STRLEN n, U32 f) {
  SV *sv = p2xs_newSVpvn(s, n, s == NULL);
  if (f & SVf_UTF8) sv->sv_flags |= SVf_UTF8;
  if (f & SVs_TEMP) sv_2mortal(sv);
  return sv;
}
SV *p2xs_newSVsv(SV *src) {
  SV *sv = sv_alloc(SVt_NULL);
  if (src) p2xs_sv_setsv(sv, src);
  return sv;
}
SV *p2xs_newRV(SV *r, int inc) {
  SV *sv = sv_alloc(SVt_IV);
  sv->rv = inc ? p2xs_refcnt_inc(r) : r;
  sv->sv_flags |= SVf_ROK;
  return sv;
}

/* ---- p2 values <-> SVs ---- */
static PN xs_send0(PN recv, const char *m) { return potion_send(recv, potion_str(P, m)); }
/* a box: an object of the class P2XS::Box (shared by all XS modules: a lobby global) with two ivars,
 * the tagged integers BOX_TAG and the SV pointer (a tagged integer, the collector does not follow it) */
static PN box_vt = PN_NIL;
static PNType box_type;
static void box_class(void) {
  PN g = potion_str(P, "P2XS::Box");
  if (box_vt != PN_NIL) return;
  box_vt = potion_bind(P, P->lobby, g) == PN_NIL ? PN_NIL : potion_send(P->lobby, g);
  if (box_vt == PN_NIL) {
    PN ivars = PN_PUSH(PN_PUSH(PN_TUP0(), potion_str(P, "tag")), potion_str(P, "sv"));
    box_vt = potion_class(P, PN_NIL, PN_NIL, ivars);
    potion_define_global(P, g, box_vt);
  }
  box_type = potion_class_type(P, box_vt);
}
static int is_box(PN v) {
  if (!PN_IS_PTR(v) || PN_TYPE(v) != box_type) return 0;
  return ((struct PNObject *)potion_fwd(v))->ivars[0] == BOX_TAG;
}
static SV *box_sv(PN v) { return (SV *)(uintptr_t)PN_INT(((struct PNObject *)potion_fwd(v))->ivars[1]); }
static int is_sref(PN v) { return PN_IS_PTR(v) && potion_bind(P, v, potion_str(P, "p5deref")) != PN_NIL; }
static HV *stash_of_pn(PN v) {
  PN cls = potion_send(P->lobby, potion_str(P, "p5classof"), v);
  if (!PN_IS_STR(cls)) return NULL;
  return p2xs_gv_stashpvn(PN_STR_PTR(cls), PN_STR_LEN(cls), GV_ADD);
}
static int valid_utf8(const U8 *s, STRLEN n, int *high) {
  STRLEN i = 0;
  *high = 0;
  while (i < n) {
    U8 c = s[i];
    STRLEN k, len;
    if (c < 0x80) { i++; continue; }
    *high = 1;
    len = c == 0xFF ? 0 : c >= 0xC2 ? (STRLEN)p2xs_utf8skip(&c) : 0; /* also perl's extended 5-7 byte forms (chr(N > 0x1FFFFF)) */
    if (!len || i + len > n) return 0;
    for (k = 1; k < len; k++) if ((s[i + k] & 0xC0) != 0x80) return 0;
    i += len;
  }
  return 1;
}
static SV *pn2sv(PN v);
static void sv_from_str(SV *sv, const char *s, STRLEN n) {
  int high;
  p2xs_sv_setpvn(sv, s, n, 0);
  if (valid_utf8((const U8 *)sv->pv, n, &high) && high) sv->sv_flags |= SVf_UTF8;
}
/* the SV a p2 reference value refers to (an owned reference) */
static SV *referent_of(PN v) {
  SV *r;
  HV *st;
  long t;
  if (is_box(v)) return p2xs_refcnt_inc(box_sv(v));
  t = PN_TYPE(v);
  if (t == PN_TTUPLE) r = sv_alloc(SVt_PVAV);
  else if (t == PN_TTABLE) r = sv_alloc(SVt_PVHV);
  else if (t == PN_TCLOSURE) r = sv_alloc(SVt_PVCV);
  else if (t == PN_TFILE) r = sv_alloc(SVt_PVGV);
  else if (is_sref(v)) {
    PN val = xs_send0(v, "p5deref");
    SV *tmp = pn2sv(val);
    r = sv_alloc(SVt_PVMG);
    p2xs_sv_setsv(r, tmp);
    p2xs_refcnt_dec(tmp);
    r->owner = &p2xs_sref_owner;
  } else r = sv_alloc(SVt_PVMG);
  r->root = reg_put(v);
  st = stash_of_pn(v);
  if (st) { r->stash = st; r->sv_flags |= SVs_OBJECT; }
  return r;
}
static SV *pn2sv(PN v) {
  if (v == PN_NIL || v == P5NOARG) return sv_alloc(SVt_NULL);
  if (v == PN_TRUE) return p2xs_newSVsv(&PL_sv_yes);
  if (v == PN_FALSE) return p2xs_newSVsv(&PL_sv_no);
  if (PN_IS_INT(v)) return p2xs_newSViv((IV)PN_INT(v));
  if (PN_IS_DBL(v)) return p2xs_newSVnv(((struct PNDouble *)potion_fwd(v))->value);
  if (PN_IS_BIG(v)) {
    PN s = potion_send(v, PN_string);
    SV *sv = sv_alloc(SVt_PVNV);
    char *e;
    sv_from_str(sv, PN_STR_PTR(s), PN_STR_LEN(s));
    sv->nv = strtod(sv->pv, &e);
    sv->sv_flags |= SVf_NOK | SVp_NOK;
    return sv;
  }
  if (PN_IS_STR(v) || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TBYTES)) {
    SV *sv = sv_alloc(SVt_PV);
    sv_from_str(sv, PN_STR_PTR(v), PN_STR_LEN(v));
    return sv;
  }
  if (PN_IS_PTR(v)) {
    SV *rv = sv_alloc(SVt_IV);
    rv->rv = referent_of(v);
    rv->sv_flags |= SVf_ROK;
    return rv;
  }
  return sv_alloc(SVt_NULL);
}
static PN str2pn(SV *sv) {
  const U8 *s = (const U8 *)sv->pv;
  STRLEN n = sv->cur, i, extra = 0;
  if (!s) return potion_str2(P, "", 0);
  if (!SvUTF8(sv))
    for (i = 0; i < n; i++) if (s[i] >= 0x80) extra++;
  if (!extra) return potion_str2(P, (char *)s, n);
  { /* bytes: the characters 0x80..0xff are two bytes in a p2 string */
    char *b = p2xs_malloc(n + extra + 1), *d = b;
    PN r;
    for (i = 0; i < n; i++) {
      if (s[i] < 0x80) *d++ = (char)s[i];
      else { *d++ = (char)(0xC0 | (s[i] >> 6)); *d++ = (char)(0x80 | (s[i] & 0x3F)); }
    }
    r = potion_str2(P, b, (size_t)(d - b));
    free(b);
    return r;
  }
}
static PN num2pn(SV *sv) {
  if (sv->sv_flags & SVf_IOK) {
    if (SvIsUV(sv)) {
      UV u = (UV)sv->iv;
      if (u < ((UV)1 << 62)) return PN_NUM((IV)u);
      return potion_double(P, (double)u);
    }
    if (sv->iv < ((IV)1 << 62) && sv->iv > -((IV)1 << 62)) return PN_NUM(sv->iv);
    return potion_double(P, (double)sv->iv);
  }
  return potion_double(P, sv->nv);
}
static PN referent_pn(SV *r) {
  if (r->root) {
    if (r->owner == &p2xs_sref_owner) return reg_get(r->root);
    return reg_get(r->root);
  }
  if (SvOBJECT(r) || r->magic) { /* an object (or a C pointer holder) keeps its identity: a box */
    PN box = potion_object_new(P, PN_NIL, box_vt);
    ((struct PNObject *)potion_fwd(box))->ivars[0] = BOX_TAG;
    ((struct PNObject *)potion_fwd(box))->ivars[1] = PN_NUM((intptr_t)r);
    p2xs_refcnt_inc(r); /* the box keeps it: p2 has no DESTROY */
    r->root = reg_put(box);
    if (SvOBJECT(r) && r->stash && r->stash->name)
      potion_send(P->lobby, potion_str(P, "bless"), reg_get(r->root), potion_str(P, r->stash->name));
    return reg_get(r->root);
  }
  { /* a plain scalar: a p2 reference to a copy of the value */
    PN val = p2xs_sv_2pn_pub(r);
    return potion_send(P->lobby, potion_str(P, "p5mkvref"), val);
  }
}
static PN sv2pn(SV *sv) {
  U32 f;
  if (!sv || sv == &PL_sv_undef) return PN_NIL;
  if (sv == &PL_sv_yes) return PN_TRUE;
  if (sv == &PL_sv_no) return PN_FALSE;
  if (sv->root && (SvTYPE(sv) == SVt_PVAV || SvTYPE(sv) == SVt_PVHV || SvTYPE(sv) == SVt_PVCV || SvTYPE(sv) == SVt_PVGV))
    return reg_get(sv->root);
  f = sv->sv_flags;
  if (f & SVf_ROK) return sv->rv ? referent_pn(sv->rv) : PN_NIL;
  if ((f & SVf_POK) && !((f & SVp_PVNUM) && (f & (SVf_IOK | SVf_NOK)))) return str2pn(sv);
  if (f & (SVf_IOK | SVf_NOK)) return num2pn(sv);
  if (f & SVp_POK) return str2pn(sv);
  if (f & (SVp_IOK | SVp_NOK)) return num2pn(sv);
  if (sv->root) return reg_get(sv->root);
  return PN_NIL;
}
PN p2xs_sv_2pn_pub(SV *sv) { return sv2pn(sv); }
SV *p2xs_pn_2sv(PN v) { return pn2sv(v); }

/* ---- write back: an element of a p2 array/hash, a p2 global or the target of a p2 reference ---- */
static PN av_tuple(AV *av) { return reg_get(av->root); }
static void av_put(AV *av, SSize_t i, PN v) {
  PN t = av_tuple(av);
  if (!PN_IS_TUPLE(t)) return;
  if (i < (SSize_t)PN_TUPLE_LEN(t)) {
    ((struct PNTuple *)potion_fwd(t))->set[i] = v;
    PN_TOUCH(t);
  } else {
    while ((SSize_t)PN_TUPLE_LEN(t) < i) t = PN_PUSH(t, PN_NIL);
    t = PN_PUSH(t, v);
    reg_set(av->root, t);
  }
}
static PN key_pn(SV *k) { return k ? str2pn(k) : PN_STR0; }
void p2xs_sv_wb(SV *sv) {
  SV *o = sv->owner;
  PN v;
  if (!o) return;
  v = sv2pn(sv);
  if (o == &p2xs_global_owner) potion_define_global(P, key_pn(sv->key), v);
  else if (o == &p2xs_sref_owner) { if (sv->root) potion_send(reg_get(sv->root), potion_str(P, "p5assign"), v); }
  else if (SvTYPE(o) == SVt_PVAV) av_put(o, sv->idx, v);
  else if (SvTYPE(o) == SVt_PVHV && o->root) potion_table_set(P, reg_get(o->root), key_pn(sv->key), v);
}
/* make SV an element of the aggregate AGG (the aggregate takes the reference count) */
static void adopt(SV *agg, SV *sv, SSize_t idx, SV *key) {
  if (SvIMMORTAL(sv) || sv->owner) return;
  sv->owner = agg;
  sv->idx = idx;
  if (key) sv->key = key;
  sv->next = agg->kids;
  agg->kids = sv;
}

/* ---- reading ---- */
static int looks_num(const char *s, STRLEN n, int *isint) {
  const char *e = s + n, *p = s;
  int digits = 0;
  *isint = 1;
  while (p < e && isSPACE(*p)) p++;
  if (p < e && (*p == '+' || *p == '-')) p++;
  if (e - p >= 3 && (!strncasecmp(p, "inf", 3) || !strncasecmp(p, "nan", 3))) { *isint = 0; return 1; }
  while (p < e && isDIGIT(*p)) { p++; digits++; }
  if (p < e && *p == '.') { *isint = 0; p++; while (p < e && isDIGIT(*p)) { p++; digits++; } }
  if (!digits) return 0;
  if (p < e && (*p == 'e' || *p == 'E')) {
    const char *q = p + 1;
    if (q < e && (*q == '+' || *q == '-')) q++;
    if (q < e && isDIGIT(*q)) { *isint = 0; p = q; while (p < e && isDIGIT(*p)) p++; }
  }
  while (p < e && isSPACE(*p)) p++;
  return p == e ? 1 : 2; /* 2: trailing garbage */
}
IV p2xs_sv_2iv(SV *sv) {
  U32 f;
  if (!sv) return 0;
  f = sv->sv_flags;
  if (f & SVf_IOK) return sv->iv;
  if (f & SVf_NOK) return sv->nv < (NV)IV_MIN ? IV_MIN : sv->nv > (NV)IV_MAX ? IV_MAX : (IV)sv->nv;
  if ((f & SVf_POK) && sv->pv) {
    int isint;
    if (looks_num(sv->pv, sv->cur, &isint) && isint) return (IV)strtoll(sv->pv, NULL, 10);
    return (IV)strtod(sv->pv, NULL);
  }
  if (f & SVf_ROK) return PTR2IV(sv->rv);
  return 0;
}
UV p2xs_sv_2uv(SV *sv) {
  if (sv && (sv->sv_flags & SVf_IOK)) return (UV)sv->iv;
  if (sv && (sv->sv_flags & SVf_POK) && sv->pv && sv->pv[0] != '-') {
    int isint;
    if (looks_num(sv->pv, sv->cur, &isint) && isint) return (UV)strtoull(sv->pv, NULL, 10);
  }
  if (sv && (sv->sv_flags & SVf_NOK) && sv->nv >= 0) return sv->nv >= 18446744073709551615.0 ? UV_MAX : (UV)sv->nv;
  return (UV)p2xs_sv_2iv(sv);
}
NV p2xs_sv_2nv(SV *sv) {
  U32 f;
  if (!sv) return 0;
  f = sv->sv_flags;
  if (f & SVf_NOK) return sv->nv;
  if (f & SVf_IOK) return SvIsUV(sv) ? (NV)(UV)sv->iv : (NV)sv->iv;
  if ((f & SVf_POK) && sv->pv) return strtod(sv->pv, NULL);
  if (f & SVf_ROK) return (NV)PTR2UV(sv->rv);
  return 0;
}
static void fmt_nv(char *buf, size_t n, NV v) {
  if (isnan(v)) snprintf(buf, n, "NaN");
  else if (isinf(v)) snprintf(buf, n, v < 0 ? "-Inf" : "Inf");
  else if (v == 0) snprintf(buf, n, "%s", signbit(v) ? "-0" : "0");
  else snprintf(buf, n, "%.15g", v);
}
static void ref_string(SV *sv, char *buf, size_t n) {
  SV *r = sv->rv;
  const char *t = p2xs_sv_reftype(r, 0);
  if (SvOBJECT(r) && r->stash && r->stash->name) snprintf(buf, n, "%s=%s(0x%" UVxf ")", r->stash->name, t, PTR2UV(r));
  else snprintf(buf, n, "%s(0x%" UVxf ")", t, PTR2UV(r));
}
char *p2xs_sv_2pv(SV *sv, STRLEN *lp, int force) {
  U32 f;
  char buf[256];
  if (!sv) { if (lp) *lp = 0; return (char *)""; }
  f = sv->sv_flags;
  if (f & SVp_POK) { if (!sv->pv) p2xs_pv_ensure(sv); if (lp) *lp = sv->cur; return sv->pv; }
  if (f & SVf_IOK) snprintf(buf, sizeof buf, SvIsUV(sv) ? "%" UVuf : "%" IVdf, sv->iv);
  else if (f & SVf_NOK) fmt_nv(buf, sizeof buf, sv->nv);
  else if (f & SVf_ROK) ref_string(sv, buf, sizeof buf);
  else if (SvTYPE(sv) == SVt_PVAV || SvTYPE(sv) == SVt_PVHV || SvTYPE(sv) == SVt_PVCV || SvTYPE(sv) == SVt_PVGV) {
    if (lp) *lp = 0;
    return (char *)"";
  } else { /* undef */
    if (force) { p2xs_sv_setpvn(sv, "", 0, 0); if (lp) *lp = 0; return sv->pv; }
    if (lp) *lp = 0;
    return (char *)"";
  }
  if (SvREADONLY(sv) && !(f & SVf_ROK)) { if (lp) *lp = strlen(buf); return p2xs_form("%s", buf); }
  {
    STRLEN n = strlen(buf);
    p2xs_sv_grow(sv, n);
    memcpy(sv->pv, buf, n + 1);
    sv->cur = n;
    if (!(f & SVf_ROK)) sv->sv_flags |= SVf_POK | SVp_POK | SVp_PVNUM;
    if (lp) *lp = n;
    return sv->pv;
  }
}
char *p2xs_sv_2pvbyte(SV *sv, STRLEN *lp) {
  if (sv && SvUTF8(sv) && !SvIMMORTAL(sv)) p2xs_sv_utf8_downgrade(sv, 0);
  return p2xs_sv_2pv(sv, lp, 0);
}
char *p2xs_sv_2pvutf8(SV *sv, STRLEN *lp) {
  if (sv && !SvIMMORTAL(sv)) { (void)p2xs_sv_2pv(sv, NULL, 0); p2xs_sv_utf8_upgrade(sv); }
  return p2xs_sv_2pv(sv, lp, 0);
}
bool p2xs_sv_true(SV *sv) {
  U32 f;
  if (!sv || sv == &PL_sv_undef) return 0;
  f = sv->sv_flags;
  if (f & SVf_ROK) return 1;
  if (f & SVp_POK && !(f & SVp_PVNUM)) return sv->pv && sv->cur && !(sv->cur == 1 && sv->pv[0] == '0');
  if (f & SVf_IOK) return sv->iv != 0;
  if (f & SVf_NOK) return sv->nv != 0.0;
  if (f & SVp_POK) return sv->pv && sv->cur && !(sv->cur == 1 && sv->pv[0] == '0');
  return SvTYPE(sv) == SVt_PVAV ? p2xs_av_len(sv) >= 0 : SvTYPE(sv) == SVt_PVHV ? p2xs_hv_count(sv) > 0 : SvTYPE(sv) >= SVt_PVAV;
}
STRLEN p2xs_sv_len(SV *sv) { STRLEN n; (void)p2xs_sv_2pv(sv, &n, 0); return n; }
STRLEN p2xs_sv_len_utf8(SV *sv) {
  STRLEN n;
  char *s = p2xs_sv_2pv(sv, &n, 0);
  return SvUTF8(sv) ? p2xs_utf8_length((const U8 *)s, (const U8 *)s + n) : n;
}
I32 p2xs_sv_cmp(SV *a, SV *b) {
  STRLEN la, lb;
  const char *pa = p2xs_sv_2pv(a, &la, 0), *pb = p2xs_sv_2pv(b, &lb, 0);
  int c = memcmp(pa, pb, la < lb ? la : lb);
  if (c) return c < 0 ? -1 : 1;
  return la < lb ? -1 : la > lb;
}

/* ---- setting ---- */
static void sv_prepare_set(SV *sv) {
  if (SvREADONLY(sv)) p2xs_croak("%s", "Modification of a read-only value attempted");
  if (sv->sv_flags & SVf_ROK) { SV *r = sv->rv; sv->rv = NULL; sv->sv_flags &= ~SVf_ROK; p2xs_refcnt_dec(r); }
}
void p2xs_sv_setiv(SV *sv, IV i) {
  sv_prepare_set(sv);
  sv->iv = i;
  sv->sv_flags = (sv->sv_flags & ~(SVf_OK | SVf_UTF8 | SVf_IVisUV | SVp_PVNUM)) | SVf_IOK | SVp_IOK;
  if (SvTYPE(sv) == SVt_NULL) sv->sv_flags |= SVt_IV;
  p2xs_sv_wb(sv);
}
void p2xs_sv_setuv(SV *sv, UV u) {
  p2xs_sv_setiv(sv, (IV)u);
  if (u > (UV)IV_MAX) { sv->sv_flags |= SVf_IVisUV; p2xs_sv_wb(sv); }
}
void p2xs_sv_setnv(SV *sv, NV n) {
  sv_prepare_set(sv);
  sv->nv = n;
  sv->sv_flags = (sv->sv_flags & ~(SVf_OK | SVf_UTF8 | SVf_IVisUV | SVp_PVNUM)) | SVf_NOK | SVp_NOK;
  if (SvTYPE(sv) < SVt_NV) sv->sv_flags = (sv->sv_flags & ~SVTYPEMASK) | SVt_NV;
  p2xs_sv_wb(sv);
}
void p2xs_sv_setnv_or_iv(SV *sv, int delta) {
  if ((sv->sv_flags & SVf_IOK) || !SvOK(sv)) p2xs_sv_setiv(sv, p2xs_sv_2iv(sv) + delta);
  else p2xs_sv_setnv(sv, p2xs_sv_2nv(sv) + delta);
}
void p2xs_sv_setpvn(SV *sv, const char *s, STRLEN n, int isnull) {
  sv_prepare_set(sv);
  if (isnull) { p2xs_sv_set_undef(sv); return; }
  if (s >= sv->pv && sv->pv && s < sv->pv + sv->len) { /* from its own buffer */
    char *tmp = p2xs_savepvn(s, n);
    p2xs_sv_grow(sv, n);
    memcpy(sv->pv, tmp, n);
    free(tmp);
  } else {
    p2xs_sv_grow(sv, n);
    if (n) memcpy(sv->pv, s, n);
  }
  sv->pv[n] = 0;
  sv->cur = n;
  sv->sv_flags = (sv->sv_flags & ~(SVf_OK | SVf_UTF8 | SVf_IVisUV | SVp_PVNUM)) | SVf_POK | SVp_POK;
  p2xs_sv_wb(sv);
}
char *p2xs_sv_setpv_bufsize(SV *sv, STRLEN cur, STRLEN len) {
  p2xs_sv_grow(sv, cur > len ? cur : len);
  sv->cur = cur;
  sv->pv[cur] = 0;
  sv->sv_flags = (sv->sv_flags & ~(SVf_OK | SVf_UTF8 | SVf_IVisUV | SVp_PVNUM)) | SVf_POK | SVp_POK;
  return sv->pv;
}
void p2xs_sv_usepvn(SV *sv, char *p, STRLEN n) {
  if (!p) { p2xs_sv_set_undef(sv); return; }
  p2xs_sv_setpvn(sv, p, n, 0);
  free(p);
}
void p2xs_sv_set_undef(SV *sv) {
  if (SvREADONLY(sv)) return;
  if (sv->sv_flags & SVf_ROK) { SV *r = sv->rv; sv->rv = NULL; p2xs_refcnt_dec(r); }
  sv->sv_flags &= ~(SVf_OK | SVf_UTF8 | SVf_IVisUV | SVp_PVNUM);
  p2xs_sv_wb(sv);
}
void p2xs_sv_setrv(SV *sv, SV *r, int inc) {
  sv_prepare_set(sv);
  sv->rv = inc ? p2xs_refcnt_inc(r) : r;
  sv->sv_flags = (sv->sv_flags & ~(SVf_OK | SVf_UTF8 | SVf_IVisUV | SVp_PVNUM)) | SVf_ROK;
  p2xs_sv_wb(sv);
}
void p2xs_sv_setsv(SV *d, SV *s) {
  U32 keep;
  if (d == s || !d) return;
  if (!s || s == &PL_sv_undef) { p2xs_sv_set_undef(d); return; }
  sv_prepare_set(d);
  if (SvTYPE(s) == SVt_PVAV || SvTYPE(s) == SVt_PVHV || SvTYPE(s) == SVt_PVCV) { /* copying an aggregate: a reference to it */
    p2xs_sv_setrv(d, s, 1);
    return;
  }
  keep = d->sv_flags & (SVTYPEMASK | SVs_TEMP | SVs_OBJECT | SVs_GMG | SVs_SMG | SVs_RMG);
  d->sv_flags = keep | (s->sv_flags & (SVf_OK | SVf_UTF8 | SVf_IVisUV | SVp_PVNUM));
  d->iv = s->iv;
  d->nv = s->nv;
  if (s->sv_flags & SVf_ROK) d->rv = p2xs_refcnt_inc(s->rv);
  if (s->sv_flags & SVp_POK) {
    STRLEN n = s->cur;
    p2xs_sv_grow(d, n);
    if (n) memcpy(d->pv, s->pv, n);
    d->pv[n] = 0;
    d->cur = n;
  }
  if (SvTYPE(d) < SvTYPE(s) && SvTYPE(s) <= SVt_PVMG) d->sv_flags = (d->sv_flags & ~SVTYPEMASK) | SvTYPE(s);
  if (!d->root && s->root && SvTYPE(s) == SVt_PVGV) { d->root = reg_put(reg_get(s->root)); d->sv_flags = (d->sv_flags & ~SVTYPEMASK) | SVt_PVGV; }
  p2xs_sv_wb(d);
}
void p2xs_sv_copypv(SV *d, SV *s) {
  STRLEN n;
  const char *p = p2xs_sv_2pv(s, &n, 0);
  p2xs_sv_setpvn(d, p, n, 0);
  if (SvUTF8(s)) d->sv_flags |= SVf_UTF8;
}
void p2xs_sv_catpvn(SV *sv, const char *s, STRLEN n, int flags) {
  STRLEN cur;
  (void)p2xs_sv_2pv(sv, &cur, 1);
  if ((flags & SV_CATUTF8) && !SvUTF8(sv)) { p2xs_sv_utf8_upgrade(sv); cur = sv->cur; }
  if (s >= sv->pv && sv->pv && s < sv->pv + sv->len) { /* appending part of itself */
    char *tmp = p2xs_savepvn(s, n);
    p2xs_sv_grow(sv, cur + n);
    memcpy(sv->pv + cur, tmp, n);
    free(tmp);
  } else {
    p2xs_sv_grow(sv, cur + n);
    if (n) memcpy(sv->pv + cur, s, n);
  }
  sv->cur = cur + n;
  sv->pv[sv->cur] = 0;
  sv->sv_flags = (sv->sv_flags & ~(SVf_IOK | SVf_NOK | SVp_IOK | SVp_NOK | SVf_IVisUV | SVp_PVNUM)) | SVf_POK | SVp_POK;
  p2xs_sv_wb(sv);
}
void p2xs_sv_catsv(SV *d, SV *s) {
  STRLEN n;
  const char *p;
  if (!s) return;
  if (SvUTF8(s) && !SvUTF8(d)) p2xs_sv_utf8_upgrade(d);
  if (SvUTF8(d) && !SvUTF8(s)) { /* bytes appended to characters */
    SV *tmp = p2xs_newSVsv(s);
    p2xs_sv_utf8_upgrade(tmp);
    p2xs_sv_catpvn(d, tmp->pv, tmp->cur, 0);
    p2xs_refcnt_dec(tmp);
    return;
  }
  p = p2xs_sv_2pv(s, &n, 0);
  p2xs_sv_catpvn(d, p, n, 0);
}
void p2xs_sv_insert(SV *sv, STRLEN off, STRLEN len, const char *s, STRLEN n) {
  STRLEN cur;
  char *tmp;
  (void)p2xs_sv_2pv(sv, &cur, 1);
  if (off > cur) off = cur;
  if (off + len > cur) len = cur - off;
  tmp = p2xs_malloc(cur - len + n + 1);
  memcpy(tmp, sv->pv, off);
  memcpy(tmp + off, s, n);
  memcpy(tmp + off + n, sv->pv + off + len, cur - off - len);
  p2xs_sv_setpvn(sv, tmp, cur - len + n, 0);
  free(tmp);
}
void p2xs_sv_chop(SV *sv, const char *p) {
  STRLEN skip;
  if (!p || !sv->pv || p < sv->pv || p > sv->pv + sv->cur) return;
  skip = (STRLEN)(p - sv->pv);
  memmove(sv->pv, p, sv->cur - skip + 1);
  sv->cur -= skip;
  p2xs_sv_wb(sv);
}

/* ---- utf8 ---- */
STRLEN p2xs_sv_utf8_upgrade(SV *sv) {
  STRLEN n, i, extra = 0;
  U8 *s;
  if (!SvOK(sv) || SvROK(sv)) return 0;
  (void)p2xs_sv_2pv(sv, &n, 0);
  if (SvUTF8(sv)) return sv->cur;
  s = (U8 *)sv->pv;
  for (i = 0; i < n; i++) if (s[i] >= 0x80) extra++;
  if (extra) {
    U8 *b = p2xs_malloc(n + extra + 1), *d = b;
    for (i = 0; i < n; i++) {
      if (s[i] < 0x80) *d++ = s[i];
      else { *d++ = (U8)(0xC0 | (s[i] >> 6)); *d++ = (U8)(0x80 | (s[i] & 0x3F)); }
    }
    *d = 0;
    if (sv->len) free(sv->pv);
    sv->pv = (char *)b;
    sv->cur = n + extra;
    sv->len = n + extra + 1;
  }
  sv->sv_flags |= SVf_UTF8;
  return sv->cur;
}
bool p2xs_sv_utf8_downgrade(SV *sv, bool fail_ok) {
  const U8 *s, *e;
  U8 *d;
  if (!SvUTF8(sv)) return 1;
  if (!sv->pv) { sv->sv_flags &= ~SVf_UTF8; return 1; }
  s = (const U8 *)sv->pv; e = s + sv->cur;
  while (s < e) { /* first check: every character fits a byte */
    STRLEN l;
    UV c = p2xs_utf8_to_uvchr_buf(s, e, &l);
    if (c > 0xFF) {
      if (fail_ok) return 0;
      p2xs_croak("Wide character in %s", "subroutine entry");
    }
    s += l ? l : 1;
  }
  p2xs_pv_ensure(sv);
  s = (const U8 *)sv->pv; e = s + sv->cur; d = (U8 *)sv->pv;
  while (s < e) {
    STRLEN l;
    UV c = p2xs_utf8_to_uvchr_buf(s, e, &l);
    *d++ = (U8)c;
    s += l ? l : 1;
  }
  *d = 0;
  sv->cur = (STRLEN)((char *)d - sv->pv);
  sv->sv_flags &= ~SVf_UTF8;
  return 1;
}
bool p2xs_sv_utf8_decode(SV *sv) {
  int high;
  if (!SvPOKp(sv)) return 1;
  if (!valid_utf8((const U8 *)sv->pv, sv->cur, &high)) return 0;
  if (high) sv->sv_flags |= SVf_UTF8;
  return 1;
}
void p2xs_sv_utf8_encode(SV *sv) { p2xs_sv_utf8_upgrade(sv); sv->sv_flags &= ~SVf_UTF8; }
U8 *p2xs_utf8_hop(const U8 *s, SSize_t off) {
  if (off >= 0) { while (off--) s += p2xs_utf8skip(s); }
  else { while (off++) { do { s--; } while (((*s) & 0xC0) == 0x80); } }
  return (U8 *)s;
}
int p2xs_utf8skip(const U8 *s) { U8 c = *s; return c < 0xC0 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : c < 0xF8 ? 4 : c < 0xFC ? 5 : c < 0xFE ? 6 : 7; }
int p2xs_uvchr_skip(UV c) { return c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : c < 0x200000 ? 4 : c < 0x4000000 ? 5 : c < 0x80000000UL ? 6 : 7; }
UV p2xs_utf8_to_uvchr_buf(const U8 *s, const U8 *e, STRLEN *lp) {
  int n = p2xs_utf8skip(s), i;
  UV c;
  if (*s < 0x80) { if (lp) *lp = 1; return *s; }
  if (*s < 0xC0 || s + n > e) { if (lp) *lp = 1; return UNICODE_REPLACEMENT; }
  c = *s & (0x7F >> n);
  for (i = 1; i < n; i++) {
    if ((s[i] & 0xC0) != 0x80) { if (lp) *lp = (STRLEN)i; return UNICODE_REPLACEMENT; }
    c = (c << 6) | (s[i] & 0x3F);
  }
  if (lp) *lp = (STRLEN)n;
  return c;
}
U8 *p2xs_uvchr_to_utf8(U8 *d, UV c) {
  if (c < 0x80) { *d++ = (U8)c; return d; }
  if (c < 0x800) { *d++ = (U8)(0xC0 | (c >> 6)); *d++ = (U8)(0x80 | (c & 0x3F)); return d; }
  if (c < 0x10000) { *d++ = (U8)(0xE0 | (c >> 12)); *d++ = (U8)(0x80 | ((c >> 6) & 0x3F)); *d++ = (U8)(0x80 | (c & 0x3F)); return d; }
  if (c < 0x200000) { *d++ = (U8)(0xF0 | (c >> 18)); *d++ = (U8)(0x80 | ((c >> 12) & 0x3F)); *d++ = (U8)(0x80 | ((c >> 6) & 0x3F)); *d++ = (U8)(0x80 | (c & 0x3F)); return d; }
  /* perl's extended UTF-8: 5 bytes up to 0x3FFFFFF, 6 up to 0x7FFFFFFF, then 0xFE + 6 continuation bytes */
  if (c < 0x4000000) { *d++ = (U8)(0xF8 | (c >> 24)); *d++ = (U8)(0x80 | ((c >> 18) & 0x3F)); *d++ = (U8)(0x80 | ((c >> 12) & 0x3F)); *d++ = (U8)(0x80 | ((c >> 6) & 0x3F)); *d++ = (U8)(0x80 | (c & 0x3F)); return d; }
  if (c < 0x80000000UL) { *d++ = (U8)(0xFC | (c >> 30)); *d++ = (U8)(0x80 | ((c >> 24) & 0x3F)); *d++ = (U8)(0x80 | ((c >> 18) & 0x3F)); *d++ = (U8)(0x80 | ((c >> 12) & 0x3F)); *d++ = (U8)(0x80 | ((c >> 6) & 0x3F)); *d++ = (U8)(0x80 | (c & 0x3F)); return d; }
  *d++ = 0xFE; *d++ = (U8)(0x80 | ((c >> 30) & 0x3F)); *d++ = (U8)(0x80 | ((c >> 24) & 0x3F)); *d++ = (U8)(0x80 | ((c >> 18) & 0x3F)); *d++ = (U8)(0x80 | ((c >> 12) & 0x3F)); *d++ = (U8)(0x80 | ((c >> 6) & 0x3F)); *d++ = (U8)(0x80 | (c & 0x3F));
  return d;
}
STRLEN p2xs_utf8_length(const U8 *s, const U8 *e) {
  STRLEN n = 0;
  while (s < e) { s += p2xs_utf8skip(s); n++; }
  return n;
}
bool p2xs_is_utf8_string(const U8 *s, STRLEN n) { int high; return valid_utf8(s, n ? n : strlen((const char *)s), &high); }
bool p2xs_is_invariant(const U8 *s, STRLEN n) { STRLEN i; for (i = 0; i < n; i++) if (s[i] >= 0x80) return 0; return 1; }
U8 *p2xs_bytes_to_utf8(const U8 *s, STRLEN *lp) {
  STRLEN n = *lp, i;
  U8 *b = p2xs_malloc(n * 2 + 1), *d = b;
  for (i = 0; i < n; i++) d = p2xs_uvchr_to_utf8(d, s[i]);
  *d = 0;
  *lp = (STRLEN)(d - b);
  return b;
}
U8 *p2xs_utf8_to_bytes(U8 *s, STRLEN *lp) {
  const U8 *p = s, *e = s + *lp;
  U8 *d = s;
  while (p < e) {
    STRLEN l;
    UV c = p2xs_utf8_to_uvchr_buf(p, e, &l);
    if (c > 0xFF) { *lp = (STRLEN)-1; return NULL; }
    *d++ = (U8)c; p += l;
  }
  *d = 0;
  *lp = (STRLEN)(d - s);
  return s;
}

/* ---- numbers ---- */
I32 p2xs_looks_like_number(SV *sv) {
  int isint;
  STRLEN n;
  const char *s;
  if (SvNIOK(sv)) return 1;
  if (!SvPOKp(sv)) return 0;
  s = p2xs_sv_2pv(sv, &n, 0);
  return looks_num(s, n, &isint) == 1;
}
int p2xs_grok_number(const char *s, STRLEN n, UV *valuep) {
  int isint, r = looks_num(s, n, &isint);
  int flags;
  if (r != 1) return 0;
  while (n && isSPACE(*s)) { s++; n--; }
  flags = *s == '-' ? IS_NUMBER_NEG : 0;
  if (isint) {
    if (valuep) *valuep = strtoull(*s == '-' || *s == '+' ? s + 1 : s, NULL, 10);
    return flags | IS_NUMBER_IN_UV;
  }
  return flags | IS_NUMBER_NOT_INT;
}
bool p2xs_grok_atoUV(const char *s, UV *v, const char **e) {
  const char *p = s;
  UV r = 0;
  if (!isDIGIT(*p)) return 0;
  while (isDIGIT(*p) && (!e || !*e || p < *e)) {
    if (r > (UV_MAX - (UV)(*p - '0')) / 10) return 0;
    r = r * 10 + (UV)(*p - '0');
    p++;
  }
  if (e) *e = p;
  *v = r;
  return 1;
}
UV p2xs_grok_base(const char *s, STRLEN *lp, I32 *flags, NV *rest, int base) {
  const char *p = s, *e = s + *lp;
  UV r = 0;
  if (base == 16 && e - p >= 2 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
  if (base == 2 && e - p >= 2 && p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) p += 2;
  for (; p < e; p++) {
    int d;
    if (*p == '_' && flags && (*flags & PERL_SCAN_ALLOW_UNDERSCORES)) continue;
    d = isDIGIT(*p) ? *p - '0' : isXDIGIT(*p) ? toLOWER(*p) - 'a' + 10 : 99;
    if (d >= base) break;
    r = r * (UV)base + (UV)d;
  }
  *lp = (STRLEN)(p - s);
  if (rest) *rest = 0;
  if (flags) *flags = 0;
  return r;
}
NV p2xs_scan_base(const char *s, STRLEN n, STRLEN *rl, int base) {
  STRLEN l = n;
  UV r = p2xs_grok_base(s, &l, NULL, NULL, base);
  if (rl) *rl = l;
  return (NV)r;
}

/* ---- references and objects ---- */
const char *p2xs_sv_reftype(const SV *sv, int ob) {
  if (!sv) return "UNKNOWN";
  if (ob && SvOBJECT(sv) && sv->stash && sv->stash->name) return sv->stash->name;
  switch (SvTYPE(sv)) {
    case SVt_PVAV: return "ARRAY";
    case SVt_PVHV: return "HASH";
    case SVt_PVCV: return "CODE";
    case SVt_PVGV: return "GLOB";
    case SVt_PVIO: return "IO";
    case SVt_REGEXP: return "Regexp";
    default: return SvROK(sv) ? "REF" : "SCALAR";
  }
}
SV *p2xs_sv_ref(SV *d, const SV *sv, int ob) {
  if (!d) d = sv_newmortal();
  p2xs_sv_setpvn(d, p2xs_sv_reftype(sv, ob), strlen(p2xs_sv_reftype(sv, ob)), 0);
  return d;
}
int p2xs_sv_isobject(SV *sv) { return sv && SvROK(sv) && sv->rv && SvOBJECT(sv->rv); }
int p2xs_sv_isa(SV *sv, const char *name) {
  return p2xs_sv_isobject(sv) && sv->rv->stash && sv->rv->stash->name && !strcmp(sv->rv->stash->name, name);
}
bool p2xs_sv_derived_from(SV *sv, const char *name) {
  PN v, r;
  if (!sv) return 0;
  if (SvROK(sv) && !SvOBJECT(sv->rv)) return !strcmp(p2xs_sv_reftype(sv->rv, 0), name);
  v = sv2pn(sv);
  if (!PN_IS_PTR(v)) return 0;
  r = potion_send(v, potion_str(P, "p5meth"), potion_str(P, "isa"), potion_str(P, name));
  return r != PN_NIL && r != PN_FALSE && !(PN_IS_STR(r) && PN_STR_LEN(r) == 0);
}
SV *p2xs_sv_bless(SV *rv, HV *stash) {
  SV *r;
  if (!rv || !SvROK(rv) || !(r = rv->rv)) p2xs_croak("%s", "Can't bless non-reference value");
  r->stash = stash;
  r->sv_flags |= SVs_OBJECT;
  if (r->root && stash && stash->name)
    potion_send(P->lobby, potion_str(P, "bless"), reg_get(r->root), potion_str(P, stash->name));
  return rv;
}
SV *p2xs_newSVrv(SV *rv, const char *cls) {
  SV *r = sv_alloc(SVt_NULL);
  p2xs_sv_setrv(rv, r, 0);
  if (cls) p2xs_sv_bless(rv, p2xs_gv_stashpvn(cls, strlen(cls), GV_ADD));
  return r;
}
SV *p2xs_sv_setref_pv(SV *rv, const char *cls, void *p) {
  if (!p) { p2xs_sv_set_undef(rv); return rv; }
  p2xs_sv_setiv(p2xs_newSVrv(rv, cls), PTR2IV(p));
  return rv;
}
SV *p2xs_sv_setref_iv(SV *rv, const char *cls, IV i) { p2xs_sv_setiv(p2xs_newSVrv(rv, cls), i); return rv; }
SV *p2xs_sv_setref_nv(SV *rv, const char *cls, NV n) { p2xs_sv_setnv(p2xs_newSVrv(rv, cls), n); return rv; }
SV *p2xs_sv_setref_pvn(SV *rv, const char *cls, const char *p, STRLEN n) { p2xs_sv_setpvn(p2xs_newSVrv(rv, cls), p, n, 0); return rv; }

/* ---- magic ---- */
MAGIC *p2xs_sv_magicext(SV *sv, SV *obj, int how, const MGVTBL *vtbl, const char *name, I32 namlen) {
  MAGIC *mg = p2xs_calloc(1, sizeof(MAGIC));
  mg->mg_type = (char)how;
  mg->mg_virtual = (MGVTBL *)vtbl;
  mg->mg_obj = obj;
  if (obj && obj != sv) { p2xs_refcnt_inc(obj); mg->mg_flags |= MGf_REFCOUNTED; }
  if (name && namlen > 0) { mg->mg_ptr = p2xs_savepvn(name, (STRLEN)namlen); mg->mg_len = namlen; }
  else { mg->mg_ptr = (char *)name; mg->mg_len = namlen; }
  mg->mg_moremagic = sv->magic;
  sv->magic = mg;
  if (SvTYPE(sv) < SVt_PVMG) p2xs_sv_upgrade(sv, SVt_PVMG);
  sv->sv_flags |= SVs_RMG;
  return mg;
}
MAGIC *p2xs_mg_findext(const SV *sv, int type, const MGVTBL *vtbl, int usevtbl) {
  MAGIC *mg;
  if (!sv) return NULL;
  for (mg = sv->magic; mg; mg = mg->mg_moremagic)
    if (mg->mg_type == (char)type && (!usevtbl || mg->mg_virtual == vtbl)) return mg;
  return NULL;
}
int p2xs_sv_unmagic(SV *sv, int type, const MGVTBL *vtbl) {
  MAGIC **mgp = &sv->magic;
  while (*mgp) {
    MAGIC *mg = *mgp;
    if (vtbl == (MGVTBL *)-1 || (mg->mg_type == (char)type && (!vtbl || mg->mg_virtual == vtbl))) {
      *mgp = mg->mg_moremagic;
      if (mg->mg_virtual && mg->mg_virtual->svt_free) mg->mg_virtual->svt_free(p2xs_interp, sv, mg);
      if ((mg->mg_flags & MGf_REFCOUNTED) && mg->mg_obj) p2xs_refcnt_dec(mg->mg_obj);
      if (mg->mg_len > 0 && mg->mg_ptr) free(mg->mg_ptr);
      free(mg);
    } else mgp = &mg->mg_moremagic;
  }
  if (!sv->magic) sv->sv_flags &= ~(SVs_GMG | SVs_SMG | SVs_RMG);
  return 0;
}

/* ---- stacks and scopes ---- */
SV **p2xs_stack_grow(SV **sp, SV **p, SSize_t n) {
  SSize_t off = sp - PL_stack_base, poff = p - PL_stack_base, size = PL_stack_max - PL_stack_base + 1;
  SSize_t need = poff + n + 1;
  if (need < size) return sp;
  size = need + size + 128;
  PL_stack_base = p2xs_realloc(PL_stack_base, size * sizeof(SV *));
  PL_stack_max = PL_stack_base + size - 1;
  PL_stack_sp = PL_stack_base + (PL_stack_sp - PL_stack_base > size ? 0 : (PL_stack_sp - PL_stack_base));
  return PL_stack_base + off;
}
static SSize_t mark_size;
void p2xs_markstack_grow(void) {
  SSize_t off = PL_markstack_ptr - PL_markstack;
  mark_size = mark_size * 2 + 32;
  PL_markstack = p2xs_realloc(PL_markstack, mark_size * sizeof(I32));
  PL_markstack_ptr = PL_markstack + off;
  PL_markstack_max = PL_markstack + mark_size;
}
enum { SAVE_SCOPE, SAVE_TMPSFLOOR, SAVE_FREESV, SAVE_FREEPV, SAVE_DESTRUCTOR, SAVE_DESTRUCTOR_X, SAVE_INT, SAVE_I32, SAVE_IV, SAVE_BOOL, SAVE_PTR };
typedef struct { long type; void *p; IV v; void *f; } p2xs_save;
static p2xs_save *save_stack;
static SSize_t save_ix, save_max;
static void save_push(long type, void *p, IV v, void *f) {
  if (save_ix >= save_max) { save_max = save_max * 2 + 32; save_stack = p2xs_realloc(save_stack, save_max * sizeof(p2xs_save)); }
  save_stack[save_ix].type = type; save_stack[save_ix].p = p; save_stack[save_ix].v = v; save_stack[save_ix].f = f;
  save_ix++;
}
void p2xs_enter(void) { save_push(SAVE_SCOPE, NULL, 0, NULL); }
static void leave_to(SSize_t base) {
  while (save_ix > base) {
    p2xs_save *s = &save_stack[--save_ix];
    switch (s->type) {
      case SAVE_TMPSFLOOR: PL_tmps_floor = (SSize_t)s->v; break;
      case SAVE_FREESV: p2xs_refcnt_dec((SV *)s->p); break;
      case SAVE_FREEPV: free(s->p); break;
      case SAVE_DESTRUCTOR: ((void (*)(void *))s->f)(s->p); break;
      case SAVE_DESTRUCTOR_X: ((void (*)(PerlInterpreter *, void *))s->f)(p2xs_interp, s->p); break;
      case SAVE_INT: *(int *)s->p = (int)s->v; break;
      case SAVE_I32: *(I32 *)s->p = (I32)s->v; break;
      case SAVE_IV: *(IV *)s->p = s->v; break;
      case SAVE_BOOL: *(bool *)s->p = s->v != 0; break;
      case SAVE_PTR: *(void **)s->p = s->f; break;
      default: break;
    }
  }
}
void p2xs_leave(void) {
  SSize_t i = save_ix;
  while (i > 0 && save_stack[i - 1].type != SAVE_SCOPE) i--;
  leave_to(i);
  if (save_ix > 0) save_ix--; /* the scope mark */
}
void p2xs_savetmps(void) { save_push(SAVE_TMPSFLOOR, NULL, (IV)PL_tmps_floor, NULL); PL_tmps_floor = PL_tmps_ix; }
void p2xs_freetmps(void) {
  while (PL_tmps_ix > PL_tmps_floor) {
    SV *sv = PL_tmps_stack[PL_tmps_ix--];
    if (sv) { sv->sv_flags &= ~SVs_TEMP; p2xs_refcnt_dec(sv); }
  }
}
void p2xs_save_free(SV *p, int ispv) { save_push(ispv ? SAVE_FREEPV : SAVE_FREESV, p, 0, NULL); }
void p2xs_save_destructor(void (*f)(void *), void *p, void (*fx)(PerlInterpreter *, void *)) {
  if (f) save_push(SAVE_DESTRUCTOR, p, 0, (void *)f); else save_push(SAVE_DESTRUCTOR_X, p, 0, (void *)fx);
}
void p2xs_save_int(int *p) { save_push(SAVE_INT, p, *p, NULL); }
void p2xs_save_i32(I32 *p) { save_push(SAVE_I32, p, *p, NULL); }
void p2xs_save_iv(IV *p) { save_push(SAVE_IV, p, *p, NULL); }
void p2xs_save_bool(bool *p) { save_push(SAVE_BOOL, p, *p, NULL); }
void p2xs_save_ptr(void **p) { save_push(SAVE_PTR, p, 0, *p); }

/* ---- frames: one per XSUB call, a croak longjmps to it ---- */
typedef struct p2xs_frame {
  struct p2xs_frame *prev;
  SSize_t tmps_floor, tmps_ix, sp_off, mark_off, save_ix;
  U32 gimme;
  jmp_buf jb;
} p2xs_frame;
static p2xs_frame *p2xs_top;
static void frame_restore(p2xs_frame *fr) {
  leave_to(fr->save_ix);
  PL_tmps_floor = fr->tmps_ix;
  p2xs_freetmps();
  PL_tmps_floor = fr->tmps_floor;
  PL_stack_sp = PL_stack_base + fr->sp_off;
  PL_markstack_ptr = PL_markstack + fr->mark_off;
  PL_p2xs_gimme = fr->gimme;
}
/* a p2 die in a callback (call_sv without G_EVAL) longjmps past the C frames of the XSUBs below it:
 * frames deeper on the C stack than the current one are stale, their state is restored */
static void frame_unwind_stale(void *here) {
  while (p2xs_top && (char *)p2xs_top < (char *)here) {
    p2xs_frame *fr = p2xs_top;
    p2xs_top = fr->prev;
    frame_restore(fr);
  }
}
static void frame_push(p2xs_frame *fr) {
  fr->prev = p2xs_top;
  fr->tmps_floor = PL_tmps_floor;
  fr->tmps_ix = PL_tmps_ix;
  fr->sp_off = PL_stack_sp - PL_stack_base;
  fr->mark_off = PL_markstack_ptr - PL_markstack;
  fr->save_ix = save_ix;
  fr->gimme = PL_p2xs_gimme;
  PL_tmps_floor = PL_tmps_ix;
  p2xs_top = fr;
}
static void frame_pop(p2xs_frame *fr) {
  frame_restore(fr);
  p2xs_top = fr->prev;
}
static void die_pn(PN err) {
  potion_send(P->lobby, potion_str(P, "die"), err);
  exit(255); /* not reached: die longjmps to an eval or exits */
}
static U32 want_now(void) {
  PN w = potion_send(P->lobby, potion_str(P, "p5wantget"));
  return w == PN_NIL ? G_VOID : w == PN_FALSE ? G_SCALAR : G_LIST;
}

/* the native of every XSUB: arguments a0..a11, PN_P5NOARG for the missing ones */
static PN p2xs_tramp(Potion *Pp, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7,
                     PN a8, PN a9, PN a10, PN a11) {
  p2xs_frame fr;
  volatile PN ret = PN_NIL;
  PN a[12];
  CV *cv = (CV *)(uintptr_t)PN_INT(((struct PNClosure *)potion_fwd(cl))->data[0]);
  SSize_t n = 0, extra = 0, i;
  volatile PN rest = PN_NIL;
  a[0] = a0; a[1] = a1; a[2] = a2; a[3] = a3; a[4] = a4; a[5] = a5;
  a[6] = a6; a[7] = a7; a[8] = a8; a[9] = a9; a[10] = a10; a[11] = a11;
  (void)Pp; (void)self;
  frame_unwind_stale(&fr);
  while (n < 12 && a[n] != P5NOARG) n++;
  if (n == 12 && PN_IS_TUPLE(a[11]) && PN_TUPLE_LEN(a[11]) >= 1 && PN_TUPLE_AT(a[11], 0) == P5REST) {
    rest = a[11]; n = 11; extra = (SSize_t)PN_TUPLE_LEN(rest) - 1;
  } else if (n == 12 && !((Potion *)p2xs_interp)->p5args) {
    /* a JIT call site compiled before any XS module was known pads the arguments with nil, not with
     * the sentinel, and only 8 argument slots: a trailing undef argument is taken for a missing one */
    n = 8;
    while (n > 0 && a[n - 1] == PN_NIL) n--;
  }
  frame_push(&fr);
  PL_p2xs_gimme = want_now();
  if (setjmp(fr.jb) == 0) {
    SV **sp = PL_stack_sp, **base;
    SSize_t nret;
    PUSHMARK(sp);
    EXTEND(sp, n + extra);
    for (i = 0; i < n; i++) { SV *sv = pn2sv(a[i]); *++sp = sv_2mortal(sv); }
    for (i = 0; i < extra; i++) { SV *sv = pn2sv(PN_TUPLE_AT(rest, i + 1)); *++sp = sv_2mortal(sv); }
    PL_stack_sp = sp;
    cv->xsub(p2xs_interp, cv);
    base = PL_stack_base + fr.sp_off;
    nret = PL_stack_sp - base;
    if (nret <= 0) ret = PL_p2xs_gimme == G_LIST ? PN_TUP0() : PN_NIL;
    else if (nret == 1 || PL_p2xs_gimme != G_LIST) ret = sv2pn(*PL_stack_sp);
    else {
      PN t = PN_TUP0();
      for (i = 1; i <= nret; i++) { PN v = sv2pn(base[i]); t = PN_PUSH(t, v); }
      ret = t;
    }
    frame_pop(&fr);
    return ret;
  }
  frame_pop(&fr);
  die_pn(p2xs_err);
  return PN_NIL;
}

/* ---- errors ---- */
static void croak_pn(PN err) __attribute__((noreturn));
static void croak_pn(PN err) {
  p2xs_err = err;
  if (p2xs_top) longjmp(p2xs_top->jb, 1);
  die_pn(err);
  exit(255);
}
void p2xs_vcroak(const char *fmt, va_list *ap) {
  SV *m;
  PN e;
  if (!fmt) croak_pn(sv2pn(p2xs_errsv()));
  m = p2xs_newSV(0);
  p2xs_sv_vcatpvf(m, fmt, ap);
  e = sv2pn(m);
  p2xs_refcnt_dec(m);
  croak_pn(e);
}
void p2xs_croak(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  p2xs_vcroak(fmt, &ap);
}
void p2xs_croak_sv(SV *sv) { croak_pn(sv2pn(sv)); }
void p2xs_croak_xs_usage(const CV *cv, const char *params) {
  p2xs_croak("Usage: %s(%s)", cv && cv->name ? cv->name : "XSUB", params);
}
OP *p2xs_die(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  p2xs_vcroak(fmt, &ap);
  return NULL;
}
void p2xs_vwarn(const char *fmt, va_list *ap) {
  SV *m = p2xs_newSV(0);
  PN w;
  p2xs_sv_vcatpvf(m, fmt, ap);
  w = sv2pn(m);
  p2xs_refcnt_dec(m);
  potion_send(P->lobby, potion_str(P, "warn"), w);
}
void p2xs_warn(const char *fmt, ...) { va_list ap; va_start(ap, fmt); p2xs_vwarn(fmt, &ap); va_end(ap); }
void p2xs_warner(U32 cat, const char *fmt, ...) { va_list ap; (void)cat; va_start(ap, fmt); p2xs_vwarn(fmt, &ap); va_end(ap); }

/* ---- formatting: printf with perl's %-p (SV*), %2p (HEK*), %d%lu%4p (UTF8f) ---- */
void p2xs_sv_vcatpvf(SV *sv, const char *fmt, va_list *ap) {
  const char *p = fmt;
  if (!SvPOKp(sv)) p2xs_sv_setpvn(sv, "", 0, 0);
  while (*p) {
    const char *start = p, *q;
    char spec[64], buf[512], conv;
    int minus = 0, width = -1, prec = -1;
    STRLEN sl;
    char lenmod[3] = { 0, 0, 0 };
    if (*p != '%') {
      const char *e = strchr(p, '%');
      STRLEN n = e ? (STRLEN)(e - p) : strlen(p);
      p2xs_sv_catpvn(sv, p, n, 0);
      p += n;
      continue;
    }
    p++;
    if (*p == '%') { p2xs_sv_catpvn(sv, "%", 1, 0); p++; continue; }
    q = p;
    while (*q && strchr("-+ 0#", *q)) { if (*q == '-') minus = 1; q++; }
    if (*q == '*') { width = va_arg(*ap, int); q++; }
    else if (isDIGIT(*q)) { width = 0; while (isDIGIT(*q)) width = width * 10 + (*q++ - '0'); }
    if (*q == '.') {
      q++;
      if (*q == '*') { prec = va_arg(*ap, int); q++; }
      else { prec = 0; while (isDIGIT(*q)) prec = prec * 10 + (*q++ - '0'); }
    }
    while (*q && strchr("hlLqjztV", *q)) {
      if (strlen(lenmod) < 2) lenmod[strlen(lenmod)] = *q;
      q++;
    }
    conv = *q;
    if (!conv) break;
    p = q + 1;
    if (conv == 'p' && minus) { /* SVf: an SV */
      SV *a = va_arg(*ap, SV *);
      STRLEN n;
      const char *s = p2xs_sv_2pv(a, &n, 0);
      if (width > 0 && n > (STRLEN)width) n = (STRLEN)width;
      if (a && SvUTF8(a) && !SvUTF8(sv)) p2xs_sv_utf8_upgrade(sv);
      p2xs_sv_catpvn(sv, s, n, 0);
      continue;
    }
    if (conv == 'p' && (width == 2 || width == 3)) { /* HEKf */
      HEK *h = va_arg(*ap, HEK *);
      if (h) p2xs_sv_catpvn(sv, h->key, h->len, 0);
      continue;
    }
    if (conv == 'd' && !lenmod[0] && !strncmp(p, "%" UVuf "%4p", strlen("%" UVuf "%4p"))) { /* UTF8f */
      int u = va_arg(*ap, int);
      UV l = va_arg(*ap, UV);
      const char *s = va_arg(*ap, const char *);
      (void)u;
      p2xs_sv_catpvn(sv, s, (STRLEN)l, 0);
      p += strlen("%" UVuf "%4p");
      continue;
    }
    sl = (STRLEN)(p - start);
    if (sl >= sizeof spec) sl = sizeof spec - 1;
    memcpy(spec, start, sl); spec[sl] = 0;
    switch (conv) {
      case 'd': case 'i': case 'c':
        if (!strcmp(lenmod, "l")) snprintf(buf, sizeof buf, spec, va_arg(*ap, long));
        else if (!strcmp(lenmod, "ll") || !strcmp(lenmod, "q") || !strcmp(lenmod, "j")) snprintf(buf, sizeof buf, spec, va_arg(*ap, long long));
        else if (!strcmp(lenmod, "z") || !strcmp(lenmod, "t")) snprintf(buf, sizeof buf, spec, va_arg(*ap, ptrdiff_t));
        else snprintf(buf, sizeof buf, spec, va_arg(*ap, int));
        break;
      case 'u': case 'o': case 'x': case 'X': case 'b': case 'B':
        if (conv == 'b' || conv == 'B') { /* binary */
          unsigned long long v = !strcmp(lenmod, "l") ? va_arg(*ap, unsigned long) : (lenmod[0] == 'l' || lenmod[0] == 'q' || lenmod[0] == 'j') ? va_arg(*ap, unsigned long long)
            : (lenmod[0] == 'z' || lenmod[0] == 't') ? va_arg(*ap, size_t) : va_arg(*ap, unsigned int);
          char bits[70]; int k = 0;
          do { bits[k++] = (char)('0' + (v & 1)); v >>= 1; } while (v && k < 68);
          { int m; for (m = 0; m < k; m++) buf[m] = bits[k - 1 - m]; buf[k] = 0; }
        }
        else if (!strcmp(lenmod, "l")) snprintf(buf, sizeof buf, spec, va_arg(*ap, unsigned long));
        else if (!strcmp(lenmod, "ll") || !strcmp(lenmod, "q") || !strcmp(lenmod, "j")) snprintf(buf, sizeof buf, spec, va_arg(*ap, unsigned long long));
        else if (!strcmp(lenmod, "z") || !strcmp(lenmod, "t")) snprintf(buf, sizeof buf, spec, va_arg(*ap, size_t));
        else snprintf(buf, sizeof buf, spec, va_arg(*ap, unsigned int));
        break;
      case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A':
        if (lenmod[0] == 'L') snprintf(buf, sizeof buf, spec, va_arg(*ap, long double));
        else snprintf(buf, sizeof buf, spec, va_arg(*ap, double));
        break;
      case 's': {
        const char *s = va_arg(*ap, const char *);
        if (!s) s = "(null)";
        if (width < 0 && prec < 0) { p2xs_sv_catpvn(sv, s, strlen(s), 0); continue; }
        snprintf(buf, sizeof buf, spec, s);
        break;
      }
      case 'p': snprintf(buf, sizeof buf, spec, va_arg(*ap, void *)); break;
      case 'n': (void)va_arg(*ap, void *); buf[0] = 0; break;
      default: snprintf(buf, sizeof buf, "%s", spec); break;
    }
    p2xs_sv_catpvn(sv, buf, strlen(buf), 0);
  }
}
void p2xs_sv_catpvf(SV *sv, const char *fmt, ...) { va_list ap; va_start(ap, fmt); p2xs_sv_vcatpvf(sv, fmt, &ap); va_end(ap); }
void p2xs_sv_vsetpvf(SV *sv, const char *fmt, va_list *ap) { p2xs_sv_setpvn(sv, "", 0, 0); p2xs_sv_vcatpvf(sv, fmt, ap); }
void p2xs_sv_setpvf(SV *sv, const char *fmt, ...) { va_list ap; va_start(ap, fmt); p2xs_sv_vsetpvf(sv, fmt, &ap); va_end(ap); }
SV *p2xs_vnewSVpvf(const char *fmt, va_list *ap) { SV *sv = p2xs_newSVpvn("", 0, 0); p2xs_sv_vcatpvf(sv, fmt, ap); return sv; }
SV *p2xs_newSVpvf(const char *fmt, ...) { va_list ap; SV *sv; va_start(ap, fmt); sv = p2xs_vnewSVpvf(fmt, &ap); va_end(ap); return sv; }
static SV *form_sv;
char *p2xs_vform(const char *fmt, va_list *ap) {
  if (!form_sv) form_sv = p2xs_newSV(0);
  p2xs_sv_vsetpvf(form_sv, fmt, ap);
  return form_sv->pv;
}
char *p2xs_form(const char *fmt, ...) { va_list ap; char *r; va_start(ap, fmt); r = p2xs_vform(fmt, &ap); va_end(ap); return r; }

/* ---- arrays ---- */
AV *p2xs_newAV(void) { AV *av = sv_alloc(SVt_PVAV); av->root = reg_put(PN_TUP0()); return av; }
SSize_t p2xs_av_len(AV *av) {
  PN t;
  if (!av || SvTYPE(av) != SVt_PVAV) return -1;
  t = av_tuple(av);
  return PN_IS_TUPLE(t) ? (SSize_t)PN_TUPLE_LEN(t) - 1 : -1;
}
AV *p2xs_av_make(SSize_t n, SV **svp) {
  AV *av = p2xs_newAV();
  SSize_t i;
  for (i = 0; i < n; i++) p2xs_av_push(av, p2xs_newSVsv(svp[i]));
  return av;
}
static SV *av_proxy(AV *av, SSize_t i) {
  PN t = av_tuple(av);
  SV *sv = pn2sv(PN_IS_TUPLE(t) && i < (SSize_t)PN_TUPLE_LEN(t) ? PN_TUPLE_AT(t, i) : PN_NIL);
  adopt(av, sv, i, NULL);
  return sv;
}
SV **p2xs_av_fetch(AV *av, SSize_t i, I32 lval) {
  SSize_t len = p2xs_av_len(av) + 1;
  SV *sv;
  if (i < 0) i += len;
  if (i < 0) return NULL;
  if (i >= len && !lval) return NULL;
  sv = av_proxy(av, i);
  if (i >= len) av_put(av, i, PN_NIL);
  return &sv->svp;
}
SV **p2xs_av_store(AV *av, SSize_t i, SV *val) {
  SSize_t len = p2xs_av_len(av) + 1;
  if (i < 0) i += len;
  if (i < 0) return NULL;
  if (!val) val = &PL_sv_undef;
  av_put(av, i, sv2pn(val));
  adopt(av, val, i, NULL);
  return &val->svp;
}
void p2xs_av_push(AV *av, SV *val) { p2xs_av_store(av, p2xs_av_len(av) + 1, val); }
static void av_rebuild(AV *av, SSize_t from, SSize_t to, SSize_t lead) { /* the elements from..to-1, after LEAD undefs */
  PN t = av_tuple(av), nt = PN_TUP0();
  SSize_t i;
  SV *k;
  for (i = 0; i < lead; i++) nt = PN_PUSH(nt, PN_NIL);
  for (i = from; i < to; i++) { t = av_tuple(av); nt = PN_PUSH(nt, PN_TUPLE_AT(t, i)); }
  reg_set(av->root, nt);
  for (k = av->kids; k; k = k->next) k->idx = k->idx - from + lead; /* the proxies move along */
}
SV *p2xs_av_pop(AV *av) {
  SSize_t len = p2xs_av_len(av) + 1;
  SV *sv;
  if (len <= 0) return &PL_sv_undef;
  sv = pn2sv(PN_TUPLE_AT(av_tuple(av), len - 1));
  av_rebuild(av, 0, len - 1, 0);
  return sv;
}
SV *p2xs_av_shift(AV *av) {
  SSize_t len = p2xs_av_len(av) + 1;
  SV *sv;
  if (len <= 0) return &PL_sv_undef;
  sv = pn2sv(PN_TUPLE_AT(av_tuple(av), 0));
  av_rebuild(av, 1, len, 0);
  return sv;
}
void p2xs_av_unshift(AV *av, SSize_t n) { if (n > 0) av_rebuild(av, 0, p2xs_av_len(av) + 1, n); }
SV *p2xs_av_delete(AV *av, SSize_t i) {
  SV **svp = p2xs_av_fetch(av, i, 0);
  SV *r;
  if (!svp) return NULL;
  r = sv_2mortal(p2xs_newSVsv(*svp));
  av_put(av, i < 0 ? i + p2xs_av_len(av) + 1 : i, PN_NIL);
  return r;
}
void p2xs_av_clear(AV *av) {
  PN t = av_tuple(av);
  if (PN_IS_TUPLE(t)) ((struct PNTuple *)potion_fwd(t))->len = 0;
}
void p2xs_av_fill(AV *av, SSize_t n) {
  SSize_t len = p2xs_av_len(av) + 1;
  if (n + 1 < len) av_rebuild(av, 0, n + 1, 0);
  else if (n + 1 > len) av_put(av, n, PN_NIL);
}
SV **p2xs_av_array(AV *av) {
  SSize_t n = p2xs_av_len(av) + 1, i;
  free(av->avarray);
  av->avarray = p2xs_malloc((size_t)(n + 1) * sizeof(SV *));
  for (i = 0; i < n; i++) av->avarray[i] = av_proxy(av, i);
  av->avarray[n] = NULL;
  return av->avarray;
}

/* ---- hashes ---- */
static PN hv_table(HV *hv) { return hv && hv->root ? reg_get(hv->root) : PN_NIL; }
static PN key2pn(const char *k, I32 kl) {
  SV tmp;
  memset(&tmp, 0, sizeof tmp);
  tmp.pv = (char *)k;
  tmp.cur = (STRLEN)(kl < 0 ? -kl : kl);
  tmp.sv_flags = SVf_POK | SVp_POK | (kl < 0 ? SVf_UTF8 : 0);
  return str2pn(&tmp);
}
HV *p2xs_newHV(void) { HV *hv = sv_alloc(SVt_PVHV); hv->root = reg_put(potion_table_empty(P)); return hv; }
HV *p2xs_newHVhv(HV *o) {
  HV *hv = p2xs_newHV();
  PN keys, t;
  SSize_t i;
  if (!o || !o->root) return hv;
  keys = potion_send(hv_table(o), potion_str(P, "keys"));
  for (i = 0; PN_IS_TUPLE(keys) && i < (SSize_t)PN_TUPLE_LEN(keys); i++) {
    PN k = PN_TUPLE_AT(keys, i);
    t = hv_table(o);
    potion_table_set(P, hv_table(hv), k, potion_table_at(P, PN_NIL, t, k));
  }
  return hv;
}
I32 p2xs_hv_count(HV *hv) {
  PN t = hv_table(hv);
  return PN_IS_TABLE(t) ? (I32)((struct PNTable *)potion_fwd(t))->size : 0;
}
static SV *hv_proxy(HV *hv, PN key) {
  PN t = hv_table(hv);
  SV *sv = pn2sv(potion_table_at(P, PN_NIL, t, key));
  SV *ks = pn2sv(key);
  adopt(hv, sv, 0, ks);
  if (sv->key != ks) p2xs_refcnt_dec(ks);
  return sv;
}
SV **p2xs_hv_fetch(HV *hv, const char *k, I32 kl, I32 lval) {
  PN key, t;
  SV *sv;
  if (!hv || !hv->root) return NULL;
  key = key2pn(k, kl);
  t = hv_table(hv);
  if (potion_table_exists(P, PN_NIL, t, key) != PN_TRUE) {
    if (!lval) return NULL;
    potion_table_set(P, hv_table(hv), key, PN_NIL);
  }
  sv = hv_proxy(hv, key);
  return &sv->svp;
}
SV **p2xs_hv_store(HV *hv, const char *k, I32 kl, SV *val) {
  PN key, v;
  SV *ks;
  if (!hv || !hv->root) return NULL;
  if (!val) val = &PL_sv_undef;
  key = key2pn(k, kl);
  v = sv2pn(val);
  potion_table_set(P, hv_table(hv), key, v);
  ks = p2xs_newSVpvn(k, (STRLEN)(kl < 0 ? -kl : kl), 0);
  if (kl < 0) ks->sv_flags |= SVf_UTF8;
  adopt(hv, val, 0, ks);
  if (val->key != ks) p2xs_refcnt_dec(ks);
  return &val->svp;
}
bool p2xs_hv_exists(HV *hv, const char *k, I32 kl) {
  if (!hv || !hv->root) return 0;
  return potion_table_exists(P, PN_NIL, hv_table(hv), key2pn(k, kl)) == PN_TRUE;
}
SV *p2xs_hv_delete(HV *hv, const char *k, I32 kl, I32 flags) {
  PN key, old;
  if (!hv || !hv->root) return NULL;
  key = key2pn(k, kl);
  if (potion_table_exists(P, PN_NIL, hv_table(hv), key) != PN_TRUE) return NULL;
  old = potion_table_at(P, PN_NIL, hv_table(hv), key);
  potion_table_delete(P, PN_NIL, hv_table(hv), key);
  if (flags & G_DISCARD) return NULL;
  return sv_2mortal(pn2sv(old));
}
void p2xs_hv_clear(HV *hv) {
  PN keys;
  SSize_t i;
  if (!hv || !hv->root) return;
  keys = potion_send(hv_table(hv), potion_str(P, "keys"));
  for (i = 0; PN_IS_TUPLE(keys) && i < (SSize_t)PN_TUPLE_LEN(keys); i++)
    potion_table_delete(P, PN_NIL, hv_table(hv), PN_TUPLE_AT(keys, i));
}
static HE *he_new(HV *hv, PN key, SV *val) {
  HE *he = p2xs_calloc(1, sizeof(HE));
  SV *ks = pn2sv(key);
  STRLEN n;
  const char *s = p2xs_sv_2pvbyte(ks, &n);
  he->hent_hek = p2xs_calloc(1, sizeof(HEK));
  he->hent_hek->key = p2xs_savepvn(s, n);
  he->hent_hek->len = n;
  he->hent_hek->hash = p2xs_hash(s, n);
  he->keysv = ks;
  he->hent_val = val ? p2xs_refcnt_inc(val) : NULL;
  (void)hv;
  return he;
}
HE *p2xs_hv_fetch_ent(HV *hv, SV *k, I32 lval) {
  STRLEN n;
  const char *s = p2xs_sv_2pv(k, &n, 0);
  SV **svp = p2xs_hv_fetch(hv, s, SvUTF8(k) ? -(I32)n : (I32)n, lval);
  HE *he;
  if (!svp) return NULL;
  he = he_new(hv, key2pn(s, SvUTF8(k) ? -(I32)n : (I32)n), *svp);
  he->hent_next = hv->he_list; hv->he_list = he;
  return he;
}
HE *p2xs_hv_store_ent(HV *hv, SV *k, SV *val) {
  STRLEN n;
  const char *s = p2xs_sv_2pv(k, &n, 0);
  SV **svp = p2xs_hv_store(hv, s, SvUTF8(k) ? -(I32)n : (I32)n, val);
  HE *he;
  if (!svp) return NULL;
  he = he_new(hv, key2pn(s, SvUTF8(k) ? -(I32)n : (I32)n), *svp);
  he->hent_next = hv->he_list; hv->he_list = he;
  return he;
}
void *p2xs_hv_common(HV *hv, SV *keysv, const char *k, STRLEN kl, int action, int unused, SV *val) {
  (void)unused;
  if (keysv) { k = p2xs_sv_2pv(keysv, &kl, 0); }
  if (action & HV_FETCH_ISSTORE) return p2xs_hv_store(hv, k, (I32)kl, val);
  if (action & HV_FETCH_ISEXISTS) return p2xs_hv_exists(hv, k, (I32)kl) ? (void *)&PL_sv_yes : NULL;
  if (action & HV_DELETE) return p2xs_hv_delete(hv, k, (I32)kl, 0);
  return p2xs_hv_fetch(hv, k, (I32)kl, action & HV_FETCH_LVALUE);
}
I32 p2xs_hv_iterinit(HV *hv) {
  PN keys;
  if (!hv || !hv->root) return 0;
  keys = potion_send(hv_table(hv), potion_str(P, "keys"));
  reg_del(hv->iter_root);
  hv->iter_root = reg_put(keys);
  hv->iter_pos = 0;
  return PN_IS_TUPLE(keys) ? (I32)PN_TUPLE_LEN(keys) : 0;
}
HE *p2xs_hv_iternext(HV *hv) {
  PN keys, key;
  SV *val;
  if (!hv || !hv->iter_root) return NULL;
  keys = reg_get(hv->iter_root);
  if (!PN_IS_TUPLE(keys) || hv->iter_pos >= (IV)PN_TUPLE_LEN(keys)) { reg_del(hv->iter_root); hv->iter_root = 0; return NULL; }
  key = PN_TUPLE_AT(keys, hv->iter_pos);
  hv->iter_pos++;
  he_free(hv->iter_he);
  hv->iter_he = NULL;
  val = hv_proxy(hv, key);
  hv->iter_he = he_new(hv, key, val);
  return hv->iter_he;
}
char *p2xs_hv_iterkey(HE *he, I32 *lp) { if (lp) *lp = (I32)he->hent_hek->len; return he->hent_hek->key; }
SV *p2xs_hv_iternextsv(HV *hv, char **kp, I32 *lp) {
  HE *he = p2xs_hv_iternext(hv);
  if (!he) return NULL;
  *kp = he->hent_hek->key;
  *lp = (I32)he->hent_hek->len;
  return he->hent_val;
}
U32 p2xs_hash(const char *s, STRLEN n) {
  U32 h = 2166136261u;
  STRLEN i;
  for (i = 0; i < n; i++) { h ^= (U8)s[i]; h *= 16777619u; }
  return h;
}

/* ---- stashes, globals, subs ---- */
typedef struct p2xs_named { struct p2xs_named *next; char *name; long kind; SV *sv; } p2xs_named;
static p2xs_named *named;
static SV *named_get(const char *name, long kind) {
  p2xs_named *n;
  for (n = named; n; n = n->next) if (n->kind == kind && !strcmp(n->name, name)) return n->sv;
  return NULL;
}
static SV *named_add(const char *name, long kind, SV *sv) {
  p2xs_named *n = p2xs_calloc(1, sizeof *n);
  n->name = p2xs_savepvn(name, strlen(name));
  n->kind = kind;
  n->sv = sv;
  n->next = named;
  named = n;
  return sv;
}
HV *p2xs_gv_stashpvn(const char *name, STRLEN len, I32 flags) {
  char buf[512];
  SV *st;
  PN have;
  if (len >= sizeof buf) len = sizeof buf - 1;
  memcpy(buf, name, len); buf[len] = 0;
  if (!strncmp(buf, "main::", 6) && buf[6]) memmove(buf, buf + 6, strlen(buf + 6) + 1);
  if (!strcmp(buf, "::")) strcpy(buf, "main");
  if ((st = named_get(buf, 1))) return st;
  if (!(flags & GV_ADD)) {
    have = potion_send(P->lobby, potion_str(P, "p5haspkg"), potion_str(P, buf));
    if (have != PN_TRUE && strcmp(buf, "main")) return NULL;
  }
  st = sv_alloc(SVt_PVHV);
  st->sv_refcnt = 1000000;
  st->name = p2xs_savepvn(buf, strlen(buf));
  return named_add(buf, 1, st);
}
static void global_name(char *buf, size_t n, char sigil, const char *name) {
  if (!strncmp(name, "main::", 6)) name += 6;
  else if (!strncmp(name, "::", 2)) name += 2;
  snprintf(buf, n, "%c%s", sigil, name);
}
static PN global_get(const char *gname) {
  PN k = potion_str(P, gname);
  if (potion_bind(P, P->lobby, k) == PN_NIL) return PN_NIL;
  return potion_send(P->lobby, k);
}
SV *p2xs_get_sv(const char *name, I32 flags) {
  char g[512];
  SV *sv, *fresh;
  global_name(g, sizeof g, '$', name);
  sv = named_get(g, 2);
  if (!sv && !(flags & GV_ADD) && potion_bind(P, P->lobby, potion_str(P, g)) == PN_NIL) return NULL;
  fresh = pn2sv(global_get(g));
  if (!sv) {
    sv = named_add(g, 2, sv_alloc(SVt_NULL));
    sv->sv_refcnt = 1000000;
    sv->owner = &p2xs_global_owner;
    sv->key = p2xs_newSVpvn(g, strlen(g), 0);
  }
  { SV *o = sv->owner; sv->owner = NULL; p2xs_sv_setsv(sv, fresh); sv->owner = o; }
  p2xs_refcnt_dec(fresh);
  return sv;
}
SV *p2xs_errsv(void) { return p2xs_get_sv("@", GV_ADD); }
static SV *get_agg(const char *name, I32 flags, char sigil) {
  char g[512];
  SV *sv;
  PN v;
  global_name(g, sizeof g, sigil, name);
  v = global_get(g);
  if (v == PN_NIL) {
    if (!(flags & GV_ADD)) return NULL;
    v = sigil == '@' ? PN_TUP0() : potion_table_empty(P);
    potion_define_global(P, potion_str(P, g), v);
  }
  sv = named_get(g, 3);
  if (!sv) {
    sv = named_add(g, 3, sv_alloc(sigil == '@' ? SVt_PVAV : SVt_PVHV));
    sv->sv_refcnt = 1000000;
    sv->root = reg_put(v);
  } else reg_set(sv->root, v);
  return sv;
}
AV *p2xs_get_av(const char *name, I32 flags) { return get_agg(name, flags, '@'); }
HV *p2xs_get_hv(const char *name, I32 flags) { return get_agg(name, flags, '%'); }
static CV *cv_of_pn(PN c, const char *name) {
  CV *cv = sv_alloc(SVt_PVCV);
  cv->root = reg_put(c);
  if (name) cv->name = p2xs_savepvn(name, strlen(name));
  return cv;
}
CV *p2xs_get_cv(const char *name, I32 flags) {
  PN c;
  SV *cv;
  (void)flags;
  if ((cv = named_get(name, 4))) return cv;
  c = potion_send(P->lobby, potion_str(P, "p5subref"), potion_str(P, "main"), potion_str(P, name));
  if (!PN_IS_CLOSURE(c)) return NULL;
  cv = cv_of_pn(c, name);
  cv->sv_refcnt = 1000000;
  return named_add(name, 4, cv);
}
GV *p2xs_gv_fetchpv(const char *name, I32 flags) {
  SV *gv;
  (void)flags;
  if ((gv = named_get(name, 5))) return gv;
  gv = sv_alloc(SVt_PVGV);
  gv->sv_refcnt = 1000000;
  gv->name = p2xs_savepvn(name, strlen(name));
  if (!strcmp(name, "STDIN") || !strcmp(name, "main::STDIN")) gv->io = p2xs_perlio_std(0);
  else if (!strcmp(name, "STDOUT") || !strcmp(name, "main::STDOUT")) gv->io = p2xs_perlio_std(1);
  else if (!strcmp(name, "STDERR") || !strcmp(name, "main::STDERR")) gv->io = p2xs_perlio_std(2);
  return named_add(name, 5, gv);
}
GV *p2xs_gv_fetchmethod(HV *stash, const char *name) {
  char buf[512];
  PN c;
  if (!stash || !stash->name) return NULL;
  c = potion_send(potion_str(P, stash->name), potion_str(P, "p5meth"), potion_str(P, "can"), potion_str(P, name));
  if (!PN_IS_CLOSURE(c)) return NULL;
  snprintf(buf, sizeof buf, "%s::%s", stash->name, name);
  return cv_of_pn(c, buf);
}
SV *p2xs_gv_sv(GV *gv) { return gv && gv->name ? p2xs_get_sv(gv->name, GV_ADD) : &PL_sv_undef; }
CV *p2xs_sv_2cv(SV *sv) {
  if (!sv) return NULL;
  if (SvROK(sv)) sv = sv->rv;
  if (SvTYPE(sv) == SVt_PVCV) return sv;
  if (SvPOK(sv)) return p2xs_get_cv(sv->pv, 0);
  return NULL;
}
SV *p2xs_cv_name(CV *cv, SV *sv) {
  if (!sv) sv = sv_newmortal();
  p2xs_sv_setpvn(sv, cv && cv->name ? cv->name : "__ANON__", strlen(cv && cv->name ? cv->name : "__ANON__"), 0);
  return sv;
}
CV *p2xs_newXS(const char *name, XSUBADDR_t f, const char *file, const char *proto) {
  CV *cv = sv_alloc(SVt_PVCV);
  PN clo, nm;
  (void)file;
  cv->sv_refcnt = 1000000; /* a sub lives as long as the program */
  cv->xsub = f;
  cv->name = name ? p2xs_savepvn(name, strlen(name)) : NULL;
  cv->cvproto = proto ? p2xs_savepvn(proto, strlen(proto)) : NULL;
  clo = potion_closure_new(P, (PN_F)p2xs_tramp, p2xs_sig, 1);
  ((struct PNClosure *)potion_fwd(clo))->data[0] = PN_NUM((intptr_t)cv);
  cv->root = reg_put(clo);
  if (name) {
    nm = potion_str(P, name);
    clo = reg_get(cv->root);
    ((struct PNClosure *)potion_fwd(clo))->name = nm;
    PN_TOUCH(clo);
    if (proto) potion_send(P->lobby, potion_str(P, "p5defsub"), nm, reg_get(cv->root), potion_str(P, proto)); /* with the prototype: prototype(\&name), unary parsing */
    else potion_send(P->lobby, potion_str(P, "p5defsub"), nm, reg_get(cv->root)); /* the registry: methods, \&name, imports */
    if (strchr(name, ':')) potion_define_global(P, potion_str(P, name), reg_get(cv->root)); /* Pkg::name(...) */
    if (p2xs_names != PN_NIL) p2xs_names = PN_PUSH(p2xs_names, potion_str(P, name));
  }
  return cv;
}
static void xs_constsub(pTHX_ CV *cv) {
  dXSARGS;
  (void)items;
  ST(0) = (SV *)cv->any.any_ptr;
  XSRETURN(1);
}
CV *p2xs_newCONSTSUB(HV *stash, const char *name, SV *sv) {
  char buf[512];
  CV *cv;
  if (stash && stash->name && !strstr(name, "::")) snprintf(buf, sizeof buf, "%s::%s", stash->name, name);
  else snprintf(buf, sizeof buf, "%s", name);
  cv = p2xs_newXS(buf, xs_constsub, __FILE__, "");
  cv->any.any_ptr = sv ? sv : &PL_sv_undef;
  return cv;
}

/* ---- calling p2 code ---- */
static PN code_of(SV *sv) {
  if (!sv) return PN_NIL;
  if (SvROK(sv)) sv = sv->rv;
  if (sv->root) return reg_get(sv->root);
  if (SvPOK(sv)) {
    CV *cv = p2xs_get_cv(sv->pv, 0);
    return cv ? reg_get(cv->root) : PN_NIL;
  }
  return PN_NIL;
}
/* the native closure p5eval runs for G_EVAL: data[0] the code (or a method name), data[1] the arguments */
static PN eval_thunk(Potion *Pp, PN cl, PN self, PN arg) {
  struct PNClosure *c = (struct PNClosure *)potion_fwd(cl);
  PN code = c->data[0], args = c->data[1];
  (void)Pp; (void)self; (void)arg;
  if (PN_IS_STR(code)) { /* a method call: the invocant is the first argument */
    PN inv = PN_TUPLE_LEN(args) ? PN_TUPLE_AT(args, 0) : PN_NIL, rest = PN_TUP0();
    PN_SIZE i;
    for (i = 1; i < PN_TUPLE_LEN(args); i++) rest = PN_PUSH(rest, PN_TUPLE_AT(((struct PNClosure *)potion_fwd(cl))->data[1], i));
    return potion_send(inv, potion_str(P, "p5meth"), ((struct PNClosure *)potion_fwd(cl))->data[0], rest);
  }
  return potion_send(code, potion_str(P, "p5callv"), args);
}
static I32 call_common(PN code, I32 flags) {
  SV **sp = PL_stack_sp, **mark;
  I32 ax;
  SSize_t i, items;
  U32 want = (U32)(flags & G_WANT);
  PN args = PN_TUP0(), r;
  SSize_t nres;
  if (!want) want = G_SCALAR;
  if (!(flags & G_NOARGS)) {
    ax = POPMARK;
    mark = PL_stack_base + ax;
    items = sp - mark;
    for (i = 1; i <= items; i++) { PN v = sv2pn(mark[i]); args = PN_PUSH(args, v); }
    PL_stack_sp = sp = mark;
  }
  potion_send(P->lobby, potion_str(P, "p5want"), PN_NUM(want == G_LIST ? 1 : want == G_VOID ? 2 : 0));
  if (flags & G_EVAL) {
    PN thunk = potion_closure_new(P, (PN_F)eval_thunk, PN_NIL, 2), err;
    ((struct PNClosure *)potion_fwd(thunk))->data[0] = code;
    ((struct PNClosure *)potion_fwd(thunk))->data[1] = args;
    PN_TOUCH(thunk);
    r = potion_send(P->lobby, potion_str(P, "p5eval"), thunk);
    err = global_get("$@");
    if (PN_IS_STR(err) ? PN_STR_LEN(err) > 0 : (err != PN_NIL && err != PN_FALSE)) {
      sp = PL_stack_sp;
      if (want == G_SCALAR) { EXTEND(sp, 1); *++sp = &PL_sv_undef; PL_stack_sp = sp; return 1; }
      return 0;
    }
  } else if (PN_IS_STR(code)) {
    PN inv = PN_TUPLE_LEN(args) ? PN_TUPLE_AT(args, 0) : PN_NIL, rest = PN_TUP0();
    PN_SIZE k;
    for (k = 1; k < PN_TUPLE_LEN(args); k++) rest = PN_PUSH(rest, PN_TUPLE_AT(args, k));
    r = potion_send(inv, potion_str(P, "p5meth"), code, rest);
  } else {
    if (!PN_IS_CLOSURE(code)) p2xs_croak("%s", "Not a CODE reference");
    r = potion_send(code, potion_str(P, "p5callv"), args);
  }
  if (flags & G_DISCARD || want == G_VOID) return 0;
  sp = PL_stack_sp;
  if (want == G_SCALAR) {
    PN v = PN_IS_TUPLE(r) ? (PN_TUPLE_LEN(r) ? PN_TUPLE_AT(r, PN_TUPLE_LEN(r) - 1) : PN_NIL) : r;
    SV *sv = sv_2mortal(pn2sv(v));
    EXTEND(sp, 1);
    *++sp = sv;
    PL_stack_sp = sp;
    return 1;
  }
  nres = PN_IS_TUPLE(r) ? (SSize_t)PN_TUPLE_LEN(r) : 1;
  EXTEND(sp, nres);
  for (i = 0; i < nres; i++) {
    SV *sv = sv_2mortal(pn2sv(PN_IS_TUPLE(r) ? PN_TUPLE_AT(r, i) : r));
    *++sp = sv;
  }
  PL_stack_sp = sp;
  return (I32)nres;
}
I32 p2xs_call_sv(SV *sv, I32 flags) {
  PN code;
  if (flags & G_METHOD) return p2xs_call_method(p2xs_sv_2pv(sv, NULL, 0), flags & ~G_METHOD);
  code = code_of(sv);
  return call_common(code, flags);
}
I32 p2xs_call_pv(const char *name, I32 flags) {
  CV *cv = p2xs_get_cv(name, 0);
  if (!cv) p2xs_croak("Undefined subroutine &%s called", name);
  return call_common(reg_get(cv->root), flags);
}
I32 p2xs_call_method(const char *name, I32 flags) { return call_common(potion_str(P, name), flags); }
I32 p2xs_call_argv(const char *name, I32 flags, char **argv) {
  dSP;
  PUSHMARK(sp);
  while (argv && *argv) { XPUSHs(sv_2mortal(p2xs_newSVpvn(*argv, strlen(*argv), 0))); argv++; }
  PUTBACK;
  return p2xs_call_pv(name, flags);
}
SV *p2xs_eval_pv(const char *code, I32 croak_on_error) {
  PN r = potion_send(potion_str(P, code), potion_str(P, "p5evalstr")), err = global_get("$@");
  if (croak_on_error && PN_IS_STR(err) && PN_STR_LEN(err) > 0) croak_pn(err);
  return sv_2mortal(pn2sv(r));
}
I32 p2xs_eval_sv(SV *sv, I32 flags) {
  SV *r = p2xs_eval_pv(p2xs_sv_2pv(sv, NULL, 0), 0);
  dSP;
  if (flags & G_DISCARD) return 0;
  XPUSHs(r);
  PUTBACK;
  return 1;
}

/* ---- IO ---- */
static PerlIO p2xs_std[3] = { { 0, NULL, 0, 0 }, { 1, NULL, 0, 0 }, { 2, NULL, 0, 0 } };
PerlIO *p2xs_perlio_std(int fd) {
  p2xs_std[fd].fp = fd == 0 ? stdin : fd == 1 ? stdout : stderr;
  return &p2xs_std[fd];
}
PerlIO *p2xs_io_fp(IO *io) { return io ? io->io : NULL; }
/* the IO of a file handle: a p2 PNFile (open my $fh), a glob (*FH: its IO slot) or a name.
 * A glob without a handle croaks "Bad filehandle: NAME", a handle that is not open has no PerlIO
 * (IoIFP is NULL), as in perl */
IO *p2xs_sv_2io(SV *sv) {
  PN v, fd;
  if (!sv) p2xs_croak("%s", "Bad filehandle");
  if (SvROK(sv)) sv = sv->rv;
  if (sv->io) return sv;
  if (SvPOK(sv) && !sv->root) return p2xs_gv_fetchpv(sv->pv, 0);
  v = reg_get(sv->root);
  if (PN_IS_PTR(v) && potion_bind(P, v, potion_str(P, "p5globname")) != PN_NIL) {
    PN fh = potion_send(P->lobby, potion_str(P, "p5globslot"), v, potion_str(P, ""), potion_str(P, "IO"));
    if (fh == PN_NIL) {
      PN qn = potion_send(v, potion_str(P, "p5globname"));
      const char *n = PN_IS_STR(qn) ? PN_STR_PTR(qn) : "";
      char buf[256];
      snprintf(buf, sizeof buf, "%s", strncmp(n, "main::", 6) ? n : n + 6);
      p2xs_croak("Bad filehandle: %s", buf);
    }
    v = fh;
  }
  fd = potion_send(P->lobby, potion_str(P, "fileno"), v);
  if (!PN_IS_INT(fd)) return sv; /* not open: no PerlIO */
  if (PN_INT(fd) <= 2) sv->io = p2xs_perlio_std((int)PN_INT(fd));
  else { sv->io = p2xs_calloc(1, sizeof(PerlIO)); sv->io->fd = (int)PN_INT(fd); }
  return sv;
}
SSize_t p2xs_perlio_read(PerlIO *f, void *b, Size_t n) {
  SSize_t got = 0;
  if (!f) return -1;
  if (f->fp && f->fd == 0) { got = (SSize_t)fread(b, 1, n, f->fp); if (!got) f->eof = 1; return got; }
  while ((Size_t)got < n) {
    SSize_t r = read(f->fd, (char *)b + got, n - (Size_t)got);
    if (r < 0) { if (errno == EINTR) continue; f->err = 1; return got ? got : -1; }
    if (r == 0) { f->eof = 1; break; }
    got += r;
  }
  return got;
}
SSize_t p2xs_perlio_write(PerlIO *f, const void *b, Size_t n) {
  if (!f) return -1;
  if (f->fp) return (SSize_t)fwrite(b, 1, n, f->fp);
  return write(f->fd, b, n);
}
int p2xs_perlio_vprintf(PerlIO *f, const char *fmt, va_list ap) {
  SV *m = p2xs_newSV(0);
  va_list cp;
  int n;
  va_copy(cp, ap);
  p2xs_sv_vcatpvf(m, fmt, &cp);
  va_end(cp);
  n = (int)p2xs_perlio_write(f, m->pv, m->cur);
  p2xs_refcnt_dec(m);
  return n;
}
int p2xs_perlio_printf(PerlIO *f, const char *fmt, ...) { va_list ap; int n; va_start(ap, fmt); n = p2xs_perlio_vprintf(f, fmt, ap); va_end(ap); return n; }
int p2xs_perlio_stdoutf(const char *fmt, ...) { va_list ap; int n; va_start(ap, fmt); n = p2xs_perlio_vprintf(p2xs_perlio_std(1), fmt, ap); va_end(ap); return n; }
int p2xs_perlio_getc(PerlIO *f) { unsigned char c; return p2xs_perlio_read(f, &c, 1) == 1 ? c : EOF; }
int p2xs_perlio_flush(PerlIO *f) { return f && f->fp ? fflush(f->fp) : 0; }
int p2xs_perlio_close(PerlIO *f) {
  if (!f) return -1;
  if (f->fp && f->fd > 2) { int r = fclose(f->fp); f->fp = NULL; return r; }
  if (f->fd > 2) return close(f->fd);
  return 0;
}
PerlIO *p2xs_perlio_open(const char *name, const char *mode) {
  FILE *fp = fopen(name, mode);
  PerlIO *f;
  if (!fp) return NULL;
  f = p2xs_calloc(1, sizeof(PerlIO));
  f->fp = fp;
  f->fd = fileno(fp);
  return f;
}
FILE *p2xs_perlio_file(PerlIO *f) {
  if (!f) return NULL;
  if (!f->fp) f->fp = fdopen(dup(f->fd), "r+");
  return f->fp;
}
PerlIO *p2xs_perlio_import(FILE *fp) {
  PerlIO *f = p2xs_calloc(1, sizeof(PerlIO));
  f->fp = fp;
  f->fd = fileno(fp);
  return f;
}

/* ---- misc ---- */
char *p2xs_ninstr(const char *b, const char *be, const char *l, const char *le) {
  STRLEN n = (STRLEN)(le - l);
  if (!n) return (char *)b;
  for (; b + n <= be; b++) if (!memcmp(b, l, n)) return (char *)b;
  return NULL;
}
char *p2xs_rninstr(const char *b, const char *be, const char *l, const char *le) {
  STRLEN n = (STRLEN)(le - l);
  const char *p;
  if (!n) return (char *)be;
  for (p = be - n; p >= b; p--) if (!memcmp(p, l, n)) return (char *)p;
  return NULL;
}
Size_t p2xs_strlcpy(char *d, const char *s, Size_t n) {
  Size_t l = strlen(s);
  if (n) { Size_t c = l >= n ? n - 1 : l; memcpy(d, s, c); d[c] = 0; }
  return l;
}
Size_t p2xs_strlcat(char *d, const char *s, Size_t n) {
  Size_t dl = strlen(d);
  if (dl >= n) return dl + strlen(s);
  return dl + p2xs_strlcpy(d + dl, s, n - dl);
}
void p2xs_sv_dump(SV *sv) {
  if (!sv) { fprintf(stderr, "SV = 0\n"); return; }
  fprintf(stderr, "SV = %s(0x%" UVxf ") REFCNT = %u FLAGS = 0x%x\n", p2xs_sv_reftype(sv, 0), PTR2UV(sv), sv->sv_refcnt, sv->sv_flags);
  if (SvIOK(sv)) fprintf(stderr, "  IV = %" IVdf "\n", sv->iv);
  if (SvNOK(sv)) fprintf(stderr, "  NV = %g\n", sv->nv);
  if (SvPOKp(sv) && sv->pv) fprintf(stderr, "  PV = \"%.*s\"\\0 CUR = %lu LEN = %lu\n", (int)sv->cur, sv->pv, (unsigned long)sv->cur, (unsigned long)sv->len);
}

/* ---- the entry from XSLoader::load ---- */
/* p2xs_init(P, boot): sets up the stacks once, runs the boot XSUB and returns the names of the subs
 * it defined (the parser qualifies calls of them) */
P2XS_EXPORT PN p2xs_init(Potion *Pp, XSUBADDR_t boot) {
  p2xs_frame fr;
  volatile PN names;
  p2xs_interp = (PerlInterpreter *)Pp;
  if (!p2xs_reg) {
    p2xs_reg = potion_table_empty(Pp);
    potion_gc_root(Pp, &p2xs_reg);
    p2xs_err = PN_NIL;
    potion_gc_root(Pp, &p2xs_err);
    p2xs_names = PN_NIL;
    potion_gc_root(Pp, &p2xs_names);
    /* the signature |a0:=SENTINEL,...,a11:=SENTINEL (the VM fills the missing arguments with the sentinel),
     * built as the tuple potion_sig makes: potion_sig would run the parser, and p2xs_init runs while a
     * parse is going on (the parser boots a module when it loads it) */
    potion_gc_root(Pp, &p2xs_sig);
    p2xs_sig = PN_PUSH(PN_TUP0(), PN_NUM('|'));
    { long k;
      for (k = 0; k < 12; k++) {
        char nm[8];
        PN name;
        snprintf(nm, sizeof nm, "a%ld", k);
        name = potion_str(Pp, nm);
        p2xs_sig = PN_PUSH(PN_PUSH(PN_PUSH(p2xs_sig, name), PN_NUM(':')), P5NOARG);
      } }
    potion_gc_root(Pp, &box_vt);
    box_class();
    PL_stack_base = p2xs_malloc(128 * sizeof(SV *));
    PL_stack_base[0] = &PL_sv_undef;
    PL_stack_sp = PL_stack_base;
    PL_stack_max = PL_stack_base + 127;
    mark_size = 64;
    PL_markstack = p2xs_malloc(mark_size * sizeof(I32));
    PL_markstack[0] = 0;
    PL_markstack_ptr = PL_markstack;
    PL_markstack_max = PL_markstack + mark_size;
    PL_tmps_max = 128;
    PL_tmps_stack = p2xs_malloc(PL_tmps_max * sizeof(SV *));
  }
  p2xs_names = PN_TUP0();
  frame_unwind_stale(&fr);
  frame_push(&fr);
  if (setjmp(fr.jb) == 0) {
    SV **sp = PL_stack_sp;
    PUSHMARK(sp);
    PL_stack_sp = sp;
    boot(p2xs_interp, NULL);
    frame_pop(&fr);
    names = p2xs_names;
    p2xs_names = PN_NIL;
    return names;
  }
  frame_pop(&fr);
  p2xs_names = PN_NIL;
  die_pn(p2xs_err);
  return PN_NIL;
}
