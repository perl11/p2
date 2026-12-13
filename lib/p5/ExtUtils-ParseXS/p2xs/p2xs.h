/**\file p2xs.h
  The perl5 XS API on top of p2: what EXTERN.h, perl.h and XSUB.h give an XS module.

  An XS module converted by ExtUtils::ParseXS (lib/p5/ExtUtils-ParseXS) is compiled against this
  header instead of perl's, linked with p2xs.c and libp2, and loaded by XSLoader::load.
  pTHX is the Potion interpreter. An SV is a C struct owned by the XS code (reference counted,
  mortals are freed when the XSUB returns); the values of the p2 program are converted at the
  boundary: arguments into SVs, results back into p2 values (p2xs.c). p2 arrays, hashes, code
  and file handles stay p2 objects, an AV/HV/CV/GV of them refers to the object (a GC rooted
  registry slot). A plain scalar that XS code makes a reference to (newRV + sv_bless: the
  object pattern of Digest::MD5) becomes a p2 user object holding the SV pointer.

  Emulated version: perl 5.42 (PERL_VERSION), 64 bit IV/UV, MULTIPLICITY, no ithreads.
  Not available: the OP tree, pads, regexp engine internals, formats, the parser API
  (the perl API names a module uses that are missing here are reported by the converter).

  (c) 2026 perl11.com */
#ifndef P2XS_H
#define P2XS_H 1

#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <inttypes.h>
#include <limits.h>
#include <ctype.h>
#include <math.h>
#include <errno.h>
#include <setjmp.h>
#include <assert.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#ifndef _WIN32
# include <unistd.h>
#endif
#ifndef __cplusplus
# include <stdbool.h>
#endif

/* ---- version ---- */
#define PERL_REVISION     5
#define PERL_VERSION      42
#define PERL_SUBVERSION   0
#define PERL_API_REVISION    5
#define PERL_API_VERSION     42
#define PERL_API_SUBVERSION  0
#define PERL_VERSION_MAJOR   PERL_REVISION
#define PERL_VERSION_MINOR   PERL_VERSION
#define PERL_VERSION_PATCH   PERL_SUBVERSION
#define PERL_BCDVERSION      0x5042000
#define PERL_DECIMAL_VERSION 5042000
#define PERL_VERSION_STRING  "5.42.0"
#define PERL_P2              1 /* this is p2's XS emulation */
#define PERL_JNP_TO_DECIMAL_(maJor,miNor,Patch) ((maJor) * 1000000 + (miNor) * 1000 + (Patch))
#define PERL_VERSION_EQ(j,n,p) (PERL_DECIMAL_VERSION == PERL_JNP_TO_DECIMAL_(j,n,p))
#define PERL_VERSION_NE(j,n,p) (! PERL_VERSION_EQ(j,n,p))
#define PERL_VERSION_LT(j,n,p) (PERL_DECIMAL_VERSION < PERL_JNP_TO_DECIMAL_(j,n,p))
#define PERL_VERSION_LE(j,n,p) (PERL_DECIMAL_VERSION <= PERL_JNP_TO_DECIMAL_(j,n,p))
#define PERL_VERSION_GT(j,n,p) (! PERL_VERSION_LE(j,n,p))
#define PERL_VERSION_GE(j,n,p) (! PERL_VERSION_LT(j,n,p))
#define PERL_PATCHLEVEL_H_IMPLICIT 1
#define MULTIPLICITY 1
#define PERL_IMPLICIT_CONTEXT 1
#define PERL_NO_DEV_RANDOM 1

/* ---- compiler ---- */
#ifdef __cplusplus
# define EXTERN_C extern "C"
# define START_EXTERN_C extern "C" {
# define END_EXTERN_C }
#else
# define EXTERN_C extern
# define START_EXTERN_C
# define END_EXTERN_C
#endif
#if defined(_WIN32)
# define P2XS_EXPORT __declspec(dllexport)
#else
# define P2XS_EXPORT __attribute__((visibility("default")))
#endif
/* Perl_name(aTHX_ args): aTHX_ is "my_perl," only after the arguments are split, so the THX
 * argument is dropped after expansion: P2XS_APPLY(f, P2XS_SKIP1(__VA_ARGS__)) is f(args) */
#define P2XS_SKIP1(t, ...) __VA_ARGS__
#define P2XS_APPLY(f, ...) f(__VA_ARGS__)
#define STMT_START do
#define STMT_END while (0)
#define PERL_UNUSED_VAR(x)  ((void)sizeof(x))
#define PERL_UNUSED_ARG(x)  ((void)sizeof(x))
#define PERL_UNUSED_DECL    __attribute__((unused))
#define PERL_UNUSED_CONTEXT
#define PERL_UNUSED_RESULT(v) STMT_START { (void)(v); } STMT_END
#define PERL_STATIC_INLINE  static inline
#define PERL_STATIC_NO_RET  static
#define PERL_STATIC_FORCE_INLINE static inline
#define PERL_CALLCONV       extern
#define PERL_CALLCONV_NO_RET extern
#define PERL_XS_EXPORT_C    P2XS_EXPORT
#define STATIC  static
#define register
#define LIKELY(x)   __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)
#define EXPECT(e,v) __builtin_expect(e, v)
#define NOT_REACHED abort()
#define ASSUME(x) ((void)0)
#define dNOOP     struct p2xs_dnoop
#define NOOP      (void)0
#define dVAR      dNOOP
#define __ASSERT_(x)
#define PERL_ARGS_ASSERT(x)
#define PERL_DEB(a)
#define DEBUG_p(a)
#define FUNCTION__  __func__
#define PERL_DEBUG(a)
#define GCC_DIAG_IGNORE(x)
#define GCC_DIAG_RESTORE
#define GCC_DIAG_IGNORE_STMT(x) NOOP
#define GCC_DIAG_RESTORE_STMT NOOP
#define CLANG_DIAG_IGNORE(x)
#define CLANG_DIAG_RESTORE
#define CLANG_DIAG_IGNORE_STMT(x) NOOP
#define CLANG_DIAG_RESTORE_STMT NOOP
#define PERL_DEBUG_PAD(i) 0
#define CPERLscope(x) x
#define CPERLarg void
#define _(args) args
#define PERL_STRLEN_ROUNDUP(n) ((((n)+7)/8)*8)
#define STRINGIFY(a) #a
#define STRINGIFY_(a) STRINGIFY(a)
#define C_ARRAY_LENGTH(a) (sizeof(a)/sizeof((a)[0]))
#define C_ARRAY_END(a) ((a) + C_ARRAY_LENGTH(a))
#define CAT2(a,b) a##b
#define STR_WITH_LEN(s)  ("" s ""), (sizeof(s)-1)
#define ASSERT_IS_LITERAL(s) ("" s "")
#define cBOOL(cbool) ((cbool) ? (bool)1 : (bool)0)
#define TRUE  1
#define FALSE 0
#ifndef MIN
# define MIN(a,b) ((a) < (b) ? (a) : (b))
#endif
#ifndef MAX
# define MAX(a,b) ((a) > (b) ? (a) : (b))
#endif
#define PERL_ABS(x) ((x) < 0 ? -(x) : (x))

/* ---- types (64 bit perl) ---- */
typedef int8_t   I8;
typedef uint8_t  U8;
typedef int16_t  I16;
typedef uint16_t U16;
typedef int32_t  I32;
typedef uint32_t U32;
typedef int64_t  I64;
typedef uint64_t U64;
typedef int64_t  IV;
typedef uint64_t UV;
typedef double   NV;
typedef size_t   STRLEN;
typedef size_t   Size_t;
typedef ptrdiff_t SSize_t;
typedef int64_t  Quad_t;
typedef uint64_t Uquad_t;
typedef U32      line_t;
typedef UV       PTRV;
typedef int      Signal_t;
typedef U64      U64TYPE;
typedef I64      I64TYPE;
typedef double   Time_t_dummy;
typedef off_t    Off_t;
typedef mode_t   Mode_t;
typedef int      Pid_t_dummy;
typedef I32      SSize_t32_dummy;
#define Sock_size_t int
#define IVSIZE 8
#define UVSIZE 8
#define NVSIZE 8
#define PTRSIZE 8
#define LONGSIZE ((int)sizeof(long))
#define INTSIZE 4
#define SHORTSIZE 2
#define DOUBLESIZE 8
#define I32SIZE 4
#define U32SIZE 4
#define I16SIZE 2
#define U16SIZE 2
#define I8SIZE 1
#define U8SIZE 1
#define SIZE_SIZE ((int)sizeof(size_t))
#define LSEEKSIZE 8
#define HAS_QUAD 1
#define BYTEORDER 0x12345678
#define IVTYPE int64_t
#define UVTYPE uint64_t
#define NVTYPE double
#define IV_MAX INT64_MAX
#define IV_MIN INT64_MIN
#define UV_MAX UINT64_MAX
#define UV_MIN 0
#define I32_MAX INT32_MAX
#define I32_MIN INT32_MIN
#define U32_MAX UINT32_MAX
#define U32_MIN 0
#define I16_MAX INT16_MAX
#define I16_MIN INT16_MIN
#define U16_MAX UINT16_MAX
#define I8_MAX INT8_MAX
#define I8_MIN INT8_MIN
#define U8_MAX UINT8_MAX
#define SSize_t_MAX PTRDIFF_MAX
#define Size_t_MAX SIZE_MAX
#define STRLEN_MAX SIZE_MAX
#define NV_DIG 15
#define NV_MAX DBL_MAX
#define NV_INF ((NV)INFINITY)
#define NV_NAN ((NV)NAN)
#define IVdf PRId64
#define UVuf PRIu64
#define UVof PRIo64
#define UVxf PRIx64
#define UVXf PRIX64
#define NVef "e"
#define NVff "f"
#define NVgf "g"
#define I32df "d"
#define U32uf "u"
#define U32of "o"
#define U32xf "x"
#define U32Xf "X"
#define I64df PRId64
#define U64uf PRIu64
#define Size_t_size 8
#define SSize_t_size 8
#define SVf  "-p"
#define SVf32 "-32p"
#define SVf256 "-256p"
#define SVf_(n) "-" STRINGIFY(n) "p"
#define HEKf "2p"
#define HEKf256 "3p"
#define UTF8f "d%" UVuf "%4p"
#define SVfARG(p) ((void*)(p))
#define HEKfARG(p) ((void*)(p))
#define UTF8fARG(u,l,p) (int)cBOOL(u), (UV)(l), (void*)(p)
#define PNf "-1p"
#define PNfARG(pn) (void*)(pn)
#define INT2PTR(any,d)  ((any)(PTRV)(d))
#define NUM2PTR(any,d)  ((any)(PTRV)(d))
#define PTR2IV(p)       ((IV)(PTRV)(p))
#define PTR2UV(p)       ((UV)(PTRV)(p))
#define PTR2NV(p)       ((NV)(PTRV)(p))
#define PTR2ul(p)       ((unsigned long)(PTRV)(p))
#define PTR2nat(p)      ((PTRV)(p))
#define PTR2INT(p)      ((int)(PTRV)(p))
#define INT2SIZE(x)     ((Size_t)(x))
#define I_V(n) ((IV)(n))
#define U_V(n) ((UV)(n))
#define I_32(n) ((I32)(n))
#define U_32(n) ((U32)(n))
#define U_I(n) ((unsigned int)(n))
#define U_S(n) ((unsigned short)(n))
#define U_L(n) ((unsigned long)(n))
#define FITS_IN_8_BITS(c) ((sizeof(c) == 1) || ((UV)(c) & ~0xFF) == 0)
#define NATIVE_TO_ASCII(c) (c)
#define ASCII_TO_NATIVE(c) (c)
#define NATIVE_TO_UNI(c) (c)
#define UNI_TO_NATIVE(c) (c)
#define NATIVE_TO_LATIN1(c) (c)
#define LATIN1_TO_NATIVE(c) (c)
#define NATIVE8_TO_UNI(c) (c)

/* ---- the interpreter (one, the p2 VM) ---- */
typedef struct Potion_State PerlInterpreter;
typedef struct p2xs_sv SV;
typedef struct p2xs_sv AV;
typedef struct p2xs_sv HV;
typedef struct p2xs_sv CV;
typedef struct p2xs_sv GV;
typedef struct p2xs_sv IO;
typedef struct p2xs_sv REGEXP;
typedef struct p2xs_sv FORMAT_dummy;
typedef struct p2xs_he HE;
typedef struct p2xs_hek HEK;
typedef struct p2xs_magic MAGIC;
typedef struct p2xs_mgvtbl MGVTBL;
typedef struct p2xs_perlio PerlIO;
typedef struct p2xs_clone_params CLONE_PARAMS;
/* internal structures this emulation does not have: pointers to them compile, a use does not */
typedef struct op OP;
typedef struct unop UNOP;
typedef struct binop BINOP;
typedef struct listop LISTOP;
typedef struct logop LOGOP;
typedef struct svop SVOP;
typedef struct padop PADOP;
typedef struct pvop PVOP;
typedef struct methop METHOP;
typedef struct loop LOOP;
typedef struct pmop PMOP;
typedef struct cop COP;
typedef struct block_hooks BHK;
typedef struct jmpenv JMPENV;
typedef struct stackinfo PERL_SI;
typedef struct context PERL_CONTEXT;
typedef struct padlist PADLIST;
typedef struct padnamelist PADNAMELIST;
typedef struct padname PADNAME;
typedef struct regexp_engine regexp_engine;
typedef struct ptr_tbl PTR_TBL_t;
typedef struct p2xs_sv *PAD_dummy;
typedef SV PAD;
typedef struct refcounted_he COPHH;
typedef struct yy_parser yy_parser;
typedef struct interpreter_dummy interpreter;
typedef void *perl_mutex;
typedef void *perl_cond;
typedef void *perl_key;
typedef void *perl_RnW1_mutex_t;
typedef U32 cv_flags_t;
typedef U16 PADOFFSET_dummy;
typedef size_t PADOFFSET;
typedef I32 (*filter_t)(PerlInterpreter *, int, SV *, int);
typedef void (*XSINIT_t)(PerlInterpreter *);
typedef void (*Sighandler_t)(int);
typedef void (*DESTRUCTORFUNC_NOCONTEXT_t)(void *);
typedef void (*DESTRUCTORFUNC_t)(PerlInterpreter *, void *);
typedef void (*XSUBADDR_t)(PerlInterpreter *, CV *);
typedef union { void *any_ptr; SV *any_sv; SV **any_svp; GV *any_gv; AV *any_av; HV *any_hv; OP *any_op; char *any_pv; char **any_pvp;
  I32 any_i32; U32 any_u32; I32 *any_i32p; IV any_iv; UV any_uv; long any_long; bool any_bool; void (*any_dptr)(void *);
  void (*any_dxptr)(PerlInterpreter *, void *); } ANY;

extern PerlInterpreter *p2xs_interp;
#define pTHX     PerlInterpreter *my_perl PERL_UNUSED_DECL
#define pTHX_    pTHX,
#define aTHX     my_perl
#define aTHX_    aTHX,
#define pTHX__FORMAT
#define pTHX__VALUE
#define pTHX__VALUE_
#define pTHXo    pTHX
#define pTHXo_   pTHX_
#define aTHXo    aTHX
#define aTHXo_   aTHX_
#define tTHX     PerlInterpreter *
#define dTHXa(a) pTHX = (PerlInterpreter *)(a)
#define dTHX     pTHX = p2xs_interp
#define dTHXs    dTHX
#define dTHXR    dTHX
#define dTHXoa(a) dTHXa(a)
#define aTHXa(a) NOOP
#define PERL_GET_THX      p2xs_interp
#define PERL_GET_CONTEXT  p2xs_interp
#define PERL_GET_INTERP   p2xs_interp
#define PERL_SET_CONTEXT(i) (p2xs_interp = (i))
#define PERL_SET_THX(i)     (p2xs_interp = (i))
#define PERL_SET_INTERP(i)  (p2xs_interp = (i))
#define vTHX aTHX
#define dJMPENV NOOP
#define PERL_UNUSED_THX() NOOP

/* MY_CXT: per interpreter module data; one interpreter */
#define START_MY_CXT static my_cxt_t my_cxt;
#define dMY_CXT_SV dNOOP
#define dMY_CXT    dNOOP
#define dMY_CXT_INTERP(i) dNOOP
#define MY_CXT_INIT NOOP
#define MY_CXT_INIT_INTERP(i) NOOP
#define MY_CXT_CLONE NOOP
#define MY_CXT     my_cxt
#define pMY_CXT    my_cxt_t *my_cxtp
#define pMY_CXT_   pMY_CXT,
#define _pMY_CXT   ,pMY_CXT
#define aMY_CXT    (&my_cxt)
#define aMY_CXT_   aMY_CXT,
#define _aMY_CXT   ,aMY_CXT

/* ---- SV ---- */
typedef enum {
  SVt_NULL, SVt_IV, SVt_NV, SVt_PV, SVt_INVLIST, SVt_PVIV, SVt_PVNV, SVt_PVMG, SVt_REGEXP, SVt_PVGV, SVt_PVLV,
  SVt_PVAV, SVt_PVHV, SVt_PVCV, SVt_PVFM, SVt_PVIO, SVt_PVOBJ, SVt_LAST
} svtype;
#define SVt_RV SVt_IV
#define SVt_PVBM SVt_PVMG
#define SVt_MASK 0x1f
#define SVTYPEMASK 0xff
#define SVf_IOK     0x00000100
#define SVf_NOK     0x00000200
#define SVf_POK     0x00000400
#define SVf_ROK     0x00000800
#define SVp_IOK     0x00001000
#define SVp_NOK     0x00002000
#define SVp_POK     0x00004000
#define SVp_SCREAM  0x00008000
#define SVf_PROTECT 0x00010000
#define SVs_PADTMP  0x00020000
#define SVs_PADSTALE 0x00040000
#define SVs_TEMP    0x00080000
#define SVs_OBJECT  0x00100000
#define SVs_GMG     0x00200000
#define SVs_SMG     0x00400000
#define SVs_RMG     0x00800000
#define SVf_FAKE    0x01000000
#define SVf_OOK     0x02000000
#define SVf_BREAK   0x04000000
#define SVf_READONLY 0x08000000
#define SVf_AMAGIC  0x10000000
#define SVf_UTF8    0x20000000
#define SVf_IsCOW   0x10000000
#define SVf_IVisUV  0x80000000
#define SVp_PVNUM   0x40000000 /* p2: the string is a cache of the number (SvPV of a number) */
#define SVf_OK      (SVf_IOK|SVf_NOK|SVf_POK|SVf_ROK|SVp_IOK|SVp_NOK|SVp_POK)
#define SVf_THINKFIRST (SVf_READONLY|SVf_PROTECT|SVf_ROK|SVf_FAKE)
#define PRIVSHIFT 4
#define SVs_PADMY 0

