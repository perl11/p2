/** \file lib/p6/p6native.c
  NativeCall for p6 on the builtin ffi (core/ffi.c), Buf/Blob, and the module registry of `use`. Included by
  libp6.c.

  The translator (syn/pvip_to_pn.c) makes a native sub `NAME = p6_native(lib, version, symbol, return type,
  its class, (param types), (their classes), rw mask)`. The library and the symbol are looked up at the first
  call. Types: int8 .. uint64, long, ulong, longlong, size_t, ssize_t, bool, num32, num64, Str (char*, UTF-8),
  Pointer and Pointer[T], CArray[T], Buf/Blob (the bytes), callbacks `&f (int32, Str --> num64)`, classes
  `is repr('CPointer')` (an opaque handle) and `is repr('CStruct')` / 'CUnion' (the attributes are the fields,
  C alignment; `HAS Inner $.in` embeds a struct, `HAS int32 @.a[4] is CArray` an array).

  An object of a repr class keeps its C address in the hidden attribute __cptr, and in __cowner the object whose
  memory it shares (an embedded HAS struct: the outer one must live as long). A CStruct object made in p6 gets
  its memory at its first native call; before each call its attributes are written to the memory, after the
  call they are read back, so the C side may change them (a field that still points to the same address keeps
  its object). A returned struct pointer becomes an object of the class with the fields read (pointers to
  structs too, 8 levels deep). `is rw` scalars are passed by address, the call returns (result, the rw
  values ..) and the call site assigns them.

  Memory: what p6 allocates (CStruct memory, CArray and Buf buffers, the strings stored into struct fields and
  CArray[Str] elements) is freed when the GC finds its object dead (potion_gc_finalizer); memory that C returned
  is never freed. A callback trampoline (32, core/ffi.c) is released when its closure dies; the C side must not
  call it later (as in Rakudo: keep the closure referenced while C may call it).

  Not done: CUnion writes of several fields, variadic functions, `is native` with a Callable library returning a
  list, the `--> Pointer` type object for NULL (it is nil here), CArray.allocate, inline arrays of structs. */

#include <dlfcn.h>
#include <stdint.h>

static PN p6n_ntype_vt, p6n_carray_vt, p6n_pointer_vt, p6n_buf_vt;
static int p6n_isbuf(Potion *P, PN v);
static PN p6n_reprs;     /* (type, kind, names, chars, classes, type names, offsets, size, align, counts, element
                            chars) per repr class */
static PN p6n_mods;      /* the exports of the loaded modules, by name */
#define P6N_IV(o, k) (((struct PNObject *)(o))->ivars[k])
/* the ivars: NType name, elem, eclass. Pointer addr, elem, eclass. */
enum { CA_PTR, CA_N, CA_ELEM, CA_ECLS, CA_CAP, CA_OWNER, CA_KEEP };  /* CArray; n -1: unknown (C memory) */
enum { BUF_PTR, BUF_N, BUF_CAP, BUF_KIND };                          /* Buf / Blob */

static int p6n_is(Potion *P, PN v, PN vt) { return vt && PN_IS_PTR(v) && PN_TYPE(v) == potion_class_type(P, vt); }
static void p6n_fin_free(Potion *P, void *data) { free(data); }
static void *p6n_ptr(PN v) { return v == PN_NIL ? NULL : (void *)(intptr_t)PN_INT(v); }

/* the signature character of a type name (core/ffi.c), 'p' for pointers, classes, Buf, callbacks; 0 for none */
static char p6n_char(const char *s, size_t n) {
  static const struct { const char *n; char c; } m[] = {
    { "int8", 'c' }, { "int16", 's' }, { "int32", 'i' }, { "int64", 'l' }, { "uint8", 'C' }, { "byte", 'C' },
    { "uint16", 'S' }, { "uint32", 'I' }, { "uint64", 'L' },
#ifdef _WIN32
    { "long", 'i' }, { "ulong", 'I' },  /* LLP64 */
#else
    { "long", 'l' }, { "ulong", 'L' },
#endif
    { "longlong", 'l' }, { "ulonglong", 'L' }, { "size_t", 'L' }, { "ssize_t", 'l' }, { "num32", 'f' },
    { "num64", 'd' }, { "num", 'd' }, { "Num", 'd' }, { "Int", 'l' }, { "int", 'l' }, { "bool", 'b' },
    { "Bool", 'b' }, { "Str", 'z' }, { "void", 'v' }, { 0, 0 } };
  int i;
  if (!n) return 0;
  for (i = 0; m[i].n; i++) if (strlen(m[i].n) == n && !memcmp(m[i].n, s, n)) return m[i].c;
  return 'p';
}
static char p6n_charpn(PN name) { return PN_IS_STR(name) ? p6n_char(PN_STR_PTR(name), PN_STR_LEN(name)) : 0; }
static int p6n_size(char t) { return t == 'v' || !t ? 0 : potion_ffi_size(t); }
static int p6n_is_cb(PN name) { return PN_IS_STR(name) && PN_STR_LEN(name) > 2 && !memcmp(PN_STR_PTR(name), "&(", 2); }

/* the inner type of "CArray[int32]" / "Pointer[Foo]" as a string, else nil */
static PN p6n_inner(Potion *P, PN name, const char *outer) {
  size_t ol = strlen(outer), n;
  const char *s;
  if (!PN_IS_STR(name)) return PN_NIL;
  s = PN_STR_PTR(name);
  n = PN_STR_LEN(name);
  if (n > ol + 2 && !memcmp(s, outer, ol) && s[ol] == '[' && s[n - 1] == ']') return PN_STRN((char *)s + ol + 1, n - ol - 2);
  return PN_NIL;
}

/* ---- repr classes ---- */
#define P6R_TYPE 0
#define P6R_KIND 1
#define P6R_NAMES 2
#define P6R_CHARS 3
#define P6R_CLASSES 4
#define P6R_TNAMES 5
#define P6R_OFFS 6
#define P6R_SIZE 7
#define P6R_ALIGN 8
#define P6R_COUNTS 9
#define P6R_ECHARS 10
static PN p6n_repr_type(Potion *P, PNType t) {
  PN_SIZE i;
  if (!PN_IS_TUPLE(p6n_reprs)) return PN_NIL;
  for (i = 0; i < PN_TUPLE_LEN(p6n_reprs); i++) {
    PN e = PN_TUPLE_AT(p6n_reprs, i);
    if (PN_INT(PN_TUPLE_AT(e, P6R_TYPE)) == (long)t) return e;
  }
  return PN_NIL;
}
/* the repr entry of an object of a repr class (or of the class itself), else nil */
static PN p6n_repr(Potion *P, PN v) {
  if (!PN_IS_PTR(v)) return PN_NIL;
  if (PN_TYPE(v) == PN_TVTABLE) return p6n_repr_type(P, potion_class_type(P, v));
  if (PN_TYPE(v) < PN_TUSER) return PN_NIL;
  return p6n_repr_type(P, PN_TYPE(v));
}
static int p6n_kind_is(PN e, const char *k) { return e != PN_NIL && !strcmp(PN_STR_PTR(PN_TUPLE_AT(e, P6R_KIND)), k); }
static int p6n_is_struct(PN e) { return p6n_kind_is(e, "CStruct") || p6n_kind_is(e, "CUnion"); }
#define P6R_FIELD(e, slot, k) PN_TUPLE_AT(PN_TUPLE_AT(e, slot), k)

/* a HAS field "HAS:T" / "HAS:T:N": the type T into b and N (0 without), -1 for another field */
static long p6n_has(PN tname, char *b, size_t sz) {
  const char *s, *c;
  size_t n;
  long cnt = 0;
  if (!PN_IS_STR(tname)) return -1;
  s = PN_STR_PTR(tname);
  n = PN_STR_LEN(tname);
  if (n < 4 || memcmp(s, "HAS:", 4)) return -1;
  s += 4; n -= 4;
  c = s + n;
  while (c > s && c[-1] >= '0' && c[-1] <= '9') c--;
  if (c < s + n && c > s + 1 && c[-1] == ':' && c[-2] != ':') { cnt = strtol(c, NULL, 10); n = (size_t)(c - 1 - s); }
  snprintf(b, sz, "%.*s", (int)n, s);
  return cnt;
}

/* p6_repr(Class, kind, (names), (type names), (classes)): `class Foo is repr('CStruct') { has int32 $.x; .. }` */
PN p6_repr(Potion *P, PN cl, PN self, PN cls, PN kind, PN names, PN tnames, PN classes) {
  char chars[128], echars[128], tb[160];
  PN offs = PN_TUP0(), counts = PN_TUP0(), e;
  size_t off = 0, maxal = 1;
  int k, n = PN_IS_TUPLE(names) ? (int)PN_TUPLE_LEN(names) : 0, uni = PN_IS_STR(kind) && !strcmp(PN_STR_PTR(kind), "CUnion");
  if (n > 120) n = 120;
  for (k = 0; k < n; k++) {
    char c = p6n_charpn(PN_TUPLE_AT(tnames, k)), ec = 0;
    long cnt = p6n_has(PN_TUPLE_AT(tnames, k), tb, sizeof tb);
    size_t sz, al;
    if (cnt > 0) { /* HAS int32 @.a[4] is CArray: the elements in place */
      ec = p6n_char(tb, strlen(tb));
      if (!ec || ec == 'v' || (ec == 'p' && PN_IS_PTR(PN_TUPLE_AT(classes, k)))) /* no structs (a class) in place */
        return p6_die(P, cl, self, PN_STR("HAS @.a[N] is CArray: only native element types"));
      c = 'A';
      al = (size_t)p6n_size(ec);
      sz = al * (size_t)cnt;
    } else if (cnt == 0) { /* HAS Inner $.in: the struct in place */
      PN e2 = p6n_repr(P, PN_TUPLE_AT(classes, k));
      if (!p6n_is_struct(e2)) return p6_die(P, cl, self, PN_STR("HAS needs a CStruct or CUnion class defined before"));
      c = 'H';
      sz = (size_t)PN_INT(PN_TUPLE_AT(e2, P6R_SIZE));
      al = (size_t)PN_INT(PN_TUPLE_AT(e2, P6R_ALIGN));
    } else {
      if (!c || c == 'v') c = 'p';
      sz = (size_t)p6n_size(c);
      al = sz ? sz : 1;
    }
    chars[k] = c;
    echars[k] = ec ? ec : '-';
    counts = PN_PUSH(counts, PN_NUM(cnt > 0 ? cnt : 0));
    if (al > maxal) maxal = al;
    if (uni) { offs = PN_PUSH(offs, PN_NUM(0)); if (sz > off) off = sz; continue; }
    off = (off + al - 1) / al * al;
    offs = PN_PUSH(offs, PN_NUM((int64_t)off));
    off += sz;
  }
  chars[n] = 0;
  echars[n] = 0;
  off = (off + maxal - 1) / maxal * maxal;
  e = PN_TUP(PN_NUM((int64_t)potion_class_type(P, cls)));
  e = PN_PUSH(e, kind);
  e = PN_PUSH(e, names);
  e = PN_PUSH(e, potion_str(P, chars));
  e = PN_PUSH(e, classes);
  e = PN_PUSH(e, tnames);
  e = PN_PUSH(e, offs);
  e = PN_PUSH(e, PN_NUM((int64_t)(off ? off : sizeof(void *))));
  e = PN_PUSH(e, PN_NUM((int64_t)maxal));
  e = PN_PUSH(e, counts);
  e = PN_PUSH(e, potion_str(P, echars));
  p6n_reprs = PN_PUSH(p6n_reprs, e);
  return cls;
}

/* ---- values in C memory ---- */
static PN p6n_cobj(Potion *P, PN cls, void *addr, int depth, PN owner);
static PN p6n_carray_wrap(Potion *P, void *addr, PN elem, PN ecls);
static PN p6n_pointer_wrap(Potion *P, void *addr, PN elem, PN ecls);
static intptr_t p6n_struct_out(Potion *P, PN obj, int depth);
static PN p6n_callback(Potion *P, PN cl, PN self, PN user, PN sig, PN classes);

/* the C address of a value used as a pointer: nil, an integer, a Pointer, a CArray, a Buf, a repr object */
static intptr_t p6n_addr(Potion *P, PN v, int depth) {
  PN e;
  if (v == PN_NIL || v == PN_FALSE) return 0;
  if (PN_IS_INT(v)) return (intptr_t)PN_INT(v);
  if (PN_IS_BIG(v)) { uint64_t u; return potion_big_to_u64(v, &u) ? (intptr_t)u : 0; }
  if (p6n_is(P, v, p6n_pointer_vt)) return (intptr_t)p6n_ptr(P6N_IV(v, 0));
  if (p6n_is(P, v, p6n_carray_vt)) return (intptr_t)p6n_ptr(P6N_IV(v, CA_PTR));
  if (p6n_isbuf(P, v)) return (intptr_t)p6n_ptr(P6N_IV(v, BUF_PTR));
  if (p6n_is(P, v, p6n_ntype_vt) || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE)) return 0; /* a type object: NULL */
  e = p6n_repr(P, v);
  if (e != PN_NIL) {
    if (p6n_is_struct(e)) return p6n_struct_out(P, v, depth);
    return (intptr_t)p6n_ptr(potion_obj_get(P, PN_NIL, v, PN_STR("__cptr")));
  }
  return 0;
}

static int64_t p6n_int(Potion *P, PN v) {
  if (PN_IS_INT(v)) return PN_INT(v);
  if (v == PN_TRUE) return 1;
  if (PN_IS_DBL(v)) return (int64_t)PN_DBL(v);
  if (PN_IS_BIG(v)) { uint64_t u; return potion_big_to_u64(v, &u) ? (int64_t)u : 0; }
  if (PN_IS_STR(v)) return strtoll(PN_STR_PTR(v), NULL, 0);
  return (int64_t)p6n_addr(P, v, 0);
}
static double p6n_dbl(Potion *P, PN v) {
  if (PN_IS_DBL(v)) return PN_DBL(v);
  if (PN_IS_STR(v)) return strtod(PN_STR_PTR(v), NULL);
  return (double)p6n_int(P, v);
}

