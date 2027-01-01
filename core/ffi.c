/** \file ffi.c
  the builtin foreign function interface: call a C function of a shared library
  with a signature string, without libffi.

  A signature is the return type followed by the argument types, one character each:
  \verbatim
    v void (return only)
    c int8    C uint8    s int16   S uint16   i int32   I uint32   l int64   L uint64
    b bool (an int, true/false when returned)
    f float   d double
    p pointer: nil is NULL, an integer is the address, a string its bytes; a returned
      NULL is nil, any other pointer its address (an integer)
    z char* string (UTF-8): nil is NULL, other values are stringified; a returned
      string is copied, NULL is nil
  \endverbatim
  The C type `long` is `i` on Windows (32 bit) and `l` elsewhere, `size_t` is `L`.

  How the call is made: on x86-64 (System V) and AArch64 the integer and the floating
  point arguments are assigned to two independent register files, in order, so one call
  shape `R f(int64 x16, double x8)` passes any mix of up to 8 floating point arguments:
  the integer ones beyond the registers go to the stack in 8 byte slots, like the
  callee expects them (not on Apple arm64, which packs stack arguments: there all the
  integer arguments must fit the 8 registers). Win64 assigns the registers by position:
  the four register positions are called through one of 16 prototypes, the rest are
  8 byte stack slots. A float travels in the low 32 bits of a double register, so it is
  passed and returned as a double with those bits. Not supported: struct values,
  variadic functions (on x86-64 System V and Win64 the integer-only ones work), other
  CPUs.

 (c) 2026 perl11.org */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "p2.h"
#include "internal.h"
#ifdef WITH_EXTERN
#include <dlfcn.h>

typedef union { int64_t i; double d; } ffi_word;

#if defined(_WIN64)
# define FFI_MAXARGS 12
#elif (defined(__x86_64__) || defined(__aarch64__)) && !defined(_WIN32)
# define FFI_SYSV 1
# if defined(__APPLE__) && defined(__aarch64__)
#  define FFI_MAXINT 8   /* stack arguments are packed: only the registers */
# else
#  define FFI_MAXINT 16
# endif
# define FFI_MAXFLT 8
# define FFI_MAXARGS 24
#else
# define FFI_MAXARGS 0   /* no calling convention for this CPU */
#endif

static int ffi_is_float(char t) { return t == 'f' || t == 'd'; }

/* the 64 bit register image of a float argument: its bits in the low half */
static double ffi_float_word(double v) {
  union { double d; uint64_t u; } w;
  union { float f; uint32_t u; } f;
  f.f = (float)v;
  w.u = f.u;
  return w.d;
}
static double ffi_float_ret(double r) {
  union { double d; uint64_t u; } w;
  union { float f; uint32_t u; } f;
  w.d = r;
  f.u = (uint32_t)w.u;
  return (double)f.f;
}