struct p2xs_sv {
  U32 sv_refcnt;
  U32 sv_flags;
  IV iv;            /* also the UV (SVf_IVisUV) */
  NV nv;
  char *pv;         /* the string buffer (malloc), NUL terminated */
  STRLEN cur, len;  /* used bytes, allocated bytes */
  SV *rv;           /* the referent of a reference (SVf_ROK) */
  MAGIC *magic;
  HV *stash;        /* the class of a blessed referent (SVs_OBJECT) */
  long root;        /* the registry slot of the p2 value this SV stands for, 0 = none (p2xs.c) */
  SV *owner;        /* an element proxy: the AV/HV it belongs to, a store writes back (p2xs.c) */
  IV idx;           /* its index (AV) */
  SV *key;          /* its key (HV), or the global's name (owner == p2xs_globals) */
  SV *svp;          /* av_fetch/hv_fetch return &sv->svp, which points to the SV itself */
  SV *kids;         /* the element proxies an aggregate owns: a list through next */
  SV *next;
  XSUBADDR_t xsub;  /* a CV of an XSUB */
  ANY any;          /* XSANY of the CV */
  char *name;       /* the full name of a CV, of a stash (HvNAME), of a GV */
  PerlIO *io;       /* an IO/GV of a file handle */
  long iter_root;   /* hv_iterinit: the registry slot of the key list */
  IV iter_pos;
  HE *iter_he;
  void *cvproto;    /* the prototype string of a CV */
  SV **avarray;     /* AvARRAY: the element proxies, built on demand */
  HE *he_list;      /* the HEs hv_fetch_ent / hv_store_ent returned */
};

struct p2xs_hek { STRLEN len; U32 hash; char *key; };
struct p2xs_he { HEK *hent_hek; SV *hent_val; HE *hent_next; SV *keysv; };

/* the basic flag accessors */
#define SvANY(sv)     (sv)
#define SvFLAGS(sv)   ((sv)->sv_flags)
#define SvREFCNT(sv)  ((sv)->sv_refcnt)
#define SvTYPE(sv)    ((svtype)((sv)->sv_flags & SVTYPEMASK))
#define SvIOK(sv)     ((sv)->sv_flags & SVf_IOK)
#define SvNOK(sv)     ((sv)->sv_flags & SVf_NOK)
#define SvPOK(sv)     ((sv)->sv_flags & SVf_POK)
#define SvROK(sv)     ((sv)->sv_flags & SVf_ROK)
#define SvIOKp(sv)    ((sv)->sv_flags & SVp_IOK)
#define SvNOKp(sv)    ((sv)->sv_flags & SVp_NOK)
#define SvPOKp(sv)    ((sv)->sv_flags & SVp_POK)
#define SvNIOK(sv)    ((sv)->sv_flags & (SVf_IOK|SVf_NOK))
#define SvNIOKp(sv)   ((sv)->sv_flags & (SVp_IOK|SVp_NOK))
#define SvOK(sv)      ((sv)->sv_flags & SVf_OK)
#define SvOKp(sv)     ((sv)->sv_flags & (SVp_IOK|SVp_NOK|SVp_POK))
#define SvIsUV(sv)    ((sv)->sv_flags & SVf_IVisUV)
#define SvUTF8(sv)    ((sv)->sv_flags & SVf_UTF8)
#define SvREADONLY(sv) ((sv)->sv_flags & (SVf_READONLY|SVf_PROTECT))
#define SvIMMORTAL(sv) ((sv) == &PL_sv_undef || (sv) == &PL_sv_yes || (sv) == &PL_sv_no || (sv) == &PL_sv_zero)
#define SvOBJECT(sv)  ((sv)->sv_flags & SVs_OBJECT)
#define SvTEMP(sv)    ((sv)->sv_flags & SVs_TEMP)
#define SvPADTMP(sv)  ((sv)->sv_flags & SVs_PADTMP)
#define SvPADSTALE(sv) 0
#define SvFAKE(sv)    ((sv)->sv_flags & SVf_FAKE)
#define SvOOK(sv)     0
#define SvAMAGIC(sv)  0
#define SvGAMAGIC(sv) 0
#define SvMAGICAL(sv) ((sv)->sv_flags & (SVs_GMG|SVs_SMG|SVs_RMG))
#define SvGMAGICAL(sv) ((sv)->sv_flags & SVs_GMG)
#define SvSMAGICAL(sv) ((sv)->sv_flags & SVs_SMG)
#define SvRMAGICAL(sv) ((sv)->sv_flags & SVs_RMG)
#define SvIsCOW(sv)   0
#define SvIsCOW_static(sv) 0
#define SvTAINTED(sv) 0
#define SvTAINT(sv)   NOOP
#define SvTAINTED_on(sv) NOOP
#define SvTAINTED_off(sv) NOOP
#define SvVOK(sv)     0
#define SvVALID(sv)   0
#define SvTAIL(sv)    0
#define SvSCREAM(sv)  0
#define SvWEAKREF(sv) 0
#define SvTHINKFIRST(sv) ((sv)->sv_flags & SVf_THINKFIRST)
#define SvIOK_on(sv)  ((sv)->sv_flags |= (SVf_IOK|SVp_IOK))
#define SvNOK_on(sv)  ((sv)->sv_flags |= (SVf_NOK|SVp_NOK))
#define SvPOK_on(sv)  (p2xs_pv_ensure(sv), (sv)->sv_flags = ((sv)->sv_flags | SVf_POK|SVp_POK) & ~SVp_PVNUM)
#define SvROK_on(sv)  ((sv)->sv_flags |= SVf_ROK)
#define SvIOKp_on(sv) ((sv)->sv_flags |= SVp_IOK)
#define SvNOKp_on(sv) ((sv)->sv_flags |= SVp_NOK)
#define SvPOKp_on(sv) (p2xs_pv_ensure(sv), (sv)->sv_flags |= SVp_POK)
#define SvIOK_off(sv) ((sv)->sv_flags &= ~(SVf_IOK|SVp_IOK|SVf_IVisUV))
#define SvNOK_off(sv) ((sv)->sv_flags &= ~(SVf_NOK|SVp_NOK))
#define SvPOK_off(sv) ((sv)->sv_flags &= ~(SVf_POK|SVp_POK|SVp_PVNUM))
#define SvROK_off(sv) ((sv)->sv_flags &= ~SVf_ROK)
#define SvOK_off(sv)  ((sv)->sv_flags &= ~(SVf_OK|SVf_IVisUV|SVf_UTF8|SVp_PVNUM))
#define SvOK_off_exc_UV(sv) ((sv)->sv_flags &= ~(SVf_OK|SVf_UTF8))
#define SvNIOK_off(sv) ((sv)->sv_flags &= ~(SVf_IOK|SVf_NOK|SVp_IOK|SVp_NOK|SVf_IVisUV))
#define SvIOK_only(sv) (SvOK_off(sv), (sv)->sv_flags |= (SVf_IOK|SVp_IOK))
#define SvIOK_only_UV(sv) (SvOK_off_exc_UV(sv), (sv)->sv_flags |= (SVf_IOK|SVp_IOK))
#define SvNOK_only(sv) (SvOK_off(sv), (sv)->sv_flags |= (SVf_NOK|SVp_NOK))
#define SvPOK_only(sv) (p2xs_pv_ensure(sv), (sv)->sv_flags = ((sv)->sv_flags & ~(SVf_OK|SVf_IVisUV|SVf_UTF8|SVp_PVNUM)) | (SVf_POK|SVp_POK))
#define SvPOK_only_UTF8(sv) (p2xs_pv_ensure(sv), (sv)->sv_flags = ((sv)->sv_flags & ~(SVf_OK|SVf_IVisUV|SVp_PVNUM)) | (SVf_POK|SVp_POK))
#define SvIsUV_on(sv)  ((sv)->sv_flags |= SVf_IVisUV)
#define SvIsUV_off(sv) ((sv)->sv_flags &= ~SVf_IVisUV)
#define SvUTF8_on(sv)  ((sv)->sv_flags |= SVf_UTF8)
#define SvUTF8_off(sv) ((sv)->sv_flags &= ~SVf_UTF8)
#define SvREADONLY_on(sv)  ((sv)->sv_flags |= SVf_READONLY)
#define SvREADONLY_off(sv) ((sv)->sv_flags &= ~SVf_READONLY)
#define SvTEMP_on(sv)  ((sv)->sv_flags |= SVs_TEMP)
#define SvTEMP_off(sv) ((sv)->sv_flags &= ~SVs_TEMP)
#define SvOBJECT_on(sv)  ((sv)->sv_flags |= SVs_OBJECT)
#define SvOBJECT_off(sv) ((sv)->sv_flags &= ~SVs_OBJECT)
#define SvPADTMP_on(sv)  ((sv)->sv_flags |= SVs_PADTMP)
#define SvPADTMP_off(sv) ((sv)->sv_flags &= ~SVs_PADTMP)
#define SvFAKE_on(sv)  ((sv)->sv_flags |= SVf_FAKE)
#define SvFAKE_off(sv) ((sv)->sv_flags &= ~SVf_FAKE)
#define SvAMAGIC_on(sv)  NOOP
#define SvAMAGIC_off(sv) NOOP
#define SvMAGICAL_on(sv)  ((sv)->sv_flags |= SVs_RMG)
#define SvMAGICAL_off(sv) ((sv)->sv_flags &= ~(SVs_GMG|SVs_SMG|SVs_RMG))
#define SvGMAGICAL_on(sv) ((sv)->sv_flags |= SVs_GMG)
#define SvGMAGICAL_off(sv) ((sv)->sv_flags &= ~SVs_GMG)
#define SvSMAGICAL_on(sv) ((sv)->sv_flags |= SVs_SMG)
#define SvSMAGICAL_off(sv) ((sv)->sv_flags &= ~SVs_SMG)
#define SvRMAGICAL_on(sv) ((sv)->sv_flags |= SVs_RMG)
#define SvRMAGICAL_off(sv) ((sv)->sv_flags &= ~SVs_RMG)
#define SvOOK_off(sv) NOOP
#define SvFLAGS_set(sv, f) ((sv)->sv_flags = (f))
#define SvREFCNT_inc(sv) p2xs_refcnt_inc((SV *)(sv))
#define SvREFCNT_inc_simple(sv) SvREFCNT_inc(sv)
#define SvREFCNT_inc_simple_NN(sv) SvREFCNT_inc(sv)
#define SvREFCNT_inc_NN(sv) SvREFCNT_inc(sv)
#define SvREFCNT_inc_void(sv) ((void)SvREFCNT_inc(sv))
#define SvREFCNT_inc_void_NN(sv) ((void)SvREFCNT_inc(sv))
#define SvREFCNT_inc_simple_void(sv) ((void)SvREFCNT_inc(sv))
#define SvREFCNT_inc_simple_void_NN(sv) ((void)SvREFCNT_inc(sv))
#define SvREFCNT_dec(sv) p2xs_refcnt_dec((SV *)(sv))
#define SvREFCNT_dec_NN(sv) p2xs_refcnt_dec((SV *)(sv))
#define SvREFCNT_dec_ret_NULL(sv) (p2xs_refcnt_dec((SV *)(sv)), (SV *)NULL)
#define SvREFCNT_IMMORTAL 1000
#define SvPVX(sv)      ((sv)->pv)
#define SvPVX_const(sv) ((const char *)(sv)->pv)
#define SvPVX_mutable(sv) ((sv)->pv)
#define SvPVXx(sv)     SvPVX(sv)
#define SvPVXtrue(sv)  ((sv)->pv && ((sv)->cur > 1 || ((sv)->cur && *(sv)->pv != '0')))
#define SvCUR(sv)      ((sv)->cur)
#define SvLEN(sv)      ((sv)->len)
#define SvEND(sv)      ((sv)->pv + (sv)->cur)
#define SvIVX(sv)      ((sv)->iv)
#define SvUVX(sv)      ((UV)(sv)->iv)
#define SvNVX(sv)      ((sv)->nv)
#define SvRV(sv)       ((sv)->rv)
#define SvRV_const(sv) ((const SV *)(sv)->rv)
#define SvMAGIC(sv)    ((sv)->magic)
#define SvSTASH(sv)    ((sv)->stash)
#define SvCUR_set(sv, n) ((sv)->cur = (STRLEN)(n))
#define SvLEN_set(sv, n) ((sv)->len = (STRLEN)(n))
#define SvIV_set(sv, v)  ((sv)->iv = (IV)(v))
#define SvUV_set(sv, v)  ((sv)->iv = (IV)(UV)(v))
#define SvNV_set(sv, v)  ((sv)->nv = (NV)(v))
#define SvPV_set(sv, p)  ((sv)->pv = (p))
#define SvRV_set(sv, r)  ((sv)->rv = (r))
#define SvMAGIC_set(sv, m) ((sv)->magic = (m))
#define SvSTASH_set(sv, s) ((sv)->stash = (s))
#define SvREFCNT_set(sv, n) ((sv)->sv_refcnt = (n))
#define SvGROW(sv, n)  p2xs_sv_grow(sv, (STRLEN)(n))
#define SvGROW_mutable(sv, n) SvGROW(sv, n)
#define SvPV_renew(sv, n) ((void)p2xs_sv_grow(sv, (STRLEN)(n)))
#define SvPV_shrink_to_cur(sv) NOOP
#define SvPV_free(sv)  p2xs_sv_pv_free(sv)
#define SvUPGRADE(sv, t) (SvTYPE(sv) >= (t) ? (void)0 : p2xs_sv_upgrade(sv, t))
#define sv_upgrade(sv, t) p2xs_sv_upgrade(sv, t)
#define SvTRUE(sv)     p2xs_sv_true(sv)
#define SvTRUE_nomg(sv) p2xs_sv_true(sv)
#define SvTRUE_NN(sv)  p2xs_sv_true(sv)
#define SvTRUE_nomg_NN(sv) p2xs_sv_true(sv)
#define SvTRUEx(sv)    p2xs_sv_true(sv)
#define SvIV(sv)       p2xs_sv_2iv(sv)
#define SvIV_nomg(sv)  p2xs_sv_2iv(sv)
#define SvIVx(sv)      p2xs_sv_2iv(sv)
#define SvUV(sv)       p2xs_sv_2uv(sv)
#define SvUV_nomg(sv)  p2xs_sv_2uv(sv)
#define SvUVx(sv)      p2xs_sv_2uv(sv)
#define SvNV(sv)       p2xs_sv_2nv(sv)
#define SvNV_nomg(sv)  p2xs_sv_2nv(sv)
#define SvNVx(sv)      p2xs_sv_2nv(sv)
#define SvPV(sv, lp)   p2xs_sv_2pv(sv, &(lp), 0)
#define SvPV_const(sv, lp) ((const char *)p2xs_sv_2pv(sv, &(lp), 0))
#define SvPV_mutable(sv, lp) p2xs_sv_2pv(sv, &(lp), 0)
#define SvPV_nomg(sv, lp) p2xs_sv_2pv(sv, &(lp), 0)
#define SvPV_nomg_const(sv, lp) ((const char *)p2xs_sv_2pv(sv, &(lp), 0))
#define SvPV_flags(sv, lp, f) p2xs_sv_2pv(sv, &(lp), 0)
#define SvPV_flags_const(sv, lp, f) ((const char *)p2xs_sv_2pv(sv, &(lp), 0))
#define SvPV_nolen(sv) p2xs_sv_2pv(sv, NULL, 0)
#define SvPV_nolen_const(sv) ((const char *)p2xs_sv_2pv(sv, NULL, 0))
#define SvPV_nomg_nolen(sv) p2xs_sv_2pv(sv, NULL, 0)
#define SvPVx(sv, lp)  SvPV(sv, lp)
#define SvPVx_nolen(sv) SvPV_nolen(sv)
#define SvPVx_nolen_const(sv) SvPV_nolen_const(sv)
#define SvPVx_const(sv, lp) SvPV_const(sv, lp)
#define SvPV_force(sv, lp) p2xs_sv_2pv(sv, &(lp), 1)
#define SvPV_force_nolen(sv) p2xs_sv_2pv(sv, NULL, 1)
#define SvPV_force_nomg(sv, lp) p2xs_sv_2pv(sv, &(lp), 1)
#define SvPV_force_nomg_nolen(sv) p2xs_sv_2pv(sv, NULL, 1)
#define SvPV_force_flags(sv, lp, f) p2xs_sv_2pv(sv, &(lp), 1)
#define SvPVbyte(sv, lp) p2xs_sv_2pvbyte(sv, &(lp))
#define SvPVbyte_nolen(sv) p2xs_sv_2pvbyte(sv, NULL)
#define SvPVbyte_force(sv, lp) p2xs_sv_2pvbyte(sv, &(lp))
#define SvPVbytex(sv, lp) SvPVbyte(sv, lp)
#define SvPVbyte_nomg(sv, lp) SvPVbyte(sv, lp)
#define SvPVbyte_or_null(sv, lp) (SvOK(sv) ? SvPVbyte(sv, lp) : ((lp) = 0, (char *)NULL))
#define SvPVutf8(sv, lp) p2xs_sv_2pvutf8(sv, &(lp))
#define SvPVutf8_nolen(sv) p2xs_sv_2pvutf8(sv, NULL)
#define SvPVutf8_force(sv, lp) p2xs_sv_2pvutf8(sv, &(lp))
#define SvPVutf8x(sv, lp) SvPVutf8(sv, lp)
#define SvPVutf8_nomg(sv, lp) SvPVutf8(sv, lp)
#define SvPVutf8_or_null(sv, lp) (SvOK(sv) ? SvPVutf8(sv, lp) : ((lp) = 0, (char *)NULL))
#define SvPV_nolen_const_dummy 0
#define SvSetSV(d, s) STMT_START { if ((d) != (s)) sv_setsv(d, s); } STMT_END
#define SvSetSV_nosteal(d, s) SvSetSV(d, s)
#define SvSetMagicSV(d, s) STMT_START { if ((d) != (s)) sv_setsv_mg(d, s); } STMT_END
#define SvSetMagicSV_nosteal(d, s) SvSetMagicSV(d, s)
#define SvSetSV_and(d, s, finally) STMT_START { if ((d) != (s)) { sv_setsv(d, s); finally; } } STMT_END
#define SvGETMAGIC(sv) NOOP
#define SvSETMAGIC(sv) p2xs_sv_wb(sv)
#define SvGETMAGIC_dummy 0
#define SvSHARE(sv) NOOP
#define SvLOCK(sv) NOOP
#define SvUNLOCK(sv) NOOP
#define SvVSTRING_mg(sv) ((MAGIC *)NULL)
#define SvPOK_or_cached_IV(sv) (SvPOK(sv) || SvIOK(sv))
#define SvPOK_nog(sv) SvPOK(sv)
#define SvPOK_nogthink(sv) SvPOK(sv)
#define SvIOK_notUV(sv) (SvIOK(sv) && !SvIsUV(sv))
#define SvIOK_UV(sv) (SvIOK(sv) && SvIsUV(sv))
#define SvUOK(sv) SvIOK_UV(sv)
#define SvIOK_nog(sv) SvIOK(sv)
#define SvNOK_nog(sv) SvNOK(sv)
#define SvPVXx_dummy 0
#define SvLEN_dummy 0
#define SvIV_please(sv) (void)SvIV(sv)
#define SvIV_please_nomg(sv) (void)SvIV(sv)
#define SvNV_please_dummy 0
#define SvSTASH_dummy 0
#define SV_CONST(name) newSVpvs(#name)
#define SV_GMAGIC 2
#define SV_IMMEDIATE_UNREF 1
#define SV_COW_DROP_PV 4
#define SV_NOSTEAL 16
#define SV_CONST_RETURN 32
#define SV_SMAGIC 128
#define SV_HAS_TRAILING_NUL 256
#define SV_COW_SHARED_HASH_KEYS 512
#define SV_COW_OTHER_PVS 1024
#define SV_UTF8_NO_ENCODING 2048
#define SV_UNDEF_RETURNS_NULL 4096
#define SV_FORCE_UTF8_UPGRADE 8192
#define SV_SKIP_OVERLOAD 16384
#define SV_CATBYTES 32768
#define SV_CATUTF8 65536
#define SV_DO_COW_SVSETSV 0
#define SV_NOSTEAL_dummy 0