static PN p6n_load(Potion *P, char t, const void *a) {
  switch (t) {
    case 'c': return PN_NUM(*(const int8_t *)a);
    case 'C': return PN_NUM(*(const uint8_t *)a);
    case 'b': return *(const uint8_t *)a ? PN_TRUE : PN_FALSE;
    case 's': { int16_t v; memcpy(&v, a, 2); return PN_NUM(v); }
    case 'S': { uint16_t v; memcpy(&v, a, 2); return PN_NUM(v); }
    case 'i': { int32_t v; memcpy(&v, a, 4); return PN_NUM(v); }
    case 'I': { uint32_t v; memcpy(&v, a, 4); return PN_NUM((int64_t)v); }
    case 'l': { int64_t v; memcpy(&v, a, 8); return potion_big_from_i64(P, v); }
    case 'L': { uint64_t v; memcpy(&v, a, 8); return potion_big_from_u64(P, v); }
    case 'f': { float v; memcpy(&v, a, 4); return potion_double(P, v); }
    case 'd': { double v; memcpy(&v, a, 8); return potion_double(P, v); }
    case 'z': { const char *s; memcpy(&s, a, sizeof s); return s ? potion_str(P, s) : PN_NIL; }
    case 'p': { void *p; memcpy(&p, a, sizeof p); return p ? potion_big_from_u64(P, (uint64_t)(uintptr_t)p) : PN_NIL; }
  }
  return PN_NIL;
}

/* a C string copy owned by the object owner (freed with it); the copy that it replaces is freed if owner had it */
static void p6n_store_str(Potion *P, void *a, const char *s, PN owner) {
  char *old, *c = NULL;
  memcpy(&old, a, sizeof old);
  if (s && old && !strcmp(old, s)) return; /* the same text: keep it */
  if (s) {
    c = strdup(s);
    if (!c) potion_allocation_error();
    if (owner != PN_NIL) potion_gc_finalizer(P, owner, p6n_fin_free, c);
  }
  memcpy(a, &c, sizeof c);
  if (old && owner != PN_NIL && potion_gc_finalizer_cancel(P, owner, old)) free(old);
}

/* the value v of C type t at a; strings are copies owned by owner (nil: never freed) */
static void p6n_store(Potion *P, char t, void *a, PN v, int depth, PN owner) {
  switch (t) {
    case 'c': case 'C': case 'b': { uint8_t x = t == 'b' ? (uint8_t)(v != PN_NIL && v != PN_FALSE && p6n_int(P, v) != 0) : (uint8_t)p6n_int(P, v); memcpy(a, &x, 1); break; }
    case 's': case 'S': { uint16_t x = (uint16_t)p6n_int(P, v); memcpy(a, &x, 2); break; }
    case 'i': case 'I': { uint32_t x = (uint32_t)p6n_int(P, v); memcpy(a, &x, 4); break; }
    case 'l': case 'L': { int64_t x = p6n_int(P, v); memcpy(a, &x, 8); break; }
    case 'f': { float x = (float)p6n_dbl(P, v); memcpy(a, &x, 4); break; }
    case 'd': { double x = p6n_dbl(P, v); memcpy(a, &x, 8); break; }
    case 'z':
      if (v != PN_NIL && !PN_IS_STR(v)) v = p6_strval(P, v);
      p6n_store_str(P, a, v == PN_NIL ? NULL : PN_STR_PTR(v), owner);
      break;
    case 'p':
      if (PN_IS_STR(v)) p6n_store_str(P, a, PN_STR_PTR(v), owner);
      else { void *p = (void *)p6n_addr(P, v, depth + 1); memcpy(a, &p, sizeof p); }
      break;
  }
}

static char *p6n_base(Potion *P, PN obj) { return (char *)p6n_ptr(potion_obj_get(P, PN_NIL, obj, PN_STR("__cptr"))); }

/* a CStruct object to its C memory (made at the first use, freed with the object); returns the address */
static intptr_t p6n_struct_out(Potion *P, PN obj, int depth) {
  PN e = p6n_repr(P, obj);
  char *base;
  PN_SIZE k, n;
  if (e == PN_NIL) return 0;
  base = p6n_base(P, obj);
  if (!base) {
    base = calloc(1, (size_t)PN_INT(PN_TUPLE_AT(e, P6R_SIZE)));
    if (!base) potion_allocation_error();
    potion_obj_set(P, PN_NIL, obj, PN_STR("__cptr"), PN_NUM((intptr_t)base));
    potion_gc_finalizer(P, obj, p6n_fin_free, base);
  }
  if (depth > 8) return (intptr_t)base;
  n = PN_TUPLE_LEN(PN_TUPLE_AT(e, P6R_NAMES));
  for (k = 0; k < n; k++) {
    PN v = potion_obj_get(P, PN_NIL, obj, P6R_FIELD(e, P6R_NAMES, k));
    char t = PN_STR_PTR(PN_TUPLE_AT(e, P6R_CHARS))[k];
    char *at = base + PN_INT(P6R_FIELD(e, P6R_OFFS, k));
    if (v == PN_NIL) {
      if (p6n_kind_is(e, "CUnion")) continue; /* only the fields that were set */
      if (t == 'H' || t == 'A') continue;     /* an embedded struct or array keeps its memory */
    }
    if (t == 'H') { /* the struct in place: the field object writes itself there, another object is copied */
      if (p6n_base(P, v) == at) p6n_struct_out(P, v, depth + 1);
      else if (p6n_repr(P, v) != PN_NIL) {
        char *src = (char *)p6n_struct_out(P, v, depth + 1);
        PN e2 = p6n_repr(P, v);
        if (src) memcpy(at, src, (size_t)PN_INT(PN_TUPLE_AT(e2, P6R_SIZE)));
      }
    } else if (t == 'A') { /* the array in place: another CArray or a list is copied */
      char ec = PN_STR_PTR(PN_TUPLE_AT(e, P6R_ECHARS))[k];
      long cnt = PN_INT(P6R_FIELD(e, P6R_COUNTS, k)), i;
      size_t esz = (size_t)p6n_size(ec);
      if (p6n_is(P, v, p6n_carray_vt)) {
        char *src = (char *)p6n_ptr(P6N_IV(v, CA_PTR));
        long m = PN_INT(P6N_IV(v, CA_N));
        if (src && src != at) memcpy(at, src, (size_t)(m >= 0 && m < cnt ? m : cnt) * esz);
      } else if (PN_IS_TUPLE(v))
        for (i = 0; i < cnt && i < (long)PN_TUPLE_LEN(v); i++) p6n_store(P, ec, at + (size_t)i * esz, PN_TUPLE_AT(v, i), depth, obj);
    } else p6n_store(P, t, at, v, depth, obj);
  }
  return (intptr_t)base;
}

static int p6n_same_addr(Potion *P, PN cur, void *p) {
  if (!PN_IS_PTR(cur) || PN_TYPE(cur) < PN_TUSER) return 0;
  if (p6n_is(P, cur, p6n_carray_vt) || p6n_is(P, cur, p6n_pointer_vt)) return p6n_ptr(P6N_IV(cur, 0)) == p;
  return p6n_repr(P, cur) != PN_NIL && p6n_base(P, cur) == p;
}

static void p6n_struct_in(Potion *P, PN obj, int depth);

/* the fields of a CStruct object from its C memory. A pointer field that still points to its object keeps it
 * (the object may own that memory); an embedded HAS field is an object sharing the memory */
static void p6n_struct_in(Potion *P, PN obj, int depth) {
  PN e = p6n_repr(P, obj);
  char *base = p6n_base(P, obj);
  PN_SIZE k, n;
  if (!p6n_is_struct(e) || !base) return;
  n = PN_TUPLE_LEN(PN_TUPLE_AT(e, P6R_NAMES));
  for (k = 0; k < n; k++) {
    char t = PN_STR_PTR(PN_TUPLE_AT(e, P6R_CHARS))[k];
    char *at = base + PN_INT(P6R_FIELD(e, P6R_OFFS, k));
    PN fname = P6R_FIELD(e, P6R_NAMES, k), fcls = P6R_FIELD(e, P6R_CLASSES, k), tname = P6R_FIELD(e, P6R_TNAMES, k);
    PN cur = potion_obj_get(P, PN_NIL, obj, fname), v;
    if (t == 'H') {
      if (p6n_same_addr(P, cur, at)) { if (depth < 8) p6n_struct_in(P, cur, depth + 1); continue; }
      v = p6n_cobj(P, fcls, at, depth + 1, obj);
    } else if (t == 'A') {
      char tb[160];
      if (p6n_same_addr(P, cur, at)) continue;
      p6n_has(tname, tb, sizeof tb);
      v = p6n_carray_wrap(P, at, PN_STR(tb), fcls);
      P6N_IV(v, CA_N) = P6R_FIELD(e, P6R_COUNTS, k);
      P6N_IV(v, CA_CAP) = P6R_FIELD(e, P6R_COUNTS, k);
      P6N_IV(v, CA_OWNER) = obj;
      PN_TOUCH(v);
    } else if (t == 'p') {
      void *p;
      memcpy(&p, at, sizeof p);
      if (p && p6n_same_addr(P, cur, p)) { if (depth < 8) p6n_struct_in(P, cur, depth + 1); continue; }
      if (!p) v = PN_NIL;
      else if (fcls != PN_NIL && p6n_repr(P, fcls) != PN_NIL && depth < 8) v = p6n_cobj(P, fcls, p, depth + 1, PN_NIL);
      else if (p6n_inner(P, tname, "CArray") != PN_NIL) v = p6n_carray_wrap(P, p, p6n_inner(P, tname, "CArray"), fcls);
      else if (p6n_inner(P, tname, "Pointer") != PN_NIL) v = p6n_pointer_wrap(P, p, p6n_inner(P, tname, "Pointer"), fcls);
      else v = potion_big_from_u64(P, (uint64_t)(uintptr_t)p);
    } else v = p6n_load(P, t, at);
    potion_obj_set(P, PN_NIL, obj, fname, v);
  }
}

/* an object of a repr class for C memory: a CPointer handle, a CStruct with its fields read. owner: the object
 * whose memory addr is in (kept alive by the new one), nil for C memory */
static PN p6n_cobj(Potion *P, PN cls, void *addr, int depth, PN owner) {
  PN o = potion_object_new(P, PN_NIL, cls);
  potion_obj_set(P, PN_NIL, o, PN_STR("__cptr"), PN_NUM((intptr_t)addr));
  if (owner != PN_NIL) potion_obj_set(P, PN_NIL, o, PN_STR("__cowner"), owner);
  p6n_struct_in(P, o, depth);
  return o;
}

/* ---- the type objects: int32, Pointer[T], CArray[T], classes ---- */
PN p6_ntype(Potion *P, PN cl, PN self, PN name, PN elem, PN ecls) {
  PN o = potion_object_new(P, PN_NIL, p6n_ntype_vt);
  P6N_IV(o, 0) = name;
  P6N_IV(o, 1) = elem;
  P6N_IV(o, 2) = ecls;
  PN_TOUCH(o);
  return o;
}
static PN p6n_ntype_str(Potion *P, PN cl, PN self) {
  PN n = P6N_IV(self, 0), e = P6N_IV(self, 1);
  if (PN_IS_STR(e) && PN_STR_LEN(e)) {
    PN s = PN_STRCAT(PN_STR_PTR(n), "[");
    s = PN_STRCAT(PN_STR_PTR(s), PN_STR_PTR(P6N_IV(self, 1)));
    return PN_STRCAT(PN_STR_PTR(s), "]");
  }
  return n;
}
static PN p6n_false(Potion *P, PN cl, PN self) { return PN_FALSE; }

static PN p6n_pointer_wrap(Potion *P, void *addr, PN elem, PN ecls) {
  PN o = potion_object_new(P, PN_NIL, p6n_pointer_vt);
  P6N_IV(o, 0) = addr ? PN_NUM((intptr_t)addr) : PN_NIL;
  P6N_IV(o, 1) = elem;
  P6N_IV(o, 2) = ecls;
  PN_TOUCH(o);
  return o;
}
static PN p6n_carray_wrap(Potion *P, void *addr, PN elem, PN ecls) {
  PN o = potion_object_new(P, PN_NIL, p6n_carray_vt);
  P6N_IV(o, CA_PTR) = addr ? PN_NUM((intptr_t)addr) : PN_NIL;
  P6N_IV(o, CA_N) = PN_NUM(-1);
  P6N_IV(o, CA_ELEM) = elem;
  P6N_IV(o, CA_ECLS) = ecls;
  P6N_IV(o, CA_CAP) = PN_NUM(0);
  P6N_IV(o, CA_OWNER) = PN_NIL;
  P6N_IV(o, CA_KEEP) = PN_NIL;
  PN_TOUCH(o);
  return o;
}

static size_t p6n_esize(PN elem) { char t = p6n_charpn(elem); return (size_t)(t && t != 'v' ? p6n_size(t) : (int)sizeof(void *)); }
static char p6n_echar(PN elem) { char t = p6n_charpn(elem); return t && t != 'v' ? t : 'p'; }

/* a value of element type `elem` (or class ecls) at addr */
static PN p6n_elem_load(Potion *P, PN elem, PN ecls, void *a) {
  char t = p6n_echar(elem);
  if (t == 'p') {
    void *p;
    memcpy(&p, a, sizeof p);
    if (ecls != PN_NIL && p6n_repr(P, ecls) != PN_NIL) return p ? p6n_cobj(P, ecls, p, 0, PN_NIL) : PN_NIL;
    return p ? potion_big_from_u64(P, (uint64_t)(uintptr_t)p) : PN_NIL;
  }
  return p6n_load(P, t, a);
}

/* element i of a CArray: the object stored there stays alive with the array (its address is in the memory) */
static void p6n_carray_store(Potion *P, PN self, long i, PN v) {
  char *buf = (char *)p6n_ptr(P6N_IV(self, CA_PTR));
  PN owner = P6N_IV(self, CA_OWNER) != PN_NIL ? P6N_IV(self, CA_OWNER) : self; /* an embedded array: its struct */
  p6n_store(P, p6n_echar(P6N_IV(self, CA_ELEM)), buf + (size_t)i * p6n_esize(P6N_IV(self, CA_ELEM)), v, 0, owner);
  if (PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER) {
    if (P6N_IV(self, CA_KEEP) == PN_NIL) { PN t = potion_table_empty(P); P6N_IV(self, CA_KEEP) = t; PN_TOUCH(self); }
    potion_table_put(P, PN_NIL, P6N_IV(self, CA_KEEP), PN_NUM(i), v);
  }
}

