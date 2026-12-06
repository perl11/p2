/** \file lib/p6/p6native.c
  NativeCall for p6 on the builtin ffi (core/ffi.c), included by libp6.c, and the module registry of `use`.

  The translator (syn/pvip_to_pn.c) makes a native sub `NAME = p6_native(lib, version, symbol, return type,
  its class, (param types), (their classes), rw mask)`. The library and the symbol are looked up at the first
  call. Types: int8 .. uint64, long, ulong, longlong, size_t, ssize_t, bool, num32, num64, Str (char*, UTF-8),
  Pointer and Pointer[T], CArray[T], classes `is repr('CPointer')` (an opaque handle) and `is repr('CStruct')`
  (the attributes are the fields, C alignment). An object of such a class keeps its C address in the hidden
  attribute __cptr: a CStruct object made in p6 gets its memory at its first native call (malloc'ed, never
  freed: p2 has no finalizers); before each call its attributes are written to the memory, after the call they
  are read back, so the C side may change them. A returned struct pointer becomes an object of the class with
  the fields read (pointers to structs too, 8 levels deep). `is rw` scalars are passed by address, the call
  returns (result, the rw values ..) and the call site assigns them.
  Not done: callbacks (Callable parameters), struct values (HAS), CUnion writes of several fields, Buf/Blob,
  variadic functions, `is native` with a Callable library returning a list, the `--> Pointer` type object
  for NULL (it is nil here), sized CArray.allocate. */

#include <dlfcn.h>
#include <stdint.h>

static PN p6n_ntype_vt, p6n_carray_vt, p6n_pointer_vt;
static PN p6n_reprs;     /* (type, kind, names, chars, classes, type names, offsets, size) per repr class */
static PN p6n_mods;      /* the exports of the loaded modules, by name */
#define P6N_IV(o, k) (((struct PNObject *)(o))->ivars[k])
/* NType: name, elem, eclass. CArray: ptr, n, elem, eclass, cap. Pointer: addr, elem, eclass. */

static int p6n_is(Potion *P, PN v, PN vt) { return vt && PN_IS_PTR(v) && PN_TYPE(v) == potion_class_type(P, vt); }

/* the signature character of a type name (core/ffi.c), 'p' for pointers and classes, 0 for none */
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

/* p6_repr(Class, kind, (names), (type names), (classes)): `class Foo is repr('CStruct') { has int32 $.x; .. }` */
PN p6_repr(Potion *P, PN cl, PN self, PN cls, PN kind, PN names, PN tnames, PN classes) {
  char chars[128];
  PN offs = PN_TUP0(), e;
  size_t off = 0, maxal = 1;
  int k, n = PN_IS_TUPLE(names) ? (int)PN_TUPLE_LEN(names) : 0, uni = PN_IS_STR(kind) && !strcmp(PN_STR_PTR(kind), "CUnion");
  if (n > 120) n = 120;
  for (k = 0; k < n; k++) {
    char c = p6n_charpn(PN_TUPLE_AT(tnames, k));
    size_t sz, al;
    if (!c || c == 'v') c = 'p';
    chars[k] = c;
    sz = (size_t)p6n_size(c);
    al = sz ? sz : 1;
    if (al > maxal) maxal = al;
    if (uni) { offs = PN_PUSH(offs, PN_NUM(0)); if (sz > off) off = sz; continue; }
    off = (off + al - 1) / al * al;
    offs = PN_PUSH(offs, PN_NUM((long)off));
    off += sz;
  }
  chars[n] = 0;
  off = (off + maxal - 1) / maxal * maxal;
  e = PN_TUP(PN_NUM((long)potion_class_type(P, cls)));
  e = PN_PUSH(e, kind);
  e = PN_PUSH(e, names);
  e = PN_PUSH(e, potion_str(P, chars));
  e = PN_PUSH(e, classes);
  e = PN_PUSH(e, tnames);
  e = PN_PUSH(e, offs);
  e = PN_PUSH(e, PN_NUM((long)(off ? off : sizeof(void *))));
  p6n_reprs = PN_PUSH(p6n_reprs, e);
  return cls;
}