/* call fn with the n words in a (types in t), the result in *out. 0 on success, else an error text */
static const char *ffi_call_words(void *fn, char ret, const char *t, int n, ffi_word *a, ffi_word *out) {
  int rflt = ffi_is_float(ret);
#if defined(FFI_SYSV)
  int64_t iv[16];
  double dv[8];
  int ni = 0, nf = 0, k;
  memset(iv, 0, sizeof iv);
  memset(dv, 0, sizeof dv);
  for (k = 0; k < n; k++) {
    if (ffi_is_float(t[k])) {
      if (nf == FFI_MAXFLT) return "too many floating point arguments for a native call (8 at most)";
      dv[nf++] = a[k].d;
    } else {
      if (ni == FFI_MAXINT) return "too many integer arguments for a native call";
      iv[ni++] = a[k].i;
    }
  }
# define FFI_I16 int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, \
                 int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t
# define FFI_D8  double, double, double, double, double, double, double, double
# define FFI_IA  iv[0], iv[1], iv[2], iv[3], iv[4], iv[5], iv[6], iv[7], \
                 iv[8], iv[9], iv[10], iv[11], iv[12], iv[13], iv[14], iv[15]
# define FFI_DA  dv[0], dv[1], dv[2], dv[3], dv[4], dv[5], dv[6], dv[7]
  if (rflt) out->d = ((double (*)(FFI_I16, FFI_D8))fn)(FFI_IA, FFI_DA);
  else      out->i = ((int64_t (*)(FFI_I16, FFI_D8))fn)(FFI_IA, FFI_DA);
  return NULL;
#elif defined(_WIN64)
  ffi_word w[12];
  int mask = 0, k;
  memset(w, 0, sizeof w);
  for (k = 0; k < n; k++) {
    w[k] = a[k];
    if (k < 4 && ffi_is_float(t[k])) mask |= 1 << k;
  }
# define FT_I int64_t
# define FT_D double
# define FM_I i
# define FM_D d
# define FFI_W8 int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t
# define FFI_WA w[4].i, w[5].i, w[6].i, w[7].i, w[8].i, w[9].i, w[10].i, w[11].i
# define FFI_WCALL(R, a0, a1, a2, a3) \
  ((R (*)(FT_##a0, FT_##a1, FT_##a2, FT_##a3, FFI_W8))fn)(w[0].FM_##a0, w[1].FM_##a1, w[2].FM_##a2, w[3].FM_##a3, FFI_WA)
# define FFI_WCASE(m, a0, a1, a2, a3) \
  case m: if (rflt) out->d = FFI_WCALL(double, a0, a1, a2, a3); else out->i = FFI_WCALL(int64_t, a0, a1, a2, a3); break;
  switch (mask) {
    FFI_WCASE(0, I, I, I, I)  FFI_WCASE(1, D, I, I, I)  FFI_WCASE(2, I, D, I, I)  FFI_WCASE(3, D, D, I, I)
    FFI_WCASE(4, I, I, D, I)  FFI_WCASE(5, D, I, D, I)  FFI_WCASE(6, I, D, D, I)  FFI_WCASE(7, D, D, D, I)
    FFI_WCASE(8, I, I, I, D)  FFI_WCASE(9, D, I, I, D)  FFI_WCASE(10, I, D, I, D) FFI_WCASE(11, D, D, I, D)
    FFI_WCASE(12, I, I, D, D) FFI_WCASE(13, D, I, D, D) FFI_WCASE(14, I, D, D, D) FFI_WCASE(15, D, D, D, D)
  }
  return NULL;
#else
  (void)fn; (void)ret; (void)t; (void)n; (void)a; (void)out; (void)rflt;
  return "native calls are not supported on this CPU";
#endif
}

/** byte size of a signature type, 0 for v */
int potion_ffi_size(char t) {
  switch (t) {
    case 'c': case 'C': case 'b': return 1;
    case 's': case 'S': return 2;
    case 'i': case 'I': case 'f': return 4;
    case 'l': case 'L': case 'd': return 8;
    case 'p': case 'z': return (int)sizeof(void *);
  }
  return 0;
}

static int ffi_int(Potion *P, PN v, int64_t *out) {
  if (PN_IS_INT(v)) { *out = PN_INT(v); return 1; }
  if (v == PN_NIL || v == PN_FALSE) { *out = 0; return 1; }
  if (v == PN_TRUE) { *out = 1; return 1; }
  if (PN_IS_BIG(v)) { uint64_t u; if (!potion_big_to_u64(v, &u)) return 0; *out = (int64_t)u; return 1; }
  if (PN_IS_DBL(v)) { *out = (int64_t)PN_DBL(v); return 1; }
  if (PN_IS_STR(v)) { *out = strtoll(PN_STR_PTR(v), NULL, 0); return 1; }
  return 0;
}

static int ffi_dbl(Potion *P, PN v, double *out) {
  if (PN_IS_INT(v)) { *out = (double)PN_INT(v); return 1; }
  if (PN_IS_DBL(v)) { *out = PN_DBL(v); return 1; }
  if (v == PN_NIL || v == PN_FALSE) { *out = 0; return 1; }
  if (v == PN_TRUE) { *out = 1; return 1; }
  if (PN_IS_BIG(v)) { uint64_t u; if (!potion_big_to_u64(v, &u)) return 0; *out = (double)(int64_t)u; return 1; }
  if (PN_IS_STR(v)) { *out = strtod(PN_STR_PTR(v), NULL); return 1; }
  return 0;
}

/* the C word of an argument value (strings already stringified; a string pointer is only valid until the next
   allocation). 0 when the value does not convert */
static int ffi_word_of(Potion *P, char t, PN v, ffi_word *w) {
  int64_t i = 0;
  double d = 0;
  switch (t) {
    case 'f': case 'd':
      if (!ffi_dbl(P, v, &d)) return 0;
      w->d = t == 'f' ? ffi_float_word(d) : d;
      return 1;
    case 'z':
      w->i = v == PN_NIL ? 0 : (int64_t)(intptr_t)PN_STR_PTR(v);
      return 1;
    case 'p':
      if (PN_IS_STR(v)) { w->i = (int64_t)(intptr_t)PN_STR_PTR(v); return 1; }
      if (!ffi_int(P, v, &i)) return 0;
      w->i = i;
      return 1;
    case 'c': case 'C': case 'b': case 's': case 'S': case 'i': case 'I': case 'l': case 'L':
      if (!ffi_int(P, v, &i)) return 0;
      switch (t) {
        case 'c': i = (int8_t)i; break;
        case 'C': i = (uint8_t)i; break;
        case 'b': i = i != 0; break;
        case 's': i = (int16_t)i; break;
        case 'S': i = (uint16_t)i; break;
        case 'i': i = (int32_t)i; break;
        case 'I': i = (uint32_t)i; break;
      }
      w->i = i;
      return 1;
  }
  return 0;
}

/* the value of a C word of type t (a returned value, a callback argument). The narrow integer types are read
   from the low bytes only: the upper bits of a register are undefined for them */
static PN ffi_pn_of(Potion *P, char t, ffi_word r) {
  switch (t) {
    case 'c': return PN_NUM((int8_t)r.i);
    case 'C': return PN_NUM((uint8_t)r.i);
    case 'b': return (uint8_t)r.i ? PN_TRUE : PN_FALSE;
    case 's': return PN_NUM((int16_t)r.i);
    case 'S': return PN_NUM((uint16_t)r.i);
    case 'i': return PN_NUM((int32_t)r.i);
    case 'I': return PN_NUM((uint32_t)r.i);
    case 'l': return potion_big_from_i64(P, r.i);
    case 'L': return potion_big_from_u64(P, (uint64_t)r.i);
    case 'f': return potion_double(P, ffi_float_ret(r.d));
    case 'd': return potion_double(P, r.d);
    case 'p': return r.i ? potion_big_from_u64(P, (uint64_t)r.i) : PN_NIL;
    case 'z': return r.i ? potion_str(P, (const char *)(intptr_t)r.i) : PN_NIL;
  }
  return PN_NIL;
}

static int ffi_known(char t) { return t && strchr("cCbsSiIlLfdpz", t) != NULL; }

/** call fn with the argc values of argv, types the signature (return type first).
    \returns the converted result; on an error nil and the message in err (err[0] is 0 on success) */
PN potion_ffi_call(Potion *P, void *fn, const char *types, int argc, PN *argv, char *err, size_t errlen) {
  ffi_word w[FFI_MAXARGS > 0 ? FFI_MAXARGS : 1], r;
  PN conv[FFI_MAXARGS > 0 ? FFI_MAXARGS : 1];
  const char *at = types + 1, *msg;
  char ret = types[0];
  int n = (int)strlen(at), k;
  memset(err, 0, errlen < 16 ? errlen : 16); /* whole words: the stack scan rewrites a stale pointer with a zero first byte */
  if (FFI_MAXARGS == 0) { snprintf(err, errlen, "native calls are not supported on this CPU"); return PN_NIL; }
  if (n > FFI_MAXARGS) { snprintf(err, errlen, "too many arguments for a native call (%d at most)", FFI_MAXARGS); return PN_NIL; }
  if (argc < n) { snprintf(err, errlen, "too few arguments for a native call: %d of %d", argc, n); return PN_NIL; }
  if (ret != 'v' && !ffi_known(ret)) { snprintf(err, errlen, "unknown native return type '%c'", ret); return PN_NIL; }
  /* first everything that allocates (stringification), then the raw pointers into the strings:
     a collection moves strings, the pointers are taken when nothing allocates any more */
  for (k = 0; k < n; k++) {
    PN v = argv[k];
    if (at[k] == 'z' && v != PN_NIL && !PN_IS_STR(v)) v = potion_send(v, PN_string);
    conv[k] = v;
  }
  for (k = 0; k < n; k++) {
    if (!ffi_known(at[k])) { snprintf(err, errlen, "unknown native type '%c'", at[k]); return PN_NIL; }
    if (!ffi_word_of(P, at[k], conv[k], &w[k])) {
      snprintf(err, errlen, "native argument %d: cannot convert a %s to the C type '%c'", k + 1,
               PN_STR_PTR(potion_send(PN_VTABLE(PN_TYPE(conv[k])), PN_string)), at[k]);
      return PN_NIL;
    }
  }
  r.i = 0;
  msg = ffi_call_words(fn, ret, at, n, w, &r);
  if (msg) { snprintf(err, errlen, "%s", msg); return PN_NIL; }
  return ret == 'v' ? PN_NIL : ffi_pn_of(P, ret, r);
}

/* ---- callbacks: C function pointers that call a closure ----
   A fixed pool of trampolines, each a C function of its own that knows its slot. On x86-64 System V and
   AArch64 a trampoline is declared R t(int64 x8, double x8): it sees the integer and the floating point
   argument registers (and on x86-64 the first two integer stack words), whatever the caller's prototype,
   so a slot serves any signature of up to 8 integer and 8 floating point arguments; there are two per slot,
   for an integer and a floating point return register. Win64 assigns the 4 register slots by position:
   the trampolines exist for each of the 16 integer/float patterns of the first 4 arguments, 4 slots each,
   the arguments 5..12 are stack words. A closure keeps its slot (the same closure and signature get the
   same function), the slots are never released. */
#if defined(FFI_SYSV)
# define FFI_NCB 32
#elif defined(_WIN64)
# define FFI_NWCB 4
# define FFI_NCB (16 * FFI_NWCB)
#else
# define FFI_NCB 0
#endif

#if FFI_NCB > 0
static struct ffi_cb { Potion *P; PN cl; char types[16]; char *rbuf; } ffi_cbs[FFI_NCB];

/* the call of slot s with its arguments in positional words */
static ffi_word ffi_cb_run(int s, ffi_word *w) {
  struct ffi_cb *c = &ffi_cbs[s];
  Potion *P = c->P;
  PN argv[13], r;
  ffi_word out;
  int k, n = (int)strlen(c->types + 1);
  char rt = c->types[0];
  out.i = 0;
  if (c->cl == PN_NIL) return out; /* released: its closure is gone */
  argv[0] = P->lobby;
  for (k = 0; k < n; k++) argv[k + 1] = ffi_pn_of(P, c->types[1 + k], w[k]);
  r = potion_call(P, c->cl, (PN_SIZE)n + 1, argv);
  if (rt == 'v') return out;
  if ((rt == 'z' || rt == 'p') && r != PN_NIL && !PN_IS_INT(r) && !PN_IS_BIG(r)) {
    /* a string result: a copy that lives until the next call of the callback */
    if (!PN_IS_STR(r)) r = potion_send(r, PN_string);
    free(c->rbuf);
    c->rbuf = strdup(PN_STR_PTR(r));
    out.i = (int64_t)(intptr_t)c->rbuf;
    return out;
  }
  if (!ffi_word_of(P, rt, r, &out)) out.i = 0;
  return out;
}

# if defined(FFI_SYSV)
/* the arguments in signature order: the n-th integer type from the integer registers, the n-th float from the
   floating point ones */
static ffi_word ffi_cb_sysv(int s, int64_t *iv, double *dv) {
  ffi_word w[16];
  const char *t = ffi_cbs[s].types + 1;
  int k, ni = 0, nd = 0;
  for (k = 0; t[k] && k < 16; k++) {
    if (ffi_is_float(t[k])) w[k].d = dv[nd++];
    else w[k].i = iv[ni++];
  }
  return ffi_cb_run(s, w);
}
#  define FFI_CB_PARAMS int64_t a0, int64_t a1, int64_t a2, int64_t a3, int64_t a4, int64_t a5, int64_t a6, int64_t a7, \
                        double d0, double d1, double d2, double d3, double d4, double d5, double d6, double d7
#  define FFI_CB_ARRAYS int64_t iv[8] = { a0, a1, a2, a3, a4, a5, a6, a7 }; \
                        double dv[8] = { d0, d1, d2, d3, d4, d5, d6, d7 }
#  define FFI_CB(n) \
  static int64_t ffi_cbi##n(FFI_CB_PARAMS) { FFI_CB_ARRAYS; return ffi_cb_sysv(n, iv, dv).i; } \
  static double ffi_cbd##n(FFI_CB_PARAMS) { FFI_CB_ARRAYS; return ffi_cb_sysv(n, iv, dv).d; }
FFI_CB(0) FFI_CB(1) FFI_CB(2) FFI_CB(3) FFI_CB(4) FFI_CB(5) FFI_CB(6) FFI_CB(7)
FFI_CB(8) FFI_CB(9) FFI_CB(10) FFI_CB(11) FFI_CB(12) FFI_CB(13) FFI_CB(14) FFI_CB(15)
FFI_CB(16) FFI_CB(17) FFI_CB(18) FFI_CB(19) FFI_CB(20) FFI_CB(21) FFI_CB(22) FFI_CB(23)
FFI_CB(24) FFI_CB(25) FFI_CB(26) FFI_CB(27) FFI_CB(28) FFI_CB(29) FFI_CB(30) FFI_CB(31)
#  define FFI_CBP(n) { (void *)ffi_cbi##n, (void *)ffi_cbd##n }
static void *ffi_cb_fns[FFI_NCB][2] = {
  FFI_CBP(0), FFI_CBP(1), FFI_CBP(2), FFI_CBP(3), FFI_CBP(4), FFI_CBP(5), FFI_CBP(6), FFI_CBP(7),
  FFI_CBP(8), FFI_CBP(9), FFI_CBP(10), FFI_CBP(11), FFI_CBP(12), FFI_CBP(13), FFI_CBP(14), FFI_CBP(15),
  FFI_CBP(16), FFI_CBP(17), FFI_CBP(18), FFI_CBP(19), FFI_CBP(20), FFI_CBP(21), FFI_CBP(22), FFI_CBP(23),
  FFI_CBP(24), FFI_CBP(25), FFI_CBP(26), FFI_CBP(27), FFI_CBP(28), FFI_CBP(29), FFI_CBP(30), FFI_CBP(31) };
# else /* _WIN64: slot = mask * FFI_NWCB + k */
#  define FFI_WP int64_t a4, int64_t a5, int64_t a6, int64_t a7, int64_t a8, int64_t a9, int64_t a10, int64_t a11
#  define FFI_WREST w[4].i = a4; w[5].i = a5; w[6].i = a6; w[7].i = a7; w[8].i = a8; w[9].i = a9; w[10].i = a10; w[11].i = a11
#  define FFI_WCB1(m, k, A, B, C, D) \
  static int64_t ffi_cbi_##m##_##k(FT_##A a0, FT_##B a1, FT_##C a2, FT_##D a3, FFI_WP) { \
    ffi_word w[12]; w[0].FM_##A = a0; w[1].FM_##B = a1; w[2].FM_##C = a2; w[3].FM_##D = a3; FFI_WREST; \
    return ffi_cb_run(m * FFI_NWCB + k, w).i; } \
  static double ffi_cbd_##m##_##k(FT_##A a0, FT_##B a1, FT_##C a2, FT_##D a3, FFI_WP) { \
    ffi_word w[12]; w[0].FM_##A = a0; w[1].FM_##B = a1; w[2].FM_##C = a2; w[3].FM_##D = a3; FFI_WREST; \
    return ffi_cb_run(m * FFI_NWCB + k, w).d; }
#  define FFI_WCB(m, A, B, C, D) FFI_WCB1(m, 0, A, B, C, D) FFI_WCB1(m, 1, A, B, C, D) \
                                 FFI_WCB1(m, 2, A, B, C, D) FFI_WCB1(m, 3, A, B, C, D)
FFI_WCB(0, I, I, I, I)  FFI_WCB(1, D, I, I, I)  FFI_WCB(2, I, D, I, I)  FFI_WCB(3, D, D, I, I)
FFI_WCB(4, I, I, D, I)  FFI_WCB(5, D, I, D, I)  FFI_WCB(6, I, D, D, I)  FFI_WCB(7, D, D, D, I)
FFI_WCB(8, I, I, I, D)  FFI_WCB(9, D, I, I, D)  FFI_WCB(10, I, D, I, D) FFI_WCB(11, D, D, I, D)
FFI_WCB(12, I, I, D, D) FFI_WCB(13, D, I, D, D) FFI_WCB(14, I, D, D, D) FFI_WCB(15, D, D, D, D)
#  define FFI_WCBP1(m, k) { (void *)ffi_cbi_##m##_##k, (void *)ffi_cbd_##m##_##k }
#  define FFI_WCBP(m) FFI_WCBP1(m, 0), FFI_WCBP1(m, 1), FFI_WCBP1(m, 2), FFI_WCBP1(m, 3)
static void *ffi_cb_fns[FFI_NCB][2] = {
  FFI_WCBP(0), FFI_WCBP(1), FFI_WCBP(2), FFI_WCBP(3), FFI_WCBP(4), FFI_WCBP(5), FFI_WCBP(6), FFI_WCBP(7),
  FFI_WCBP(8), FFI_WCBP(9), FFI_WCBP(10), FFI_WCBP(11), FFI_WCBP(12), FFI_WCBP(13), FFI_WCBP(14), FFI_WCBP(15) };
# endif
#endif

/** the trampoline fn (made by potion_ffi_callback) is free again; a later call of it does nothing */
void potion_ffi_callback_release(Potion *P, void *fn) {
#if FFI_NCB > 0
  int s;
  for (s = 0; s < FFI_NCB; s++)
    if (ffi_cbs[s].cl != PN_NIL && (ffi_cb_fns[s][0] == fn || ffi_cb_fns[s][1] == fn)) {
      potion_gc_unroot(P, &ffi_cbs[s].cl);
      ffi_cbs[s].cl = PN_NIL;
      free(ffi_cbs[s].rbuf);
      ffi_cbs[s].rbuf = NULL;
      return;
    }
#else
  (void)P; (void)fn;
#endif
}

/** a C function pointer that calls the closure cl with the C arguments of the signature types (return type
    first, as for potion_ffi_call; the closure gets the converted values and its result is converted back).
    NULL and a message in err when the signature does not fit or all trampolines are taken. */
void *potion_ffi_callback(Potion *P, PN cl, const char *types, char *err, size_t errlen) {
#if FFI_NCB > 0
  int k, n = (int)strlen(types) - 1, s, lo = 0, hi = FFI_NCB, free_s = -1;
  memset(err, 0, errlen < 16 ? errlen : 16); /* whole words: the stack scan rewrites a stale pointer with a zero first byte */
  if (n < 0 || n > 12 || (types[0] != 'v' && !ffi_known(types[0]))) { snprintf(err, errlen, "callback signature '%s' not supported", types); return NULL; }
  for (k = 0; k < n; k++)
    if (!ffi_known(types[1 + k])) { snprintf(err, errlen, "callback argument type '%c' not supported", types[1 + k]); return NULL; }
# if defined(FFI_SYSV)
  { int ni = 0, nd = 0;
    for (k = 0; k < n; k++) { if (ffi_is_float(types[1 + k])) nd++; else ni++; }
    if (ni > 8 || nd > 8) { snprintf(err, errlen, "a callback takes at most 8 integer and 8 floating point arguments"); return NULL; } }
# else
  { int mask = 0;
    for (k = 0; k < n && k < 4; k++) if (ffi_is_float(types[1 + k])) mask |= 1 << k;
    lo = mask * FFI_NWCB; hi = lo + FFI_NWCB; }
# endif
  for (s = lo; s < hi; s++) {
    if (ffi_cbs[s].cl == cl && !strcmp(ffi_cbs[s].types, types)) break;
    if (free_s < 0 && ffi_cbs[s].cl == PN_NIL) free_s = s;
  }
  if (s == hi) {
    if (free_s < 0) { snprintf(err, errlen, "too many callbacks (%d trampolines)", hi - lo); return NULL; }
    s = free_s;
    ffi_cbs[s].P = P;
    snprintf(ffi_cbs[s].types, sizeof ffi_cbs[s].types, "%s", types);
    ffi_cbs[s].cl = cl;
    potion_gc_root(P, &ffi_cbs[s].cl); /* the slot keeps its closure */
  }
  return ffi_cb_fns[s][ffi_is_float(types[0]) ? 1 : 0];
#else
  (void)P; (void)cl; (void)types;
  snprintf(err, errlen, "callbacks are not supported on this CPU");
  return NULL;
#endif
}

/** dlopen a library for native calls: NULL or "" is the running program with its libraries */
void *potion_ffi_open(const char *lib) {
  return dlopen(lib && *lib ? lib : NULL, RTLD_LAZY);
}

void *potion_ffi_sym(void *handle, const char *name) {
  return handle ? dlsym(handle, name) : dlsym(RTLD_DEFAULT, name);
}

/* a function made by potion_ffi_func: data[0] the address, data[1] the signature */
static PN potion_ffi_invoke(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5,
                            PN a6, PN a7, PN a8, PN a9, PN a10, PN a11) {
  PN argv[12] = { a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11 };
  char err[200];
  PN types = PN_CLOSURE(cl)->data[1], r;
  void *fn = (void *)(intptr_t)PN_INT(PN_CLOSURE(cl)->data[0]);
  r = potion_ffi_call(P, fn, PN_STR_PTR(types), 12, argv, err, sizeof err);
  if (err[0]) return potion_error(P, potion_str(P, err), 0, 0, PN_NIL);
  return r;
}

/** a function value calling fn: a closure of as many arguments as the signature has.
    Up to 12 arguments. */
PN potion_ffi_func(Potion *P, void *fn, const char *types, PN name) {
  PN ts = potion_str(P, types), sig = PN_TUP0(), cl; /* types may be a GC string's bytes: copy before allocating */
  int k, n = (int)PN_STR_LEN(ts) - 1;
  if (n > 12) n = 12;
  for (k = 0; k < n; k++) {
    char nm[8];
    snprintf(nm, sizeof nm, "a%d", k);
    sig = PN_PUSH(sig, potion_str(P, nm));
  }
  cl = potion_closure_new(P, (PN_F)potion_ffi_invoke, n ? sig : PN_NIL, 2);
  PN_CLOSURE(cl)->data[0] = PN_NUM((intptr_t)fn);
  PN_CLOSURE(cl)->data[1] = ts;
  PN_CLOSURE(cl)->name = name;
  PN_TOUCH(cl);
  return cl;
}

/**\memberof Lobby
  "ffi" method: a function of a shared library, `ffi(nil, "labs", "ll")`
  \param lib the library file (nil: the program and its libraries)
  \param name the C symbol
  \param types the signature: return type, then the argument types (see core/ffi.c)
  \return the function, or nil when the library or the symbol is missing */
static PN potion_ffi_lobby(Potion *P, PN cl, PN self, PN lib, PN name, PN types) {
  void *h, *fn;
  PN_CHECK_STR(name);
  PN_CHECK_STR(types);
  h = potion_ffi_open(PN_IS_STR(lib) ? PN_STR_PTR(lib) : NULL);
  if (!h) return PN_NIL;
  fn = potion_ffi_sym(h, PN_STR_PTR(name));
  if (!fn) return PN_NIL;
  return potion_ffi_func(P, fn, PN_STR_PTR(types), name);
}

/**\memberof Lobby
  "ffi_callback" method: the address of a C function that calls the closure, `ffi_callback((a, b): a - b, "iii")`
  \param types the signature of the C function: return type, then the argument types
  \return the address (an integer), to pass as a "p" argument */
static PN potion_ffi_callback_lobby(Potion *P, PN cl, PN self, PN fn, PN types) {
  char err[200];
  void *p;
  PN_CHECK_STR(types);
  if (!PN_IS_CLOSURE(fn)) return potion_error(P, potion_str(P, "ffi_callback: not a function"), 0, 0, PN_NIL);
  p = potion_ffi_callback(P, fn, PN_STR_PTR(types), err, sizeof err);
  if (!p) return potion_error(P, potion_str(P, err), 0, 0, PN_NIL);
  return potion_big_from_u64(P, (uint64_t)(uintptr_t)p);
}

void potion_ffi_init(Potion *P) {
  potion_method(P->lobby, "ffi", potion_ffi_lobby, "lib=o,name=S,types=S");
  potion_method(P->lobby, "ffi_callback", potion_ffi_callback_lobby, "fn=o,types=S");
}
#endif