/* a CArray of the values (a list), its memory freed with it */
static PN p6n_carray_make(Potion *P, PN elem, PN ecls, PN vals) {
  PN o;
  int i;
  size_t cap;
  char *buf;
  if (!PN_IS_TUPLE(vals)) vals = vals == PN_NIL ? PN_TUP0() : PN_TUP(vals);
  if (PN_TUPLE_LEN(vals) == 1 && PN_IS_TUPLE(PN_TUPLE_AT(vals, 0))) vals = PN_TUPLE_AT(vals, 0); /* .new(@list) */
  cap = PN_TUPLE_LEN(vals) > 4 ? PN_TUPLE_LEN(vals) : 4;
  buf = calloc(cap, p6n_esize(elem));
  if (!buf) potion_allocation_error();
  o = p6n_carray_wrap(P, buf, elem, ecls);
  potion_gc_finalizer(P, o, p6n_fin_free, buf);
  P6N_IV(o, CA_N) = PN_NUM((int64_t)PN_TUPLE_LEN(vals));
  P6N_IV(o, CA_CAP) = PN_NUM((int64_t)cap);
  for (i = 0; i < (int)PN_TUPLE_LEN(vals); i++) p6n_carray_store(P, o, i, PN_TUPLE_AT(vals, i));
  return o;
}

/* CArray[int32].new(1, 2, 3): the translator passes the values as one list */
PN p6_carray_new(Potion *P, PN cl, PN self, PN t, PN vals) {
  if (!p6n_is(P, t, p6n_ntype_vt) || !PN_IS_STR(P6N_IV(t, 0)) || strcmp(PN_STR_PTR(P6N_IV(t, 0)), "CArray"))
    return p6_die(P, cl, self, PN_STR("CArray.new: not a CArray type"));
  return p6n_carray_make(P, P6N_IV(t, 1), P6N_IV(t, 2), vals);
}

/* Pointer.new(addr) / Pointer[T].new(addr) / $carray-type.new(@list): one argument (a native method cannot count
 * its optional arguments, so the literal CArray[T].new(a, b, ..) is p6_carray_new) */
static PN p6n_ntype_new(Potion *P, PN cl, PN self, PN a0) {
  PN name = P6N_IV(self, 0);
  const char *nm = PN_IS_STR(name) ? PN_STR_PTR(name) : "";
  if (!strcmp(nm, "Pointer")) return p6n_pointer_wrap(P, (void *)(intptr_t)p6n_int(P, a0), P6N_IV(self, 1), P6N_IV(self, 2));
  if (!strcmp(nm, "CArray")) return p6n_carray_make(P, P6N_IV(self, 1), P6N_IV(self, 2), PN_IS_TUPLE(a0) ? a0 : PN_TUP0());
  return p6_die(P, cl, self, PN_STRCAT("Cannot make a ", (char *)nm));
}

static PN p6n_carray_at(Potion *P, PN cl, PN self, PN idx) {
  long i = (long)p6n_int(P, idx), n = PN_INT(P6N_IV(self, CA_N));
  char *buf = (char *)p6n_ptr(P6N_IV(self, CA_PTR));
  if (!buf || i < 0 || (n >= 0 && i >= n)) return PN_NIL;
  return p6n_elem_load(P, P6N_IV(self, CA_ELEM), P6N_IV(self, CA_ECLS), buf + (size_t)i * p6n_esize(P6N_IV(self, CA_ELEM)));
}
static PN p6n_carray_put(Potion *P, PN cl, PN self, PN idx, PN v) {
  long i = (long)p6n_int(P, idx), n = PN_INT(P6N_IV(self, CA_N)), cap = PN_INT(P6N_IV(self, CA_CAP));
  size_t esz = p6n_esize(P6N_IV(self, CA_ELEM));
  char *buf = (char *)p6n_ptr(P6N_IV(self, CA_PTR));
  if (i < 0) return p6_die(P, cl, self, PN_STR("CArray: a negative index"));
  if (n >= 0 && i >= cap) {
    char *nb;
    long nc = cap ? cap : 4;
    if (P6N_IV(self, CA_OWNER) != PN_NIL) return p6_die(P, cl, self, PN_STR("CArray: an index beyond an embedded array"));
    while (nc <= i) nc *= 2; /* an array made here grows (C must not keep the old address) */
    nb = realloc(buf, (size_t)nc * esz);
    if (!nb) potion_allocation_error();
    memset(nb + (size_t)cap * esz, 0, (size_t)(nc - cap) * esz);
    if (buf) potion_gc_finalizer_update(P, self, buf, nb);
    else potion_gc_finalizer(P, self, p6n_fin_free, nb);
    buf = nb;
    P6N_IV(self, CA_PTR) = PN_NUM((intptr_t)buf);
    P6N_IV(self, CA_CAP) = PN_NUM(nc);
  }
  if (!buf) return p6_die(P, cl, self, PN_STR("CArray: no memory behind a NULL array"));
  if (n >= 0 && i >= n) P6N_IV(self, CA_N) = PN_NUM(i + 1);
  p6n_carray_store(P, self, i, v);
  return v;
}
static PN p6n_carray_elems(Potion *P, PN cl, PN self) { long n = PN_INT(P6N_IV(self, CA_N)); return PN_NUM(n < 0 ? 0 : n); }
static PN p6n_carray_list(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0();
  long i, n = PN_INT(P6N_IV(self, CA_N));
  for (i = 0; i < n; i++) out = PN_PUSH(out, p6n_carray_at(P, cl, self, PN_NUM(i)));
  return out;
}
static PN p6n_carray_str(Potion *P, PN cl, PN self) {
  PN l = p6n_carray_list(P, cl, self);
  return potion_send(l, PN_STR("join"), PN_STR(" "));
}

static PN p6n_pointer_int(Potion *P, PN cl, PN self) { return P6N_IV(self, 0) == PN_NIL ? PN_NUM(0) : P6N_IV(self, 0); }
static PN p6n_pointer_bool(Potion *P, PN cl, PN self) { return P6N_IV(self, 0) == PN_NIL ? PN_FALSE : PN_TRUE; }
static PN p6n_pointer_deref(Potion *P, PN cl, PN self) {
  if (P6N_IV(self, 0) == PN_NIL) return p6_die(P, cl, self, PN_STR("Cannot dereference a NULL Pointer"));
  if (P6N_IV(self, 1) == PN_NIL) return p6_die(P, cl, self, PN_STR("Cannot dereference an untyped Pointer"));
  return p6n_elem_load(P, P6N_IV(self, 1), P6N_IV(self, 2), p6n_ptr(P6N_IV(self, 0)));
}
static PN p6n_pointer_str(Potion *P, PN cl, PN self) {
  char b[64];
  snprintf(b, sizeof b, "NativeCall::Types::Pointer<0x%lx>", (long)(intptr_t)p6n_ptr(P6N_IV(self, 0)));
  return potion_str(P, b);
}

/* ---- Buf / Blob: elements in C memory (freed with the object), passed to native code as a pointer. Every kind is a class:
 * Blob; Buf is Blob; Blob[T] is Blob, Buf[T] is Buf (blob8 is Blob[uint8], buf8 Buf[uint8], ..); utf8, utf16, utf32 are Blobs ---- */
static PN p6n_bufs; /* name => class */
static const char *p6n_buf_canon(const char *k, char *b, size_t sz) { /* buf8 -> Buf[uint8] */
  int w = 0;
  if (!strncmp(k, "buf", 3) && isdigit((unsigned char)k[3])) { w = atoi(k + 3); snprintf(b, sz, "Buf[uint%d]", w); return b; }
  if (!strncmp(k, "blob", 4) && isdigit((unsigned char)k[4])) { w = atoi(k + 4); snprintf(b, sz, "Blob[uint%d]", w); return b; }
  return k;
}
static int p6n_isbufname(const char *k) {
  static const char *n[] = { "Blob", "Buf", "utf8", "utf16", "utf32", "buf8", "buf16", "buf32", "buf64", "blob8", "blob16", "blob32", "blob64", 0 };
  int i;
  for (i = 0; n[i]; i++) if (!strcmp(n[i], k)) return 1;
  return !strncmp(k, "Buf[", 4) || !strncmp(k, "Blob[", 5);
}
static PN p6n_buf_class(Potion *P, const char *kind) {
  char b[64];
  const char *c = p6n_buf_canon(kind, b, sizeof b);
  PN nm = potion_str(P, c), vt = potion_table_at(P, PN_NIL, p6n_bufs, nm), par;
  if (vt != PN_NIL) return vt;
  par = !strcmp(c, "Blob") ? p6n_buf_vt : !strcmp(c, "Buf") ? p6n_buf_class(P, "Blob") : !strncmp(c, "Buf[", 4) ? p6n_buf_class(P, "Buf") : p6n_buf_class(P, "Blob");
  vt = potion_class(P, 0, par, PN_NIL);
  ((struct PNVtable *)vt)->meta = ((struct PNVtable *)potion_fwd(p6n_buf_vt))->meta; /* the methods of the type object */
  nm = potion_str(P, c);
  ((struct PNVtable *)vt)->name = nm;
  PN_TOUCH(vt);
  potion_table_set(P, p6n_bufs, nm, vt);
  return vt;
}
/* the class of a kind known only at run time: Buf[int16] */
static PN p6_bufclass(Potion *P, PN cl, PN self, PN kind) { return p6n_buf_class(P, PN_STR_PTR(kind)); }
static int p6n_isbuf(Potion *P, PN v) { /* an instance of any kind */
  PNType t;
  if (!PN_IS_PTR(v) || PN_TYPE(v) < PN_TUSER) return 0;
  for (t = PN_TYPE(v); t; t = ((struct PNVtable *)potion_fwd(PN_VTABLE(t)))->parent) if (t == potion_class_type(P, p6n_buf_vt)) return 1;
  return 0;
}
/* the bytes of an element, negative for a signed type */
#define p6n_buf_w(s) p6n_buf_w_(P, s)
static int p6n_buf_w_(Potion *P, PN self) {
  const char *k = PN_STR_PTR(P6N_IV(self, BUF_KIND)), *p = strpbrk(k, "0123456789");
  int w = p ? atoi(p) / 8 : 1;
  if (w != 1 && w != 2 && w != 4 && w != 8) w = 1;
  return strstr(k, "[int") ? -w : w;
}
static PN p6n_buf_get(const unsigned char *b, int w, long i) {
  switch (w) {
  case 1: return PN_NUM(b[i]);
  case -1: return PN_NUM(((const signed char *)b)[i]);
  case 2: return PN_NUM(((const uint16_t *)b)[i]);
  case -2: return PN_NUM(((const int16_t *)b)[i]);
  case 4: return PN_NUM((int64_t)((const uint32_t *)b)[i]);
  case -4: return PN_NUM(((const int32_t *)b)[i]);
  default: return PN_NIL;
  }
}
static PN p6n_buf_val(Potion *P, PN self, long i) {
  int w = p6n_buf_w(self);
  unsigned char *b = p6n_ptr(P6N_IV(self, BUF_PTR));
  if (w == -8) return potion_big_from_i64(P, ((const int64_t *)b)[i]);
  if (w == 8) return potion_big_from_u64(P, ((const uint64_t *)b)[i]);
  return p6n_buf_get(b, w, i);
}
static PN p6n_buf_make(Potion *P, const char *kind, const unsigned char *bytes, size_t n) {
  size_t cap = n > 8 ? n : 8;
  unsigned char *b = calloc(cap, 1);
  char kb[64];
  PN o, k, vt;
  snprintf(kb, sizeof kb, "%s", kind);
  if (!b) potion_allocation_error();
  if (n) memcpy(b, bytes, n);
  vt = p6n_buf_class(P, kb);
  k = ((struct PNVtable *)vt)->name;
  o = potion_object_new(P, PN_NIL, vt);
  P6N_IV(o, BUF_PTR) = PN_NUM((intptr_t)b);
  P6N_IV(o, BUF_N) = PN_NUM((int64_t)n);
  P6N_IV(o, BUF_CAP) = PN_NUM((int64_t)cap);
  P6N_IV(o, BUF_KIND) = k;
  PN_TOUCH(o);
  potion_gc_finalizer(P, o, p6n_fin_free, b);
  return o;
}
/* room for N elements (of the width of the kind); new ones are 0 */
static unsigned char *p6n_buf_grow(Potion *P, PN self, long n) {
  int w = abs(p6n_buf_w(self));
  long cap = PN_INT(P6N_IV(self, BUF_CAP)), need = n * w;
  unsigned char *b = p6n_ptr(P6N_IV(self, BUF_PTR)), *nb;
  if (need > cap) {
    long nc = cap * 2 > need ? cap * 2 : need;
    nb = realloc(b, (size_t)nc);
    if (!nb) potion_allocation_error();
    memset(nb + cap, 0, (size_t)(nc - cap));
    potion_gc_finalizer_update(P, self, b, nb);
    b = nb;
    P6N_IV(self, BUF_PTR) = PN_NUM((intptr_t)b);
    P6N_IV(self, BUF_CAP) = PN_NUM(nc);
  }
  if (n > PN_INT(P6N_IV(self, BUF_N))) P6N_IV(self, BUF_N) = PN_NUM(n);
  return b;
}
static void p6n_buf_store(Potion *P, PN self, long i, PN v) {
  int w = abs(p6n_buf_w(self));
  int64_t x = (int64_t)p6n_int(P, v);
  unsigned char *b = p6n_buf_grow(P, self, i + 1);
  if (w == 1) b[i] = (unsigned char)x;
  else if (w == 2) ((uint16_t *)b)[i] = (uint16_t)x;
  else if (w == 4) ((uint32_t *)b)[i] = (uint32_t)x;
  else ((uint64_t *)b)[i] = (uint64_t)x;
}
/* the elements of V (a list, lists in it, a Buf, one number) behind the ones of SELF */
static void p6n_buf_pushall(Potion *P, PN self, PN v) {
  long i;
  if (v == PN_NIL || v == PN_P5NOARG) return;
  if (PN_IS_TUPLE(v)) { for (i = 0; i < (long)PN_TUPLE_LEN(v); i++) p6n_buf_pushall(P, self, PN_TUPLE_AT(v, i)); return; }
  if (p6n_isbuf(P, v)) {
    long n = PN_INT(P6N_IV(v, BUF_N));
    for (i = 0; i < n; i++) p6n_buf_store(P, self, PN_INT(P6N_IV(self, BUF_N)), p6n_buf_val(P, v, i));
    return;
  }
  p6n_buf_store(P, self, PN_INT(P6N_IV(self, BUF_N)), v);
}
/* Buf.new(1, 2, 3), Blob.new, buf8.new, blob8.new: the values as one list */
PN p6_buf_new(Potion *P, PN cl, PN self, PN kind, PN vals) {
  PN o = p6n_buf_make(P, PN_IS_STR(kind) ? PN_STR_PTR(kind) : "Buf", NULL, 0);
  p6n_buf_pushall(P, o, vals);
  return o;
}
/* $type.new(..): the type object is the receiver (also an instance) */
#define p6n_buf_kindname(v) p6n_buf_kindname_(P, v)
static PN p6n_buf_kindname_(Potion *P, PN v) {
  return ((struct PNVtable *)potion_fwd(PN_TYPE(v) == PN_TVTABLE ? v : PN_VTABLE(PN_TYPE(v))))->name;
}
static PN p6n_buf_tnew(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d, PN e, PN f, PN g) {
  PN v[7] = { a, b, c, d, e, f, g }, o = p6n_buf_make(P, PN_STR_PTR(p6n_buf_kindname(self)), NULL, 0);
  int i;
  for (i = 0; i < 7; i++) p6n_buf_pushall(P, o, v[i]);
  return o;
}
#define p6n_buf_mutable(s) p6n_buf_mutable_(P, s)
static int p6n_buf_mutable_(Potion *P, PN self) { return !strncmp(PN_STR_PTR(P6N_IV(self, BUF_KIND)), "Buf", 3); }
#define P6N_BUFOBJ(what) \
  if (PN_TYPE(self) == PN_TVTABLE) return p6_die(P, cl, self, potion_str(P, "Cannot " what " a Blob type object"))