/* immortals */
extern SV p2xs_sv_undef_s, p2xs_sv_yes_s, p2xs_sv_no_s, p2xs_sv_zero_s, p2xs_sv_placeholder_s;
#define PL_sv_undef p2xs_sv_undef_s
#define PL_sv_yes   p2xs_sv_yes_s
#define PL_sv_no    p2xs_sv_no_s
#define PL_sv_zero  p2xs_sv_zero_s
#define PL_sv_placeholder p2xs_sv_placeholder_s
extern STRLEN p2xs_na;
#define PL_na p2xs_na
#define PL_Sv p2xs_PL_Sv
extern SV *p2xs_PL_Sv;
#define PL_Xpv ((char *)NULL)

/* creating SVs */
#define newSV(len)          p2xs_newSV((STRLEN)(len))
#define newSV_type(t)       p2xs_newSV_type(t)
#define newSV_type_mortal(t) sv_2mortal(p2xs_newSV_type(t))
#define newSViv(i)          p2xs_newSViv((IV)(i))
#define newSVuv(u)          p2xs_newSVuv((UV)(u))
#define newSVnv(n)          p2xs_newSVnv((NV)(n))
#define newSVbool(b)        p2xs_newSVsv((b) ? &PL_sv_yes : &PL_sv_no)
#define newSV_true()        p2xs_newSVsv(&PL_sv_yes)
#define newSV_false()       p2xs_newSVsv(&PL_sv_no)
#define newSVpv(s, len)     p2xs_newSVpvn(s, (len) ? (STRLEN)(len) : ((s) ? strlen(s) : 0), (s) == NULL)
#define newSVpvn(s, len)    p2xs_newSVpvn(s, (STRLEN)(len), (s) == NULL)
#define newSVpvs(s)         p2xs_newSVpvn("" s "", sizeof(s) - 1, 0)
#define newSVpvn_flags(s, len, f) p2xs_newSVpvn_flags(s, (STRLEN)(len), (U32)(f))
#define newSVpvs_flags(s, f) p2xs_newSVpvn_flags("" s "", sizeof(s) - 1, (U32)(f))
#define newSVpv_share(s, h) newSVpv(s, 0)
#define newSVpvn_share(s, l, h) p2xs_newSVpvn_flags(s, (STRLEN)((l) < 0 ? -(l) : (l)), (l) < 0 ? SVf_UTF8 : 0)
#define newSVpvs_share(s)   newSVpvs(s)
#define newSVpvn_utf8(s, l, u) p2xs_newSVpvn_flags(s, (STRLEN)(l), (u) ? SVf_UTF8 : 0)
#define newSVhek(h)         p2xs_newSVpvn((h)->key, (h)->len, 0)
#define newSVsv(sv)         p2xs_newSVsv(sv)
#define newSVsv_nomg(sv)    p2xs_newSVsv(sv)
#define newSVsv_flags(sv, f) p2xs_newSVsv(sv)
#define newSVpvf            p2xs_newSVpvf
#define newSVpvf_nocontext  p2xs_newSVpvf
#define vnewSVpvf(f, a)     p2xs_vnewSVpvf(f, a)
#define newRV(sv)           p2xs_newRV((SV *)(sv), 1)
#define newRV_inc(sv)       p2xs_newRV((SV *)(sv), 1)
#define newRV_noinc(sv)     p2xs_newRV((SV *)(sv), 0)
#define newSVrv(rv, cls)    p2xs_newSVrv(rv, cls)
#define newSVsv_mortal_dummy 0
#define newSVavdefelem_dummy 0
#define sv_newmortal()      sv_2mortal(p2xs_newSV(0))
#define sv_2mortal(sv)      p2xs_sv_2mortal((SV *)(sv))
#define sv_mortalcopy(sv)   sv_2mortal(p2xs_newSVsv(sv))
#define sv_mortalcopy_flags(sv, f) sv_mortalcopy(sv)
#define sv_free(sv)         p2xs_refcnt_dec((SV *)(sv))
#define sv_free2(sv, r)     p2xs_refcnt_dec((SV *)(sv))
#define sv_newref(sv)       p2xs_refcnt_inc((SV *)(sv))
#define sv_clear(sv)        p2xs_sv_clear(sv)
#define sv_dump(sv)         p2xs_sv_dump(sv)
#define sv_dump_depth(sv, d) p2xs_sv_dump(sv)
#define newSVsv_dummy 0
#define new_version(v)      p2xs_newSVsv(v)
#define upg_version(sv, q)  (sv)
#define vcmp(a, b)          sv_cmp(a, b)

/* setting */
#define sv_setiv(sv, i)     p2xs_sv_setiv(sv, (IV)(i))
#define sv_setiv_mg(sv, i)  p2xs_sv_setiv(sv, (IV)(i))
#define sv_setuv(sv, u)     p2xs_sv_setuv(sv, (UV)(u))
#define sv_setuv_mg(sv, u)  p2xs_sv_setuv(sv, (UV)(u))
#define sv_setnv(sv, n)     p2xs_sv_setnv(sv, (NV)(n))
#define sv_setnv_mg(sv, n)  p2xs_sv_setnv(sv, (NV)(n))
#define sv_setbool(sv, b)   p2xs_sv_setsv(sv, (b) ? &PL_sv_yes : &PL_sv_no)
#define sv_setbool_mg(sv, b) sv_setbool(sv, b)
#define sv_set_true(sv)     sv_setbool(sv, 1)
#define sv_set_false(sv)    sv_setbool(sv, 0)
#define sv_set_bool(sv, b)  sv_setbool(sv, b)
#define sv_setpv(sv, s)     p2xs_sv_setpvn(sv, s, (s) ? strlen(s) : 0, (s) == NULL)
#define sv_setpv_mg(sv, s)  sv_setpv(sv, s)
#define sv_setpvn(sv, s, l) p2xs_sv_setpvn(sv, s, (STRLEN)(l), (s) == NULL)
#define sv_setpvn_mg(sv, s, l) sv_setpvn(sv, s, l)
#define sv_setpvn_fresh(sv, s, l) sv_setpvn(sv, s, l)
#define sv_setpvs(sv, s)    p2xs_sv_setpvn(sv, "" s "", sizeof(s) - 1, 0)
#define sv_setpvs_mg(sv, s) sv_setpvs(sv, s)
#define sv_setpv_bufsize(sv, cur, len) p2xs_sv_setpv_bufsize(sv, (STRLEN)(cur), (STRLEN)(len))
#define sv_usepvn(sv, p, l) p2xs_sv_usepvn(sv, p, (STRLEN)(l))
#define sv_usepvn_mg(sv, p, l) p2xs_sv_usepvn(sv, p, (STRLEN)(l))
#define sv_usepvn_flags(sv, p, l, f) p2xs_sv_usepvn(sv, p, (STRLEN)(l))
#define sv_setsv(d, s)      p2xs_sv_setsv(d, s)
#define sv_setsv_mg(d, s)   p2xs_sv_setsv(d, s)
#define sv_setsv_nomg(d, s) p2xs_sv_setsv(d, s)
#define sv_setsv_flags(d, s, f) p2xs_sv_setsv(d, s)
#define sv_setpvf           p2xs_sv_setpvf
#define sv_setpvf_mg        p2xs_sv_setpvf
#define sv_setpvf_nocontext p2xs_sv_setpvf
#define sv_setpvf_mg_nocontext p2xs_sv_setpvf
#define sv_vsetpvf(sv, f, a) p2xs_sv_vsetpvf(sv, f, a)
#define sv_vsetpvfn(sv, f, l, a, s, n, t) p2xs_sv_vsetpvf(sv, f, a)
#define sv_setref_pv(rv, cls, p) p2xs_sv_setref_pv(rv, cls, (void *)(p))
#define sv_setref_iv(rv, cls, i) p2xs_sv_setref_iv(rv, cls, (IV)(i))
#define sv_setref_uv(rv, cls, u) p2xs_sv_setref_iv(rv, cls, (IV)(u))
#define sv_setref_nv(rv, cls, n) p2xs_sv_setref_nv(rv, cls, (NV)(n))
#define sv_setref_pvn(rv, cls, p, n) p2xs_sv_setref_pvn(rv, cls, p, (STRLEN)(n))
#define sv_setrv_noinc(sv, r) p2xs_sv_setrv(sv, (SV *)(r), 0)
#define sv_setrv_inc(sv, r) p2xs_sv_setrv(sv, (SV *)(r), 1)
#define sv_setrv_noinc_mg(sv, r) sv_setrv_noinc(sv, r)
#define sv_setrv_inc_mg(sv, r) sv_setrv_inc(sv, r)
#define sv_set_undef(sv)    p2xs_sv_set_undef(sv)
#define sv_setsv_undef_dummy 0
#define sv_unref(sv)        p2xs_sv_set_undef(sv)
#define sv_unref_flags(sv, f) p2xs_sv_set_undef(sv)
#define sv_copypv(d, s)     p2xs_sv_copypv(d, s)
#define sv_copypv_nomg(d, s) p2xs_sv_copypv(d, s)
#define sv_copypv_flags(d, s, f) p2xs_sv_copypv(d, s)
#define sv_catpv(sv, s)     p2xs_sv_catpvn(sv, s, strlen(s), 0)
#define sv_catpv_mg(sv, s)  sv_catpv(sv, s)
#define sv_catpvn(sv, s, l) p2xs_sv_catpvn(sv, s, (STRLEN)(l), 0)
#define sv_catpvn_mg(sv, s, l) sv_catpvn(sv, s, l)
#define sv_catpvn_nomg(sv, s, l) sv_catpvn(sv, s, l)
#define sv_catpvn_flags(sv, s, l, f) p2xs_sv_catpvn(sv, s, (STRLEN)(l), (int)(f))
#define sv_catpvs(sv, s)    p2xs_sv_catpvn(sv, "" s "", sizeof(s) - 1, 0)
#define sv_catpvs_mg(sv, s) sv_catpvs(sv, s)
#define sv_catpvs_nomg(sv, s) sv_catpvs(sv, s)
#define sv_catpvs_flags(sv, s, f) sv_catpvn_flags(sv, "" s "", sizeof(s) - 1, f)
#define sv_catpv_flags(sv, s, f) sv_catpvn_flags(sv, s, strlen(s), f)
#define sv_catpv_nomg(sv, s) sv_catpv(sv, s)
#define sv_catsv(d, s)      p2xs_sv_catsv(d, s)
#define sv_catsv_mg(d, s)   p2xs_sv_catsv(d, s)
#define sv_catsv_nomg(d, s) p2xs_sv_catsv(d, s)
#define sv_catsv_flags(d, s, f) p2xs_sv_catsv(d, s)
#define sv_catpvf           p2xs_sv_catpvf
#define sv_catpvf_mg        p2xs_sv_catpvf
#define sv_catpvf_nocontext p2xs_sv_catpvf
#define sv_catpvf_mg_nocontext p2xs_sv_catpvf
#define sv_vcatpvf(sv, f, a) p2xs_sv_vcatpvf(sv, f, a)
#define sv_vcatpvfn(sv, f, l, a, s, n, t) p2xs_sv_vcatpvf(sv, f, a)
#define sv_vcatpvfn_flags(sv, f, l, a, s, n, t, fl) p2xs_sv_vcatpvf(sv, f, a)
#define sv_insert(sv, o, l, s, n) p2xs_sv_insert(sv, (STRLEN)(o), (STRLEN)(l), s, (STRLEN)(n))
#define sv_insert_flags(sv, o, l, s, n, f) sv_insert(sv, o, l, s, n)
#define sv_chop(sv, p)      p2xs_sv_chop(sv, p)
#define sv_inc(sv)          p2xs_sv_setnv_or_iv(sv, 1)
#define sv_dec(sv)          p2xs_sv_setnv_or_iv(sv, -1)
#define sv_inc_nomg(sv)     sv_inc(sv)
#define sv_dec_nomg(sv)     sv_dec(sv)
#define sv_replace(d, s)    (p2xs_sv_setsv(d, s), p2xs_refcnt_dec(s))
#define sv_force_normal(sv) NOOP
#define sv_force_normal_flags(sv, f) NOOP
#define sv_taint(sv)        NOOP
#define sv_untaint(sv)      NOOP
#define sv_tainted(sv)      0
#define sv_get_backrefs(sv) ((SV *)NULL)
#define sv_rvweaken(sv)     (sv)
#define sv_rvunweaken(sv)   (sv)
#define sv_nosharing(sv)    NOOP