/* ---- values in C memory ---- */
static PN p6n_cobj(Potion *P, PN cls, void *addr, int depth);
static PN p6n_carray_wrap(Potion *P, void *addr, PN elem, PN ecls);
static PN p6n_pointer_wrap(Potion *P, void *addr, PN elem, PN ecls);
static intptr_t p6n_struct_out(Potion *P, PN obj, int depth);

/* the C address of a value used as a pointer: nil, an integer, a Pointer, a CArray, a repr object */
static intptr_t p6n_addr(Potion *P, PN v, int depth) {
  PN e;
  if (v == PN_NIL || v == PN_FALSE) return 0;
  if (PN_IS_INT(v)) return (intptr_t)PN_INT(v);
  if (PN_IS_BIG(v)) { uint64_t u; return potion_big_to_u64(v, &u) ? (intptr_t)u : 0; }
  if (p6n_is(P, v, p6n_pointer_vt)) return P6N_IV(v, 0) == PN_NIL ? 0 : (intptr_t)PN_INT(P6N_IV(v, 0));
  if (p6n_is(P, v, p6n_carray_vt)) return P6N_IV(v, 0) == PN_NIL ? 0 : (intptr_t)PN_INT(P6N_IV(v, 0));
  if (p6n_is(P, v, p6n_ntype_vt) || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE)) return 0; /* a type object: NULL */
  e = p6n_repr(P, v);
  if (e != PN_NIL) {
    PN a;
    if (p6n_kind_is(e, "CStruct") || p6n_kind_is(e, "CUnion")) return p6n_struct_out(P, v, depth);
    a = potion_obj_get(P, PN_NIL, v, PN_STR("__cptr"));
    return a == PN_NIL ? 0 : (intptr_t)PN_INT(a);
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
    case 'I': { uint32_t v; memcpy(&v, a, 4); return PN_NUM((long)v); }
    case 'l': { int64_t v; memcpy(&v, a, 8); return potion_big_from_i64(P, v); }
    case 'L': { uint64_t v; memcpy(&v, a, 8); return potion_big_from_u64(P, v); }
    case 'f': { float v; memcpy(&v, a, 4); return potion_double(P, v); }
    case 'd': { double v; memcpy(&v, a, 8); return potion_double(P, v); }
    case 'z': { const char *s; memcpy(&s, a, sizeof s); return s ? potion_str(P, s) : PN_NIL; }
    case 'p': { void *p; memcpy(&p, a, sizeof p); return p ? potion_big_from_u64(P, (uint64_t)(uintptr_t)p) : PN_NIL; }
  }
  return PN_NIL;
}

static void p6n_store(Potion *P, char t, void *a, PN v, int depth) {
  switch (t) {
    case 'c': case 'C': case 'b': { uint8_t x = t == 'b' ? (uint8_t)(v != PN_NIL && v != PN_FALSE && p6n_int(P, v) != 0) : (uint8_t)p6n_int(P, v); memcpy(a, &x, 1); break; }
    case 's': case 'S': { uint16_t x = (uint16_t)p6n_int(P, v); memcpy(a, &x, 2); break; }
    case 'i': case 'I': { uint32_t x = (uint32_t)p6n_int(P, v); memcpy(a, &x, 4); break; }
    case 'l': case 'L': { int64_t x = p6n_int(P, v); memcpy(a, &x, 8); break; }
    case 'f': { float x = (float)p6n_dbl(P, v); memcpy(a, &x, 4); break; }
    case 'd': { double x = p6n_dbl(P, v); memcpy(a, &x, 8); break; }
    case 'z': {
      char *old, *s = NULL;
      memcpy(&old, a, sizeof old);
      if (v != PN_NIL) {
        if (!PN_IS_STR(v)) v = p6_strval(P, v);
        if (old && !strcmp(old, PN_STR_PTR(v))) break; /* the same text: keep it */
        s = strdup(PN_STR_PTR(v)); /* C owns it: not freed */
      }
      memcpy(a, &s, sizeof s);
      break;
    }
    case 'p': {
      void *p;
      if (PN_IS_STR(v)) p = strdup(PN_STR_PTR(v));
      else p = (void *)p6n_addr(P, v, depth + 1);
      memcpy(a, &p, sizeof p);
      break;
    }
  }
}