static long p6n_buf_index(Potion *P, PN self, PN idx) {
  long i, n = PN_INT(P6N_IV(self, BUF_N));
  if (PN_IS_CLOSURE(idx)) idx = p6_invoke(P, idx, P->lobby, PN_TUP(PN_NUM(n))); /* *-1 */
  i = (long)p6n_int(P, idx);
  return i;
}
static PN p6n_buf_at(Potion *P, PN cl, PN self, PN idx) {
  long i;
  P6N_BUFOBJ("index");
  if (PN_IS_TUPLE(idx)) { /* a slice */
    PN r = PN_TUP0();
    for (i = 0; i < (long)PN_TUPLE_LEN(idx); i++) { PN x = p6n_buf_at(P, cl, self, PN_TUPLE_AT(idx, i)); if (x != PN_NIL) r = PN_PUSH(r, x); }
    return r;
  }
  i = p6n_buf_index(P, self, idx);
  return i < 0 || i >= PN_INT(P6N_IV(self, BUF_N)) ? (i >= 0 ? PN_ZERO : PN_NIL) : p6n_buf_val(P, self, i);
}
static PN p6n_buf_put(Potion *P, PN cl, PN self, PN idx, PN v) {
  long i;
  P6N_BUFOBJ("modify");
  if (!p6n_buf_mutable(self)) return p6_die(P, cl, self, PN_STR("Cannot modify an immutable Blob"));
  i = p6n_buf_index(P, self, idx);
  if (i < 0) return p6_die(P, cl, self, PN_STR("Buf: a negative index"));
  p6n_buf_store(P, self, i, v);
  return v;
}
static PN p6n_buf_elems(Potion *P, PN cl, PN self) { P6N_BUFOBJ("count"); return P6N_IV(self, BUF_N); }
static PN p6n_buf_bytes(Potion *P, PN cl, PN self) { P6N_BUFOBJ("count"); return PN_NUM(PN_INT(P6N_IV(self, BUF_N)) * abs(p6n_buf_w(self))); }
static PN p6n_buf_bool(Potion *P, PN cl, PN self) { return PN_BOOL(PN_TYPE(self) != PN_TVTABLE && PN_INT(P6N_IV(self, BUF_N)) > 0); }
static PN p6n_buf_list(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0();
  long i, n;
  P6N_BUFOBJ("list");
  n = PN_INT(P6N_IV(self, BUF_N));
  for (i = 0; i < n; i++) out = PN_PUSH(out, p6n_buf_val(P, self, i));
  return out;
}
/* Buf:0x<01 FF> (Raku's .gist; buf8 is Buf[uint8], "héllo".encode is utf8); more than 100 elements end with ... */
static PN p6n_buf_gist(Potion *P, PN cl, PN self) {
  const char *k;
  long i, n;
  int w;
  char *s, *o;
  PN r;
  if (PN_TYPE(self) == PN_TVTABLE) {
    r = potion_strcat(P, "(", PN_STR_PTR(p6n_buf_kindname(self)));
    return potion_strcat(P, PN_STR_PTR(r), ")");
  }
  k = PN_STR_PTR(P6N_IV(self, BUF_KIND)); n = PN_INT(P6N_IV(self, BUF_N)); w = abs(p6n_buf_w(self));
  s = malloc((size_t)(n > 100 ? 100 : n) * 18 + 128);
  if (!s) potion_allocation_error();
  o = s + sprintf(s, "%s:0x<", k);
  for (i = 0; i < n && i < 100; i++) {
    unsigned char *b = p6n_ptr(P6N_IV(self, BUF_PTR));
    unsigned long long x = w == 1 ? b[i] : w == 2 ? ((uint16_t *)b)[i] : w == 4 ? ((uint32_t *)b)[i] : ((uint64_t *)b)[i];
    o += sprintf(o, i ? " %0*llX" : "%0*llX", w * 2, x);
  }
  strcpy(o, n > 100 ? " ...>" : ">");
  r = potion_str(P, s);
  free(s);
  return r;
}
static PN p6n_buf_raku(Potion *P, PN cl, PN self) {
  PN r, l;
  long i, n;
  if (PN_TYPE(self) == PN_TVTABLE) return p6n_buf_kindname(self);
  r = potion_strcat(P, PN_STR_PTR(P6N_IV(self, BUF_KIND)), ".new(");
  n = PN_INT(P6N_IV(self, BUF_N));
  for (i = 0; i < n; i++) {
    l = p6c_str(P, p6n_buf_val(P, self, i));
    if (i) r = potion_strcat(P, PN_STR_PTR(r), ",");
    r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(l));
  }
  return potion_strcat(P, PN_STR_PTR(r), ")");
}
static PN p6n_buf_like(Potion *P, PN self, long from, long n) { /* the elements FROM.. as a new one of the same kind */
  long len = PN_INT(P6N_IV(self, BUF_N)), w = abs(p6n_buf_w(self));
  unsigned char *tmp;
  PN o;
  if (from < 0) from = 0;
  if (from > len) from = len;
  if (n < 0) n = 0;
  if (from + n > len) n = len - from;
  tmp = malloc((size_t)(n * w) + 1);
  if (!tmp) potion_allocation_error();
  memcpy(tmp, (unsigned char *)p6n_ptr(P6N_IV(self, BUF_PTR)) + from * w, (size_t)(n * w));
  o = p6n_buf_make(P, PN_STR_PTR(P6N_IV(self, BUF_KIND)), tmp, (size_t)(n * w));
  P6N_IV(o, BUF_N) = PN_NUM(n);
  free(tmp);
  return o;
}
static PN p6n_buf_subbuf(Potion *P, PN cl, PN self, PN from, PN n) {
  long f, l, len;
  P6N_BUFOBJ("subbuf");
  len = PN_INT(P6N_IV(self, BUF_N));
  if (PN_IS_TUPLE(from)) { /* a range */
    l = (long)PN_TUPLE_LEN(from);
    f = l ? (long)p6n_int(P, PN_TUPLE_AT(from, 0)) : 0;
  } else {
    f = p6n_buf_index(P, self, from);
    l = PN_IS_CLOSURE(n) ? p6n_buf_index(P, self, n) - f : n == PN_NIL || n == PN_P5NOARG ? len - f : (long)p6n_int(P, n);
  }
  if (f < 0 || f > len) {
    char b[120];
    snprintf(b, sizeof b, "From argument to subbuf out of range. Is: %ld, should be in 0..%ld", f, len);
    return p6_die(P, cl, self, potion_str(P, b));
  }
  if (l < 0) return p6_die(P, cl, self, potion_str(P, "Len element to subbuf out of range"));
  return p6n_buf_like(P, self, f, l);
}
/* push / append: the elements behind; unshift / prepend in front; the Buf itself */
static PN p6n_buf_push(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d) {
  PN v[4] = { a, b, c, d };
  int i;
  P6N_BUFOBJ("modify");
  if (!p6n_buf_mutable(self)) return p6_die(P, cl, self, PN_STR("Cannot modify an immutable Blob"));
  for (i = 0; i < 4; i++) p6n_buf_pushall(P, self, v[i]);
  return self;
}
static PN p6n_buf_unshift(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d) {
  PN v[4] = { a, b, c, d }, o;
  unsigned char *m;
  long n, k, w, i;
  P6N_BUFOBJ("modify");
  if (!p6n_buf_mutable(self)) return p6_die(P, cl, self, PN_STR("Cannot modify an immutable Blob"));
  o = p6n_buf_make(P, PN_STR_PTR(P6N_IV(self, BUF_KIND)), NULL, 0);
  for (i = 0; i < 4; i++) p6n_buf_pushall(P, o, v[i]);
  n = PN_INT(P6N_IV(self, BUF_N)); k = PN_INT(P6N_IV(o, BUF_N)); w = abs(p6n_buf_w(self));
  m = p6n_buf_grow(P, self, n + k);
  memmove(m + k * w, m, (size_t)(n * w));
  memcpy(m, p6n_ptr(P6N_IV(o, BUF_PTR)), (size_t)(k * w));
  return self;
}
static PN p6n_buf_pop(Potion *P, PN cl, PN self) {
  long n;
  PN v;
  P6N_BUFOBJ("modify");
  if (!p6n_buf_mutable(self)) return p6_die(P, cl, self, PN_STR("Cannot modify an immutable Blob"));
  n = PN_INT(P6N_IV(self, BUF_N));
  if (!n) return p6_die(P, cl, self, potion_str(P, "Cannot pop from an empty Buf"));
  v = p6n_buf_val(P, self, n - 1);
  P6N_IV(self, BUF_N) = PN_NUM(n - 1);
  return v;
}
static PN p6n_buf_shift(Potion *P, PN cl, PN self) {
  long n, w;
  unsigned char *b;
  PN v;
  P6N_BUFOBJ("modify");
  if (!p6n_buf_mutable(self)) return p6_die(P, cl, self, PN_STR("Cannot modify an immutable Blob"));
  n = PN_INT(P6N_IV(self, BUF_N)); w = abs(p6n_buf_w(self));
  if (!n) return p6_die(P, cl, self, potion_str(P, "Cannot shift from an empty Buf"));
  v = p6n_buf_val(P, self, 0);
  b = p6n_ptr(P6N_IV(self, BUF_PTR));
  memmove(b, b + w, (size_t)((n - 1) * w));
  P6N_IV(self, BUF_N) = PN_NUM(n - 1);
  return v;
}
/* splice(FROM, N, VALUES): the elements taken out */
static PN p6n_buf_splice(Potion *P, PN cl, PN self, PN from, PN cnt, PN vals) {
  long n, f, k, w, ins, tail;
  unsigned char *b;
  PN out, o;
  P6N_BUFOBJ("modify");
  if (!p6n_buf_mutable(self)) return p6_die(P, cl, self, PN_STR("Cannot modify an immutable Blob"));
  n = PN_INT(P6N_IV(self, BUF_N)); w = abs(p6n_buf_w(self));
  f = from == PN_NIL || from == PN_P5NOARG ? 0 : p6n_buf_index(P, self, from);
  k = cnt == PN_NIL || cnt == PN_P5NOARG ? n - f : (long)p6n_int(P, cnt);
  if (f < 0 || f > n) return p6_die(P, cl, self, potion_str(P, "Offset argument to splice out of range"));
  if (k < 0) k = 0;
  if (f + k > n) k = n - f;
  out = p6n_buf_like(P, self, f, k);
  o = p6n_buf_make(P, PN_STR_PTR(P6N_IV(self, BUF_KIND)), NULL, 0);
  p6n_buf_pushall(P, o, vals);
  ins = PN_INT(P6N_IV(o, BUF_N)); tail = n - f - k;
  b = p6n_buf_grow(P, self, n + ins);
  memmove(b + (f + ins) * w, b + (f + k) * w, (size_t)(tail * w));
  memcpy(b + f * w, p6n_ptr(P6N_IV(o, BUF_PTR)), (size_t)(ins * w));
  P6N_IV(self, BUF_N) = PN_NUM(n - k + ins);
  return out;
}
static PN p6n_buf_realloc(Potion *P, PN cl, PN self, PN cnt) {
  long n, k, w;
  P6N_BUFOBJ("modify");
  n = PN_INT(P6N_IV(self, BUF_N)); k = (long)p6n_int(P, cnt); w = abs(p6n_buf_w(self));
  if (k < 0) return p6_die(P, cl, self, potion_str(P, "Cannot use a negative size"));
  if (k > n) p6n_buf_grow(P, self, k);
  else { memset((unsigned char *)p6n_ptr(P6N_IV(self, BUF_PTR)) + k * w, 0, (size_t)((n - k) * w)); P6N_IV(self, BUF_N) = PN_NUM(k); }
  return self;
}
/* Buf.allocate(N [, VALUES]): N elements, 0 or the values repeated */
static PN p6n_buf_allocate(Potion *P, PN cl, PN self, PN cnt, PN vals) {
  PN o = p6n_buf_make(P, PN_STR_PTR(p6n_buf_kindname(self)), NULL, 0), v;
  long n = (long)p6n_int(P, cnt), i, k;
  if (n < 0) return p6_die(P, cl, self, potion_str(P, "Cannot use a negative size"));
  if (n) p6n_buf_grow(P, o, n);
  if (vals != PN_NIL && vals != PN_P5NOARG) {
    v = p6n_isbuf(P, vals) ? p6n_buf_list(P, cl, vals) : PN_IS_TUPLE(vals) ? vals : PN_TUP(vals);
    k = (long)PN_TUPLE_LEN(v);
    for (i = 0; k && i < n; i++) p6n_buf_store(P, o, i, PN_TUPLE_AT(v, i % k));
  }
  return o;
}
static PN p6n_buf_reverse(Potion *P, PN cl, PN self) {
  long n, i;
  PN o;
  P6N_BUFOBJ("reverse");
  n = PN_INT(P6N_IV(self, BUF_N));
  o = p6n_buf_like(P, self, 0, n);
  for (i = 0; i < n; i++) p6n_buf_store(P, o, n - 1 - i, p6n_buf_val(P, self, i));
  return o;
}
/* a cmp b, a eqv b: byte by byte, then the length */
static PN p6n_buf_cmp(Potion *P, PN cl, PN self, PN o) {
  long n, m, i;
  if (PN_TYPE(self) == PN_TVTABLE || !p6n_isbuf(P, o)) return PN_NUM(self == o ? 0 : -1);
  n = PN_INT(P6N_IV(self, BUF_N)); m = PN_INT(P6N_IV(o, BUF_N));
  for (i = 0; i < n && i < m; i++) {
    long a = (long)p6n_int(P, p6n_buf_val(P, self, i)), b = (long)p6n_int(P, p6n_buf_val(P, o, i));
    if (a != b) return PN_NUM(a < b ? -1 : 1);
  }
  return PN_NUM(n < m ? -1 : n > m);
}
static int p6n_buf_same(Potion *P, PN a, PN b) { return PN_TYPE(a) == PN_TYPE(b) && p6n_buf_cmp(P, PN_NIL, a, b) == PN_ZERO; }
/* A ~ B, A ~& B, ~| , ~^ of two Bufs (KIND '~' '&' '|' '^'); A x N is 'x' */
static PN p6_bufop(Potion *P, PN a, PN b, char kind) {
  PN o = p6n_buf_like(P, a, 0, kind == '~' ? PN_INT(P6N_IV(a, BUF_N)) : 0);
  long n = PN_INT(P6N_IV(a, BUF_N)), i, m;
  if (kind == '~') { p6n_buf_pushall(P, o, b); return o; }
  if (kind == 'x') { m = (long)p6n_int(P, b); for (i = 0; i < m; i++) p6n_buf_pushall(P, o, a); return o; }
  m = PN_INT(P6N_IV(b, BUF_N));
  for (i = 0; i < (n > m ? n : m); i++) {
    long x = i < n ? (long)p6n_int(P, p6n_buf_val(P, a, i)) : 0, y = i < m ? (long)p6n_int(P, p6n_buf_val(P, b, i)) : 0;
    p6n_buf_store(P, o, i, PN_NUM(kind == '&' ? x & y : kind == '|' ? x | y : x ^ y));
  }
  return o;
}
/* read-int16(OFFSET, ENDIAN) ..: BITS a multiple of 8; ENDIAN 0 native, 1 little, 2 big (or nil) */
static int p6n_endian(Potion *P, PN e) { /* 1: big */
  e = p6_ev(P, e);
  if (!PN_IS_INT(e) || PN_INT(e) == 0) { unsigned short one = 1; return !*(unsigned char *)&one; }
  return PN_INT(e) == 2;
}
static PN p6n_u128(Potion *P, uint64_t hi, uint64_t lo) { /* hi * 2**64 + lo */
  PN r;
  if (!hi) return potion_big_from_u64(P, lo);
  r = potion_big_mul(P, potion_big_mul(P, potion_big_from_u64(P, hi), PN_NUM(1LL << 32)), PN_NUM(1LL << 32));
  return potion_big_add(P, r, potion_big_from_u64(P, lo));
}
static PN p6n_pow2(Potion *P, int n) { return potion_big_pow(P, PN_NUM(2), (unsigned long)n); }
static PN p6n_buf_range(Potion *P, PN cl, PN self, const char *m, long off, long bytes) { /* nil, or the error */
  long n;
  char b[160];
  if (PN_TYPE(self) == PN_TVTABLE) { snprintf(b, sizeof b, "Cannot call %s on a type object", m); return p6_die(P, cl, self, potion_str(P, b)); }
  n = PN_INT(P6N_IV(self, BUF_N));
  if (off < 0 || off + bytes > n) { snprintf(b, sizeof b, "%s from %ld with %ld bytes out of range (0..%ld)", m, off, bytes, n - 1); return p6_die(P, cl, self, potion_str(P, b)); }
  return PN_NIL;
}
static PN p6n_buf_rdint(Potion *P, PN cl, PN self, const char *m, PN off, PN en, int bytes, int sgn) {
  long o = (long)p6n_int(P, off);
  int big = p6n_endian(P, en), i;
  uint64_t hi = 0, lo = 0;
  unsigned char *b;
  PN e = p6n_buf_range(P, cl, self, m, o, bytes), r;
  if (e != PN_NIL) return e;
  b = (unsigned char *)p6n_ptr(P6N_IV(self, BUF_PTR)) + o;
  for (i = 0; i < bytes; i++) {
    unsigned char c = b[big ? i : bytes - 1 - i];
    hi = (hi << 8) | (lo >> 56);
    lo = (lo << 8) | c;
  }
  if (bytes <= 8) {
    if (sgn) {
      int sh = 64 - bytes * 8;
      return potion_big_from_i64(P, (int64_t)(lo << sh) >> sh);
    }
    return potion_big_from_u64(P, lo);
  }
  r = p6n_u128(P, hi, lo);
  return sgn && hi >> 63 ? potion_big_sub(P, r, p6n_pow2(P, 128)) : r;
}
/* the low BYTES*8 bits of an integer value as hi, lo (two's complement) */
static void p6n_int128(Potion *P, PN v, uint64_t *hi, uint64_t *lo) {
  v = p6_ev(P, v);
  if (PN_IS_INT(v)) { *lo = (uint64_t)(int64_t)PN_INT(v); *hi = PN_INT(v) < 0 ? ~0ULL : 0; return; }
  if (PN_IS_BIG(v)) {
    PN m = p6n_pow2(P, 128), r, t;
    char buf[80], *p;
    r = potion_big_mod(P, v, m);
    t = potion_send(r, PN_string);
    snprintf(buf, sizeof buf, "%s", PN_IS_STR(t) ? PN_STR_PTR(t) : "0");
    *hi = *lo = 0;
    for (p = buf; *p; p++) { /* decimal to 128 bits */
      uint64_t a, b2;
      if (!isdigit((unsigned char)*p)) continue;
      a = (*lo & 0xffffffffULL) * 10 + (uint64_t)(*p - '0');
      b2 = (*lo >> 32) * 10 + (a >> 32);
      *hi = *hi * 10 + (b2 >> 32);
      *lo = (b2 << 32) | (a & 0xffffffffULL);
    }
    if (buf[0] == '-') { *lo = ~*lo + 1; *hi = ~*hi + (*lo == 0); }
    return;
  }
  *lo = (uint64_t)p6n_int(P, v); *hi = (int64_t)*lo < 0 ? ~0ULL : 0;
}
static PN p6n_buf_wrbytes(Potion *P, PN cl, PN self, const char *m, long o, const unsigned char *le, int bytes, int big) {
  unsigned char *b;
  char e[120];
  int i;
  if (o < 0) { snprintf(e, sizeof e, "%s: the offset %ld is negative", m, o); return p6_die(P, cl, self, potion_str(P, e)); }
  if (PN_TYPE(self) == PN_TVTABLE) self = p6n_buf_make(P, PN_STR_PTR(p6n_buf_kindname(self)), NULL, 0); /* buf8.write-..: a new one */
  else if (!p6n_buf_mutable(self)) return p6_die(P, cl, self, PN_STR("Cannot modify an immutable Blob"));
  b = p6n_buf_grow(P, self, o + bytes) + o;
  for (i = 0; i < bytes; i++) b[big ? bytes - 1 - i : i] = le[i];
  return self;
}
static PN p6n_buf_wrint(Potion *P, PN cl, PN self, const char *m, PN off, PN v, PN en, int bytes) {
  uint64_t hi, lo;
  unsigned char le[16];
  int i;
  p6n_int128(P, v, &hi, &lo);
  for (i = 0; i < 16; i++) le[i] = (unsigned char)((i < 8 ? lo >> (8 * i) : hi >> (8 * (i - 8))) & 0xff);
  return p6n_buf_wrbytes(P, cl, self, m, (long)p6n_int(P, off), le, bytes, p6n_endian(P, en));
}
#define P6N_RW(bits) \
  static PN p6n_rdi##bits(Potion *P, PN cl, PN self, PN o, PN e) { return p6n_buf_rdint(P, cl, self, "read-int" #bits, o, e, bits / 8, 1); } \
  static PN p6n_rdu##bits(Potion *P, PN cl, PN self, PN o, PN e) { return p6n_buf_rdint(P, cl, self, "read-uint" #bits, o, e, bits / 8, 0); } \
  static PN p6n_wri##bits(Potion *P, PN cl, PN self, PN o, PN v, PN e) { return p6n_buf_wrint(P, cl, self, "write-int" #bits, o, v, e, bits / 8); } \
  static PN p6n_wru##bits(Potion *P, PN cl, PN self, PN o, PN v, PN e) { return p6n_buf_wrint(P, cl, self, "write-uint" #bits, o, v, e, bits / 8); }