/* reading, comparing */
#define sv_2iv(sv)          p2xs_sv_2iv(sv)
#define sv_2iv_flags(sv, f) p2xs_sv_2iv(sv)
#define sv_2uv(sv)          p2xs_sv_2uv(sv)
#define sv_2uv_flags(sv, f) p2xs_sv_2uv(sv)
#define sv_2nv(sv)          p2xs_sv_2nv(sv)
#define sv_2nv_flags(sv, f) p2xs_sv_2nv(sv)
#define sv_2pv(sv, lp)      p2xs_sv_2pv(sv, lp, 0)
#define sv_2pv_flags(sv, lp, f) p2xs_sv_2pv(sv, lp, 0)
#define sv_2pv_nolen(sv)    p2xs_sv_2pv(sv, NULL, 0)
#define sv_2pvbyte(sv, lp)  p2xs_sv_2pvbyte(sv, lp)
#define sv_2pvbyte_flags(sv, lp, f) p2xs_sv_2pvbyte(sv, lp)
#define sv_2pvbyte_nolen(sv) p2xs_sv_2pvbyte(sv, NULL)
#define sv_2pvutf8(sv, lp)  p2xs_sv_2pvutf8(sv, lp)
#define sv_2pvutf8_flags(sv, lp, f) p2xs_sv_2pvutf8(sv, lp)
#define sv_2pvutf8_nolen(sv) p2xs_sv_2pvutf8(sv, NULL)
#define sv_pvn_force(sv, lp) p2xs_sv_2pv(sv, lp, 1)
#define sv_pvn_force_flags(sv, lp, f) p2xs_sv_2pv(sv, lp, 1)
#define sv_pv(sv)           p2xs_sv_2pv(sv, NULL, 0)
#define sv_pvbyte(sv)       p2xs_sv_2pvbyte(sv, NULL)
#define sv_pvutf8(sv)       p2xs_sv_2pvutf8(sv, NULL)
#define sv_pvn(sv, lp)      p2xs_sv_2pv(sv, lp, 0)
#define sv_2bool(sv)        p2xs_sv_true(sv)
#define sv_2bool_flags(sv, f) p2xs_sv_true(sv)
#define sv_true(sv)         p2xs_sv_true(sv)
#define sv_2cv(sv, st, gv, lref) p2xs_sv_2cv(sv)
#define sv_2io(sv)          p2xs_sv_2io(sv)
#define sv_2num(sv)         (sv)
#define sv_len(sv)          p2xs_sv_len(sv)
#define sv_len_utf8(sv)     p2xs_sv_len_utf8(sv)
#define sv_len_utf8_nomg(sv) p2xs_sv_len_utf8(sv)
#define sv_cmp(a, b)        p2xs_sv_cmp(a, b)
#define sv_cmp_flags(a, b, f) p2xs_sv_cmp(a, b)
#define sv_cmp_locale(a, b) p2xs_sv_cmp(a, b)
#define sv_eq(a, b)         (p2xs_sv_cmp(a, b) == 0)
#define sv_eq_flags(a, b, f) (p2xs_sv_cmp(a, b) == 0)
#define sv_streq(a, b)      (p2xs_sv_cmp(a, b) == 0)
#define sv_streq_flags(a, b, f) (p2xs_sv_cmp(a, b) == 0)
#define sv_numeq(a, b)      (SvNV(a) == SvNV(b))
#define sv_numeq_flags(a, b, f) sv_numeq(a, b)
#define sv_reftype(sv, ob)  p2xs_sv_reftype(sv, ob)
#define sv_ref(d, sv, ob)   p2xs_sv_ref(d, sv, ob)
#define sv_isobject(sv)     p2xs_sv_isobject(sv)
#define sv_isa(sv, n)       p2xs_sv_isa(sv, n)
#define sv_isa_sv(sv, n)    p2xs_sv_isa(sv, SvPV_nolen(n))
#define sv_derived_from(sv, n) p2xs_sv_derived_from(sv, n)
#define sv_derived_from_pv(sv, n, f) p2xs_sv_derived_from(sv, n)
#define sv_derived_from_pvn(sv, n, l, f) p2xs_sv_derived_from(sv, n)
#define sv_derived_from_sv(sv, n, f) p2xs_sv_derived_from(sv, SvPV_nolen(n))
#define sv_does(sv, n)      p2xs_sv_derived_from(sv, n)
#define sv_does_pv(sv, n, f) p2xs_sv_derived_from(sv, n)
#define sv_does_sv(sv, n, f) p2xs_sv_derived_from(sv, SvPV_nolen(n))
#define sv_bless(rv, stash) p2xs_sv_bless(rv, stash)
#define sv_utf8_upgrade(sv) p2xs_sv_utf8_upgrade(sv)
#define sv_utf8_upgrade_nomg(sv) p2xs_sv_utf8_upgrade(sv)
#define sv_utf8_upgrade_flags(sv, f) p2xs_sv_utf8_upgrade(sv)
#define sv_utf8_upgrade_flags_grow(sv, f, g) p2xs_sv_utf8_upgrade(sv)
#define sv_utf8_downgrade(sv, ok) p2xs_sv_utf8_downgrade(sv, ok)
#define sv_utf8_downgrade_nomg(sv, ok) p2xs_sv_utf8_downgrade(sv, ok)
#define sv_utf8_downgrade_flags(sv, ok, f) p2xs_sv_utf8_downgrade(sv, ok)
#define sv_utf8_decode(sv)  p2xs_sv_utf8_decode(sv)
#define sv_utf8_encode(sv)  p2xs_sv_utf8_encode(sv)
#define sv_recode_to_utf8(sv, e) ((char *)NULL)
#define SvUTF8_on_dummy 0
#define looks_like_number(sv) p2xs_looks_like_number(sv)
#define grok_number(s, l, v) p2xs_grok_number(s, (STRLEN)(l), v)
#define grok_number_flags(s, l, v, f) p2xs_grok_number(s, (STRLEN)(l), v)
#define grok_atoUV(s, v, e) p2xs_grok_atoUV(s, v, e)
#define my_atof(s)          strtod(s, NULL)
#define my_atof2(s, v)      (*(v) = strtod(s, (char **)0), (char *)(s) + strlen(s))
#define my_strtod(s, e)     strtod(s, e)
#define Atof(s)             strtod(s, NULL)
#define Atol(s)             atol(s)
#define Strtol(s, e, b)     strtol(s, e, b)
#define Strtoul(s, e, b)    strtoul(s, e, b)
#define IS_NUMBER_IN_UV     0x01
#define IS_NUMBER_GREATER_THAN_UV_MAX 0x02
#define IS_NUMBER_NOT_INT   0x04
#define IS_NUMBER_NEG       0x08
#define IS_NUMBER_INFINITY  0x10
#define IS_NUMBER_NAN       0x20
#define IS_NUMBER_TRAILING  0x40
#define PERL_SCAN_ALLOW_UNDERSCORES 0x01
#define PERL_SCAN_DISALLOW_PREFIX 0x02
#define PERL_SCAN_SILENT_ILLDIGIT 0x08
#define PERL_SCAN_GREATER_THAN_UV_MAX 0x04
#define grok_hex(s, l, f, r) p2xs_grok_base(s, l, f, r, 16)
#define grok_oct(s, l, f, r) p2xs_grok_base(s, l, f, r, 8)
#define grok_bin(s, l, f, r) p2xs_grok_base(s, l, f, r, 2)
#define scan_hex(s, l, r)   p2xs_scan_base(s, l, r, 16)
#define scan_oct(s, l, r)   p2xs_scan_base(s, l, r, 8)
#define scan_bin(s, l, r)   p2xs_scan_base(s, l, r, 2)
#define SvIV_nomg_dummy 0

/* ---- magic ---- */
struct p2xs_mgvtbl {
  int (*svt_get)(PerlInterpreter *, SV *, MAGIC *);
  int (*svt_set)(PerlInterpreter *, SV *, MAGIC *);
  U32 (*svt_len)(PerlInterpreter *, SV *, MAGIC *);
  int (*svt_clear)(PerlInterpreter *, SV *, MAGIC *);
  int (*svt_free)(PerlInterpreter *, SV *, MAGIC *);
  int (*svt_copy)(PerlInterpreter *, SV *, MAGIC *, SV *, const char *, I32);
  int (*svt_dup)(PerlInterpreter *, MAGIC *, CLONE_PARAMS *);
  int (*svt_local)(PerlInterpreter *, SV *, MAGIC *);
};
struct p2xs_magic {
  MAGIC *mg_moremagic;
  MGVTBL *mg_virtual;
  U16 mg_private;
  char mg_type;
  U8 mg_flags;
  SSize_t mg_len;
  SV *mg_obj;
  char *mg_ptr;
};
struct p2xs_clone_params { AV *stashes; UV flags; PerlInterpreter *proto_perl; PerlInterpreter *new_perl; AV *unreferenced; };
#define MGf_TAINTEDDIR 1
#define MGf_MINMATCH   1
#define MGf_REQUIRE_GV 1
#define MGf_REFCOUNTED 2
#define MGf_GSKIP      4
#define MGf_COPY       8
#define MGf_DUP        0x10
#define MGf_LOCAL      0x20
#define MGf_BYTES      0x40
#define MGf_PERSIST    0x80
#define PERL_MAGIC_sv '\0'
#define PERL_MAGIC_arylen '#'
#define PERL_MAGIC_rhash '%'
#define PERL_MAGIC_debugvar '*'
#define PERL_MAGIC_pos '.'
#define PERL_MAGIC_symtab ':'
#define PERL_MAGIC_backref '<'
#define PERL_MAGIC_arylen_p '@'
#define PERL_MAGIC_bm 'B'
#define PERL_MAGIC_overload_table 'c'
#define PERL_MAGIC_regdata 'D'
#define PERL_MAGIC_regdatum 'd'
#define PERL_MAGIC_env 'E'
#define PERL_MAGIC_envelem 'e'
#define PERL_MAGIC_fm 'f'
#define PERL_MAGIC_regex_global 'g'
#define PERL_MAGIC_hints 'H'
#define PERL_MAGIC_hintselem 'h'
#define PERL_MAGIC_isa 'I'
#define PERL_MAGIC_isaelem 'i'
#define PERL_MAGIC_nkeys 'k'
#define PERL_MAGIC_dbfile 'L'
#define PERL_MAGIC_dbline 'l'
#define PERL_MAGIC_shared 'N'
#define PERL_MAGIC_shared_scalar 'n'
#define PERL_MAGIC_collxfrm 'o'
#define PERL_MAGIC_tied 'P'
#define PERL_MAGIC_tiedelem 'p'
#define PERL_MAGIC_tiedscalar 'q'
#define PERL_MAGIC_qr 'r'
#define PERL_MAGIC_sig 'S'
#define PERL_MAGIC_sigelem 's'
#define PERL_MAGIC_taint 't'
#define PERL_MAGIC_uvar 'U'
#define PERL_MAGIC_uvar_elem 'u'
#define PERL_MAGIC_vstring 'V'
#define PERL_MAGIC_vec 'v'
#define PERL_MAGIC_utf8 'w'
#define PERL_MAGIC_substr 'x'
#define PERL_MAGIC_nonelem 'Y'
#define PERL_MAGIC_defelem 'y'
#define PERL_MAGIC_lvref '\\'
#define PERL_MAGIC_checkcall ']'
#define PERL_MAGIC_ext '~'
#define PERL_MAGIC_READONLY_ACCEPTABLE 0
#define sv_magicext(sv, obj, how, vtbl, name, namlen) p2xs_sv_magicext(sv, obj, how, vtbl, name, (I32)(namlen))
#define sv_magic(sv, obj, how, name, namlen) ((void)p2xs_sv_magicext(sv, obj, how, NULL, name, (I32)(namlen)))
#define sv_unmagic(sv, type) p2xs_sv_unmagic(sv, type, NULL)
#define sv_unmagicext(sv, type, vtbl) p2xs_sv_unmagic(sv, type, vtbl)
#define mg_find(sv, type)   p2xs_mg_findext(sv, type, NULL, 0)
#define mg_findext(sv, type, vtbl) p2xs_mg_findext(sv, type, vtbl, 1)
#define mg_magical(sv)      NOOP
#define mg_get(sv)          0
#define mg_set(sv)          (p2xs_sv_wb(sv), 0)
#define mg_free(sv)         p2xs_sv_unmagic(sv, 0, (MGVTBL *)-1)
#define mg_size(sv)         0
#define mg_length(sv)       ((U32)SvCUR(sv))
#define mg_copy(sv, nsv, k, kl) 0
#define SvTIED_obj(sv, mg)  ((sv))
#define SvTIED_mg(sv, how)  ((MAGIC *)NULL)
#define SvMAGIC_dummy 0

/* ---- the stacks ---- */
extern SV **PL_stack_base, **PL_stack_sp, **PL_stack_max;
extern I32 *PL_markstack, *PL_markstack_ptr, *PL_markstack_max;
extern SV **PL_tmps_stack;
extern SSize_t PL_tmps_ix, PL_tmps_floor, PL_tmps_max;
extern U32 PL_p2xs_gimme;
#define dSP       SV **sp = PL_stack_sp
#define djSP      dSP
#define dMARK     SV **mark = PL_stack_base + POPMARK
#define dORIGMARK const I32 origmark = (I32)(mark - PL_stack_base)
#define ORIGMARK  (PL_stack_base + origmark)
#define dAX       const I32 ax = (I32)(MARK - PL_stack_base + 1)
#define dAXMARK   I32 ax = POPMARK; SV **mark = PL_stack_base + ax++
#define dITEMS    I32 items = (I32)(SP - MARK)
#define dXSARGS   dSP; dAXMARK; dITEMS
#define dXSI32    I32 ix = XSANY.any_i32
#define dXSFUNCTION(ret) ret (*XSFUNCTION)
#define dXSTARG   SV * const targ = sv_newmortal()
#define dTARGET   SV * targ = sv_newmortal()
#define dTARG     SV *targ
#define dXSBOOTARGSXSAPIVERCHK  dXSARGS
#define dXSBOOTARGSAPIVERCHK    dXSARGS
#define dXSBOOTARGSNOVERCHK     dXSARGS
#define dUNDERBAR dNOOP
#define UNDERBAR  DEFSV
#define TARG      targ
#define SP        sp
#define MARK      mark
#define ST(off)   PL_stack_base[ax + (off)]
#define POPMARK   (*PL_markstack_ptr--)
#define TOPMARK   (*PL_markstack_ptr)
#define INCMARK   (++PL_markstack_ptr)
#define PUSHMARK(p) STMT_START { if (UNLIKELY(++PL_markstack_ptr == PL_markstack_max)) p2xs_markstack_grow(); \
                                 *PL_markstack_ptr = (I32)((p) - PL_stack_base); } STMT_END
#define PUTBACK   PL_stack_sp = sp
#define SPAGAIN   sp = PL_stack_sp
#define SPAGAIN_dummy 0
#define MSPAGAIN  STMT_START { sp = PL_stack_sp; mark = ORIGMARK; } STMT_END
#define EXTEND(p, n) STMT_START { if (UNLIKELY(PL_stack_max - (p) < (SSize_t)(n))) { \
                                  sp = p2xs_stack_grow(sp, p, (SSize_t)(n)); PERL_UNUSED_VAR(sp); } } STMT_END
#define MEXTEND(p, n) STMT_START { if (UNLIKELY(PL_stack_max - (p) < (SSize_t)(n))) { \
                                   const SSize_t markoff = mark - PL_stack_base; \
                                   sp = p2xs_stack_grow(sp, p, (SSize_t)(n)); mark = PL_stack_base + markoff; } } STMT_END