/* a CStruct object to its C memory (made at the first use); returns the address */
static intptr_t p6n_struct_out(Potion *P, PN obj, int depth) {
  PN e = p6n_repr(P, obj), a = potion_obj_get(P, PN_NIL, obj, PN_STR("__cptr"));
  char *base;
  PN_SIZE k, n;
  if (e == PN_NIL) return 0;
  if (a == PN_NIL) {
    base = calloc(1, (size_t)PN_INT(PN_TUPLE_AT(e, P6R_SIZE)));
    if (!base) potion_allocation_error();
    potion_obj_set(P, PN_NIL, obj, PN_STR("__cptr"), PN_NUM((intptr_t)base));
  } else base = (char *)(intptr_t)PN_INT(a);
  if (depth > 8) return (intptr_t)base;
  n = PN_TUPLE_LEN(PN_TUPLE_AT(e, P6R_NAMES));
  for (k = 0; k < n; k++) {
    PN v = potion_obj_get(P, PN_NIL, obj, PN_TUPLE_AT(PN_TUPLE_AT(e, P6R_NAMES), k));
    char t = PN_STR_PTR(PN_TUPLE_AT(e, P6R_CHARS))[k];
    long off = PN_INT(PN_TUPLE_AT(PN_TUPLE_AT(e, P6R_OFFS), k));
    if (v == PN_NIL && p6n_kind_is(e, "CUnion")) continue; /* only the fields that were set */
    p6n_store(P, t, base + off, v, depth);
  }
  return (intptr_t)base;
}

/* the fields of a CStruct object from its C memory */
static void p6n_struct_in(Potion *P, PN obj, int depth) {
  PN e = p6n_repr(P, obj), a = potion_obj_get(P, PN_NIL, obj, PN_STR("__cptr"));
  PN_SIZE k, n;
  if (e == PN_NIL || a == PN_NIL || !(p6n_kind_is(e, "CStruct") || p6n_kind_is(e, "CUnion"))) return;
  n = PN_TUPLE_LEN(PN_TUPLE_AT(e, P6R_NAMES));
  for (k = 0; k < n; k++) {
    char *base = (char *)(intptr_t)PN_INT(a);
    char t = PN_STR_PTR(PN_TUPLE_AT(e, P6R_CHARS))[k];
    long off = PN_INT(PN_TUPLE_AT(PN_TUPLE_AT(e, P6R_OFFS), k));
    PN fcls = PN_TUPLE_AT(PN_TUPLE_AT(e, P6R_CLASSES), k), tname = PN_TUPLE_AT(PN_TUPLE_AT(e, P6R_TNAMES), k), v;
    if (t == 'p') {
      void *p;
      memcpy(&p, base + off, sizeof p);
      if (!p) v = PN_NIL;
      else if (fcls != PN_NIL && p6n_repr(P, fcls) != PN_NIL && depth < 8) v = p6n_cobj(P, fcls, p, depth + 1);
      else if (p6n_inner(P, tname, "CArray") != PN_NIL) v = p6n_carray_wrap(P, p, p6n_inner(P, tname, "CArray"), fcls);
      else if (p6n_inner(P, tname, "Pointer") != PN_NIL) v = p6n_pointer_wrap(P, p, p6n_inner(P, tname, "Pointer"), fcls);
      else v = potion_big_from_u64(P, (uint64_t)(uintptr_t)p);
    } else v = p6n_load(P, t, base + off);
    potion_obj_set(P, PN_NIL, obj, PN_TUPLE_AT(PN_TUPLE_AT(e, P6R_NAMES), k), v);
  }
}