P6N_RW(8) P6N_RW(16) P6N_RW(32) P6N_RW(64) P6N_RW(128)
static PN p6n_rdnum(Potion *P, PN cl, PN self, PN off, PN en, int bytes) {
  long o = (long)p6n_int(P, off);
  int big = p6n_endian(P, en), i;
  unsigned char c[8], *b;
  unsigned short one = 1;
  int hostbig = !*(unsigned char *)&one;
  PN e = p6n_buf_range(P, cl, self, bytes == 4 ? "read-num32" : "read-num64", o, bytes);
  if (e != PN_NIL) return e;
  b = (unsigned char *)p6n_ptr(P6N_IV(self, BUF_PTR)) + o;
  for (i = 0; i < bytes; i++) c[i] = b[big == hostbig ? i : bytes - 1 - i];
  if (bytes == 4) { float f; memcpy(&f, c, 4); return potion_double(P, f); }
  { double d; memcpy(&d, c, 8); return potion_double(P, d); }
}
static PN p6n_rdn32(Potion *P, PN cl, PN self, PN o, PN e) { return p6n_rdnum(P, cl, self, o, e, 4); }
static PN p6n_rdn64(Potion *P, PN cl, PN self, PN o, PN e) { return p6n_rdnum(P, cl, self, o, e, 8); }
static PN p6n_wrnum(Potion *P, PN cl, PN self, PN off, PN v, PN en, int bytes) {
  unsigned char c[8], le[8];
  unsigned short one = 1;
  int hostbig = !*(unsigned char *)&one, i;
  double d = p6c_dbl(p6_ev(P, v));
  float f = (float)d;
  memcpy(c, bytes == 4 ? (void *)&f : (void *)&d, (size_t)bytes);
  for (i = 0; i < bytes; i++) le[i] = c[hostbig ? bytes - 1 - i : i];
  return p6n_buf_wrbytes(P, cl, self, bytes == 4 ? "write-num32" : "write-num64", (long)p6n_int(P, off), le, bytes, p6n_endian(P, en));
}
static PN p6n_wrn32(Potion *P, PN cl, PN self, PN o, PN v, PN e) { return p6n_wrnum(P, cl, self, o, v, e, 4); }
static PN p6n_wrn64(Potion *P, PN cl, PN self, PN o, PN v, PN e) { return p6n_wrnum(P, cl, self, o, v, e, 8); }
/* read-ubits(FROM, BITS) / read-bits: the bits from the bit offset FROM on, the first one the highest */
static PN p6n_rdbits_(Potion *P, PN cl, PN self, PN from, PN bits, int sgn) {
  long f = (long)p6n_int(P, from), n = (long)p6n_int(P, bits), len, i;
  PN r = PN_ZERO;
  unsigned char *b;
  uint64_t acc = 0;
  int k = 0;
  char e[140];
  if (PN_TYPE(self) == PN_TVTABLE) return p6_die(P, cl, self, potion_str(P, "Cannot read bits of a type object"));
  len = PN_INT(P6N_IV(self, BUF_N)) * 8;
  if (f < 0 || n < 0 || f + n > len) { snprintf(e, sizeof e, "read-bits from %ld with %ld bits out of range (0..%ld)", f, n, len - 1); return p6_die(P, cl, self, potion_str(P, e)); }
  b = p6n_ptr(P6N_IV(self, BUF_PTR));
  for (i = f; i < f + n; i++) {
    acc = (acc << 1) | ((b[i >> 3] >> (7 - (i & 7))) & 1);
    if (++k == 32) { r = potion_big_add(P, potion_big_mul(P, r, PN_NUM(1LL << 32)), PN_NUM((int64_t)acc)); acc = 0; k = 0; }
  }
  if (k) r = potion_big_add(P, potion_big_mul(P, r, PN_NUM(1LL << k)), PN_NUM((int64_t)acc));
  if (sgn && n && ((((unsigned char *)p6n_ptr(P6N_IV(self, BUF_PTR)))[f >> 3] >> (7 - (f & 7))) & 1)) r = potion_big_sub(P, r, p6n_pow2(P, (int)n));
  return r;
}
static PN p6n_rdubits(Potion *P, PN cl, PN self, PN f, PN n) { return p6n_rdbits_(P, cl, self, f, n, 0); }
static PN p6n_rdbits(Potion *P, PN cl, PN self, PN f, PN n) { return p6n_rdbits_(P, cl, self, f, n, 1); }
static PN p6n_wrbits(Potion *P, PN cl, PN self, PN from, PN bits, PN v) {
  long f = (long)p6n_int(P, from), n = (long)p6n_int(P, bits), i;
  unsigned char *b;
  uint64_t hi, lo;
  if (f < 0 || n < 0) return p6_die(P, cl, self, potion_str(P, "write-bits: a negative offset"));
  p6n_int128(P, v, &hi, &lo);
  if (PN_TYPE(self) == PN_TVTABLE) self = p6n_buf_make(P, PN_STR_PTR(p6n_buf_kindname(self)), NULL, 0);
  else if (!p6n_buf_mutable(self)) return p6_die(P, cl, self, PN_STR("Cannot modify an immutable Blob"));
  b = p6n_buf_grow(P, self, (f + n + 7) / 8);
  for (i = 0; i < n; i++) { /* bit I from the top is bit n-1-i of the value */
    long p = f + i, q = n - 1 - i;
    int bit = q < 64 ? (int)((lo >> q) & 1) : q < 128 ? (int)((hi >> (q - 64)) & 1) : 0;
    if (bit) b[p >> 3] |= (unsigned char)(1 << (7 - (p & 7)));
    else b[p >> 3] &= (unsigned char)~(1 << (7 - (p & 7)));
  }
  return self;
}
/* ---- encodings: the text as UTF-8 <-> the bytes of ENC ---- */
enum { ENC_UTF8, ENC_ASCII, ENC_LATIN1, ENC_UTF16, ENC_UTF16LE, ENC_UTF16BE, ENC_WIN1252 };
static int p6n_enc(Potion *P, PN cl, PN self, PN e) {
  static const struct { const char *n; int e; } t[] = { { "utf8", ENC_UTF8 }, { "utf-8", ENC_UTF8 }, { "utf8-c8", ENC_UTF8 }, { "ascii", ENC_ASCII },
    { "iso-8859-1", ENC_LATIN1 }, { "latin-1", ENC_LATIN1 }, { "latin1", ENC_LATIN1 }, { "binary", ENC_LATIN1 }, { "utf16", ENC_UTF16 }, { "utf-16", ENC_UTF16 },
    { "utf16le", ENC_UTF16LE }, { "utf-16le", ENC_UTF16LE }, { "utf16be", ENC_UTF16BE }, { "utf-16be", ENC_UTF16BE }, { "windows-1252", ENC_WIN1252 }, { 0, 0 } };
  char b[40], m[100];
  int i;
  if (!PN_IS_STR(e)) return ENC_UTF8;
  for (i = 0; i < 39 && PN_STR_PTR(e)[i]; i++) b[i] = (char)tolower((unsigned char)PN_STR_PTR(e)[i]);
  b[i] = 0;
  for (i = 0; t[i].n; i++) if (!strcmp(t[i].n, b)) return t[i].e;
  snprintf(m, sizeof m, "Unknown string encoding '%s'", b);
  p6_die(P, cl, self, potion_str(P, m));
  return -1;
}
static const unsigned short p6n_w1252[32] = { 0x20ac, 0, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0, 0x17d, 0,
  0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0, 0x17e, 0x178 };