#define PUSHs(s)  (*++sp = (s))
#define XPUSHs(s) STMT_START { EXTEND(sp, 1); *++sp = (s); } STMT_END
#define PUSHTARG  STMT_START { SvSETMAGIC(TARG); PUSHs(TARG); } STMT_END
#define XPUSHTARG STMT_START { SvSETMAGIC(TARG); XPUSHs(TARG); } STMT_END
#define TARGi(i, t)  sv_setiv(TARG, i)
#define TARGu(u, t)  sv_setuv(TARG, u)
#define TARGn(n, t)  sv_setnv(TARG, n)
#define PUSHi(i)  STMT_START { sv_setiv(TARG, (IV)(i)); PUSHs(TARG); } STMT_END
#define PUSHu(u)  STMT_START { sv_setuv(TARG, (UV)(u)); PUSHs(TARG); } STMT_END
#define PUSHn(n)  STMT_START { sv_setnv(TARG, (NV)(n)); PUSHs(TARG); } STMT_END
#define PUSHp(p, l) STMT_START { sv_setpvn(TARG, p, l); PUSHs(TARG); } STMT_END
#define PUSHpvs(s) PUSHp("" s "", sizeof(s) - 1)
#define XPUSHi(i) STMT_START { sv_setiv(TARG, (IV)(i)); XPUSHs(TARG); } STMT_END
#define XPUSHu(u) STMT_START { sv_setuv(TARG, (UV)(u)); XPUSHs(TARG); } STMT_END
#define XPUSHn(n) STMT_START { sv_setnv(TARG, (NV)(n)); XPUSHs(TARG); } STMT_END
#define XPUSHp(p, l) STMT_START { sv_setpvn(TARG, p, l); XPUSHs(TARG); } STMT_END
#define XPUSHpvs(s) XPUSHp("" s "", sizeof(s) - 1)
#define XPUSHundef STMT_START { EXTEND(sp, 1); *++sp = &PL_sv_undef; } STMT_END
#define PUSHundef_dummy 0
#define mPUSHs(s) PUSHs(sv_2mortal(s))
#define mPUSHi(i) PUSHs(sv_2mortal(newSViv(i)))
#define mPUSHu(u) PUSHs(sv_2mortal(newSVuv(u)))
#define mPUSHn(n) PUSHs(sv_2mortal(newSVnv(n)))
#define mPUSHp(p, l) PUSHs(sv_2mortal(newSVpvn(p, l)))
#define mPUSHpvs(s) PUSHs(sv_2mortal(newSVpvs(s)))
#define mXPUSHs(s) XPUSHs(sv_2mortal(s))
#define mXPUSHi(i) STMT_START { EXTEND(sp, 1); mPUSHi(i); } STMT_END
#define mXPUSHu(u) STMT_START { EXTEND(sp, 1); mPUSHu(u); } STMT_END
#define mXPUSHn(n) STMT_START { EXTEND(sp, 1); mPUSHn(n); } STMT_END
#define mXPUSHp(p, l) STMT_START { EXTEND(sp, 1); mPUSHp(p, l); } STMT_END
#define mXPUSHpvs(s) STMT_START { EXTEND(sp, 1); mPUSHpvs(s); } STMT_END
#define POPs      (*sp--)
#define POPp      SvPV_nolen(POPs)
#define POPpx     SvPV_nolen(POPs)
#define POPpconstx SvPV_nolen_const(POPs)
#define POPpbytex SvPVbyte_nolen(POPs)
#define POPn      SvNV(POPs)
#define POPi      ((IV)SvIV(POPs))
#define POPu      ((UV)SvUV(POPs))
#define POPl      ((long)SvIV(POPs))
#define POPul     ((unsigned long)SvIV(POPs))
#define TOPs      (*sp)
#define TOPm1s    (*(sp-1))
#define TOPp1s    (*(sp+1))
#define TOPp      SvPV_nolen(TOPs)
#define TOPn      SvNV(TOPs)
#define TOPi      ((IV)SvIV(TOPs))
#define TOPu      ((UV)SvUV(TOPs))
#define SETs(s)   (*sp = (s))
#define SETTARG   STMT_START { SvSETMAGIC(TARG); SETs(TARG); } STMT_END
#define SETi(i)   STMT_START { sv_setiv(TARG, (IV)(i)); SETs(TARG); } STMT_END
#define SETn(n)   STMT_START { sv_setnv(TARG, (NV)(n)); SETs(TARG); } STMT_END
#define SETu(u)   STMT_START { sv_setuv(TARG, (UV)(u)); SETs(TARG); } STMT_END
#define SETp(p, l) STMT_START { sv_setpvn(TARG, p, l); SETs(TARG); } STMT_END
#define XSprePUSH (sp = PL_stack_base + ax - 1)
#define XSRETURN(off) STMT_START { const IV tmpXSoff = (off); PL_stack_sp = PL_stack_base + ax + (tmpXSoff - 1); return; } STMT_END
#define XSRETURN_EMPTY XSRETURN(0)
#define XSRETURN_UNDEF STMT_START { ST(0) = &PL_sv_undef; XSRETURN(1); } STMT_END
#define XSRETURN_YES   STMT_START { ST(0) = &PL_sv_yes; XSRETURN(1); } STMT_END
#define XSRETURN_NO    STMT_START { ST(0) = &PL_sv_no; XSRETURN(1); } STMT_END
#define XSRETURN_IV(v) STMT_START { ST(0) = sv_2mortal(newSViv(v)); XSRETURN(1); } STMT_END
#define XSRETURN_UV(v) STMT_START { ST(0) = sv_2mortal(newSVuv(v)); XSRETURN(1); } STMT_END
#define XSRETURN_NV(v) STMT_START { ST(0) = sv_2mortal(newSVnv(v)); XSRETURN(1); } STMT_END
#define XSRETURN_PV(v) STMT_START { ST(0) = sv_2mortal(newSVpv(v, 0)); XSRETURN(1); } STMT_END
#define XSRETURN_PVN(v, n) STMT_START { ST(0) = sv_2mortal(newSVpvn(v, n)); XSRETURN(1); } STMT_END
#define XSRETURN_BOOL(v) STMT_START { ST(0) = (v) ? &PL_sv_yes : &PL_sv_no; XSRETURN(1); } STMT_END
#define XST_mIV(i, v)  (ST(i) = sv_2mortal(newSViv(v)))
#define XST_mUV(i, v)  (ST(i) = sv_2mortal(newSVuv(v)))
#define XST_mNV(i, v)  (ST(i) = sv_2mortal(newSVnv(v)))
#define XST_mPV(i, v)  (ST(i) = sv_2mortal(newSVpv(v, 0)))
#define XST_mPVN(i, v, n) (ST(i) = newSVpvn_flags(v, n, SVs_TEMP))
#define XST_mNO(i)     (ST(i) = &PL_sv_no)
#define XST_mYES(i)    (ST(i) = &PL_sv_yes)
#define XST_mUNDEF(i)  (ST(i) = &PL_sv_undef)
#define XSANY          (cv->any)
#define XSINTERFACE_FUNC(ret, cv, f) ((ret)XSANY.any_dptr)
#define XSINTERFACE_FUNC_SET(cv, f) (CvXSUBANY(cv).any_dptr = (void (*)(void *))(f))
#define XSINTERFACE_CVT(ret, name) ret (*name)()
#define XSINTERFACE_CVT_ANON(ret) ret (*)()
#define XS_VERSION_BOOTCHECK NOOP
#define XS_APIVERSION_BOOTCHECK NOOP
#define XS_BOTHVERSION_SETXSUBFN_POPMARK_BOOTCHECK NOOP
#define XS_SETXSUBFN_POPMARK NOOP
#define Perl_xs_boot_epilog(...) P2XS_APPLY(P2XS_Perl_xs_boot_epilog, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_xs_boot_epilog(ax) ((void)(ax))
#define xs_boot_epilog(ax) ((void)(ax))
#define Perl_xs_handshake(...) ((I32)0)
#define XS_EXTERNAL(name) EXTERN_C P2XS_EXPORT void name(pTHX_ CV *cv PERL_UNUSED_DECL)
#define XS_INTERNAL(name) static void name(pTHX_ CV *cv PERL_UNUSED_DECL)
#define XSPROTO(name)     void name(pTHX_ CV *cv PERL_UNUSED_DECL)
#define XS(name)          XS_EXTERNAL(name)
#define XS_EUPXS(name)    XS_EXTERNAL(name)
#define GIMME_V   ((U8)PL_p2xs_gimme)
#define GIMME     (GIMME_V == G_LIST ? G_LIST : G_SCALAR)
#define G_WANT    3
#define G_VOID    1
#define G_SCALAR  2
#define G_LIST    3
#define G_ARRAY   G_LIST
#define G_DISCARD 0x4
#define G_EVAL    0x8
#define G_NOARGS  0x10
#define G_KEEPERR 0x20
#define G_METHOD  0x80
#define G_METHOD_NAMED 0x100
#define G_RETHROW 0x2000
#define G_WRITING_TO_STDERR 0x1000
#define G_UNDEF_FILL 0x400
#define G_WARN_OFF 0
#define G_WARN_ON 1
#define G_WARN_ALL_ON 2
#define G_WARN_ALL_OFF 4
#define G_WARN_ALL_MASK 6
#define G_WARN_ONCE 8
#define G_RE_REPARSING 0x800
#define EVAL_INEVAL 1
#define EVAL_WARNONLY 2
#define EVAL_KEEPERR 4
#define EVAL_INREQUIRE 8
#define ENTER     p2xs_enter()
#define LEAVE     p2xs_leave()
#define ENTER_with_name(n) ENTER
#define LEAVE_with_name(n) LEAVE
#define SAVETMPS  p2xs_savetmps()
#define FREETMPS  p2xs_freetmps()
#define SAVEFREESV(sv) p2xs_save_free((SV *)(sv), 0)
#define SAVEMORTALIZESV(sv) p2xs_save_free((SV *)(sv), 0)
#define SAVEFREEPV(p)  p2xs_save_free((SV *)(p), 1)
#define SAVEDESTRUCTOR(f, p) p2xs_save_destructor((void (*)(void *))(f), (void *)(p), NULL)
#define SAVEDESTRUCTOR_X(f, p) p2xs_save_destructor(NULL, (void *)(p), (void (*)(PerlInterpreter *, void *))(f))
#define SAVEINT(i)     p2xs_save_int(&(i))
#define SAVEI32(i)     p2xs_save_i32(&(i))
#define SAVEIV(i)      p2xs_save_iv(&(i))
#define SAVEBOOL(b)    p2xs_save_bool(&(b))
#define SAVESPTR(s)    p2xs_save_ptr((void **)&(s))
#define SAVEVPTR(s)    p2xs_save_ptr((void **)&(s))
#define SAVEPPTR(s)    p2xs_save_ptr((void **)&(s))
#define SAVEGENERICSV(s) p2xs_save_ptr((void **)&(s))
#define SAVESTACK_POS() NOOP
#define SAVE_DEFSV     NOOP
#define save_scalar(gv) (gv)
#define save_item(sv)  NOOP
#define save_hptr(h)   NOOP
#define save_aptr(a)   NOOP
#define dITEMS_dummy 0

/* calling perl */
#define call_sv(sv, f)        p2xs_call_sv((SV *)(sv), (I32)(f))
#define call_pv(n, f)         p2xs_call_pv(n, (I32)(f))
#define call_method(n, f)     p2xs_call_method(n, (I32)(f))
#define call_argv(n, f, a)    p2xs_call_argv(n, (I32)(f), a)
#define perl_call_sv(sv, f)   call_sv(sv, f)
#define perl_call_pv(n, f)    call_pv(n, f)
#define perl_call_method(n, f) call_method(n, f)
#define perl_call_argv(n, f, a) call_argv(n, f, a)
#define eval_sv(sv, f)        p2xs_eval_sv(sv, (I32)(f))
#define eval_pv(p, c)         p2xs_eval_pv(p, (I32)(c))
#define perl_eval_sv(sv, f)   eval_sv(sv, f)
#define perl_eval_pv(p, c)    eval_pv(p, c)
#define call_list(i, av)      NOOP
#define ERRSV                 p2xs_errsv()
#define CLEAR_ERRSV()         sv_setpvs(ERRSV, "")
#define SANE_ERRSV()          NOOP
#define DEFSV                 p2xs_get_sv("_", GV_ADD)
#define DEFSV_set(sv)         sv_setsv(DEFSV, sv)
#define SAVE_ERRNO_dummy 0
#define dSAVE_ERRNO           int saved_errno = errno
#define dSAVEDERRNO           int saved_errno
#define SAVE_ERRNO            (saved_errno = errno)
#define RESTORE_ERRNO         (errno = saved_errno)

/* ---- arrays ---- */
#define newAV()               p2xs_newAV()
#define newAV_mortal()        ((AV *)sv_2mortal((SV *)p2xs_newAV()))
#define av_make(n, svp)       p2xs_av_make((SSize_t)(n), svp)
#define av_len(av)            p2xs_av_len(av)
#define av_top_index(av)      p2xs_av_len(av)
#define av_tindex(av)         p2xs_av_len(av)
#define av_count(av)          ((Size_t)(p2xs_av_len(av) + 1))
#define AvFILL(av)            p2xs_av_len(av)
#define AvFILLp(av)           p2xs_av_len(av)
#define av_fetch(av, i, l)    p2xs_av_fetch(av, (SSize_t)(i), (I32)(l))
#define av_fetch_simple(av, i, l) p2xs_av_fetch(av, (SSize_t)(i), (I32)(l))
#define av_store(av, i, sv)   p2xs_av_store(av, (SSize_t)(i), sv)
#define av_store_simple(av, i, sv) p2xs_av_store(av, (SSize_t)(i), sv)
#define av_exists(av, i)      (p2xs_av_len(av) >= (SSize_t)(i) && (SSize_t)(i) >= 0)
#define av_delete(av, i, f)   p2xs_av_delete(av, (SSize_t)(i))
#define av_push(av, sv)       p2xs_av_push(av, sv)
#define av_push_simple(av, sv) p2xs_av_push(av, sv)
#define av_pop(av)            p2xs_av_pop(av)
#define av_shift(av)          p2xs_av_shift(av)
#define av_unshift(av, n)     p2xs_av_unshift(av, (SSize_t)(n))
#define av_clear(av)          p2xs_av_clear(av)
#define av_undef(av)          p2xs_av_clear(av)
#define av_extend(av, n)      NOOP
#define av_fill(av, n)        p2xs_av_fill(av, (SSize_t)(n))
#define av_reify(av)          NOOP
#define av_create_and_push(avp, sv) STMT_START { if (!*(avp)) *(avp) = newAV(); av_push(*(avp), sv); } STMT_END
#define AvARRAY(av)           p2xs_av_array(av)
#define AvALLOC(av)           p2xs_av_array(av)
#define AvREAL(av)            1
#define AvREIFY(av)           0
#define AvREAL_on(av)         NOOP
#define AvREAL_off(av)        NOOP
#define AvREIFY_on(av)        NOOP
#define AvMAX(av)             p2xs_av_len(av)

/* ---- hashes ---- */
#define newHV()               p2xs_newHV()
#define newHV_mortal()        ((HV *)sv_2mortal((SV *)p2xs_newHV()))
#define newHVhv(hv)           p2xs_newHVhv(hv)
#define hv_fetch(hv, k, kl, l) p2xs_hv_fetch(hv, k, (I32)(kl), (I32)(l))
#define hv_fetchs(hv, k, l)   p2xs_hv_fetch(hv, "" k "", (I32)(sizeof(k) - 1), (I32)(l))
#define hv_fetch_ent(hv, k, l, h) p2xs_hv_fetch_ent(hv, k, (I32)(l))
#define hv_store(hv, k, kl, v, h) p2xs_hv_store(hv, k, (I32)(kl), v)
#define hv_stores(hv, k, v)   p2xs_hv_store(hv, "" k "", (I32)(sizeof(k) - 1), v)
#define hv_store_ent(hv, k, v, h) p2xs_hv_store_ent(hv, k, v)
#define hv_store_flags(hv, k, kl, v, h, f) p2xs_hv_store(hv, k, (I32)(kl), v)
#define hv_exists(hv, k, kl)  p2xs_hv_exists(hv, k, (I32)(kl))
#define hv_existss(hv, k)     p2xs_hv_exists(hv, "" k "", (I32)(sizeof(k) - 1))
#define hv_exists_ent(hv, k, h) p2xs_hv_exists(hv, SvPV_nolen(k), (I32)sv_len(k))
#define hv_delete(hv, k, kl, f) p2xs_hv_delete(hv, k, (I32)(kl), (I32)(f))
#define hv_deletes(hv, k, f)  p2xs_hv_delete(hv, "" k "", (I32)(sizeof(k) - 1), (I32)(f))
#define hv_delete_ent(hv, k, f, h) p2xs_hv_delete(hv, SvPV_nolen(k), (I32)sv_len(k), (I32)(f))
#define hv_clear(hv)          p2xs_hv_clear(hv)
#define hv_undef(hv)          p2xs_hv_clear(hv)
#define hv_iterinit(hv)       p2xs_hv_iterinit(hv)
#define hv_iternext(hv)       p2xs_hv_iternext(hv)
#define hv_iternext_flags(hv, f) p2xs_hv_iternext(hv)
#define hv_iterkey(he, lp)    p2xs_hv_iterkey(he, lp)
#define hv_iterkeysv(he)      sv_2mortal(newSVsv((he)->keysv))
#define hv_iterval(hv, he)    ((he)->hent_val)
#define hv_iternextsv(hv, kp, lp) p2xs_hv_iternextsv(hv, kp, lp)
#define hv_ksplit(hv, n)      NOOP
#define hv_magic(hv, gv, how) NOOP
#define hv_scalar(hv)         sv_2mortal(newSViv(HvUSEDKEYS(hv)))
#define HvUSEDKEYS(hv)        p2xs_hv_count(hv)
#define HvKEYS(hv)            p2xs_hv_count(hv)
#define HvTOTALKEYS(hv)       p2xs_hv_count(hv)
#define HvFILL(hv)            p2xs_hv_count(hv)
#define HvMAX(hv)             p2xs_hv_count(hv)
#define HvNAME(stash)         ((stash) ? (stash)->name : (char *)NULL)
#define HvNAME_get(stash)     HvNAME(stash)
#define HvNAMELEN(stash)      ((stash) && (stash)->name ? (I32)strlen((stash)->name) : 0)
#define HvNAMELEN_get(stash)  HvNAMELEN(stash)
#define HvNAMEUTF8(stash)     0
#define HvENAME(stash)        HvNAME(stash)
#define HvENAME_get(stash)    HvNAME(stash)
#define HvHasAUX(hv)          0
#define HvSHAREKEYS(hv)       0
#define HvSHAREKEYS_on(hv)    NOOP
#define HvSHAREKEYS_off(hv)   NOOP
#define HeKEY(he)             ((he)->hent_hek->key)
#define HeKLEN(he)            ((I32)(he)->hent_hek->len)
#define HeKUTF8(he)           0
#define HeKWASUTF8(he)        0
#define HeKEY_hek(he)         ((he)->hent_hek)
#define HeKEY_sv(he)          ((he)->keysv)
#define HeSVKEY(he)           ((he)->keysv)
#define HeSVKEY_force(he)     ((he)->keysv)
#define HeSVKEY_set(he, sv)   NOOP
#define HeVAL(he)             ((he)->hent_val)
#define HeHASH(he)            ((he)->hent_hek->hash)
#define HePV(he, lp)          ((lp) = (STRLEN)(he)->hent_hek->len, (he)->hent_hek->key)
#define HeUTF8(he)            0
#define HEf_SVKEY             -2
#define HEK_KEY(hek)          ((hek)->key)
#define HEK_LEN(hek)          ((I32)(hek)->len)
#define HEK_HASH(hek)         ((hek)->hash)
#define HEK_UTF8(hek)         0
#define HV_FETCH_ISSTORE      0x04
#define HV_FETCH_ISEXISTS     0x08
#define HV_FETCH_LVALUE       0x10
#define HV_FETCH_JUST_SV      0x20
#define HV_DELETE             0x40
#define HV_DISABLE_UVAR_XKEY  0x01
#define PERL_HASH(h, s, l)    ((h) = p2xs_hash(s, (STRLEN)(l)))
#define PERL_HASH_dummy 0
#define share_hek(s, l, h)    ((HEK *)NULL)
#define unshare_hek(h)        NOOP
#define hv_name_set(hv, n, l, f) NOOP