/* an object of a repr class for C memory: a CPointer handle, a CStruct with its fields read */
static PN p6n_cobj(Potion *P, PN cls, void *addr, int depth) {
  PN o = potion_object_new(P, PN_NIL, cls);
  potion_obj_set(P, PN_NIL, o, PN_STR("__cptr"), PN_NUM((intptr_t)addr));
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
  P6N_IV(o, 0) = addr ? PN_NUM((intptr_t)addr) : PN_NIL;
  P6N_IV(o, 1) = PN_NUM(-1); /* the number of elements is not known */
  P6N_IV(o, 2) = elem;
  P6N_IV(o, 3) = ecls;
  P6N_IV(o, 4) = PN_NUM(0);
  PN_TOUCH(o);
  return o;
}

/* a value of element type `elem` (or class ecls) at addr */
static PN p6n_elem_load(Potion *P, PN elem, PN ecls, void *a) {
  char t = p6n_charpn(elem);
  if (!t || t == 'v') t = 'p';
  if (t == 'p') {
    void *p;
    memcpy(&p, a, sizeof p);
    if (ecls != PN_NIL && p6n_repr(P, ecls) != PN_NIL) return p ? p6n_cobj(P, ecls, p, 0) : PN_NIL;
    return p ? potion_big_from_u64(P, (uint64_t)(uintptr_t)p) : PN_NIL;
  }
  return p6n_load(P, t, a);
}