static int p6n_putu8(char *o, unsigned long c) {
  if (c < 0x80) { o[0] = (char)c; return 1; }
  if (c < 0x800) { o[0] = (char)(0xc0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
  if (c < 0x10000) { o[0] = (char)(0xe0 | c >> 12); o[1] = (char)(0x80 | ((c >> 6) & 63)); o[2] = (char)(0x80 | (c & 63)); return 3; }
  o[0] = (char)(0xf0 | c >> 18); o[1] = (char)(0x80 | ((c >> 12) & 63)); o[2] = (char)(0x80 | ((c >> 6) & 63)); o[3] = (char)(0x80 | (c & 63));
  return 4;
}
/* the character at S (N bytes left), its length in *L; -1: malformed */
static long p6n_getu8(const unsigned char *s, size_t n, int *l) {
  int k = s[0] < 0x80 ? 1 : s[0] >= 0xc2 && s[0] < 0xe0 ? 2 : s[0] >= 0xe0 && s[0] < 0xf0 ? 3 : s[0] >= 0xf0 && s[0] < 0xf5 ? 4 : 0, i;
  long c;
  *l = 1;
  if (!k || (size_t)k > n) return -1;
  c = k == 1 ? s[0] : s[0] & (0x7f >> k);
  for (i = 1; i < k; i++) { if ((s[i] & 0xc0) != 0x80) return -1; c = (c << 6) | (s[i] & 63); }
  if ((k == 3 && (c < 0x800 || (c >= 0xd800 && c < 0xe000))) || (k == 4 && (c < 0x10000 || c > 0x10ffff))) return -1;
  *l = k;
  return c;
}
/* .decode / .decode('utf16'): the text */
static PN p6n_buf_decode(Potion *P, PN cl, PN self, PN enc) {
  int e;
  long i, n;
  size_t o = 0;
  const unsigned char *b;
  char *out;
  PN r;
  P6N_BUFOBJ("decode");
  e = PN_IS_STR(enc) ? p6n_enc(P, cl, self, enc) : !strcmp(PN_STR_PTR(P6N_IV(self, BUF_KIND)), "utf16") ? ENC_UTF16 : ENC_UTF8;
  n = PN_INT(P6N_IV(self, BUF_N)) * abs(p6n_buf_w(self));
  b = p6n_ptr(P6N_IV(self, BUF_PTR));
  if (e < 0) return PN_NIL;
  if (e == ENC_UTF8) {
    for (i = 0; i < n; ) { int l; if (p6n_getu8(b + i, (size_t)(n - i), &l) < 0) { char m[80]; snprintf(m, sizeof m, "Malformed UTF-8 near byte %02x at line 1 col %ld", b[i], i + 1); return p6_die(P, cl, self, potion_str(P, m)); } i += l; }
    return p6u_nfc(P, PN_STRN((const char *)b, (size_t)n));
  }
  out = malloc((size_t)n * 3 + 4);
  if (!out) potion_allocation_error();
  if (e >= ENC_UTF16 && e <= ENC_UTF16BE) {
    int be = e == ENC_UTF16BE;
    i = 0;
    if (e == ENC_UTF16 && n >= 2) { if (b[0] == 0xfe && b[1] == 0xff) { be = 1; i = 2; } else if (b[0] == 0xff && b[1] == 0xfe) i = 2; }
    for (; i + 1 < n; i += 2) {
      unsigned long c = be ? (unsigned long)(b[i] << 8 | b[i + 1]) : (unsigned long)(b[i + 1] << 8 | b[i]), d;
      if (c >= 0xd800 && c < 0xdc00 && i + 3 < n) {
        d = be ? (unsigned long)(b[i + 2] << 8 | b[i + 3]) : (unsigned long)(b[i + 3] << 8 | b[i + 2]);
        if (d >= 0xdc00 && d < 0xe000) { c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00); i += 2; }
      }
      o += (size_t)p6n_putu8(out + o, c);
    }
  } else
    for (i = 0; i < n; i++) {
      unsigned long c = b[i];
      if (e == ENC_ASCII && c > 127) { free(out); return p6_die(P, cl, self, potion_str(P, "Will not decode invalid ASCII (code point > 127 found)")); }
      if (e == ENC_WIN1252 && c >= 0x80 && c < 0xa0 && p6n_w1252[c - 0x80]) c = p6n_w1252[c - 0x80];
      o += (size_t)p6n_putu8(out + o, c);
    }
  r = PN_STRN(out, o);
  free(out);
  return p6u_nfc(P, r);
}
/* "text".encode / .encode('latin-1'): a utf8 Blob, Blob[uint8] or utf16; :replacement<?> for what the encoding lacks */
static PN p6n_str_encode(Potion *P, PN cl, PN self, PN enc, PN repl) {
  int e = PN_IS_STR(enc) ? p6n_enc(P, cl, self, enc) : ENC_UTF8, l;
  size_t n = PN_STR_LEN(self), i, o = 0;
  unsigned char *tmp;
  PN r;
  char rp[32] = "";
  int hasr = 0;
  if (PN_IS_TUPLE(enc)) repl = enc;
  if (PN_IS_TUPLE(repl) && PN_TUPLE_LEN(repl) == 2) { PN v = PN_TUPLE_AT(repl, 1); hasr = v != PN_FALSE; snprintf(rp, sizeof rp, "%s", PN_IS_STR(v) ? PN_STR_PTR(v) : "?"); }
  if (e < 0) return PN_NIL;
  tmp = malloc((n + 1) * 32);
  if (!tmp) potion_allocation_error();
  if (e == ENC_UTF8) { memcpy(tmp, PN_STR_PTR(self), n); o = n; } /* p6n_buf_make allocates: copy the bytes first */
  else for (i = 0; i < n; i += (size_t)l) {
    long c = p6n_getu8((const unsigned char *)PN_STR_PTR(self) + i, n - i, &l);
    int k;
    if (c < 0) c = (unsigned char)PN_STR_PTR(self)[i];
    if (e >= ENC_UTF16 && e <= ENC_UTF16BE) {
      unsigned long u[2], m = 1;
      int q;
      u[0] = (unsigned long)c;
      if (c >= 0x10000) { u[0] = 0xd800 + (((unsigned long)c - 0x10000) >> 10); u[1] = 0xdc00 + ((unsigned long)c & 0x3ff); m = 2; }
      for (q = 0; q < (int)m; q++) { tmp[o + (e == ENC_UTF16BE)] = (unsigned char)u[q]; tmp[o + (e != ENC_UTF16BE)] = (unsigned char)(u[q] >> 8); o += 2; }
      continue;
    }
    if (e == ENC_WIN1252 && c > 0xff) for (k = 0; k < 32; k++) if (p6n_w1252[k] == c) { c = 0x80 + k; break; }
    if (c > (e == ENC_ASCII ? 127 : 255)) {
      if (!hasr) {
        char m[140];
        free(tmp);
        snprintf(m, sizeof m, "Error encoding %s string: could not encode codepoint %ld", e == ENC_ASCII ? "ASCII" : e == ENC_LATIN1 ? "Latin-1" : "Windows-1252", c);
        return p6_die(P, cl, self, potion_str(P, m));
      }
      for (k = 0; rp[k]; k++) tmp[o++] = (unsigned char)rp[k];
    } else tmp[o++] = (unsigned char)c;
  }
  r = p6n_buf_make(P, e == ENC_UTF8 ? "utf8" : e == ENC_UTF16 ? "utf16" : "Blob[uint8]", tmp, o);
  if (e == ENC_UTF16) P6N_IV(r, BUF_N) = PN_NUM((int64_t)(o / 2));
  free(tmp);
  return r;
}

/* nativesizeof(T): the bytes of a native type, of a CStruct, else of a pointer */
PN p6_nativesizeof(Potion *P, PN cl, PN self, PN t) {
  if (p6n_is(P, t, p6n_ntype_vt)) {
    PN cls = P6N_IV(t, 2), e = cls != PN_NIL ? p6n_repr(P, cls) : PN_NIL;
    char c;
    if (e != PN_NIL) return p6n_kind_is(e, "CPointer") ? PN_NUM(sizeof(void *)) : PN_TUPLE_AT(e, P6R_SIZE);
    if (P6N_IV(t, 1) != PN_NIL) return PN_NUM(sizeof(void *)); /* Pointer[T], CArray[T] */
    c = p6n_charpn(P6N_IV(t, 0));
    return PN_NUM(c && c != 'v' ? p6n_size(c) : 0);
  }
  {
    PN e = p6n_repr(P, t);
    if (e != PN_NIL && !p6n_kind_is(e, "CPointer")) return PN_TUPLE_AT(e, P6R_SIZE);
  }
  return PN_NUM(sizeof(void *));
}

/* nativecast(T, pointer): the value of type T at the address */
PN p6_nativecast(Potion *P, PN cl, PN self, PN t, PN ptr) {
  void *a = (void *)p6n_addr(P, ptr, 0);
  PN name, cls;
  if (!p6n_is(P, t, p6n_ntype_vt)) return p6_die(P, cl, self, PN_STR("nativecast: the type is not a native type"));
  name = P6N_IV(t, 0);
  cls = P6N_IV(t, 2);
  if (P6N_IV(t, 1) != PN_NIL) { /* Pointer[T] / CArray[T] */
    if (PN_IS_STR(name) && !strcmp(PN_STR_PTR(name), "CArray")) return p6n_carray_wrap(P, a, P6N_IV(t, 1), cls);
    return p6n_pointer_wrap(P, a, P6N_IV(t, 1), cls);
  }
  if (cls != PN_NIL && p6n_repr(P, cls) != PN_NIL) return a ? p6n_cobj(P, cls, a, 0, PN_NIL) : PN_NIL;
  if (!a) return PN_NIL;
  {
    char c = p6n_charpn(name);
    if (c == 'z') return potion_str(P, (const char *)a); /* nativecast(Str, $p): the string at $p */
    if (c == 'p') return p6n_pointer_wrap(P, a, PN_NIL, PN_NIL);
    if (!c || c == 'v') return PN_NIL;
    return p6n_load(P, c, a);
  }
}

static PN p6_explicitly_manage(Potion *P, PN cl, PN self, PN v) { return v; }

/* ---- callbacks: &f (int32, Str --> num64) parameters ----
 * A p6 closure passed for such a parameter gets a C trampoline (core/ffi.c) that calls a wrapper (p6n_cb_call): it
 * converts the arguments (pointers of a repr class become objects) and the result. The entry keeps the closure
 * weakly (potion_gc_weak): when it dies, its trampoline is released; the same closure gets the same trampoline. */
#define P6N_NCB 64
static struct p6n_cbent { PN user; char *sig; void *fn; } p6n_cbents[P6N_NCB];

static void p6n_cb_dead(Potion *P, void *data) {
  struct p6n_cbent *e = (struct p6n_cbent *)data;
  potion_ffi_callback_release(P, e->fn);
  free(e->sig);
  e->sig = NULL;
  e->fn = NULL;
}

/* the result of a native call as a p6 value: pointers of a repr class, Pointer[T] and CArray[T] become objects */
static PN p6n_result(Potion *P, char t, PN r, PN rname, PN rcls) {
  void *a;
  PN in;
  if (t != 'p' || r == PN_NIL) return r;
  a = (void *)(intptr_t)p6n_int(P, r);
  if (rcls != PN_NIL && p6n_repr(P, rcls) != PN_NIL) return p6n_cobj(P, rcls, a, 0, PN_NIL);
  if ((in = p6n_inner(P, rname, "CArray")) != PN_NIL) return p6n_carray_wrap(P, a, in, rcls);
  if ((in = p6n_inner(P, rname, "Pointer")) != PN_NIL) return p6n_pointer_wrap(P, a, in, rcls);
  if (PN_IS_STR(rname) && !strcmp(PN_STR_PTR(rname), "Pointer")) return p6n_pointer_wrap(P, a, PN_NIL, PN_NIL);
  return r;
}

/* the value of a native argument for core/ffi.c: objects become their address */
static PN p6n_arg(Potion *P, char t, PN v) {
  if (t == 'p') {
    if (v == PN_NIL || PN_IS_INT(v) || PN_IS_BIG(v) || PN_IS_STR(v)) return v;
    return potion_big_from_u64(P, (uint64_t)p6n_addr(P, v, 0));
  }
  if (t == 'z' && (p6n_is(P, v, p6n_ntype_vt) || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE))) return PN_NIL; /* Str: NULL */
  return v;
}