/* ---- stashes, globs, subs, symbols ---- */
#define gv_stashpv(n, f)      p2xs_gv_stashpvn(n, strlen(n), (I32)(f))
#define gv_stashpvn(n, l, f)  p2xs_gv_stashpvn(n, (STRLEN)(l), (I32)(f))
#define gv_stashpvs(n, f)     p2xs_gv_stashpvn("" n "", sizeof(n) - 1, (I32)(f))
#define gv_stashsv(sv, f)     p2xs_gv_stashpvn(SvPV_nolen(sv), sv_len(sv), (I32)(f))
#define GV_ADD       0x01
#define GV_ADDMULTI  0x02
#define GV_ADDWARN   0x04
#define GV_NOADD_NOINIT 0x20
#define GV_NOINIT    0x20
#define GV_NOTQUAL   0x80
#define GV_NOEXPAND  0x100
#define GV_SUPER     0x1000
#define GV_NOADD_MASK 0x20
#define GV_ADDMG     0x400
#define SVf_UTF8_dummy 0
#define get_sv(n, f)          p2xs_get_sv(n, (I32)(f))
#define get_av(n, f)          p2xs_get_av(n, (I32)(f))
#define get_hv(n, f)          p2xs_get_hv(n, (I32)(f))
#define get_cv(n, f)          p2xs_get_cv(n, (I32)(f))
#define get_cvs(n, f)         p2xs_get_cv("" n "", (I32)(f))
#define get_cvn_flags(n, l, f) p2xs_get_cv(n, (I32)(f))
#define perl_get_sv(n, f)     get_sv(n, f)
#define perl_get_av(n, f)     get_av(n, f)
#define perl_get_hv(n, f)     get_hv(n, f)
#define perl_get_cv(n, f)     get_cv(n, f)
#define newXS(n, f, file)     p2xs_newXS(n, f, file, NULL)
#define newXS_flags(n, f, file, proto, fl) p2xs_newXS(n, f, file, proto)
#define newXS_deffile(n, f)   p2xs_newXS(n, f, __FILE__, NULL)
#define newXSproto(n, f, file, proto) p2xs_newXS(n, f, file, proto)
#define newXSproto_portable(n, f, file, proto) p2xs_newXS(n, f, file, proto)
#define Perl_newXS(...) P2XS_APPLY(P2XS_Perl_newXS, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_newXS(n, f, file) p2xs_newXS(n, f, file, NULL)
#define Perl_newXS_deffile(...) P2XS_APPLY(P2XS_Perl_newXS_deffile, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_newXS_deffile(n, f) p2xs_newXS(n, f, __FILE__, NULL)
#define Perl_newXS_flags(...) P2XS_APPLY(P2XS_Perl_newXS_flags, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_newXS_flags(n, f, file, proto, fl) p2xs_newXS(n, f, file, proto)
#define newCONSTSUB(stash, n, sv) p2xs_newCONSTSUB(stash, n, sv)
#define newCONSTSUB_flags(stash, n, l, f, sv) p2xs_newCONSTSUB(stash, n, sv)
#define CvXSUB(cv)            ((cv)->xsub)
#define CvXSUBANY(cv)         ((cv)->any)
#define CvNAME_dummy 0
#define CvGV(cv)              (cv)
#define CvSTASH(cv)           ((HV *)NULL)
#define CvFILE(cv)            ((char *)"p2xs")
#define CvROOT(cv)            ((OP *)NULL)
#define CvISXSUB(cv)          ((cv)->xsub != NULL)
#define CvCONST(cv)           0
#define CvANON(cv)            0
#define CvDEPTH(cv)           0
#define CvLVALUE(cv)          0
#define CvMETHOD(cv)          0
#define CvPADLIST(cv)         ((PADLIST *)NULL)
#define CvPROTO(cv)           ((char *)(cv)->cvproto)
#define CvPROTOLEN(cv)        ((cv)->cvproto ? strlen((char *)(cv)->cvproto) : 0)
#define CvGV_set(cv, gv)      NOOP
#define GvSV(gv)              p2xs_gv_sv(gv)
#define GvSVn(gv)             p2xs_gv_sv(gv)
#define GvAV(gv)              ((AV *)NULL)
#define GvHV(gv)              ((HV *)NULL)
#define GvCV(gv)              ((CV *)NULL)
#define GvIO(gv)              p2xs_sv_2io((SV *)(gv))
#define GvIOp(gv)             p2xs_sv_2io((SV *)(gv))
#define GvIOn(gv)             p2xs_sv_2io((SV *)(gv))
#define GvNAME(gv)            ((gv)->name)
#define GvNAMELEN(gv)         ((gv)->name ? (I32)strlen((gv)->name) : 0)
#define GvSTASH(gv)           ((HV *)NULL)
#define isGV(sv)              (SvTYPE(sv) == SVt_PVGV)
#define isGV_with_GP(sv)      isGV(sv)
#define gv_fetchpv(n, f, t)   p2xs_gv_fetchpv(n, (I32)(f))
#define gv_fetchpvn_flags(n, l, f, t) p2xs_gv_fetchpv(n, (I32)(f))
#define gv_fetchpvs(n, f, t)  p2xs_gv_fetchpv("" n "", (I32)(f))
#define gv_fetchsv(sv, f, t)  p2xs_gv_fetchpv(SvPV_nolen(sv), (I32)(f))
#define gv_fetchmethod(stash, n) p2xs_gv_fetchmethod(stash, n)
#define gv_fetchmethod_autoload(stash, n, a) p2xs_gv_fetchmethod(stash, n)
#define gv_fetchmeth_pv(stash, n, l, f) p2xs_gv_fetchmethod(stash, n)
#define gv_fetchmeth_pvn(stash, n, nl, l, f) p2xs_gv_fetchmethod(stash, n)
#define gv_fetchmeth_autoload(stash, n, nl, l) p2xs_gv_fetchmethod(stash, n)
#define gv_init(gv, stash, n, l, f) NOOP
#define gv_efullname3(sv, gv, p) sv_setpv(sv, (gv)->name)
#define gv_fullname3(sv, gv, p) sv_setpv(sv, (gv)->name)
#define gv_fullname4(sv, gv, p, k) sv_setpv(sv, (gv)->name)
#define gv_efullname4(sv, gv, p, k) sv_setpv(sv, (gv)->name)
#define cv_const_sv(cv)       ((SV *)NULL)
#define cv_undef(cv)          NOOP
#define cv_name(cv, sv, f)    p2xs_cv_name(cv, sv)
#define cv_set_call_checker(cv, f, o) NOOP
#define cv_set_call_checker_flags(cv, f, o, fl) NOOP
#define SvRV_dummy 0

/* ---- IO ---- */
struct p2xs_perlio { int fd; FILE *fp; int eof, err; };
#define PerlIO_stdout()       p2xs_perlio_std(1)
#define PerlIO_stderr()       p2xs_perlio_std(2)
#define PerlIO_stdin()        p2xs_perlio_std(0)
#define PerlIO_read(f, b, n)  p2xs_perlio_read(f, b, (Size_t)(n))
#define PerlIO_write(f, b, n) p2xs_perlio_write(f, b, (Size_t)(n))
#define PerlIO_puts(f, s)     p2xs_perlio_write(f, s, strlen(s))
#define PerlIO_putc(f, c)     STMT_START { char p2xs_c_ = (char)(c); p2xs_perlio_write(f, &p2xs_c_, 1); } STMT_END
#define PerlIO_printf         p2xs_perlio_printf
#define PerlIO_stdoutf        p2xs_perlio_stdoutf
#define PerlIO_vprintf(f, fmt, a) p2xs_perlio_vprintf(f, fmt, a)
#define PerlIO_getc(f)        p2xs_perlio_getc(f)
#define PerlIO_ungetc(f, c)   (-1)
#define PerlIO_eof(f)         ((f)->eof)
#define PerlIO_error(f)       ((f)->err)
#define PerlIO_clearerr(f)    ((f)->err = (f)->eof = 0)
#define PerlIO_flush(f)       p2xs_perlio_flush(f)
#define PerlIO_close(f)       p2xs_perlio_close(f)
#define PerlIO_fileno(f)      ((f)->fd)
#define PerlIO_open(n, m)     p2xs_perlio_open(n, m)
#define PerlIO_tell(f)        ((Off_t)lseek((f)->fd, 0, SEEK_CUR))
#define PerlIO_seek(f, o, w)  (lseek((f)->fd, o, w) < 0 ? -1 : 0)
#define PerlIO_binmode(f, i, m, l) 1
#define PerlIO_isutf8(f)      0
#define PerlIO_findFILE(f)    p2xs_perlio_file(f)
#define PerlIO_exportFILE(f, m) p2xs_perlio_file(f)
#define PerlIO_importFILE(fp, m) p2xs_perlio_import(fp)
#define PerlIO_releaseFILE(f, fp) NOOP
#define PerlIO_init(t)        NOOP
#define IoIFP(iosv)           p2xs_io_fp(iosv)
#define IoOFP(iosv)           p2xs_io_fp(iosv)
#define IoTYPE(io)            '<'
#define IoFLAGS(io)           0
#define IoLINES(io)           0
#define do_close(gv, n)       ((bool)p2xs_perlio_close(IoIFP(p2xs_sv_2io((SV *)(gv)))) == 0)
#define do_open(gv, n, l, a, m, p, f) 0
#define InputStream_dummy 0
#define PerlIO_dummy 0

/* ---- memory ---- */
#define Newx(v, n, t)         ((v) = (t *)p2xs_malloc((size_t)(n) * sizeof(t)))
#define Newxc(v, n, t, c)     ((v) = (c *)p2xs_malloc((size_t)(n) * sizeof(t)))
#define Newxz(v, n, t)        ((v) = (t *)p2xs_calloc((size_t)(n), sizeof(t)))
#define New(x, v, n, t)       Newx(v, n, t)
#define Newc(x, v, n, t, c)   Newxc(v, n, t, c)
#define Newz(x, v, n, t)      Newxz(v, n, t)
#define Renew(v, n, t)        ((v) = (t *)p2xs_realloc((void *)(v), (size_t)(n) * sizeof(t)))
#define Renewc(v, n, t, c)    ((v) = (c *)p2xs_realloc((void *)(v), (size_t)(n) * sizeof(t)))
#define Safefree(p)           free((void *)(p))
#define safefree(p)           free((void *)(p))
#define safemalloc(n)         p2xs_malloc(n)
#define safecalloc(n, s)      p2xs_calloc(n, s)
#define saferealloc(p, n)     p2xs_realloc(p, n)
#define safesysmalloc(n)      p2xs_malloc(n)
#define safesyscalloc(n, s)   p2xs_calloc(n, s)
#define safesysrealloc(p, n)  p2xs_realloc(p, n)
#define safesysfree(p)        free(p)
#define PerlMem_malloc(n)     p2xs_malloc(n)
#define PerlMem_calloc(n, s)  p2xs_calloc(n, s)
#define PerlMem_realloc(p, n) p2xs_realloc(p, n)
#define PerlMem_free(p)       free(p)
#define Copy(s, d, n, t)      ((void)memcpy((char *)(d), (const char *)(s), (n) * sizeof(t)))
#define CopyD(s, d, n, t)     memcpy((char *)(d), (const char *)(s), (n) * sizeof(t))
#define Move(s, d, n, t)      ((void)memmove((char *)(d), (const char *)(s), (n) * sizeof(t)))
#define MoveD(s, d, n, t)     memmove((char *)(d), (const char *)(s), (n) * sizeof(t))
#define Zero(d, n, t)         ((void)memset((char *)(d), 0, (n) * sizeof(t)))
#define ZeroD(d, n, t)        memset((char *)(d), 0, (n) * sizeof(t))
#define Poison(d, n, t)       ((void)memset((char *)(d), 0xAB, (n) * sizeof(t)))
#define PoisonNew(d, n, t)    Poison(d, n, t)
#define PoisonFree(d, n, t)   Poison(d, n, t)
#define PoisonWith(d, n, t, b) ((void)memset((char *)(d), (U8)(b), (n) * sizeof(t)))
#define StructCopy(s, d, t)   (*((t *)(d)) = *((t *)(s)))
#define savepv(s)             p2xs_savepvn(s, (s) ? strlen(s) : 0)
#define savepvn(s, n)         p2xs_savepvn(s, (STRLEN)(n))
#define savepvs(s)            p2xs_savepvn("" s "", sizeof(s) - 1)
#define savesharedpv(s)       savepv(s)
#define savesharedpvn(s, n)   savepvn(s, n)
#define savesharedpvs(s)      savepvs(s)
#define savesvpv(sv)          savepv(SvPV_nolen(sv))
#define savesharedsvpv(sv)    savesvpv(sv)
#define SAVECOPFILE_dummy 0
#define MEM_WRAP_CHECK(n, t)  NOOP
#define MEM_SIZE_MAX          SIZE_MAX
typedef size_t MEM_SIZE;

/* ---- strings, characters ---- */
#define strEQ(a, b)    (strcmp(a, b) == 0)
#define strNE(a, b)    (strcmp(a, b) != 0)
#define strLT(a, b)    (strcmp(a, b) < 0)
#define strLE(a, b)    (strcmp(a, b) <= 0)
#define strGT(a, b)    (strcmp(a, b) > 0)
#define strGE(a, b)    (strcmp(a, b) >= 0)
#define strnEQ(a, b, n) (strncmp(a, b, n) == 0)
#define strnNE(a, b, n) (strncmp(a, b, n) != 0)
#define strEQs(a, s)   (strncmp(a, "" s "", sizeof(s)) == 0)
#define strnEQs_dummy 0
#define memEQ(a, b, n) (memcmp(a, b, n) == 0)
#define memNE(a, b, n) (memcmp(a, b, n) != 0)
#define memEQs(a, l, s) (((l) == sizeof(s) - 1) && memEQ(a, "" s "", sizeof(s) - 1))
#define memNEs(a, l, s) (!memEQs(a, l, s))
#define memLT(a, b, n) (memcmp(a, b, n) < 0)
#define memGT(a, b, n) (memcmp(a, b, n) > 0)
#define strBEGINs(s, c) (strncmp(s, "" c "", sizeof(c) - 1) == 0)
#define memBEGINs(s, l, c) ((l) >= sizeof(c) - 1 && memEQ(s, "" c "", sizeof(c) - 1))
#define memENDs(s, l, c) ((l) >= sizeof(c) - 1 && memEQ((s) + (l) - (sizeof(c) - 1), "" c "", sizeof(c) - 1))
#define ninstr(b, be, l, le) p2xs_ninstr(b, be, l, le)
#define instr(h, n)    strstr(h, n)
#define rninstr(b, be, l, le) p2xs_rninstr(b, be, l, le)
#define my_strlcpy(d, s, n) p2xs_strlcpy(d, s, n)
#define my_strlcat(d, s, n) p2xs_strlcat(d, s, n)
#define my_snprintf    snprintf
#define my_vsnprintf   vsnprintf
#define my_sprintf     sprintf
#define my_strerror(e) strerror(e)
#define Strerror(e)    strerror(e)
#define my_setenv(n, v) setenv(n, v, 1)
#define my_exit(s)     exit(s)
#define my_failure_exit() exit(255)
#define my_bzero(p, n) memset(p, 0, n)
#define my_memset(p, c, n) memset(p, c, n)
#define my_memcmp(a, b, n) memcmp(a, b, n)
#define form           p2xs_form
#define form_nocontext p2xs_form
#define vform(f, a)    p2xs_vform(f, a)
#define mess           p2xs_form
#define mess_nocontext p2xs_form
#define vmess(f, a)    sv_2mortal(p2xs_vnewSVpvf(f, a))
#define mess_sv(sv, c) (sv)
#define isASCII(c)     ((U8)(c) < 128)
#define isALPHA(c)     (isASCII(c) && isalpha((U8)(c)))
#define isALPHANUMERIC(c) (isASCII(c) && isalnum((U8)(c)))
#define isALNUM(c)     (isASCII(c) && (isalnum((U8)(c)) || (c) == '_'))
#define isWORDCHAR(c)  isALNUM(c)
#define isIDFIRST(c)   (isASCII(c) && (isalpha((U8)(c)) || (c) == '_'))
#define isIDCONT(c)    isALNUM(c)
#define isDIGIT(c)     ((c) >= '0' && (c) <= '9')
#define isXDIGIT(c)    (isASCII(c) && isxdigit((U8)(c)))
#define isOCTAL(c)     ((c) >= '0' && (c) <= '7')
#define isSPACE(c)     ((c) == ' ' || (c) == '\t' || (c) == '\n' || (c) == '\r' || (c) == '\f' || (c) == '\v')
#define isBLANK(c)     ((c) == ' ' || (c) == '\t')
#define isPSXSPC(c)    isSPACE(c)
#define isUPPER(c)     ((c) >= 'A' && (c) <= 'Z')
#define isLOWER(c)     ((c) >= 'a' && (c) <= 'z')
#define isPRINT(c)     (isASCII(c) && isprint((U8)(c)))
#define isGRAPH(c)     (isASCII(c) && isgraph((U8)(c)))
#define isPUNCT(c)     (isASCII(c) && ispunct((U8)(c)))
#define isCNTRL(c)     (isASCII(c) && iscntrl((U8)(c)))
#define isALPHA_A(c)   isALPHA(c)
#define isALPHANUMERIC_A(c) isALPHANUMERIC(c)
#define isWORDCHAR_A(c) isWORDCHAR(c)
#define isDIGIT_A(c)   isDIGIT(c)
#define isXDIGIT_A(c)  isXDIGIT(c)
#define isSPACE_A(c)   isSPACE(c)
#define isUPPER_A(c)   isUPPER(c)
#define isLOWER_A(c)   isLOWER(c)
#define isPRINT_A(c)   isPRINT(c)
#define isGRAPH_A(c)   isGRAPH(c)
#define isPUNCT_A(c)   isPUNCT(c)
#define isCNTRL_A(c)   isCNTRL(c)
#define isIDFIRST_A(c) isIDFIRST(c)
#define isALPHA_L1(c)  (isALPHA(c) || ((U8)(c) >= 0xC0 && (U8)(c) != 0xD7 && (U8)(c) != 0xF7))
#define isWORDCHAR_L1(c) (isWORDCHAR(c) || isALPHA_L1(c))
#define isSPACE_L1(c)  (isSPACE(c) || (U8)(c) == 0x85 || (U8)(c) == 0xA0)
#define isPRINT_L1(c)  (isPRINT(c) || (U8)(c) >= 0xA0)
#define isUPPER_L1(c)  (isUPPER(c) || ((U8)(c) >= 0xC0 && (U8)(c) <= 0xDE && (U8)(c) != 0xD7))
#define isLOWER_L1(c)  (isLOWER(c) || ((U8)(c) >= 0xDF && (U8)(c) != 0xF7))
#define isDIGIT_L1(c)  isDIGIT(c)
#define isALPHA_LC(c)  isalpha((U8)(c))
#define isSPACE_LC(c)  isspace((U8)(c))
#define isDIGIT_LC(c)  isdigit((U8)(c))
#define toUPPER(c)     (isLOWER(c) ? (c) - ('a' - 'A') : (c))
#define toLOWER(c)     (isUPPER(c) ? (c) + ('a' - 'A') : (c))
#define toUPPER_A(c)   toUPPER(c)
#define toLOWER_A(c)   toLOWER(c)
#define toFOLD(c)      toLOWER(c)
#define toLOWER_L1(c)  (isUPPER_L1(c) ? (U8)((c) + 32) : (U8)(c))
#define toUPPER_LC(c)  toupper((U8)(c))
#define toLOWER_LC(c)  tolower((U8)(c))
#define READ_XDIGIT(s) ((s)++, isDIGIT(*((s) - 1)) ? *((s) - 1) - '0' : (toLOWER(*((s) - 1)) - 'a' + 10))
#define XDIGIT_VALUE(c) (isDIGIT(c) ? (c) - '0' : (toLOWER(c) - 'a' + 10))
#define OCTAL_VALUE(c) ((c) - '0')
#define UTF8_MAXBYTES  13
#define UTF8_MAXLEN    UTF8_MAXBYTES
#define UTF8_IS_INVARIANT(c) ((U8)(c) < 0x80)
#define UVCHR_IS_INVARIANT(c) ((UV)(c) < 0x80)
#define UTF8_IS_START(c) ((U8)(c) >= 0xC2)
#define UTF8_IS_CONTINUATION(c) (((U8)(c) & 0xC0) == 0x80)
#define UTF8_IS_DOWNGRADEABLE_START(c) (((U8)(c) & 0xFE) == 0xC2)
#define UTF8SKIP(s)    p2xs_utf8skip((const U8 *)(s))
#define STDCHAR        char
#define boolSV(b)      ((b) ? &PL_sv_yes : &PL_sv_no)
/* perl's utf8_hop: move OFF characters (negative: backwards), no bounds check */
#define utf8_hop(s, off) p2xs_utf8_hop((const U8 *)(s), (SSize_t)(off))
#define UTF8_SKIP(s)   UTF8SKIP(s)
#define UVCHR_SKIP(c)  p2xs_uvchr_skip((UV)(c))
#define OFFUNISKIP(c)  UVCHR_SKIP(c)
#define UNISKIP(c)     UVCHR_SKIP(c)
#define utf8_to_uvchr_buf(s, e, lp) p2xs_utf8_to_uvchr_buf((const U8 *)(s), (const U8 *)(e), lp)
#define utf8_to_uvchr(s, lp) p2xs_utf8_to_uvchr_buf((const U8 *)(s), (const U8 *)(s) + UTF8_MAXBYTES, lp)
#define utf8n_to_uvchr(s, l, lp, f) p2xs_utf8_to_uvchr_buf((const U8 *)(s), (const U8 *)(s) + (l), lp)
#define valid_utf8_to_uvchr(s, lp) p2xs_utf8_to_uvchr_buf((const U8 *)(s), (const U8 *)(s) + UTF8_MAXBYTES, lp)
#define uvchr_to_utf8(d, c) p2xs_uvchr_to_utf8(d, (UV)(c))
#define uvchr_to_utf8_flags(d, c, f) p2xs_uvchr_to_utf8(d, (UV)(c))
#define uvuni_to_utf8(d, c) p2xs_uvchr_to_utf8(d, (UV)(c))
#define utf8_length(s, e) p2xs_utf8_length((const U8 *)(s), (const U8 *)(e))
#define is_utf8_string(s, l) p2xs_is_utf8_string((const U8 *)(s), (STRLEN)(l))
#define is_utf8_string_loc(s, l, ep) p2xs_is_utf8_string((const U8 *)(s), (STRLEN)(l))
#define is_utf8_invariant_string(s, l) p2xs_is_invariant((const U8 *)(s), (STRLEN)(l))
#define is_invariant_string(s, l) p2xs_is_invariant((const U8 *)(s), (STRLEN)(l))
#define bytes_to_utf8(s, lp) p2xs_bytes_to_utf8((const U8 *)(s), lp)
#define utf8_to_bytes(s, lp) p2xs_utf8_to_bytes(s, lp)
#define bytes_from_utf8(s, lp, u) ((U8 *)(s))
#define UNICODE_REPLACEMENT 0xFFFD
#define PERL_UNICODE_MAX 0x10FFFF
#define UTF8_CHECK_ONLY 0x0002
#define UTF8_ALLOW_ANY 0x00
#define UTF8_ALLOW_EMPTY 0x0001
#define UTF8_DISALLOW_ILLEGAL_INTERCHANGE 0
#define IN_BYTES 0
#define DO_UTF8(sv) SvUTF8(sv)
#define IN_LOCALE 0
#define IN_LOCALE_RUNTIME 0
#define IN_PERL_COMPILETIME 0
#define IN_PERL_RUNTIME 1
#define IN_UNI_8_BIT 0