/* a CArray of the values (a list) */
static PN p6n_carray_make(Potion *P, PN elem, PN ecls, PN vals) {
  char t = p6n_charpn(elem);
  PN o;
  int i;
  size_t esz, cap;
  char *buf;
  if (!PN_IS_TUPLE(vals)) vals = vals == PN_NIL ? PN_TUP0() : PN_TUP(vals);
  if (PN_TUPLE_LEN(vals) == 1 && PN_IS_TUPLE(PN_TUPLE_AT(vals, 0))) vals = PN_TUPLE_AT(vals, 0); /* .new(@list) */
  esz = (size_t)(t && t != 'v' ? p6n_size(t) : (int)sizeof(void *));
  cap = PN_TUPLE_LEN(vals) > 4 ? PN_TUPLE_LEN(vals) : 4;
  buf = calloc(cap, esz);
  if (!buf) potion_allocation_error();
  o = p6n_carray_wrap(P, buf, elem, ecls);
  P6N_IV(o, 1) = PN_NUM((long)PN_TUPLE_LEN(vals));
  P6N_IV(o, 4) = PN_NUM((long)cap);
  for (i = 0; i < (int)PN_TUPLE_LEN(vals); i++)
    p6n_store(P, t && t != 'v' ? t : 'p', buf + (size_t)i * esz, PN_TUPLE_AT(vals, i), 0);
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

static size_t p6n_esize(PN elem) { char t = p6n_charpn(elem); return (size_t)(t && t != 'v' ? p6n_size(t) : (int)sizeof(void *)); }

static PN p6n_carray_at(Potion *P, PN cl, PN self, PN idx) {
  long i = (long)p6n_int(P, idx), n = PN_INT(P6N_IV(self, 1));
  char *buf = P6N_IV(self, 0) == PN_NIL ? NULL : (char *)(intptr_t)PN_INT(P6N_IV(self, 0));
  if (!buf || i < 0 || (n >= 0 && i >= n)) return PN_NIL;
  return p6n_elem_load(P, P6N_IV(self, 2), P6N_IV(self, 3), buf + (size_t)i * p6n_esize(P6N_IV(self, 2)));
}
static PN p6n_carray_put(Potion *P, PN cl, PN self, PN idx, PN v) {
  long i = (long)p6n_int(P, idx), n = PN_INT(P6N_IV(self, 1)), cap = PN_INT(P6N_IV(self, 4));
  size_t esz = p6n_esize(P6N_IV(self, 2));
  char *buf = P6N_IV(self, 0) == PN_NIL ? NULL : (char *)(intptr_t)PN_INT(P6N_IV(self, 0));
  char t = p6n_charpn(P6N_IV(self, 2));
  if (i < 0) return p6_die(P, cl, self, PN_STR("CArray: a negative index"));
  if (n >= 0 && i >= cap) { /* an array made here grows (C must not keep the old address) */
    long nc = cap ? cap : 4;
    while (nc <= i) nc *= 2;
    buf = realloc(buf, (size_t)nc * esz);
    if (!buf) potion_allocation_error();
    memset(buf + (size_t)cap * esz, 0, (size_t)(nc - cap) * esz);
    P6N_IV(self, 0) = PN_NUM((intptr_t)buf);
    P6N_IV(self, 4) = PN_NUM(nc);
  }
  if (!buf) return p6_die(P, cl, self, PN_STR("CArray: no memory behind a NULL array"));
  if (n >= 0 && i >= n) P6N_IV(self, 1) = PN_NUM(i + 1);
  p6n_store(P, t && t != 'v' ? t : 'p', buf + (size_t)i * esz, v, 0);
  return v;
}
static PN p6n_carray_elems(Potion *P, PN cl, PN self) { long n = PN_INT(P6N_IV(self, 1)); return PN_NUM(n < 0 ? 0 : n); }
static PN p6n_carray_list(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0();
  long i, n = PN_INT(P6N_IV(self, 1));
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
  return p6n_elem_load(P, P6N_IV(self, 1), P6N_IV(self, 2), (void *)(intptr_t)PN_INT(P6N_IV(self, 0)));
}
static PN p6n_pointer_str(Potion *P, PN cl, PN self) {
  char b[64];
  snprintf(b, sizeof b, "NativeCall::Types::Pointer<0x%lx>", P6N_IV(self, 0) == PN_NIL ? 0L : (long)PN_INT(P6N_IV(self, 0)));
  return potion_str(P, b);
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
  if (cls != PN_NIL && p6n_repr(P, cls) != PN_NIL) return a ? p6n_cobj(P, cls, a, 0) : PN_NIL;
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

/* the value of a native argument for core/ffi.c: objects become their address */
static PN p6n_arg(Potion *P, char t, PN v) {
  if (t == 'p') {
    if (v == PN_NIL || PN_IS_INT(v) || PN_IS_BIG(v) || PN_IS_STR(v)) return v;
    return potion_big_from_u64(P, (uint64_t)p6n_addr(P, v, 0));
  }
  if (t == 'z' && (p6n_is(P, v, p6n_ntype_vt) || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE))) return PN_NIL; /* Str: NULL */
  return v;
}

/* the result of a native call as a p6 value: pointers of a repr class, Pointer[T] and CArray[T] become objects */
static PN p6n_result(Potion *P, char t, PN r, PN rname, PN rcls) {
  void *a;
  PN in;
  if (t != 'p' || r == PN_NIL) return r;
  a = (void *)(intptr_t)p6n_int(P, r);
  if (rcls != PN_NIL && p6n_repr(P, rcls) != PN_NIL) return p6n_cobj(P, rcls, a, 0);
  if ((in = p6n_inner(P, rname, "CArray")) != PN_NIL) return p6n_carray_wrap(P, a, in, rcls);
  if ((in = p6n_inner(P, rname, "Pointer")) != PN_NIL) return p6n_pointer_wrap(P, a, in, rcls);
  if (PN_IS_STR(rname) && !strcmp(PN_STR_PTR(rname), "Pointer")) return p6n_pointer_wrap(P, a, PN_NIL, PN_NIL);
  return r;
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
  } else fn = (void *)(intptr_t)PN_INT(PN_CLOSURE(cl)->data[P6S_FN]);
  for (i = 0; i < n; i++) {
    char t = ct[1 + i];
    if ((rw >> i) & 1) { /* is rw: the address of a copy, read back after the call */
      memset(&rws[i], 0, sizeof rws[i]);
      p6n_store(P, t, &rws[i], argv[i], 0);
      conv[i] = potion_big_from_u64(P, (uint64_t)(uintptr_t)&rws[i]);
      ct[1 + i] = 'p';
    } else conv[i] = p6n_arg(P, t, argv[i]);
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
    if (!t || t == 'v') t = 'p';
    if (t == 'p' && PN_TUPLE_AT(acls, k) != PN_NIL && p6n_repr(P, PN_TUPLE_AT(acls, k)) == PN_NIL)
      t = 'p'; /* a class without a repr: passed as whatever address it has */
    types[1 + k] = t;
    snprintf(nm, sizeof nm, "a%d", k);
    sig = PN_PUSH(sig, potion_str(P, nm));
  }
  types[1 + n] = 0;
  c = potion_closure_new(P, (PN_F)p6n_invoke, n ? sig : PN_NIL, 9);
  PN_CLOSURE(c)->data[P6S_LIB] = lib;
  PN_CLOSURE(c)->data[P6S_VER] = ver;
  PN_CLOSURE(c)->data[P6S_SYM] = sym;
  PN_CLOSURE(c)->data[P6S_RNAME] = rname;
  PN_CLOSURE(c)->data[P6S_RCLS] = rcls;
  PN_CLOSURE(c)->data[P6S_RW] = PN_IS_INT(rw) ? rw : PN_NUM(0);
  PN_CLOSURE(c)->data[P6S_FN] = PN_NIL;
  PN_CLOSURE(c)->data[P6S_ANAMES] = anames;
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

static void p6_native_init(Potion *P) {
  p6n_reprs = PN_TUP0();
  potion_gc_root(P, &p6n_reprs);
  p6n_mods = potion_table_empty(P);
  potion_gc_root(P, &p6n_mods);
  p6n_ntype_vt = potion_class(P, 0, 0, PN_PUSH(PN_PUSH(PN_TUP(PN_STR("name")), PN_STR("elem")), PN_STR("ecls")));
  potion_gc_root(P, &p6n_ntype_vt);
  p6n_carray_vt = potion_class(P, 0, 0, PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(PN_STR("ptr")), PN_STR("n")), PN_STR("elem")), PN_STR("ecls")), PN_STR("cap")));
  potion_gc_root(P, &p6n_carray_vt);
  p6n_pointer_vt = potion_class(P, 0, 0, PN_PUSH(PN_PUSH(PN_TUP(PN_STR("addr")), PN_STR("elem")), PN_STR("ecls")));
  potion_gc_root(P, &p6n_pointer_vt);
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
  potion_method(P->lobby, "p6_native", p6_native, "lib=o,ver=o,sym=o,rname=o,rcls=o,anames=o,acls=o,rw=o");
  potion_method(P->lobby, "p6_ntype", p6_ntype, "name=o,elem=o,ecls=o");
  potion_method(P->lobby, "p6_carray_new", p6_carray_new, "t=o,vals=o");
  potion_method(P->lobby, "p6_repr", p6_repr, "cls=o,kind=o,names=o,tnames=o,classes=o");
  potion_method(P->lobby, "nativesizeof", p6_nativesizeof, "t=o");
  potion_method(P->lobby, "nativecast", p6_nativecast, "t=o,ptr=o");
  potion_method(P->lobby, "explicitly-manage", p6_explicitly_manage, "v=o");
  potion_method(P->lobby, "p6_modinit", p6_modinit, "name=o,proto=o");
  potion_method(P->lobby, "p6_modget", p6_modget, "exports=o,name=o");
  potion_method(P->lobby, "p6_defglobal", p6_defglobal, "name=o,v=o");
}