/* the wrapper of a callback: data 0 its entry index, 1 the argument type names, 2 their classes, 3 the return type,
 * 4 its class */
static PN p6n_cb_call(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7,
                      PN a8, PN a9, PN a10, PN a11) {
  PN av[12] = { a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11 }, args = PN_TUP0(), r;
  PN names = PN_CLOSURE(cl)->data[1], user = p6n_cbents[PN_INT(PN_CLOSURE(cl)->data[0])].user;
  PN_SIZE k;
  if (user == PN_NIL) return PN_NIL;
  for (k = 0; k < PN_TUPLE_LEN(names) && k < 12; k++) {
    PN name = PN_TUPLE_AT(PN_CLOSURE(cl)->data[1], k);
    char t = p6n_charpn(name);
    args = PN_PUSH(args, t == 'p' ? p6n_result(P, 'p', av[k], name, PN_TUPLE_AT(PN_CLOSURE(cl)->data[2], k)) : av[k]);
  }
  r = p6_invoke(P, p6n_cbents[PN_INT(PN_CLOSURE(cl)->data[0])].user, P->lobby, args);
  return p6n_charpn(PN_CLOSURE(cl)->data[3]) == 'p' ? p6n_arg(P, 'p', r) : r;
}

/* the C function pointer for the closure user with the callback signature sig ("&(int32,Str-->num64)"), classes
 * (return class, (argument classes)) */
static PN p6n_callback(Potion *P, PN cl, PN self, PN user, PN sig, PN classes) {
  char types[16], err[200], *s;
  PN names = PN_TUP0(), rname = PN_NIL, w, psig = PN_TUP0();
  size_t i, st, end, n;
  int depth = 0, k, slot = -1, tries;
  void *fn = NULL;
  if (user == PN_NIL) return PN_NIL;
  if (!PN_IS_CLOSURE(user)) return p6_die(P, cl, self, PN_STR("a callback parameter needs a Callable"));
  for (k = 0; k < P6N_NCB; k++)
    if (p6n_cbents[k].fn && p6n_cbents[k].user == user && !strcmp(p6n_cbents[k].sig, PN_STR_PTR(sig)))
      return potion_big_from_u64(P, (uint64_t)(uintptr_t)p6n_cbents[k].fn);
  s = strdup(PN_STR_PTR(sig)); /* the names are cut out of a copy: the GC moves the string */
  if (!s) potion_allocation_error();
  n = strlen(s);
  end = n - 1;
  for (i = st = 2; i <= end; i++) {
    if (i < end && s[i] == '[') depth++;
    else if (i < end && s[i] == ']') depth--;
    else if (i == end || (depth == 0 && (s[i] == ',' || (i + 2 < end && !memcmp(s + i, "-->", 3))))) {
      if (i > st) names = PN_PUSH(names, PN_STRN(s + st, i - st));
      if (i < end && s[i] == '-') { rname = PN_STRN(s + i + 3, end - i - 3); break; }
      st = i + 1;
    }
  }
  n = PN_TUPLE_LEN(names);
  if (n > 12) { free(s); return p6_die(P, cl, self, PN_STR("a callback takes 12 arguments at most")); }
  types[0] = rname == PN_NIL ? 'v' : p6n_charpn(rname);
  for (k = 0; k < (int)n; k++) {
    char t = p6n_charpn(PN_TUPLE_AT(names, k)), nm[8];
    types[1 + k] = !t || t == 'v' ? 'p' : t;
    snprintf(nm, sizeof nm, "a%d", k);
    psig = PN_PUSH(psig, potion_str(P, nm));
  }
  types[1 + n] = 0;
  for (k = 0; k < P6N_NCB; k++) if (!p6n_cbents[k].fn) { slot = k; break; }
  if (slot < 0) { free(s); return p6_die(P, cl, self, PN_STR("too many callbacks")); }
  w = potion_closure_new(P, (PN_F)p6n_cb_call, n ? psig : PN_NIL, 5);
  PN_CLOSURE(w)->data[0] = PN_NUM(slot);
  PN_CLOSURE(w)->data[1] = names;
  PN_CLOSURE(w)->data[2] = PN_IS_TUPLE(classes) && PN_TUPLE_LEN(classes) > 1 ? PN_TUPLE_AT(classes, 1) : PN_TUP0();
  PN_CLOSURE(w)->data[3] = rname;
  PN_CLOSURE(w)->data[4] = PN_IS_TUPLE(classes) && PN_TUPLE_LEN(classes) > 0 ? PN_TUPLE_AT(classes, 0) : PN_NIL;
  PN_TOUCH(w);
  for (tries = 0; tries < 2 && !fn; tries++) {
    fn = potion_ffi_callback(P, w, types, err, sizeof err);
    if (!fn && tries == 0 && strstr(err, "too many")) potion_garbagecollect(P, 0, 1); /* dead closures free theirs */
  }
  if (!fn) { free(s); return p6_die(P, cl, self, potion_str(P, err)); }
  p6n_cbents[slot].user = user;
  p6n_cbents[slot].sig = s;
  p6n_cbents[slot].fn = fn;
  potion_gc_weak(P, &p6n_cbents[slot].user);
  potion_gc_finalizer(P, user, p6n_cb_dead, &p6n_cbents[slot]);
  return potion_big_from_u64(P, (uint64_t)(uintptr_t)fn);
}

/* ---- native subs ---- */
#define P6S_LIB 0
#define P6S_VER 1
#define P6S_SYM 2
#define P6S_TYPES 3
#define P6S_RNAME 4
#define P6S_RCLS 5
#define P6S_RW 6
#define P6S_FN 7
#define P6S_ANAMES 8
#define P6S_ACLS 9

/* dlopen `is native(NAME [, VERSION])`: nil is the program, a file name is taken as it is, else libNAME.so[.VERSION]
 * (libNAME.dylib, NAME.dll); without a version also libNAME.so.N, since libNAME.so is only in the -dev packages */
static void *p6n_dlopen(Potion *P, PN lib, PN ver, char *err, size_t errlen) {
  char nm[600], vs[64] = "", dir[512] = "";
  const char *s, *base;
  void *h;
  if (PN_IS_CLOSURE(lib)) lib = p6_invoke(P, lib, P->lobby, PN_TUP0()); /* is native(&lib-name) */
  if (lib == PN_NIL || (PN_IS_STR(lib) && !PN_STR_LEN(lib))) {
    if (!(h = potion_ffi_open(NULL))) snprintf(err, errlen, "Cannot open the program for native calls: %s", dlerror());
    return h;
  }
  if (!PN_IS_STR(lib)) lib = p6_strval(P, lib);
  if (ver != PN_NIL) {
    if (!PN_IS_STR(ver)) ver = p6_strval(P, ver);
    snprintf(vs, sizeof vs, "%s", PN_STR_PTR(ver));
  }
  s = PN_STR_PTR(lib); /* nothing allocates from here on */
  base = strrchr(s, '/');
  if (!base) base = strrchr(s, '\\');
  if (base) { snprintf(dir, sizeof dir, "%.*s", (int)(base - s + 1), s); base++; }
  else base = s;
  if (strstr(base, ".so") || strstr(base, ".dylib") || strstr(base, ".dll")) { /* a file name: as it is */
    if ((h = potion_ffi_open(s))) return h;
    snprintf(err, errlen, "Cannot locate native library '%s': %s", s, dlerror());
    return NULL;
  }
  /* like Rakudo's platform-library-name: [dir/]libNAME.so[.VERSION], libNAME[.VERSION].dylib, NAME.dll */
#if defined(__APPLE__)
  if (vs[0]) snprintf(nm, sizeof nm, "%slib%s.%s.dylib", dir, base, vs); else snprintf(nm, sizeof nm, "%slib%s.dylib", dir, base);
  if ((h = potion_ffi_open(nm))) return h;
#elif defined(_WIN32)
  snprintf(nm, sizeof nm, "%s%s.dll", dir, base);
  if ((h = potion_ffi_open(nm))) return h;
  snprintf(nm, sizeof nm, "%slib%s.dll", dir, base);
  if ((h = potion_ffi_open(nm))) return h;
  snprintf(nm, sizeof nm, "%s%s.dll", dir, base);
#else
  if (vs[0]) snprintf(nm, sizeof nm, "%slib%s.so.%s", dir, base, vs); else snprintf(nm, sizeof nm, "%slib%s.so", dir, base);
  if ((h = potion_ffi_open(nm))) return h;
  if (!vs[0]) { /* libm.so is a linker script or missing without the -dev package: the versioned file */
    int v;
    char vn[600];
    for (v = 0; v < 32; v++) {
      snprintf(vn, sizeof vn, "%slib%s.so.%d", dir, base, v);
      if ((h = potion_ffi_open(vn))) return h;
    }
  }
#endif
  snprintf(err, errlen, "Cannot locate native library '%s': %s", nm, dlerror());
  return NULL;
}

static PN p6n_invoke(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7,
                     PN a8, PN a9, PN a10, PN a11) {
  PN argv[12] = { a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11 }, conv[12], r, out;
  union { int64_t i; double d; void *p; char b[8]; } rws[12];
  char ct[32], err[600];
  int i, n;
  long rw;
  void *fn;
  PN types = PN_CLOSURE(cl)->data[P6S_TYPES];
  n = (int)PN_STR_LEN(types) - 1;
  if (n > 12) n = 12;
  memcpy(ct, PN_STR_PTR(types), (size_t)n + 2);
  rw = PN_INT(PN_CLOSURE(cl)->data[P6S_RW]);
  if (PN_CLOSURE(cl)->data[P6S_FN] == PN_NIL) { /* the first call: find the library and the symbol */
    void *h = p6n_dlopen(P, PN_CLOSURE(cl)->data[P6S_LIB], PN_CLOSURE(cl)->data[P6S_VER], err, sizeof err);
    if (!h) return p6_die(P, cl, self, potion_str(P, err));
    fn = potion_ffi_sym(h, PN_STR_PTR(PN_CLOSURE(cl)->data[P6S_SYM]));
    if (!fn) {
      PN lib = PN_CLOSURE(cl)->data[P6S_LIB];
      snprintf(err, sizeof err, "Cannot locate symbol '%s' in native library '%s'", PN_STR_PTR(PN_CLOSURE(cl)->data[P6S_SYM]),
               PN_IS_STR(lib) ? PN_STR_PTR(lib) : "");
      return p6_die(P, cl, self, potion_str(P, err));
    }
    PN_CLOSURE(cl)->data[P6S_FN] = PN_NUM((intptr_t)fn);
  } else fn = p6n_ptr(PN_CLOSURE(cl)->data[P6S_FN]);
  for (i = 0; i < n; i++) {
    char t = ct[1 + i];
    PN name = PN_TUPLE_AT(PN_CLOSURE(cl)->data[P6S_ANAMES], i);
    if ((rw >> i) & 1) { /* is rw: the address of a copy, read back after the call */
      memset(&rws[i], 0, sizeof rws[i]);
      p6n_store(P, t, &rws[i], argv[i], 0, PN_NIL);
      conv[i] = potion_big_from_u64(P, (uint64_t)(uintptr_t)&rws[i]);
      ct[1 + i] = 'p';
    } else if (p6n_is_cb(name)) /* &f (..): a closure becomes a C function pointer */
      conv[i] = p6n_callback(P, cl, self, argv[i], name, PN_TUPLE_AT(PN_CLOSURE(cl)->data[P6S_ACLS], i));
    else conv[i] = p6n_arg(P, t, argv[i]);
  }
  r = potion_ffi_call(P, fn, ct, n, conv, err, sizeof err);
  if (err[0]) {
    char m[700];
    snprintf(m, sizeof m, "%s: %s", PN_STR_PTR(PN_CLOSURE(cl)->data[P6S_SYM]), err);
    return p6_die(P, cl, self, potion_str(P, m));
  }
  for (i = 0; i < n; i++) /* a CStruct argument: the C side may have changed it */
    if (!((rw >> i) & 1) && ct[1 + i] == 'p' && PN_IS_PTR(argv[i]) && PN_TYPE(argv[i]) >= PN_TUSER) p6n_struct_in(P, argv[i], 0);
  types = PN_CLOSURE(cl)->data[P6S_TYPES];
  r = p6n_result(P, PN_STR_PTR(types)[0], r, PN_CLOSURE(cl)->data[P6S_RNAME], PN_CLOSURE(cl)->data[P6S_RCLS]);
  if (!rw) return r;
  out = PN_TUP(r);
  for (i = 0; i < n; i++)
    if ((rw >> i) & 1) out = PN_PUSH(out, p6n_load(P, PN_STR_PTR(PN_CLOSURE(cl)->data[P6S_TYPES])[1 + i], &rws[i]));
  return out;
}