/* ---- errors, warnings ---- */
#define croak            p2xs_croak
#define Perl_croak(...) p2xs_croak(P2XS_SKIP1(__VA_ARGS__))
#define croak_nocontext  p2xs_croak
#define Perl_croak_nocontext p2xs_croak
#define die              p2xs_die
#define Perl_die(...) p2xs_die(P2XS_SKIP1(__VA_ARGS__))
#define die_nocontext    p2xs_die
#define vcroak(f, a)     p2xs_vcroak(f, a)
#define croak_sv(sv)     p2xs_croak_sv(sv)
#define Perl_croak_sv(...) P2XS_APPLY(P2XS_Perl_croak_sv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_croak_sv(sv) p2xs_croak_sv(sv)
#define die_sv(sv)       (p2xs_croak_sv(sv), (OP *)NULL)
#define croak_xs_usage(cv, p) p2xs_croak_xs_usage(cv, p)
#define Perl_croak_xs_usage(cv, p) p2xs_croak_xs_usage(cv, p)
#define croak_no_modify() p2xs_croak("%s", "Modification of a read-only value attempted")
#define Perl_croak_no_modify() croak_no_modify()
#define croak_memory_wrap() p2xs_croak("%s", "panic: memory wrap")
#define croak_no_mem()   p2xs_croak("%s", "Out of memory!")
#define croak_popstack() p2xs_croak("%s", "panic: POPSTACK")
#define warn             p2xs_warn
#define Perl_warn(...) p2xs_warn(P2XS_SKIP1(__VA_ARGS__))
#define warn_nocontext   p2xs_warn
#define Perl_warn_nocontext p2xs_warn
#define vwarn(f, a)      p2xs_vwarn(f, a)
#define warn_sv(sv)      p2xs_warn("%" SVf, SVfARG(sv))
#define warner           p2xs_warner
#define Perl_warner(...) p2xs_warner(P2XS_SKIP1(__VA_ARGS__))
#define warner_nocontext p2xs_warner
#define ck_warner        p2xs_warner
#define ck_warner_d      p2xs_warner
#define Perl_ck_warner(...) p2xs_warner(P2XS_SKIP1(__VA_ARGS__))
#define Perl_ck_warner_d(...) p2xs_warner(P2XS_SKIP1(__VA_ARGS__))
#define ckWARN(w)        0
#define ckWARN_d(w)      0
#define ckWARN2(a, b)    0
#define ckWARN2_d(a, b)  0
#define ckWARN3(a, b, c) 0
#define ckWARN4(a, b, c, d) 0
#define packWARN(a)      (a)
#define packWARN2(a, b)  ((a) | ((b) << 8))
#define packWARN3(a, b, c) ((a) | ((b) << 8) | ((c) << 16))
#define packWARN4(a, b, c, d) ((a) | ((b) << 8) | ((c) << 16) | ((d) << 24))
#define WARN_ALL 0
#define WARN_CLOSURE 1
#define WARN_DEPRECATED 2
#define WARN_EXITING 3
#define WARN_GLOB 4
#define WARN_IO 5
#define WARN_CLOSED 6
#define WARN_EXEC 7
#define WARN_LAYER 8
#define WARN_NEWLINE 9
#define WARN_PIPE 10
#define WARN_UNOPENED 11
#define WARN_MISC 12
#define WARN_NUMERIC 13
#define WARN_ONCE 14
#define WARN_OVERFLOW 15
#define WARN_PACK 16
#define WARN_PORTABLE 17
#define WARN_RECURSION 18
#define WARN_REDEFINE 19
#define WARN_REGEXP 20
#define WARN_SEVERE 21
#define WARN_DEBUGGING 22
#define WARN_INPLACE 23
#define WARN_INTERNAL 24
#define WARN_MALLOC 25
#define WARN_SIGNAL 26
#define WARN_SUBSTR 27
#define WARN_SYNTAX 28
#define WARN_AMBIGUOUS 29
#define WARN_BAREWORD 30
#define WARN_DIGIT 31
#define WARN_PARENTHESIS 32
#define WARN_PRECEDENCE 33
#define WARN_PRINTF 34
#define WARN_PROTOTYPE 35
#define WARN_QW 36
#define WARN_RESERVED 37
#define WARN_SEMICOLON 38
#define WARN_TAINT 39
#define WARN_THREADS 40
#define WARN_UNINITIALIZED 41
#define WARN_UNPACK 42
#define WARN_UNTIE 43
#define WARN_UTF8 44
#define WARN_VOID 45
#define WARN_IMPRECISION 46
#define WARN_ILLEGALPROTO 47
#define WARN_NON_UNICODE 48
#define WARN_NONCHAR 49
#define WARN_SURROGATE 50
#define WARN_EXPERIMENTAL 51
#define PL_dowarn        p2xs_dowarn
extern U8 p2xs_dowarn;
#define PERL_EXIT_EXPECTED 0x01
#define PERL_EXIT_DESTRUCT_END 0x02

/* ---- references, objects, misc ---- */
#define SvRXOK(sv)       0
#define SvRX(sv)         ((REGEXP *)NULL)
#define SvREFCNT_dummy 0
#define sv_setsv_cow(d, s) ((SV *)NULL)
#define SvIMMORTAL_INTERP(sv) SvIMMORTAL(sv)
#define SvIMMORTAL_TRUE(sv) ((sv) == &PL_sv_yes)
#define SvPVbyte_dummy 0
#define PL_curinterp     p2xs_interp
#define PL_perl_destruct_level 0
#define PL_phase         PERL_PHASE_RUN
#define PL_dirty         0
#define PERL_PHASE_CONSTRUCT 0
#define PERL_PHASE_START 1
#define PERL_PHASE_CHECK 2
#define PERL_PHASE_INIT 3
#define PERL_PHASE_RUN 4
#define PERL_PHASE_END 5
#define PERL_PHASE_DESTRUCT 6
#define PL_hints         0
#define PL_tainting      0
#define PL_tainted       0
#define PL_taint_warn    0
#define TAINT            NOOP
#define TAINT_NOT        NOOP
#define TAINT_IF(c)      NOOP
#define TAINT_ENV()      NOOP
#define TAINT_PROPER(s)  NOOP
#define TAINTING_get     0
#define TAINT_get        0
#define PL_defgv         ((GV *)NULL)
#define PL_errgv         ((GV *)NULL)
#define PL_stdingv       ((GV *)NULL)
#define PL_curstash      ((HV *)NULL)
#define PL_defstash      p2xs_gv_stashpvn("main", 4, GV_ADD)
#define PL_debstash      ((HV *)NULL)
#define PL_incgv         ((GV *)NULL)
#define PL_rs            p2xs_get_sv("/", GV_ADD)
#define PL_ors_sv        p2xs_get_sv("\\", GV_ADD)
#define PL_statcache_dummy 0
#define PL_op            ((OP *)NULL)
#define PL_curcop        ((COP *)NULL)
#define PL_copline       0
#define PL_main_cv       ((CV *)NULL)
#define PL_sv_arenaroot  ((SV *)NULL)
#define CopLINE(c)       0
#define CopFILE(c)       "-"
#define CopSTASH(c)      ((HV *)NULL)
#define CopSTASHPV(c)    "main"
#define CopHINTS_get(c)  0
#define OutCopFILE(c)    "-"
#define cop_hints_fetch_pvs(c, k, f) ((SV *)NULL)
#define PL_hintgv        ((GV *)NULL)
#define PL_laststatval   (-1)
#define PL_statbuf_dummy 0
#define SVfARG_dummy 0
#define PERL_HASH_SEED_dummy 0
#define SvPV_dummy 0
#define PL_amagic_generation 0
#define PL_check         p2xs_no_check
#define PL_ppaddr        p2xs_no_check
#define PL_opfreehook    NULL
#define PL_keyword_plugin NULL
#define PL_runops        NULL
#define PL_exit_flags    0
#define PL_localizing    0
#define PL_in_eval       0
#define PL_minus_c       0
#define PL_parser        ((yy_parser *)NULL)
#define PL_comppad       ((AV *)NULL)
#define PL_curpad        ((SV **)NULL)
#define PL_scopestack_ix 0
#define PL_unitcheckav   ((AV *)NULL)
#define PL_sv_count      0
#define PL_rpeepp        NULL
#define PL_peepp         NULL
#define PL_utf8cache     0
#define PL_body_roots    NULL
#define PL_modglobal     p2xs_get_hv("p2xs::modglobal", GV_ADD)
#define PL_strtab        ((HV *)NULL)
#define PL_envgv         ((GV *)NULL)
#define PL_lex_state     0
#define PL_reentrant_retint 0
#define PL_InBitmap_dummy 0
extern void *p2xs_no_check[1];
#define PERL_MAGIC_dummy 0
#define PERL_ASYNC_CHECK() NOOP
#define PERL_DESTRUCT_dummy 0
#define PERL_SYS_INIT3(a, b, c) NOOP
#define PERL_SYS_TERM() NOOP
#define dXCPT            int p2xs_xcpt_rc = 0
#define XCPT_TRY_START   p2xs_xcpt_rc = 0;
#define XCPT_TRY_END
#define XCPT_CATCH       if (p2xs_xcpt_rc)
#define XCPT_RETHROW     NOOP
#define PL_signals       0
#define PERL_SIGNALS_UNSAFE_FLAG 1
#define rsignal(s, h)    signal(s, h)
#define rsignal_state(s) SIG_DFL
#define PERL_SCRIPT_MODE "r"
#define IS_PADGV(v)      0
#define IS_PADCONST(v)   0
#define SvPV_shrink_dummy 0
#define PERL_UNUSED_VAR_dummy 0
#define PERL_INT_MAX     INT_MAX
#define PERL_INT_MIN     INT_MIN
#define PERL_LONG_MAX    LONG_MAX
#define PERL_LONG_MIN    LONG_MIN
#define PERL_UCHAR_MAX   UCHAR_MAX
#define PERL_UINT_MAX    UINT_MAX
#define PERL_ULONG_MAX   ULONG_MAX
#define PERL_USHORT_MAX  USHRT_MAX
#define PERL_SHORT_MAX   SHRT_MAX
#define PERL_SHORT_MIN   SHRT_MIN
#define PERL_QUAD_MAX    INT64_MAX
#define PERL_QUAD_MIN    INT64_MIN
#define PERL_UQUAD_MAX   UINT64_MAX
#define Perl_isnan(n)    isnan(n)
#define Perl_isinf(n)    isinf(n)
#define Perl_isfinite(n) isfinite(n)
#define Perl_floor(n)    floor(n)
#define Perl_ceil(n)     ceil(n)
#define Perl_fmod(a, b)  fmod(a, b)
#define Perl_pow(a, b)   pow(a, b)
#define Perl_sqrt(n)     sqrt(n)
#define Perl_log(n)      log(n)
#define Perl_exp(n)      exp(n)
#define Perl_frexp(n, e) frexp(n, e)
#define Perl_ldexp(n, e) ldexp(n, e)
#define Perl_modf(n, i)  modf(n, i)
#define Perl_fabs(n)     fabs(n)
#define Perl_atan2(a, b) atan2(a, b)
#define Perl_sin(n)      sin(n)
#define Perl_cos(n)      cos(n)
#define Perl_signbit(n)  signbit(n)
#define PerlProc_getpid() getpid()
#define PerlProc_exit(s) exit(s)
#define PerlProc__exit(s) _exit(s)
#define PerlEnv_getenv(n) getenv(n)
#define PerlLIO_open(n, f) open(n, f)
#define PerlLIO_open3(n, f, m) open(n, f, m)
#define PerlLIO_close(f) close(f)
#define PerlLIO_read(f, b, n) read(f, b, n)
#define PerlLIO_write(f, b, n) write(f, b, n)
#define PerlLIO_lseek(f, o, w) lseek(f, o, w)
#define PerlLIO_stat(n, b) stat(n, b)
#define PerlLIO_fstat(f, b) fstat(f, b)
#define PerlLIO_unlink(n) unlink(n)
#define PerlSock_dummy 0
#define PerlDir_dummy 0
#define Stat_t struct stat
#define Fstat(f, b) fstat(f, b)
#define seed()           ((U32)time(NULL))
#define Drand01()        drand48()
#define Rand01_dummy 0
#define PERL_HASH_INTERNAL(h, s, l) PERL_HASH(h, s, l)
#define REPLACEMENT_CHARACTER_UTF8 "\xEF\xBF\xBD"
#define PERL_PV_ESCAPE_QUOTE 1
#define pv_display(d, s, c, l, m) (sv_setpvn(d, s, c), SvPVX(d))
#define pv_escape(d, s, c, m, e, f) (sv_setpvn(d, s, c), SvPVX(d))
#define pv_pretty(d, s, c, m, a, b, f) (sv_setpvn(d, s, c), SvPVX(d))
#define sv_uni_display(d, s, l, f) (sv_setsv(d, s), SvPVX(d))
#define PERL_MG_UFUNC(n, i, s) I32 n(pTHX_ IV i, SV *s)
#define Perl_sv_2mortal(...) P2XS_APPLY(P2XS_Perl_sv_2mortal, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_2mortal(sv) sv_2mortal(sv)
#define Perl_newSVpv(...) P2XS_APPLY(P2XS_Perl_newSVpv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_newSVpv(s, l) newSVpv(s, l)
#define Perl_newSVpvn(...) P2XS_APPLY(P2XS_Perl_newSVpvn, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_newSVpvn(s, l) newSVpvn(s, l)
#define Perl_newSViv(...) P2XS_APPLY(P2XS_Perl_newSViv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_newSViv(i) newSViv(i)
#define Perl_newSVuv(...) P2XS_APPLY(P2XS_Perl_newSVuv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_newSVuv(u) newSVuv(u)
#define Perl_newSVnv(...) P2XS_APPLY(P2XS_Perl_newSVnv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_newSVnv(n) newSVnv(n)
#define Perl_newSVsv(...) P2XS_APPLY(P2XS_Perl_newSVsv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_newSVsv(s) newSVsv(s)
#define Perl_newRV(...) P2XS_APPLY(P2XS_Perl_newRV, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_newRV(s) newRV(s)
#define Perl_newRV_noinc(...) P2XS_APPLY(P2XS_Perl_newRV_noinc, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_newRV_noinc(s) newRV_noinc(s)
#define Perl_sv_setiv(...) P2XS_APPLY(P2XS_Perl_sv_setiv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_setiv(s, i) sv_setiv(s, i)
#define Perl_sv_setuv(...) P2XS_APPLY(P2XS_Perl_sv_setuv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_setuv(s, u) sv_setuv(s, u)
#define Perl_sv_setnv(...) P2XS_APPLY(P2XS_Perl_sv_setnv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_setnv(s, n) sv_setnv(s, n)
#define Perl_sv_setpv(...) P2XS_APPLY(P2XS_Perl_sv_setpv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_setpv(s, p) sv_setpv(s, p)
#define Perl_sv_setpvn(...) P2XS_APPLY(P2XS_Perl_sv_setpvn, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_setpvn(s, p, n) sv_setpvn(s, p, n)
#define Perl_sv_setsv(...) P2XS_APPLY(P2XS_Perl_sv_setsv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_setsv(d, s) sv_setsv(d, s)
#define Perl_sv_setsv_flags(...) P2XS_APPLY(P2XS_Perl_sv_setsv_flags, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_setsv_flags(d, s, f) sv_setsv(d, s)
#define Perl_sv_catpvn(...) P2XS_APPLY(P2XS_Perl_sv_catpvn, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_catpvn(s, p, n) sv_catpvn(s, p, n)
#define Perl_sv_catpv(...) P2XS_APPLY(P2XS_Perl_sv_catpv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_catpv(s, p) sv_catpv(s, p)
#define Perl_sv_catsv(...) P2XS_APPLY(P2XS_Perl_sv_catsv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_catsv(d, s) sv_catsv(d, s)
#define Perl_sv_catpvf(...) p2xs_sv_catpvf(P2XS_SKIP1(__VA_ARGS__))
#define Perl_sv_setpvf(...) p2xs_sv_setpvf(P2XS_SKIP1(__VA_ARGS__))
#define Perl_newSVpvf(...) p2xs_newSVpvf(P2XS_SKIP1(__VA_ARGS__))
#define Perl_form(...) p2xs_form(P2XS_SKIP1(__VA_ARGS__))
#define Perl_sv_2iv_flags(...) P2XS_APPLY(P2XS_Perl_sv_2iv_flags, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_2iv_flags(s, f) SvIV(s)
#define Perl_sv_2uv_flags(...) P2XS_APPLY(P2XS_Perl_sv_2uv_flags, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_2uv_flags(s, f) SvUV(s)
#define Perl_sv_2nv_flags(...) P2XS_APPLY(P2XS_Perl_sv_2nv_flags, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_2nv_flags(s, f) SvNV(s)
#define Perl_sv_2pv_flags(...) P2XS_APPLY(P2XS_Perl_sv_2pv_flags, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_2pv_flags(s, l, f) sv_2pv_flags(s, l, f)
#define Perl_sv_2bool_flags(...) P2XS_APPLY(P2XS_Perl_sv_2bool_flags, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_2bool_flags(s, f) SvTRUE(s)
#define Perl_SvTRUE(...) P2XS_APPLY(P2XS_Perl_SvTRUE, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_SvTRUE(s) SvTRUE(s)
#define Perl_SvIV(...) P2XS_APPLY(P2XS_Perl_SvIV, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_SvIV(s) SvIV(s)
#define Perl_SvUV(...) P2XS_APPLY(P2XS_Perl_SvUV, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_SvUV(s) SvUV(s)
#define Perl_SvNV(...) P2XS_APPLY(P2XS_Perl_SvNV, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_SvNV(s) SvNV(s)
#define Perl_av_fetch(...) P2XS_APPLY(P2XS_Perl_av_fetch, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_av_fetch(a, i, l) av_fetch(a, i, l)
#define Perl_av_store(...) P2XS_APPLY(P2XS_Perl_av_store, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_av_store(a, i, v) av_store(a, i, v)
#define Perl_av_push(...) P2XS_APPLY(P2XS_Perl_av_push, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_av_push(a, v) av_push(a, v)
#define Perl_av_len(...) P2XS_APPLY(P2XS_Perl_av_len, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_av_len(a) av_len(a)
#define Perl_hv_common_key_len(...) P2XS_APPLY(P2XS_Perl_hv_common_key_len, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_hv_common_key_len(h, k, l, a, v, hs) p2xs_hv_common(h, k, l, a, v)
#define Perl_get_sv(...) P2XS_APPLY(P2XS_Perl_get_sv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_get_sv(n, f) get_sv(n, f)
#define Perl_get_av(...) P2XS_APPLY(P2XS_Perl_get_av, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_get_av(n, f) get_av(n, f)
#define Perl_get_hv(...) P2XS_APPLY(P2XS_Perl_get_hv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_get_hv(n, f) get_hv(n, f)
#define Perl_get_cv(...) P2XS_APPLY(P2XS_Perl_get_cv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_get_cv(n, f) get_cv(n, f)
#define Perl_call_sv(...) P2XS_APPLY(P2XS_Perl_call_sv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_call_sv(s, f) call_sv(s, f)
#define Perl_call_pv(...) P2XS_APPLY(P2XS_Perl_call_pv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_call_pv(s, f) call_pv(s, f)
#define Perl_call_method(...) P2XS_APPLY(P2XS_Perl_call_method, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_call_method(s, f) call_method(s, f)
#define Perl_eval_pv(...) P2XS_APPLY(P2XS_Perl_eval_pv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_eval_pv(p, c) eval_pv(p, c)
#define Perl_eval_sv(...) P2XS_APPLY(P2XS_Perl_eval_sv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_eval_sv(s, f) eval_sv(s, f)
#define Perl_gv_stashpv(...) P2XS_APPLY(P2XS_Perl_gv_stashpv, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_gv_stashpv(n, f) gv_stashpv(n, f)
#define Perl_gv_stashpvn(...) P2XS_APPLY(P2XS_Perl_gv_stashpvn, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_gv_stashpvn(n, l, f) gv_stashpvn(n, l, f)
#define Perl_sv_bless(...) P2XS_APPLY(P2XS_Perl_sv_bless, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_bless(r, s) sv_bless(r, s)
#define Perl_sv_derived_from(...) P2XS_APPLY(P2XS_Perl_sv_derived_from, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_derived_from(s, n) sv_derived_from(s, n)
#define Perl_sv_isobject(...) P2XS_APPLY(P2XS_Perl_sv_isobject, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_isobject(s) sv_isobject(s)
#define Perl_sv_free(...) P2XS_APPLY(P2XS_Perl_sv_free, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_free(s) sv_free(s)
#define Perl_sv_free2(...) P2XS_APPLY(P2XS_Perl_sv_free2, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_free2(s, r) sv_free(s)
#define Perl_sv_newmortal(...) sv_newmortal()
#define Perl_newAV(...) newAV()
#define Perl_newHV(...) newHV()
#define Perl_mg_find(...) P2XS_APPLY(P2XS_Perl_mg_find, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_mg_find(s, ty) mg_find(s, ty)
#define Perl_mg_findext(...) P2XS_APPLY(P2XS_Perl_mg_findext, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_mg_findext(s, ty, v) mg_findext(s, ty, v)
#define Perl_sv_magicext(...) P2XS_APPLY(P2XS_Perl_sv_magicext, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_sv_magicext(s, o, h, v, n, l) sv_magicext(s, o, h, v, n, l)
#define Perl_stack_grow(...) P2XS_APPLY(P2XS_Perl_stack_grow, P2XS_SKIP1(__VA_ARGS__))
#define P2XS_Perl_stack_grow(sp, p, n) p2xs_stack_grow(sp, p, n)
#define Perl_markstack_grow(...) p2xs_markstack_grow()
#define Perl_push_scope(...) ENTER
#define Perl_pop_scope(...) LEAVE
#define Perl_savetmps(...) SAVETMPS
#define Perl_free_tmps(...) FREETMPS
#define Perl_safesysmalloc(n) p2xs_malloc(n)
#define Perl_safesyscalloc(n, s) p2xs_calloc(n, s)
#define Perl_safesysrealloc(p, n) p2xs_realloc(p, n)
#define Perl_safesysfree(p) free(p)
#define Perl_get_context() ((void *)p2xs_interp)
#define Perl_set_context(i) (p2xs_interp = (PerlInterpreter *)(i))