/* p6_native(lib, version, symbol, return type, its class, (param types), (their classes), rw mask) */
PN p6_native(Potion *P, PN cl, PN self, PN lib, PN ver, PN sym, PN rname, PN rcls, PN anames, PN acls, PN rw) {
  char types[16];
  PN sig = PN_TUP0(), c;
  int k, n = PN_IS_TUPLE(anames) ? (int)PN_TUPLE_LEN(anames) : 0;
  if (n > 12) return p6_die(P, cl, self, PN_STR("a native sub takes 12 arguments at most"));
  types[0] = p6n_charpn(rname);
  if (!types[0]) types[0] = 'v';
  for (k = 0; k < n; k++) {
    char t = p6n_charpn(PN_TUPLE_AT(anames, k)), nm[8];
    types[1 + k] = !t || t == 'v' ? 'p' : t;
    snprintf(nm, sizeof nm, "a%d", k);
    sig = PN_PUSH(sig, potion_str(P, nm));
  }
  types[1 + n] = 0;
  c = potion_closure_new(P, (PN_F)p6n_invoke, n ? sig : PN_NIL, 10);
  PN_CLOSURE(c)->data[P6S_LIB] = lib;
  PN_CLOSURE(c)->data[P6S_VER] = ver;
  PN_CLOSURE(c)->data[P6S_SYM] = sym;
  PN_CLOSURE(c)->data[P6S_RNAME] = rname;
  PN_CLOSURE(c)->data[P6S_RCLS] = rcls;
  PN_CLOSURE(c)->data[P6S_RW] = PN_IS_INT(rw) ? rw : PN_NUM(0);
  PN_CLOSURE(c)->data[P6S_FN] = PN_NIL;
  PN_CLOSURE(c)->data[P6S_ANAMES] = anames;
  PN_CLOSURE(c)->data[P6S_ACLS] = acls;
  PN_CLOSURE(c)->name = sym;
  PN_TOUCH(c);
  types[15] = 0;
  { PN ts = potion_str(P, types); PN_CLOSURE(c)->data[P6S_TYPES] = ts; PN_TOUCH(c); }
  return c;
}

/* ---- modules ---- */
/* p6_modinit(name, closure): run the module once, keep its exports (name, value, ..) */
PN p6_modinit(Potion *P, PN cl, PN self, PN name, PN proto) {
  PN v = potion_table_at(P, PN_NIL, p6n_mods, name);
  if (v != PN_NIL) return v;
  if (!PN_IS_CLOSURE(proto)) return PN_TUP0();
  potion_table_put(P, PN_NIL, p6n_mods, name, PN_TUP0()); /* a cycle of uses sees no exports yet */
  v = p6_invoke(P, proto, P->lobby, PN_TUP0());
  if (!PN_IS_TUPLE(v)) v = PN_TUP0();
  potion_table_put(P, PN_NIL, p6n_mods, name, v);
  return v;
}
PN p6_modget(Potion *P, PN cl, PN self, PN exports, PN name) {
  PN_SIZE i;
  if (!PN_IS_TUPLE(exports) || !PN_IS_STR(name)) return PN_NIL;
  for (i = 0; i + 1 < PN_TUPLE_LEN(exports); i += 2) {
    PN k = PN_TUPLE_AT(exports, i);
    if (PN_IS_STR(k) && !strcmp(PN_STR_PTR(k), PN_STR_PTR(name))) return PN_TUPLE_AT(exports, i + 1);
  }
  return PN_NIL;
}
/* p6_defglobal("Foo::f", f): `our sub f` of module Foo */
PN p6_defglobal(Potion *P, PN cl, PN self, PN name, PN v) {
  potion_define_global(P, name, v);
  return v;
}
/* one symbol of sub EXPORT: '&f' is the sub f, '$x' / '@a' / '%h' a variable, a bare name a class or constant */
static void p6n_export_sym(Potion *P, PN key, PN v) {
  if (!PN_IS_STR(key)) key = p6_strval(P, key);
  if (PN_STR_LEN(key) > 1 && PN_STR_PTR(key)[0] == '&') key = PN_STRN(PN_STR_PTR(key) + 1, PN_STR_LEN(key) - 1);
  potion_define_global(P, key, v);
}
/* p6_modexport(exports, (positional arguments of the use)): the module's sub EXPORT returns a Map of the symbols to
 * import (also a list of pairs); they become globals, which the importing code reaches by name */
PN p6_modexport(Potion *P, PN cl, PN self, PN exports, PN args) {
  PN f = p6_modget(P, cl, self, exports, PN_STR("EXPORT")), r, keys;
  PN_SIZE i;
  if (!PN_IS_CLOSURE(f)) return PN_NIL;
  r = p6_invoke(P, f, P->lobby, PN_IS_TUPLE(args) ? args : PN_TUP0());
  if (PN_IS_TABLE(r)) {
    keys = potion_send(r, PN_STR("keys"));
    for (i = 0; i < PN_TUPLE_LEN(keys); i++)
      p6n_export_sym(P, PN_TUPLE_AT(keys, i), potion_table_at(P, PN_NIL, r, PN_TUPLE_AT(keys, i)));
  } else if (PN_IS_TUPLE(r)) {
    for (i = 0; i < PN_TUPLE_LEN(r); i++) {
      PN p = PN_TUPLE_AT(r, i);
      if (PN_IS_TUPLE(p) && PN_TUPLE_LEN(p) == 2) p6n_export_sym(P, PN_TUPLE_AT(p, 0), PN_TUPLE_AT(p, 1));
    }
  }
  return PN_NIL;
}

static void p6_native_init(Potion *P) {
  p6n_reprs = PN_TUP0();
  potion_gc_root(P, &p6n_reprs);
  p6n_mods = potion_table_empty(P);
  potion_gc_root(P, &p6n_mods);
  p6n_ntype_vt = potion_class(P, 0, 0, PN_PUSH(PN_PUSH(PN_TUP(PN_STR("name")), PN_STR("elem")), PN_STR("ecls")));
  potion_gc_root(P, &p6n_ntype_vt);
  { PN iv = PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(PN_STR("ptr")), PN_STR("n")), PN_STR("elem")), PN_STR("ecls")), PN_STR("cap"));
    iv = PN_PUSH(PN_PUSH(iv, PN_STR("owner")), PN_STR("keep"));
    p6n_carray_vt = potion_class(P, 0, 0, iv); }
  potion_gc_root(P, &p6n_carray_vt);
  p6n_pointer_vt = potion_class(P, 0, 0, PN_PUSH(PN_PUSH(PN_TUP(PN_STR("addr")), PN_STR("elem")), PN_STR("ecls")));
  potion_gc_root(P, &p6n_pointer_vt);
  p6n_buf_vt = potion_class(P, 0, 0, PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(PN_STR("ptr")), PN_STR("n")), PN_STR("cap")), PN_STR("kind")));
  potion_gc_root(P, &p6n_buf_vt);
  potion_method(p6n_ntype_vt, "new", p6n_ntype_new, "|a=o");
  potion_method(p6n_ntype_vt, "Str", p6n_ntype_str, 0);
  potion_method(p6n_ntype_vt, "string", p6n_ntype_str, 0);
  potion_method(p6n_ntype_vt, "gist", p6n_ntype_str, 0);
  potion_method(p6n_ntype_vt, "defined", p6n_false, 0);
  potion_method(p6n_carray_vt, "at", p6n_carray_at, "i=o");
  potion_method(p6n_carray_vt, "put", p6n_carray_put, "i=o,v=o");
  potion_method(p6n_carray_vt, "elems", p6n_carray_elems, 0);
  potion_method(p6n_carray_vt, "list", p6n_carray_list, 0);
  potion_method(p6n_carray_vt, "Array", p6n_carray_list, 0);
  potion_method(p6n_carray_vt, "Str", p6n_carray_str, 0);
  potion_method(p6n_carray_vt, "string", p6n_carray_str, 0);
  potion_method(p6n_pointer_vt, "Int", p6n_pointer_int, 0);
  potion_method(p6n_pointer_vt, "Numeric", p6n_pointer_int, 0);
  potion_method(p6n_pointer_vt, "number", p6n_pointer_int, 0);
  potion_method(p6n_pointer_vt, "Bool", p6n_pointer_bool, 0);
  potion_method(p6n_pointer_vt, "defined", p6n_pointer_bool, 0);
  potion_method(p6n_pointer_vt, "deref", p6n_pointer_deref, 0);
  potion_method(p6n_pointer_vt, "Str", p6n_pointer_str, 0);
  potion_method(p6n_pointer_vt, "string", p6n_pointer_str, 0);
  p6n_bufs = potion_table_empty(P);
  potion_gc_root(P, &p6n_bufs);
  {
#define P6N_RWM(bits) \
    { "read-int" #bits, (PN_F)p6n_rdi##bits, "o=o|e=o" }, { "read-uint" #bits, (PN_F)p6n_rdu##bits, "o=o|e=o" }, \
    { "write-int" #bits, (PN_F)p6n_wri##bits, "o=o,v=o|e=o" }, { "write-uint" #bits, (PN_F)p6n_wru##bits, "o=o,v=o|e=o" }
    static const struct { const char *n; PN_F f; const char *sig; } m[] = {
      { "at", (PN_F)p6n_buf_at, "i=o" }, { "AT-POS", (PN_F)p6n_buf_at, "i=o" }, { "put", (PN_F)p6n_buf_put, "i=o,v=o" }, { "ASSIGN-POS", (PN_F)p6n_buf_put, "i=o,v=o" },
      { "elems", (PN_F)p6n_buf_elems, 0 }, { "Numeric", (PN_F)p6n_buf_elems, 0 }, { "Int", (PN_F)p6n_buf_elems, 0 }, { "number", (PN_F)p6n_buf_elems, 0 },
      { "bytes", (PN_F)p6n_buf_bytes, 0 }, { "Bool", (PN_F)p6n_buf_bool, 0 }, { "list", (PN_F)p6n_buf_list, 0 }, { "List", (PN_F)p6n_buf_list, 0 },
      { "Array", (PN_F)p6n_buf_list, 0 }, { "values", (PN_F)p6n_buf_list, 0 }, { "Seq", (PN_F)p6n_buf_list, 0 }, { "decode", (PN_F)p6n_buf_decode, "|e=o" }, { "gist", (PN_F)p6n_buf_gist, 0 },
      { "string", (PN_F)p6n_buf_gist, 0 }, { "raku", (PN_F)p6n_buf_raku, 0 }, { "perl", (PN_F)p6n_buf_raku, 0 }, { "new", (PN_F)p6n_buf_tnew, "|a=o,b=o,c=o,d=o,e=o,f=o,g=o" },
      { "subbuf", (PN_F)p6n_buf_subbuf, "f=o|n=o" }, { "push", (PN_F)p6n_buf_push, "|a=o,b=o,c=o,d=o" }, { "append", (PN_F)p6n_buf_push, "|a=o,b=o,c=o,d=o" },
      { "unshift", (PN_F)p6n_buf_unshift, "|a=o,b=o,c=o,d=o" }, { "prepend", (PN_F)p6n_buf_unshift, "|a=o,b=o,c=o,d=o" }, { "pop", (PN_F)p6n_buf_pop, 0 }, { "shift", (PN_F)p6n_buf_shift, 0 },
      { "splice", (PN_F)p6n_buf_splice, "|f=o,n=o,v=o" }, { "reallocate", (PN_F)p6n_buf_realloc, "n=o" }, { "allocate", (PN_F)p6n_buf_allocate, "n=o|v=o" },
      { "reverse", (PN_F)p6n_buf_reverse, 0 }, { "cmp", (PN_F)p6n_buf_cmp, "o=o" },
      P6N_RWM(8), P6N_RWM(16), P6N_RWM(32), P6N_RWM(64), P6N_RWM(128),
      { "read-num32", (PN_F)p6n_rdn32, "o=o|e=o" }, { "read-num64", (PN_F)p6n_rdn64, "o=o|e=o" }, { "write-num32", (PN_F)p6n_wrn32, "o=o,v=o|e=o" }, { "write-num64", (PN_F)p6n_wrn64, "o=o,v=o|e=o" },
      { "read-ubits", (PN_F)p6n_rdubits, "f=o,n=o" }, { "read-bits", (PN_F)p6n_rdbits, "f=o,n=o" }, { "write-ubits", (PN_F)p6n_wrbits, "f=o,n=o,v=o" }, { "write-bits", (PN_F)p6n_wrbits, "f=o,n=o,v=o" } };
    int mi;
    for (mi = 0; mi < (int)(sizeof m / sizeof m[0]); mi++) potion_send(p6n_buf_vt, PN_def, potion_str(P, m[mi].n), PN_FUNC(m[mi].f, (char *)m[mi].sig)), potion_send(((struct PNVtable *)p6n_buf_vt)->meta, PN_def, potion_str(P, m[mi].n), PN_FUNC(m[mi].f, (char *)m[mi].sig));
  }
  potion_method(P->lobby, "p6_bufclass", p6_bufclass, "kind=o");
  potion_method(PN_VTABLE(PN_TSTRING), "encode", p6n_str_encode, "|e=o,r=o");
  potion_method(P->lobby, "p6_native", p6_native, "lib=o,ver=o,sym=o,rname=o,rcls=o,anames=o,acls=o,rw=o");
  potion_method(P->lobby, "p6_ntype", p6_ntype, "name=o,elem=o,ecls=o");
  potion_method(P->lobby, "p6_carray_new", p6_carray_new, "t=o,vals=o");
  potion_method(P->lobby, "p6_buf_new", p6_buf_new, "kind=o,vals=o");
  potion_method(P->lobby, "p6_repr", p6_repr, "cls=o,kind=o,names=o,tnames=o,classes=o");
  potion_method(P->lobby, "nativesizeof", p6_nativesizeof, "t=o");
  potion_method(P->lobby, "nativecast", p6_nativecast, "t=o,ptr=o");
  potion_method(P->lobby, "explicitly-manage", p6_explicitly_manage, "v=o");
  potion_method(P->lobby, "p6_modinit", p6_modinit, "name=o,proto=o");
  potion_method(P->lobby, "p6_modget", p6_modget, "exports=o,name=o");
  potion_method(P->lobby, "p6_modexport", p6_modexport, "exports=o,args=o");
  potion_method(P->lobby, "p6_defglobal", p6_defglobal, "name=o,v=o");
}