/* ---- the runtime (p2xs.c) ---- */
SV *p2xs_newSV(STRLEN);
SV *p2xs_newSV_type(svtype);
SV *p2xs_newSViv(IV);
SV *p2xs_newSVuv(UV);
SV *p2xs_newSVnv(NV);
SV *p2xs_newSVpvn(const char *, STRLEN, int isnull);
SV *p2xs_newSVpvn_flags(const char *, STRLEN, U32);
SV *p2xs_newSVsv(SV *);
SV *p2xs_newSVpvf(const char *, ...) __attribute__((format(printf, 1, 2)));
SV *p2xs_vnewSVpvf(const char *, va_list *);
SV *p2xs_newRV(SV *, int inc);
SV *p2xs_newSVrv(SV *rv, const char *cls);
SV *p2xs_sv_2mortal(SV *);
SV *p2xs_refcnt_inc(SV *);
void p2xs_refcnt_dec(SV *);
void p2xs_sv_clear(SV *);
void p2xs_sv_dump(SV *);
void p2xs_pv_ensure(SV *);
char *p2xs_sv_grow(SV *, STRLEN);
void p2xs_sv_pv_free(SV *);
void p2xs_sv_upgrade(SV *, svtype);
bool p2xs_sv_true(SV *);
IV p2xs_sv_2iv(SV *);
UV p2xs_sv_2uv(SV *);
NV p2xs_sv_2nv(SV *);
char *p2xs_sv_2pv(SV *, STRLEN *, int force);
char *p2xs_sv_2pvbyte(SV *, STRLEN *);
char *p2xs_sv_2pvutf8(SV *, STRLEN *);
void p2xs_sv_wb(SV *);
void p2xs_sv_setiv(SV *, IV);
void p2xs_sv_setuv(SV *, UV);
void p2xs_sv_setnv(SV *, NV);
void p2xs_sv_setnv_or_iv(SV *, int delta);
void p2xs_sv_setpvn(SV *, const char *, STRLEN, int isnull);
char *p2xs_sv_setpv_bufsize(SV *, STRLEN, STRLEN);
void p2xs_sv_usepvn(SV *, char *, STRLEN);
void p2xs_sv_setsv(SV *, SV *);
void p2xs_sv_set_undef(SV *);
void p2xs_sv_setrv(SV *, SV *, int inc);
void p2xs_sv_copypv(SV *, SV *);
void p2xs_sv_setpvf(SV *, const char *, ...) __attribute__((format(printf, 2, 3)));
void p2xs_sv_vsetpvf(SV *, const char *, va_list *);
void p2xs_sv_catpvn(SV *, const char *, STRLEN, int flags);
void p2xs_sv_catsv(SV *, SV *);
void p2xs_sv_catpvf(SV *, const char *, ...) __attribute__((format(printf, 2, 3)));
void p2xs_sv_vcatpvf(SV *, const char *, va_list *);
void p2xs_sv_insert(SV *, STRLEN, STRLEN, const char *, STRLEN);
void p2xs_sv_chop(SV *, const char *);
SV *p2xs_sv_setref_pv(SV *, const char *, void *);
SV *p2xs_sv_setref_iv(SV *, const char *, IV);
SV *p2xs_sv_setref_nv(SV *, const char *, NV);
SV *p2xs_sv_setref_pvn(SV *, const char *, const char *, STRLEN);
STRLEN p2xs_sv_len(SV *);
STRLEN p2xs_sv_len_utf8(SV *);
I32 p2xs_sv_cmp(SV *, SV *);
const char *p2xs_sv_reftype(const SV *, int ob);
SV *p2xs_sv_ref(SV *, const SV *, int ob);
int p2xs_sv_isobject(SV *);
int p2xs_sv_isa(SV *, const char *);
bool p2xs_sv_derived_from(SV *, const char *);
SV *p2xs_sv_bless(SV *, HV *);
STRLEN p2xs_sv_utf8_upgrade(SV *);
bool p2xs_sv_utf8_downgrade(SV *, bool fail_ok);
bool p2xs_sv_utf8_decode(SV *);
void p2xs_sv_utf8_encode(SV *);
I32 p2xs_looks_like_number(SV *);
int p2xs_grok_number(const char *, STRLEN, UV *);
bool p2xs_grok_atoUV(const char *, UV *, const char **);
UV p2xs_grok_base(const char *, STRLEN *, I32 *, NV *, int base);
NV p2xs_scan_base(const char *, STRLEN, STRLEN *, int base);
CV *p2xs_sv_2cv(SV *);
IO *p2xs_sv_2io(SV *);
MAGIC *p2xs_sv_magicext(SV *, SV *, int, const MGVTBL *, const char *, I32);
int p2xs_sv_unmagic(SV *, int, const MGVTBL *);
MAGIC *p2xs_mg_findext(const SV *, int, const MGVTBL *, int usevtbl);
SV **p2xs_stack_grow(SV **, SV **, SSize_t);
void p2xs_markstack_grow(void);
void p2xs_enter(void);
void p2xs_leave(void);
void p2xs_savetmps(void);
void p2xs_freetmps(void);
void p2xs_save_free(SV *, int ispv);
void p2xs_save_destructor(void (*)(void *), void *, void (*)(PerlInterpreter *, void *));
void p2xs_save_int(int *);
void p2xs_save_i32(I32 *);
void p2xs_save_iv(IV *);
void p2xs_save_bool(bool *);
void p2xs_save_ptr(void **);
I32 p2xs_call_sv(SV *, I32);
I32 p2xs_call_pv(const char *, I32);
I32 p2xs_call_method(const char *, I32);
I32 p2xs_call_argv(const char *, I32, char **);
I32 p2xs_eval_sv(SV *, I32);
SV *p2xs_eval_pv(const char *, I32);
SV *p2xs_errsv(void);
AV *p2xs_newAV(void);
AV *p2xs_av_make(SSize_t, SV **);
SSize_t p2xs_av_len(AV *);
SV **p2xs_av_fetch(AV *, SSize_t, I32);
SV **p2xs_av_store(AV *, SSize_t, SV *);
SV *p2xs_av_delete(AV *, SSize_t);
void p2xs_av_push(AV *, SV *);
SV *p2xs_av_pop(AV *);
SV *p2xs_av_shift(AV *);
void p2xs_av_unshift(AV *, SSize_t);
void p2xs_av_clear(AV *);
void p2xs_av_fill(AV *, SSize_t);
SV **p2xs_av_array(AV *);
HV *p2xs_newHV(void);
HV *p2xs_newHVhv(HV *);
SV **p2xs_hv_fetch(HV *, const char *, I32, I32);
HE *p2xs_hv_fetch_ent(HV *, SV *, I32);
SV **p2xs_hv_store(HV *, const char *, I32, SV *);
HE *p2xs_hv_store_ent(HV *, SV *, SV *);
bool p2xs_hv_exists(HV *, const char *, I32);
SV *p2xs_hv_delete(HV *, const char *, I32, I32);
void p2xs_hv_clear(HV *);
I32 p2xs_hv_iterinit(HV *);
HE *p2xs_hv_iternext(HV *);
char *p2xs_hv_iterkey(HE *, I32 *);
SV *p2xs_hv_iternextsv(HV *, char **, I32 *);
I32 p2xs_hv_count(HV *);
void *p2xs_hv_common(HV *, SV *, const char *, STRLEN, int, int, SV *);
U32 p2xs_hash(const char *, STRLEN);
HV *p2xs_gv_stashpvn(const char *, STRLEN, I32);
SV *p2xs_get_sv(const char *, I32);
AV *p2xs_get_av(const char *, I32);
HV *p2xs_get_hv(const char *, I32);
CV *p2xs_get_cv(const char *, I32);
GV *p2xs_gv_fetchpv(const char *, I32);
GV *p2xs_gv_fetchmethod(HV *, const char *);
SV *p2xs_gv_sv(GV *);
CV *p2xs_newXS(const char *, XSUBADDR_t, const char *, const char *);
CV *p2xs_newCONSTSUB(HV *, const char *, SV *);
SV *p2xs_cv_name(CV *, SV *);
PerlIO *p2xs_perlio_std(int);
PerlIO *p2xs_io_fp(IO *);
SSize_t p2xs_perlio_read(PerlIO *, void *, Size_t);
SSize_t p2xs_perlio_write(PerlIO *, const void *, Size_t);
int p2xs_perlio_printf(PerlIO *, const char *, ...) __attribute__((format(printf, 2, 3)));
int p2xs_perlio_stdoutf(const char *, ...) __attribute__((format(printf, 1, 2)));
int p2xs_perlio_vprintf(PerlIO *, const char *, va_list);
int p2xs_perlio_getc(PerlIO *);
int p2xs_perlio_flush(PerlIO *);
int p2xs_perlio_close(PerlIO *);
PerlIO *p2xs_perlio_open(const char *, const char *);
FILE *p2xs_perlio_file(PerlIO *);
PerlIO *p2xs_perlio_import(FILE *);
void *p2xs_malloc(size_t);
void *p2xs_calloc(size_t, size_t);
void *p2xs_realloc(void *, size_t);
char *p2xs_savepvn(const char *, STRLEN);
char *p2xs_ninstr(const char *, const char *, const char *, const char *);
char *p2xs_rninstr(const char *, const char *, const char *, const char *);
Size_t p2xs_strlcpy(char *, const char *, Size_t);
Size_t p2xs_strlcat(char *, const char *, Size_t);
char *p2xs_form(const char *, ...) __attribute__((format(printf, 1, 2)));
char *p2xs_vform(const char *, va_list *);
int p2xs_utf8skip(const U8 *);
U8 *p2xs_utf8_hop(const U8 *, SSize_t);
int p2xs_uvchr_skip(UV);
UV p2xs_utf8_to_uvchr_buf(const U8 *, const U8 *, STRLEN *);
U8 *p2xs_uvchr_to_utf8(U8 *, UV);
STRLEN p2xs_utf8_length(const U8 *, const U8 *);
bool p2xs_is_utf8_string(const U8 *, STRLEN);
bool p2xs_is_invariant(const U8 *, STRLEN);
U8 *p2xs_bytes_to_utf8(const U8 *, STRLEN *);
U8 *p2xs_utf8_to_bytes(U8 *, STRLEN *);
void p2xs_croak(const char *, ...) __attribute__((noreturn, format(printf, 1, 2)));
void p2xs_vcroak(const char *, va_list *) __attribute__((noreturn));
void p2xs_croak_sv(SV *) __attribute__((noreturn));
void p2xs_croak_xs_usage(const CV *, const char *) __attribute__((noreturn));
OP *p2xs_die(const char *, ...) __attribute__((format(printf, 1, 2)));
void p2xs_warn(const char *, ...) __attribute__((format(printf, 1, 2)));
void p2xs_vwarn(const char *, va_list *);
void p2xs_warner(U32, const char *, ...) __attribute__((format(printf, 2, 3)));

#include "p2xs_vars.h"

#endif
