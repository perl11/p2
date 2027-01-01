/** \file potion.h
  The potion API

  (c) 2008 why the lucky stiff, the freelance professor
  (c) 2013-2015 perl11.com */
/**
\mainpage potion

\see doc/INTERNALS.md

Everything is an object.
Every object is a closure (lambda), even values, variables, classes, types, metaclasses, ...
It's essentially a LISP-1.

PN is either an immediate tagged value for int, bool and nil,
or a ptr to an object.

ops use a three-addresss layout: "dest = op src what" in a single word

The root class is P->lobby, which holds global values and methods.

# Methods use as first three params:
 - Potion *P - the global interpeter singleton (not threaded yet)
 - PN cl     - bound closure, the optional parent enclosing block for the lexical environment.
               This gives shared methods access to any differentiating data
               that might be stored in the closure.
 - PN self   - the object we are acting on

and optionally args, statically typed via signature strings.

# Potion method signatures:

  name=one-char type.
  - o PN (any)
  - N Num
  - & Closure
  - S String
*/
#ifndef POTION_H
#define POTION_H
#include <stdlib.h>


#define POTION_SIG      "p\07\10n"
#define POTION_VMID     0x79

#define POTION_X86      0
#define POTION_PPC      1
#define POTION_ARM      2

#include <limits.h>
#include <stdint.h>
#include <inttypes.h>
#include <string.h>
#include <fcntl.h>
#include <assert.h>
#include "config.h"
#if POTION_WIN32
# include <sys/stat.h>
# define DLLEXPORT __declspec(dllexport)
#else
# define DLLEXPORT
#endif

#define _XSTR(s) _STR(s)
#define _STR(s)  #s

#if HAVE_ASAN_ATTR
# define ATTRIBUTE_NO_ADDRESS_SAFETY_ANALYSIS __attribute__((no_address_safety_analysis))
#else
# define ATTRIBUTE_NO_ADDRESS_SAFETY_ANALYSIS
#endif
#ifdef DEBUG
# ifndef YY_DEBUG
#  define YY_DEBUG
# endif
#endif

//
// types
//
typedef uintptr_t _PN;
typedef unsigned int PN_SIZE, PNType, PNUniq;
typedef struct Potion_State Potion;
typedef volatile _PN PN;
typedef PN (*PNSyntaxParse)(Potion *, PN, char *);

struct PNObject;
struct PNFwd;
struct PNData;
struct PNString;
struct PNBytes;
struct PNDouble;
struct PNClosure;
struct PNProto;
struct PNTuple;
struct PNWeakRef;
struct PNError;
struct PNCont;
struct PNMemory;
struct PNVtable;
struct PNSyntax;

/* patch for issue #1 supplied by joeatwork */
#ifndef __WORDSIZE
# if PN_SIZE_T == 8
#  define __WORDSIZE 64
# else
#  define __WORDSIZE 32
# endif
#endif

#define PN_TNIL         0x250000    /// NIL is magic 0x250000 (type 0)
#define PN_TNUMBER      (1+PN_TNIL) /// TNumber is Int, or if fwd'd a TDouble
#define PN_TBOOLEAN     (2+PN_TNIL)
#define PN_TDOUBLE      (3+PN_TNIL) //is a Number, no arbitrary prec. yet
#define PN_TINTEGER     (4+PN_TNIL) //is a Number
#define PN_TSTRING      (5+PN_TNIL)
#define PN_TWEAK        (6+PN_TNIL)
#define PN_TCLOSURE     (7+PN_TNIL)
#define PN_TTUPLE       (8+PN_TNIL)
#define PN_TSTATE       (9+PN_TNIL)
#define PN_TFILE        (10+PN_TNIL) //0a
#define PN_TOBJECT      (11+PN_TNIL) //0b
#define PN_TVTABLE      (12+PN_TNIL) //0c
#define PN_TSOURCE      (13+PN_TNIL) //0d
#define PN_TBYTES       (14+PN_TNIL) //0e
#define PN_TPROTO       (15+PN_TNIL) //0f
#define PN_TLOBBY       (16+PN_TNIL) //10
#define PN_TTABLE       (17+PN_TNIL) //11
#define PN_TLICK        (18+PN_TNIL) //12
#define PN_TFLEX        (19+PN_TNIL) //13
#define PN_TSTRINGS     (20+PN_TNIL) //14
#define PN_TERROR       (21+PN_TNIL) //15
#define PN_TCONT        (22+PN_TNIL) //16
#define PN_TBIGINT      (23+PN_TNIL) //17 an integer beyond the tagged range (libtommath limbs)
#define PN_TUSER        (24+PN_TNIL) //18

#define vPN(t)          struct PN##t * volatile
#define PN_TYPE(x)      potion_type((PN)(x))
#define PN_VTYPE(x)     (((struct PNObject *)(x))->vt)
#define PN_TYPE_ID(t)   ((t)-PN_TNIL)
#define PN_VTABLE(t)    (PN_FLEX_AT(P->vts, PN_TYPE_ID(t)))
#define PN_TYPECHECK(t) (PN_TYPE_ID(t) >= 0 && PN_TYPE_ID(t) < PN_FLEX_SIZE(P->vts))

#define PN_NIL          ((PN)0)
#define PN_ZERO         ((PN)1)   //i.e. PN_NUM(0)
#define PN_FALSE        ((PN)2)
#define PN_TRUE         ((PN)6)
#define PN_PRIMITIVE    7
#define PN_REF_MASK     ~7
#define PN_NONE         ((PN_SIZE)-1)
/// sentinel default of the hidden $__aN parameters of p5 subs using \@_ (see p5_sub_proto)
#define PN_P5NOARG      PN_NUM(0x2a5a5a5a)
#define POTION_FWD      0xFFFFFFFE
#define POTION_COPIED   0xFFFFFFFF

#define NIL_NAME        "nil" // "undef" in p2
#define NILKIND_NAME    "NilKind"

#define PN_FINTEGER     1
#define PN_FBOOLEAN     2
/* PN_TEST evaluates its argument once: callers pass calls (PN_TEST(potion_send(..))) */
static inline int potion_test(PN v) { return v != PN_FALSE && v != PN_NIL; }
#ifdef P2
// in perl there is a lot more false: undef, 0, "0", "", (), 0.0, 0E0 (the NUMBERS are
// false, potion_double normalizes them to PN_ZERO); the STRINGS "00", "0.0" and "0E0"
// are true, and so is {} (and every tuple, also the empty one).
// PN_STR0 and PN_STR_ZERO are the interned "" and "0" (see the JIT test in vm-x86.c).
// Every tuple is true, also the empty one, as in the JIT: an array is its own reference ([] is true
// in perl), `if (@a)` is turned into a length test by the p5 grammar (p5_cond).
//Beware: TEST1(PN_NUM(0)) vs TEST(0<1) i.e. test1(1) vs test(1)
#define PN_TEST(v)      potion_test((PN)(v))
#define PN_TEST1(v)     ((PN)(v) != PN_FALSE && (PN)(v) != PN_NIL \
                         && (PN)(v) != PN_ZERO && (PN)(v) != PN_STR0 \
                         && (PN)(v) != PN_STR_ZERO)
#else
#define PN_TEST(v)      potion_test((PN)(v))
#define PN_TEST1(v)     ((PN)(v) != PN_FALSE && (PN)(v) != PN_NIL)
#endif
///\class PNBoolean
/// From cmp (x<y) to immediate object (no struct) 0x...2. PN_TRUE (0x6) or PN_FALSE (0x2)
#define PN_BOOL(v)      ((v) ? PN_TRUE : PN_FALSE) // v is a C condition (a comparison or PN_TEST), not a PN
#define PN_IS_PTR(v)    (!PN_IS_INT(v) && ((PN)(v) & PN_REF_MASK))
#define PN_IS_NIL(v)    ((PN)(v) == PN_NIL)
#define PN_IS_BOOL(v)   ((PN)(v) & PN_FBOOLEAN)
#define PN_IS_INT(v)    ((PN)(v) & PN_FINTEGER)
#define PN_IS_DBL(v)    (PN_IS_PTR(v) && ({PNType _t = potion_qptr_type((PN)v); _t == PN_TNUMBER || _t == PN_TDOUBLE;}))
#define PN_IS_BIG(v)    (PN_IS_PTR(v) && potion_qptr_type((PN)(v)) == PN_TBIGINT)
#define PN_IS_NUM(v)    (PN_IS_INT(v) || PN_IS_DBL(v) || PN_IS_BIG(v))
#define PN_IS_TUPLE(v)  (PN_IS_PTR(v) && (potion_ptr_type((PN)v) == PN_TTUPLE))
#define PN_IS_STR(v)    (PN_IS_PTR(v) && (potion_ptr_type((PN)v) == PN_TSTRING))
#define PN_IS_TABLE(v)  (PN_IS_PTR(v) && (potion_ptr_type((PN)v) == PN_TTABLE))
#define PN_IS_CLOSURE(v) (PN_IS_PTR(v) && (potion_ptr_type((PN)v) == PN_TCLOSURE))
#define PN_IS_PROTO(v)   (PN_IS_PTR(v) && (potion_ptr_type((PN)v) == PN_TPROTO))
#define PN_IS_REF(v)     (PN_IS_PTR(v) && (potion_ptr_type((PN)v) == PN_TWEAK))
#define PN_IS_METACLASS(v) (((struct PNVtable *)v)->meta == PN_NIL)
#define PN_IS_FFIPTR(p)  ((PN_IS_PTR(p) && !(p >= (_PN)P->mem && p <= (_PN)P->mem->birth_hi)) \
			  || (!PN_IS_PTR(p) && p > (_PN)P->mem->birth_hi))

#define PN_CHECK_STR(obj)  if (!PN_IS_STR(obj)) return potion_type_error_want(P, ""#obj, (PN)obj, "String")
#define PN_CHECK_STRB(obj) if (!PN_IS_STR(obj) || (PN_TYPE(obj) != PN_TBYTES)) return potion_type_error_want(P, ""#obj, (PN)obj, "String or Bytes")
#define PN_CHECK_NUM(obj)  if (!PN_IS_NUM(obj)) return potion_type_error_want(P, ""#obj, (PN)obj, "Number")
#define PN_CHECK_INT(obj)  if (!PN_IS_INT(obj)) return potion_type_error_want(P, ""#obj, (PN)obj, "Integer")
#define PN_CHECK_DBL(obj)  if (!PN_IS_DBL(obj)) return potion_type_error_want(P, ""#obj, (PN)obj, "Double")
#define PN_CHECK_BOOL(obj) if (!PN_IS_BOOL(obj)) return potion_type_error_want(P, ""#obj, (PN)obj, "Bool")
#define PN_CHECK_TUPLE(obj)   if (!PN_IS_TUPLE(obj)) return potion_type_error_want(P, ""#obj, (PN)obj, "Tuple")
#define PN_CHECK_CLOSURE(obj) if (!PN_IS_CLOSURE(obj)) return potion_type_error_want(P, ""#obj, (PN)obj, "Closure")
//exact only. TODO check derived types, parents and mixins via bind
#define PN_CHECK_TYPE(obj,type) if (type != PN_TYPE(obj)) return potion_type_error(P, (PN)obj)
#ifdef DEBUG
#define DBG_CHECK_TYPE(obj,type) PN_CHECK_TYPE(obj,type)
#define DBG_CHECK_NUM(obj) PN_CHECK_NUM(obj)
#define DBG_CHECK_INT(obj) PN_CHECK_INT(obj)
#define DBG_CHECK_DBL(obj) PN_CHECK_DBL(obj)
#define DBG_CHECK_TUPLE(obj) PN_CHECK_TUPLE(obj)
#else
#define DBG_CHECK_TYPE(obj,type)
#define DBG_CHECK_NUM(obj)
#define DBG_CHECK_INT(obj)
#define DBG_CHECK_DBL(obj)
#define DBG_CHECK_TUPLE(obj)
#endif

///\class PNInteger
/// Either a PN_INT immediate object (no struct) 0x...1
///        Integer: 31bit/63bit shifted off the last 1 bit
/// or a PNDouble double.
///\see PN_NUM (int to obj), PN_INT (obj to int), PN_IS_INT (is num obj?)
#define PN_NUM(i)       ((PN)(((uintptr_t)(intptr_t)(i) << 1) | PN_FINTEGER))
#define PN_INT(x)       ((intptr_t)(x) >> 1) /* 64 bit also where long has 32 (win64) */
#define PN_DBL(num)     (PN_IS_INT(num) ? (double)PN_INT(num) : ((struct PNDouble *)num)->value)
typedef _PN (*PN_F)(Potion *, PN, PN, ...);
/* Array-argument ABI for ahead-of-time C functions. */
typedef PN (*PN_C_F)(Potion *, PN, PN, PN *);
#define PN_PREC 16
#define PN_RAND()       PN_NUM(potion_rand_int())
#define PN_STR(x)       potion_str(P, x)
#define PN_STRN(x, l)   potion_str2(P, x, l)
#define PN_STRCAT(a, b) potion_strcat(P, (a), (b))
#define PN_STR_PTR(x)   potion_str_ptr(x)                     ///<\memberof PNString \memberof PNBytes
#define PN_STR_LEN(x)   ((struct PNString *)(x))->len         ///<\memberof PNString
#define PN_STR_B(x)     potion_bytes_string(P, PN_NIL, x)     ///<\memberof PNBytes
#define PN_CLOSURE(x)   ((struct PNClosure *)(x))             ///<\memberof PNClosure
#define PN_CLOSURE_F(x) ((struct PNClosure *)(x))->method     ///<\memberof PNClosure
#define PN_PROTO(x)     ((struct PNProto *)(x))               ///<\memberof PNProto
#define PN_FUNC(f, s)   potion_closure_new(P, (PN_F)f, potion_sig(P, s), 0) ///<\memberof PNClosure
#define PN_DEREF(x)     ((struct PNWeakRef *)(x))->data       ///<\memberof PNWeakRef
#define PN_DATA(x)      ((struct PNData *)(x))->data          ///<\memberof PNData
#define PN_TOUCH(x)     potion_gc_update(P, (PN)(x))
#define PN_ALIGN(o, x)   (((((o) - 1) / (x)) + 1) * (x))

#define PN_OBJECT_HEADER \
  PNType vt; \
  PNUniq uniq

#define PN_FLEX(N, T)    typedef struct { PN_OBJECT_HEADER; PN_SIZE len; PN_SIZE siz; T ptr[]; } N
#define PN_FLEX_AT(N, I) ((PNFlex *)(N))->ptr[I]
#define PN_FLEX_SIZE(N)  ((PNFlex *)(N))->len

#if PN_SIZE_T == 4
#define PN_NUMHASH(x)   x
#else
#define PN_NUMHASH(x)   (PNUniq)((x)>>33^(x)^(x)<<11)
#endif
#define PN_UNIQ(x)      (PN_IS_PTR(x) ? ((struct PNObject *)(x))->uniq : PN_NUMHASH(x))

#define AS_STR(x)       PN_STR_PTR(potion_send(x, PN_string))
#ifdef DEBUG
#define DBG_t(...) \
  if (P->flags & DEBUG_TRACE) fprintf(stderr, __VA_ARGS__)
#define DBG_v(...) \
  if (P->flags & DEBUG_VERBOSE) fprintf(stderr, __VA_ARGS__)
#define DBG_vt(...) \
  if (P->flags & DEBUG_VERBOSE && P->flags & DEBUG_TRACE) fprintf(stderr, __VA_ARGS__)
#define DBG_vi(...) \
  if (P->flags & DEBUG_VERBOSE && P->flags & DEBUG_INSPECT) fprintf(stderr, __VA_ARGS__)
#define DBG_c(...) \
  if (P->flags & DEBUG_COMPILE) fprintf(stderr, __VA_ARGS__)
#else
#define DBG_t(...)
#define DBG_v(...)
#define DBG_vt(...)
#define DBG_vi(...)
#define DBG_c(...)
#endif

#define PN_IS_EMPTY(T)  (PN_TUPLE_LEN(T) == 0)           ///<\memberof PNTuple
#define PN_TUP0()       potion_tuple_empty(P)            ///<\memberof PNTuple
#define PN_TUP(X)       potion_tuple_new(P, X)           ///<\memberof PNTuple
#define PN_PUSH(T, X)   potion_tuple_push(P, T, (PN)(X))   ///<\memberof PNTuple
#define PN_SHIFT(T)     potion_tuple_shift(P, 0, T)      ///<\memberof PNTuple
#define PN_GET(T, X)    potion_tuple_find(P, T, X)       ///<\memberof PNTuple
#define PN_PUT(T, X)    potion_tuple_push_unless(P, T, X) ///<\memberof PNTuple
#define PN_GET_TUPLE(t) ((struct PNTuple *)potion_fwd((PN)t)) ///<\memberof PNTuple
#define PN_TUPLE_LEN(t) PN_GET_TUPLE(t)->len             ///<\memberof PNTuple
#define PN_TUPLE_AT(t, n) PN_GET_TUPLE(t)->set[n]        ///<\memberof PNTuple
///\memberof PNTuple
#define PN_TUPLE_COUNT(T, I, B) ({ \
    struct PNTuple * volatile __t##I = PN_GET_TUPLE(T); \
    if (__t##I->len != 0) { \
      PN_SIZE I; \
      for (I = 0; I < __t##I->len; I++) B \
    } \
  })
///\memberof PNTuple
#define PN_TUPLE_EACH(T, I, V, B) ({ \
    struct PNTuple * volatile __t##V = PN_GET_TUPLE(T); \
    if (__t##V->len != 0) { \
      PN_SIZE I; \
      for (I = 0; I < __t##V->len; I++) { \
        PN V = __t##V->set[I]; \
        B \
      } \
    } \
  })

///
/// standard objects act like C structs
/// the fields are defined by the type
/// and it's a fixed size, not volatile.
///
struct PNObject {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  PN ivars[];
};

///
/// forwarding pointer (in case of
/// reallocation)
///
struct PNFwd {
  unsigned int fwd;
  PN_SIZE siz;
  PN ptr;
};

///
/// struct to wrap arbitrary data that
/// we may want to allocate from Potion.
///
/// constructor: potion_data_alloc()
/// accessor: PN_DATA()
///
struct PNData {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  PN_SIZE siz;
  char data[];
};

/// A compiled greg grammar. Static instances wrap built-in parsers; generated
/// instances retain their .y source, shared-library path and parse entry point.
struct PNSyntax {
  PN_OBJECT_HEADER;
  PN name;
  PN source;
  PN path;
  PN library;
  PN entry;
  PN data;
};

///
/// strings are immutable UTF-8, the ID is
/// incremental and they may be garbage
/// collected. (non-volatile)
///
struct PNString {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  PN_SIZE len;
  char chars[];
};

///
/// byte strings are raw character data,
/// volatile, may be appended/changed.
///
struct PNBytes {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  PN_SIZE len;
  PN_SIZE siz;
  char chars[];
};

/// PN_MANTISSA the last part of ->real
#define PN_MANTISSA(d, n) d->real[1 + n]

///
/// doubles are floating point numbers
/// stored as binary data. immutable.
///
struct PNDouble {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  double value;
};

///
/// an arbitrary precision integer, only for integers that do not fit a tagged integer (|n| >= 2**62):
/// the sign and the libtommath limbs (mp_digit) inline in the object, so the collector needs no
/// finalizer. `value` is the approximating double, at the same place as in PNDouble, so PN_DBL works.
///
struct PNBigInt {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  double value;
  int sign;          ///< 0 positive, 1 negative (mp_int.sign)
  int used;          ///< number of limbs
  int dbytes;        ///< used * sizeof(mp_digit), a multiple of 8
  int pad;
  uint64_t dp[];     ///< the mp_digit limbs, little endian
};
/// libtommath bigints (core/bigint.c). Integer operands are tagged integers or PNBigInt, results are
/// normalized: a tagged integer when it fits, else a PNBigInt.
PN potion_big_from_i64(Potion *, int64_t);
PN potion_big_from_u64(Potion *, uint64_t);
PN potion_big_from_str(Potion *, const char *, int radix); ///< nil on a syntax error
int potion_big_in64(PN);                 ///< 1 if within perl's IV/UV range -2**63 .. 2**64-1
int potion_big_to_u64(PN, uint64_t *);   ///< 1 if the value (any sign: two's complement) is within 64 bits
PN potion_big_add(Potion *, PN, PN);
PN potion_big_sub(Potion *, PN, PN);
PN potion_big_mul(Potion *, PN, PN);
PN potion_big_div(Potion *, PN, PN);     ///< truncating, nil on division by zero
PN potion_big_mod(Potion *, PN, PN);     ///< sign of the divisor, nil on division by zero
PN potion_big_pow(Potion *, PN, unsigned long);
PN potion_big_neg(Potion *, PN);
PN potion_big_and(Potion *, PN, PN);     ///< non-negative operands, arbitrary size (nil otherwise)
PN potion_big_or(Potion *, PN, PN);
PN potion_big_xor(Potion *, PN, PN);
PN potion_big_shl(Potion *, PN, unsigned long);
PN potion_big_shr(Potion *, PN, unsigned long);
int potion_big_cmp(PN, PN);              ///< -1 0 1 for integers and bigints
PN potion_big_string(Potion *, PN, int radix);

///
/// a file is wrapper around a file
/// descriptor, non-volatile but mutable.
///
struct PNFile {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  int fd;
  PN path;
  mode_t mode;
};

///
/// a closure is an anonymous function, without closed values, \see PNProto
/// non-volatile.
///
struct PNClosure {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  PN_F method;
  PN sig;            ///< signature PNTuple
  int arity;         ///< cached number of declared args, including optional
  int minargs;       ///< cached number of mandatory args, without optional
  PN_SIZE extra;     ///< 0 or 1 if has code attached at data
  PN name;           /// PNString
  PN data[];        ///< code
};

///
/// An AST fragment, non-volatile.
///
enum PN_AST {
  AST_CODE,
  AST_VALUE,
  AST_ASSIGN,
  AST_NOT,
  AST_OR,
  AST_AND,
  AST_CMP,
  AST_EQ,
  AST_NEQ,
  AST_GT,
  AST_GTE,
  AST_LT,
  AST_LTE,
  AST_PIPE,
  AST_CARET,
  AST_AMP,
  AST_WAVY,
  AST_BITL,
  AST_BITR,
  AST_PLUS,
  AST_MINUS,
  AST_INC,
  AST_TIMES,
  AST_DIV,
  AST_REM,
  AST_POW,
  AST_MSG,
  AST_PATH,
  AST_QUERY,
  AST_PATHQ,
  AST_EXPR,
  AST_LIST, /* for TABLE (=,..) and TUPLE (,...) */
  AST_BLOCK,
  AST_LICK, /* [...] */
  AST_PROTO,
  AST_DEBUG
};
struct PNSource {
  PN_OBJECT_HEADER;  	///< PNType vt; PNUniq uniq
  enum PN_AST part;     ///< AST type, avoid -Wswitch (aligned access: 4+4+8+4+24)
  struct PNSource * volatile a[3];///< PNTuple of 1-3 kids, \see ast.c
  // luxury for reflection only: debugging, error messages
  struct {
#if PN_SIZE_T != 8
    PNType fileno:16;
    PNType lineno:16;
#else
    PNType fileno:32;
    PNType lineno:32;
#endif
  } loc;                ///< bitfield of fileno and lineno
  PN line;              ///< PNString of src line
};

///
/// a prototype is compiled source code, a closure block (lambda)
/// non-volatile.
///
struct PNProto {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  PN source; ///< program name or enclosing scope
  PN sig;    ///< argument signature
  PN stack;  ///< size of the stack
  PN paths;  ///< paths (instance variables)
  PN locals; ///< local variables
  PN upvals; ///< variables in upper scopes
  PN values; ///< numbers, strings, etc.
  PN protos; ///< nested closures
  PN debugs; ///< tree parts
  PN tree;   ///< abstract syntax tree
  PN_SIZE pathsize, localsize, upvalsize;
  PN asmb;   ///< assembled instructions
  PN_F jit;  ///< jit function pointer
  int arity; ///< cached sig arity (number of args)
  PN name;   ///< PNString
  PN_C_F cfunc; ///< ahead-of-time C entry; NULL for bytecode/JIT prototypes
};

///
/// a tuple is an array of PNs.
/// volatile.
///
struct PNTuple {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  PN_SIZE len;
  PN_SIZE alloc;     ///< overallocate a bit
  PN set[];
};

///
/// a weak ref is used for upvals, it acts as
/// a memory slot, non-volatile but mutable.
///
struct PNWeakRef {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  PN data;
};

///
/// an error, including a description,
/// file location, a brief excerpt.
///
struct PNError {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  PN parent;
  PN message;
  PN line, chr;
  PN excerpt;
};

///
/// a lick is a unit of generic tree data.
///
struct PNLick {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  PN name;  ///< PNString
  PN attr;  ///< PN
  PN inner; ///< "licks" PNTuple or "text" PNString member
};

///
/// a continuation saves the stack and all
/// stack pointers.
///
struct PNCont {
  PN_OBJECT_HEADER;  ///< PNType vt; PNUniq uniq
  PN_SIZE len;
  PN stack[];  // [0] = head of potion stack
               // [1] = current %rsp
               // [2] = current %rbp
               // [3+] = full stack dump, ascending
};

/// the potion type is the 't' in the vtable tuple (m,t)
static inline PN potion_fwd(PN);

/// either immediate (NUM,BOOL,NIL) or a fwd
static inline PNType potion_type(PN obj) {
  if (PN_IS_INT(obj))  return PN_TNUMBER;
  if (PN_IS_BOOL(obj)) return PN_TBOOLEAN;
  if (PN_IS_NIL(obj))  return PN_TNIL;
#if 1
  while (1) {
    struct PNFwd *o = (struct PNFwd *)obj;
    if (o->fwd != POTION_FWD)
      return ((struct PNObject *)o)->vt;
    obj = o->ptr;
  }
#else
  return ((struct PNObject *)potion_fwd(obj))->vt;
#endif
}

/// if obj is guaranteed to be a PTR
static inline PNType potion_ptr_type(PN obj) {
  while (1) {
    struct PNFwd *o = (struct PNFwd *)obj;
    if (o->fwd != POTION_FWD)
      return ((struct PNObject *)o)->vt;
    obj = o->ptr;
  }
}
/// PN_QUICK_FWD - doing a single fwd check after a possible realloc
#define PN_QUICK_FWD(t, obj) \
  if (((struct PNFwd *)obj)->fwd == POTION_FWD) \
    obj = (t)(((struct PNFwd *)obj)->ptr);

/// if obj is guaranteed to be a PTR
/// fwd only once, no loop.
static inline PNType potion_qptr_type(PN obj) {
  PN_QUICK_FWD(PN, obj);
  return ((struct PNObject *)obj)->vt;
}

/// resolve forwarding pointers for mutable types (PNTuple, PNBytes, etc.)
static inline PN potion_fwd(PN obj) {
  while (PN_IS_PTR(obj) && ((struct PNFwd *)obj)->fwd == POTION_FWD)
    obj = ((struct PNFwd *)obj)->ptr;
  return obj;
}

/// quick access to either PNString or PNByte pointer
static inline char *potion_str_ptr(PN s) {
  /* follow the fwd chain before dispatching: a string copied by the GC is
   * marked PN_TSTRING again at the new location, but its old location now
   * holds the PNFwd (vt slot == POTION_FWD). Reading the bytes offset (+24)
   * on a forwarded string returned chars 8 bytes past the real start. */
  s = potion_fwd(s);
  if (((struct PNString *)s)->vt == PN_TSTRING)
    return ((struct PNString *)s)->chars;
  return ((struct PNBytes *)s)->chars;
}

PN_FLEX(PNFlex, PN);
//PN_FLEX(PNAsm, unsigned char);
typedef struct { PN_OBJECT_HEADER; PN_SIZE len; PN_SIZE siz; unsigned char ptr[]; } PNAsm;

///
/// the jit
///
#define OP_MAX 50 // OP_DEBUG+1 was 64, statically allocated in Potion interpreter

/* Opcode emitters share five machine-word argument slots. Concrete targets
 * cast their heterogeneous emitter signatures into this table. Fixed slots
 * are required on Darwin AArch64, whose variadic calling convention passes
 * unnamed arguments differently from ordinary function parameters. */
typedef void (*OP_F)(Potion *, struct PNProto *, PNAsm * volatile *,
                     uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);

/// definition of the jit targets: x86, ppc, arm
typedef struct {
  void (*setup)    (Potion *, struct PNProto * volatile, PNAsm * volatile *);
  void (*stack)    (Potion *, struct PNProto * volatile, PNAsm * volatile *, long);
  void (*registers)(Potion *, struct PNProto * volatile, PNAsm * volatile *, long);
  void (*local)    (Potion *, struct PNProto * volatile, PNAsm * volatile *, long, long);
  void (*upvals)   (Potion *, struct PNProto * volatile, PNAsm * volatile *, long, long, int);
  void (*jmpedit)  (Potion *, struct PNProto * volatile, PNAsm * volatile *, unsigned char *, int);
  OP_F op[OP_MAX];
  void (*finish)   (Potion *, struct PNProto * volatile, PNAsm * volatile *);
  void (*mcache)   (Potion *, struct PNVtable * volatile, PNAsm * volatile *);
  void (*ivars)    (Potion *, PN, PNAsm * volatile *);
} PNTarget;

///
/// the interpreter
/// (one per thread, houses its own garbage collector)
///

typedef enum {
  EXEC_VM = 0,      ///< bytecode (switch or cgoto)
  EXEC_JIT = 1,     ///< JIT if detected at config-time (x86, ppc)
  EXEC_DEBUG = 2,   ///< -d: instrumented bytecode (line stepping) or just slow runloop?
  EXEC_CHECK = 3,   ///< -c stop after compilation
  EXEC_COMPILE = 4, ///< to bytecode (dumpbc)
  MAX_EXEC = 5      ///< sanity-check (possible stack overwrites by callcc)
} exec_mode_t;

// P->flags: the exclusive exec enum 0-4 in the low EXEC_BITS bits, then the exclusive syntax
// mode in the next SYNTAX_BITS bits (a value, not bit flags), then the inclusive debugging flags.
// Read them with PN_EXEC_MODE / PN_SYNTAX, set the syntax with PN_SET_SYNTAX.
#define EXEC_BITS 4   ///< 0-4
#define SYNTAX_BITS 3 ///< 0-7: unset, potion, p5, p6, sql, 3 free

typedef enum {
  MODE_STD    = 1<<EXEC_BITS,   ///< 0x10 plain potion syntax (bin/potion leaves it 0)
  MODE_P2     = 2<<EXEC_BITS,   ///< 0x20 p5 syntax with the p2 extensions (bin/p2, -E)
  MODE_P6     = 3<<EXEC_BITS,   ///< 0x30 p6 syntax (-6, .p6/.raku, use v6)
  MODE_SQL    = 4<<EXEC_BITS,   ///< 0x40 sql statements (--sql, .sql): libsyntax-sql, sqlite3
  MAX_SYNTAX  = (1<<(EXEC_BITS+SYNTAX_BITS))-1     ///< 0x7f: the syntax and exec bits together
} syntax_mode_t;

#define PN_SYNTAX_BITS  (((1<<SYNTAX_BITS)-1)<<EXEC_BITS)
#define PN_SYNTAX(P)    ((int)((P)->flags & PN_SYNTAX_BITS))
#define PN_SET_SYNTAX(P, m) ((P)->flags = (Potion_Flags)(((P)->flags & ~PN_SYNTAX_BITS) | (m)))
#define PN_EXEC_MODE(P) ((int)((P)->flags & ((1<<EXEC_BITS)-1)))
#define PN_DEBUGGING(P) (PN_EXEC_MODE(P) == EXEC_DEBUG)

typedef enum {
  // exec + syntax + debug flags:
  DEBUG_INSPECT = 1<<(EXEC_BITS+SYNTAX_BITS),	 // 0x0080
  DEBUG_VERBOSE = 1<<(EXEC_BITS+SYNTAX_BITS+1)	 // 0x0100
#ifdef DEBUG
  ,
  DEBUG_TRACE   = 1<<(EXEC_BITS+SYNTAX_BITS+2),  	 // 0x0200
  DEBUG_PARSE   = 1<<(EXEC_BITS+SYNTAX_BITS+3),	 // 0x0400
  DEBUG_PARSE_VERBOSE = 1<<(EXEC_BITS+SYNTAX_BITS+4),// 0x0800
  DEBUG_COMPILE = 1<<(EXEC_BITS+SYNTAX_BITS+5),	 // 0x1000
  DEBUG_GC      = 1<<(EXEC_BITS+SYNTAX_BITS+6),	 // 0x2000
  DEBUG_JIT     = 1<<(EXEC_BITS+SYNTAX_BITS+7)	 // 0x4000
#endif
} Potion_Flags;

/// the global interpreter state P. currently singleton (not threads yet)
typedef void (*PotionCleanup)(Potion *, void *);
struct PNCleanup {
  PotionCleanup fn;
  void *data;
};
/// a native resource of a GC object: fn(P, data) runs when a collection finds the object dead (core/gc.c)
struct PNFinalizer {
  PN obj;
  PotionCleanup fn;
  void *data;
};

struct Potion_State {
  PN_OBJECT_HEADER;        ///< PNType vt; PNUniq uniq
  PNTarget target;         ///< the jit
  struct PNTable *strings; ///< table of all strings
  PN lobby;                ///< root namespace
  PNFlex * volatile vts;   ///< built in types
  Potion_Flags flags;      ///< vm flags: execution model and debug flags
  struct PNMemory *mem;    ///< allocator/gc
  PN call, callset;        ///< generic call and setter
  int prec;                ///< double precision

  //parser-only:
  PN input, source;        ///< parser input and output (AST)
  int yypos;               ///< parser buffer position
  PNAsm * volatile pbuf;   ///< parser buffer
  PN dqpieces;              ///< scratch: double-quoted string interpolation pieces
  struct PNParseRoot {     ///< GC roots of the running greg parses, innermost first
    PN *ss;                ///<   &G->ss,
    PN **vals;             ///<   &G->vals (realloc'ed),
    int *nvals;            ///<   &G->valslen
    struct PNParseRoot *prev; ///< enclosing parse (a require inside an action)
    void (*abort)(void *);  ///< frees the parse when a longjmp (eval syntax error) leaves it, or NULL
    void *parse;            ///<   its argument
  } *parse_roots;          ///< NULL when not parsing.
  int (*syntax_error_hook)(Potion *P, struct PNSource *t, const char *msg);
                                       ///< p5: inside an eval a syntax/compile error sets $@ and
                                       ///< longjmps instead of exiting (NULL: fatal, as before)
  PN line;                 ///< currently parsed line (for debug)
  PN_SIZE fileno;          ///< currently parsed file
  PN unclosed;             ///< used by parser for named block endings
  PN **gc_roots;           ///< slots outside the GC heap which hold GC pointers, see potion_gc_root
  int ngc_roots, gc_roots_cap;
  struct PNCleanup *cleanups; ///< deterministic cleanup for native allocations
  int ncleanups, cleanup_cap;
  struct PNFinalizer *fins;   ///< weak: the objects with native resources, see potion_gc_finalizer
  int nfins, fins_cap;
  int p5args;              ///< a p5 sub reads \@_: jit call sites pad the arguments with PN_P5NOARG
  PN (*numcmp_hook)(Potion *P, PN a, PN b, const char *op, int *handled);
                           ///< p5: < <= > >= with an object operand (use overload), NULL: numeric
};

///
/// the garbage collector
///
/* the exact object start maps of the conservative stack scan, in every build: without them a stale
 * stack word into the middle of an object (a JIT code buffer holding `cmp $0x25000c, (%rax)`) passed
 * the alignment and size check and was copied as a vtable (op/append.t on FreeBSD, test/p5/tie-scope.t
 * on OpenBSD, depending on the heap layout); on Windows stale integers collide with the small heap
 * addresses (0xec2c70). The cost is one byte store per allocation. */
#define P2_GCMAP 1
struct PNMemory {
  /// the birth region
  volatile void *birth_lo, *birth_hi, *birth_cur;
  volatile void **birth_storeptr;

  /// the old region (TODO: consider making the old region common to all threads)
  volatile void *old_lo, *old_hi, *old_cur;

  volatile int collecting, dirty, pass, majors, minors;
  void *cstack;  ///< machine stack start
  void *protect; ///< end of protected memory
#ifdef P2_GCMAP
  /// one byte per 8 bytes of the region, 1 at the start of an object: the conservative stack scan
  /// only accepts real object starts (a stale word into a code buffer looked like an object)
  unsigned char *birth_map, *old_map;
  unsigned char *copy_map; void *copy_lo; ///< where gc_copy records the starts of the copies
#endif
#ifdef DEBUG
  double time;
#endif
};

/* the base of the conservatively scanned C stack: the frame address of main, above all of its
 * locals (the address of one local left its neighbours outside the scanned range, depending on
 * how the compiler laid out main's frame) */
#if (defined(__GNUC__) || defined(__clang__)) && POTION_STACK_DIR < 0
#define POTION_INIT_STACK(x) \
  PN __##x = 0x571FF; void *x = ((void)__##x, __builtin_frame_address(0))
#else
#define POTION_INIT_STACK(x) \
  PN __##x = 0x571FF; void *x = (void *)&__##x
#endif
void potion_set_argv0(const char *);
void potion_garbagecollect(Potion *, int, int);
void potion_gc_root(Potion *, PN *);
void potion_gc_unroot(Potion *, PN *);
PN_SIZE potion_type_size(Potion *, const struct PNObject *);
unsigned long potion_rand_int();
double potion_rand_double();

/// quick inline allocation
static inline void *potion_gc_alloc(Potion *P, PNType vt, int siz) {
  struct PNMemory *M = P->mem;
  struct PNObject *res = 0;
  if (siz < sizeof(struct PNFwd))
    siz = sizeof(struct PNFwd);
  siz = PN_ALIGN(siz, 8); // force 64-bit alignment
  /*@ assert Value: mem_access: \valid_read(&M->dirty); */
  /*@ assert
    Value: ptr_comparison:
    \pointer_comparable((char *)M->birth_cur+siz,
                        (char *)M->birth_storeptr-2); */
  assert(M);
  assert(M->birth_cur);
  assert(M->birth_storeptr);
#ifdef P2_GCSTRESS /* make CFLAGS=-DP2_GCSTRESS: P2_GCSTRESS=N in the environment collects at every Nth allocation after potion_init */
  { static long gcs_n; static int gcs_every = -1;
    if (gcs_every < 0) { const char *e = getenv("P2_GCSTRESS"); gcs_every = e ? atoi(e) : 0; }
    if (gcs_every > 0 && (char *)M->protect - (char *)M > 4096 && ++gcs_n % gcs_every == 0)
      potion_garbagecollect(P, siz + 4 * sizeof(double), 0); }
#endif
  if (M->dirty || (char *)M->birth_cur + siz >= (char *)M->birth_storeptr - 2)
    potion_garbagecollect(P, siz + 4 * sizeof(double), 0);
  res = (struct PNObject *)M->birth_cur;
  res->vt = vt;
  res->uniq = (PNUniq)potion_rand_int();
#ifdef P2_GCMAP
  M->birth_map[((char *)res - (char *)M->birth_lo) >> 3] = 1;
#endif
  M->birth_cur = (char *)res + siz;
  return (void *)res;
}

// TODO: mmap already inits to zero?
static inline void *potion_gc_calloc(Potion *P, PNType vt, int siz) {
  return potion_gc_alloc(P, vt, siz);
}

static inline void potion_gc_note(Potion *P, PN x) {
  struct PNMemory *M = P->mem;
  if ((x > (PN)M->birth_lo && x < (PN)M->birth_hi && (x < (PN)M || x >= (PN)M->protect)) ||
      x == (PN)M->birth_storeptr[1] ||
      x == (PN)M->birth_storeptr[2] ||
      x == (PN)M->birth_storeptr[3])
       return;
  *(M->birth_storeptr--) = (void *)x;
  if ((void **)M->birth_storeptr - 4 <= (void **)M->birth_cur)
    potion_garbagecollect(P, POTION_PAGESIZE, 0);
}

/// write barrier. A realloc'ed object leaves a forwarding stub: record the stub
/// (its ptr must follow a moving copy) and the live copy (a protected copy is
/// never scanned unless recorded, else it keeps stale pointers to young objects)
static inline void potion_gc_update(Potion *P, PN x) {
  if (PN_IS_PTR(x)) {
    PN live = potion_fwd(x);
    if (live != x) potion_gc_note(P, live);
  }
  potion_gc_note(P, x);
}

/// the same without collecting: potion_gc_realloc's new object still has the size fields of the old
/// one (the caller grows it afterwards), a collection there would copy it truncated and the caller
/// would write past the copy. The collection happens at the next allocation instead.
static inline void potion_gc_update_nogc(Potion *P, PN x) {
  struct PNMemory *M = P->mem;
  PN notes[2];
  int i, n = 0;
  if (PN_IS_PTR(x)) {
    PN live = potion_fwd(x);
    if (live != x) notes[n++] = live;
  }
  notes[n++] = x;
  for (i = 0; i < n; i++) {
    PN y = notes[i];
    if ((y > (PN)M->birth_lo && y < (PN)M->birth_hi && (y < (PN)M || y >= (PN)M->protect)) ||
        y == (PN)M->birth_storeptr[1] || y == (PN)M->birth_storeptr[2] || y == (PN)M->birth_storeptr[3])
      continue;
    *(M->birth_storeptr--) = (void *)y;
  }
}

static inline void *potion_gc_realloc(Potion *P, PNType vt, struct PNObject * volatile obj, PN_SIZE sz) {
  void *dst = 0;
  PN_SIZE oldsz = 0;

  if (obj != NULL) {
    oldsz = potion_type_size(P, (const struct PNObject *)obj);
    if (oldsz >= sz)
      return (void *)obj;
  }

  if (obj != NULL) potion_gc_root(P, (PN *)&obj);
  dst = potion_gc_alloc(P, vt, sz);
  if (obj != NULL) potion_gc_unroot(P, (PN *)&obj);
  if (obj != NULL) {
    memcpy(dst, (void *)obj, oldsz);
    ((struct PNFwd *)obj)->fwd = POTION_FWD;
    ((struct PNFwd *)obj)->siz = oldsz;
    ((struct PNFwd *)obj)->ptr = (PN)dst;
    potion_gc_update_nogc(P, (PN)obj);
  }

  return dst;
}

///\memberof PNData
#define P6_SLIPUNIQ 0xFFFFFFF5u ///< the uniq of a raku Slip tuple: its items are spliced into the list it is put into
/// default constructor for PNData user-objects, as PN_TUSER type
/// \see also PNWeakRef to store external pointers only
static inline struct PNData *potion_data_alloc(Potion *P, int siz) {
  struct PNData *data = potion_gc_alloc(P, PN_TUSER, sizeof(struct PNData) + siz);
  data->siz = siz;
  return data;
}

///
/// internal errors
///
#define POTION_OK       0
#define POTION_NO_MEM   8910

///
/// method caches
/// (more great stuff from ian piumarta)
///
#define potion_send(RCV, MSG, ARGS...) ({ \
    PN _r = (PN)(RCV); \
    PN _c = potion_bind(P, _r, (MSG)); \
    if (PN_IS_CLOSURE(_c)) { \
      PN _callargs[] = { _r, ##ARGS }; \
      _c = potion_call(P, _c, sizeof(_callargs) / sizeof(PN), _callargs); \
    } \
    _c; \
  })

#define potion_method(RCV, MSG, FN, SIG) \
  potion_send(RCV, PN_def, potion_str(P, MSG), PN_FUNC(FN, SIG))
#define potion_class_method(RCV, MSG, FN, SIG) \
  potion_send(((struct PNVtable *)(RCV))->meta, PN_def, potion_str(P, MSG), PN_FUNC(FN, SIG))

/// common method names in GC protected area
extern PN PN_allocate, PN_break, PN_call, PN_class, PN_compile,
  PN_continue, PN_def, PN_delegated, PN_else, PN_elsif, PN_if,
  PN_lookup, PN_loop, PN_print, PN_redo, PN_return, PN_self, PN_string,
  PN_while;
extern PN PN_add, PN_sub, PN_mult, PN_div, PN_rem, PN_pow, PN_bitn, PN_bitl, PN_bitr;
extern PN PN_cmp, PN_number, PN_name, PN_length, PN_size, PN_STR0, PN_STR_ZERO;
extern PN PN_extern, PN_integer;
extern PN pn_filenames;

/// zero values per type
static inline PN potion_type_default(char type) {
  return type == 'N' ? PN_ZERO
       : type == 'I' ? PN_ZERO
       : type == 'S' ? PN_STR0
                     : PN_NIL;
}

///
/// the potion API
///
Potion *potion_create(void *);
void potion_destroy(Potion *);
void potion_cleanup_register(Potion *, PotionCleanup, void *);
void potion_cleanup_unregister(Potion *, PotionCleanup, void *);
void potion_gc_finalizer(Potion *, PN, PotionCleanup, void *);
int potion_gc_finalizer_update(Potion *, PN, void *, void *);
int potion_gc_finalizer_cancel(Potion *, PN, void *);
void potion_gc_weak(Potion *, PN *);
PN potion_error(Potion *, PN, long, long, PN);
void potion_fatal(char *);
void potion_allocation_error(void);
PN potion_io_error(Potion *, const char *);
PN potion_type_error(Potion *, PN);
PN potion_type_error_want(Potion *, const char *, PN, const char *);
void potion_syntax_error(Potion *, struct PNSource *, const char *, ...)
  __attribute__ ((format (printf, 3, 4)));
PNType potion_kind_of(PN);
void potion_p(Potion *, PN);
PN potion_str(Potion *, const char *);
PN potion_str2(Potion *, const char *, size_t);
PN potion_strcat(Potion *P, const char *str, const char *str2);
PN potion_str_add(Potion *P, PN, PN, PN);
PN potion_str_format(Potion *, const char *, ...)
  __attribute__ ((format (printf, 2, 3)));
PN potion_byte_str(Potion *, const char *);
PN potion_byte_str2(Potion *, const char *, size_t len);
PN potion_bytes(Potion *, size_t);
PN potion_bytes_string(Potion *, PN, PN);
PN_SIZE pn_printf(Potion *, PN, const char *, ...)
  __attribute__ ((format (printf, 3, 4)));
void potion_bytes_obj_string(Potion *, PN, PN);
PN potion_bytes_append(Potion *, PN, PN, PN);
void potion_release(Potion *, PN);
PN potion_def_method(Potion *P, PN, PN, PN, PN);
#ifdef POTION_JIT_TARGET
void potion_vtable_mcache(Potion *, PN);
#endif
PN potion_type_new(Potion *, PNType, PN);
PN potion_type_new2(Potion *, PNType, PN, PN);
void potion_type_call_is(Potion *, PN, PN);
void potion_type_callset_is(Potion *, PN, PN);
void potion_type_constructor_is(PN, PN);
char potion_type_char(PNType);
PN potion_class(Potion *, PN, PN, PN);
PN potion_ivars(Potion *, PN, PN, PN);
PN potion_obj_get_call(Potion *, PN);
PN potion_obj_get_callset(Potion *, PN);
PN potion_obj_get(Potion *, PN, PN, PN);
PN potion_obj_set(Potion *, PN, PN, PN, PN);
PN potion_object_new(Potion *, PN, PN);
PN potion_delegated(Potion *, PN, PN);
PN potion_call(Potion *, PN, PN_SIZE, PN * volatile);
int potion_closure_is_vm(PN); ///< is the closure run by the bytecode VM (not JIT, not a C function)?
/*
 * AArch64 targets may give variadic PN_F calls a different argument layout
 * from fixed-arity C and JIT methods. Keep potion_call as the ABI bridge
 * there; other targets retain the direct closure fast path.
 */
#if defined(__aarch64__) || defined(_M_ARM64)
#define PN_CLOSURE_CALL2(P, C, A0, A1) \
  potion_call((P), (C), 2, (PN[]){ (A0), (A1) })
#define PN_CLOSURE_CALL3(P, C, A0, A1, A2) \
  potion_call((P), (C), 3, (PN[]){ (A0), (A1), (A2) })
#else
#define PN_CLOSURE_CALL2(P, C, A0, A1) \
  PN_CLOSURE(C)->method((P), (C), (A0), (A1))
#define PN_CLOSURE_CALL3(P, C, A0, A1, A2) \
  PN_CLOSURE(C)->method((P), (C), (A0), (A1), (A2))
#endif
PN potion_lookup(Potion *, PN, PN, PN);
PN potion_bind(Potion *, PN, PN);
PN potion_message(Potion *, PN, PN);
PN potion_closure_new(Potion *, PN_F, PN, PN_SIZE);
PN potion_callcc(Potion *, PN, PN);
PN potion_ref(Potion *, PN);
PN potion_sig(Potion *, char *);
int potion_sig_find(Potion *, PN, PN);
PN potion_double(Potion *, double);
PN potion_strtod(Potion *, char *, int);
PN potion_num_pow(Potion *, PN, PN, PN);
PN potion_num_rand(Potion *, PN, PN);
PN potion_srand(Potion *, PN, PN, PN);
PN potion_rand(Potion *, PN, PN);
PN potion_sig_at(Potion *, PN, int);
PN potion_sig_name_at(Potion *, PN, int);
int potion_sig_arity(Potion *, PN);
int potion_sig_minargs(Potion *, PN);
PN potion_closure_arity(Potion *, PN, PN);
PN potion_closure_minargs(Potion *, PN, PN);
void potion_define_global(Potion *, PN, PN);

PN potion_obj_add(Potion *, PN, PN);
PN potion_obj_sub(Potion *, PN, PN);
PN potion_obj_mult(Potion *, PN, PN);
PN potion_obj_div(Potion *, PN, PN);
PN potion_obj_rem(Potion *, PN, PN);
PN potion_obj_pow(Potion *, PN, PN);
PN potion_obj_bitn(Potion *, PN);
PN potion_obj_bitl(Potion *, PN, PN);
PN potion_obj_bitr(Potion *, PN, PN);
PN potion_any_cmp(Potion *, PN, PN, PN);

PN potion_tuple_empty(Potion *);
PN potion_tuple_with_size(Potion *, unsigned long);
PN potion_tuple_new(Potion *, PN);
PN potion_tuple_push(Potion *, PN, PN);
PN potion_tuple_push_skipnil(Potion *, PN, PN);
PN_SIZE potion_tuple_push_unless(Potion *, PN, PN);
PN_SIZE potion_tuple_find(Potion *, PN, PN);
PN potion_tuple_at(Potion *, PN, PN, PN);
PN potion_tuple_shift(Potion *, PN, PN);
PN potion_tuple_bsearch(Potion *, PN, PN, PN);
PN potion_tuple_ins_sort(Potion *, PN, PN, PN);
PN potion_tuple_put(Potion *, PN, PN, PN, PN);
PN potion_table_empty(Potion *);
PN potion_table_put(Potion *, PN, PN, PN, PN);
PN potion_table_set(Potion *, PN, PN, PN);
PN potion_table_at(Potion *, PN, PN, PN);
PN potion_lick(Potion *, PN, PN, PN);
PN potion_source_compile(Potion *, PN, PN, PN, PN);
PN potion_source_load(Potion *, PN, PN);
PN potion_source_dump(Potion *, PN, PN, PN, PN);
PN potion_source_dumpbc(Potion *, PN, PN, PN);
PN potion_source_emitc(Potion *, PN, PN, PN);
PN potion_source_emitexe(Potion *, PN, PN, PN);
int potion_exe_build(Potion *, PN, const char *, const char *);
PN potion_c_closure(Potion *, PN, PN_SIZE);
PN potion_c_proto(Potion *, PN, PN, ...);
PN potion_c_call(Potion *, PN, PN_SIZE, PN *);
PN potion_c_method(Potion *, PN, PN, PN);
PN potion_c_run(Potion *, PN, PN, PN, PN_SIZE, PN *);

PN potion_greg_parse(Potion *, PN);
PN potion_syntax(Potion *, const char *);
PN potion_syntax_compile(Potion *, PN, PN);
PN potion_syntax_parse(Potion *, const char *, PN, const char *);
PN potion_sig_string(Potion *, PN, PN);
PN potion_filename_find(Potion *, PN);
PN potion_filename_push(Potion *, PN);

Potion *potion_gc_boot(void *);
void potion_lobby_init(Potion *);
void potion_object_init(Potion *);
void potion_error_init(Potion *);
void potion_primitive_init(Potion *);
void potion_num_init(Potion *);
void potion_bigint_init(Potion *);
void potion_str_hash_init(Potion *);
void potion_str_init(Potion *);
void potion_regex_init(Potion *);
PN potion_regex_match(Potion *, PN, PN, PN);
/// a callout of a pattern, (?C"tag"): the match start and position and the byte ovector so far; 0 continues
typedef int (*potion_regex_callout_fn)(Potion *, void *, const char *, long, long, const size_t *, int);
PN potion_regex_exec(Potion *, PN, PN, long, potion_regex_callout_fn, void *);
extern long potion_regex_nsubst; ///< substitutions made by the last subst
PN potion_regex_last(void); ///< the last pattern that matched (nil before any): perl's empty pattern //
extern int potion_regex_prepost; ///< publish $` and $' after a match (p5 clears it when no source mentions them)
extern void (*potion_regex_error_hook)(Potion *, const char *, PN, size_t); ///< a pattern that does not compile: (message, pattern, offset); p5 dies
/// p5 (?{ code }) blocks: the callout of every match whose pattern has callouts (set by libp5, with its interpreter);
/// its data argument is the subject being matched (a copy, NUL terminated)
void potion_regex_set_callout(Potion *, potion_regex_callout_fn);
PN potion_regex_captures(Potion *, PN, PN, PN);
PN potion_regex_all(Potion *, PN, PN, PN, PN);
void potion_table_init(Potion *);
void potion_syntax_init(Potion *);
void potion_source_init(Potion *);
void potion_lick_init(Potion *);
void potion_compiler_init(Potion *);
void potion_vm_init(Potion *);
void potion_cont_init(Potion *);
#ifndef SANDBOX
void potion_file_init(Potion *);
void potion_loader_init(Potion *);
void potion_loader_add(Potion *, PN path);
void potion_loader_insert(Potion *, long idx, PN path);
PN potion_load(Potion *, PN, PN, PN);
char *potion_find_file(Potion *, char *str, PN_SIZE str_len);
void *potion_dlopen_find(Potion *, char *str);
char *potion_find_require(Potion *, const char *);
/* core/ffi.c: native calls by a signature string (return type, then the argument types) */
void potion_ffi_init(Potion *);
int potion_ffi_size(char);
void *potion_ffi_open(const char *);
void *potion_ffi_sym(void *, const char *);
PN potion_ffi_call(Potion *, void *, const char *, int, PN *, char *, size_t);
PN potion_ffi_func(Potion *, void *, const char *, PN);
void *potion_ffi_callback(Potion *, PN, const char *, char *, size_t);
void potion_ffi_callback_release(Potion *, void *);
#endif
//XXX add this and the ext initializer dynamically to config.h
#if defined(STATIC) || defined(SANDBOX)
void Potion_Init_readline(Potion *);
void Potion_Init_buffile(Potion *);
void Potion_Init_aio(Potion *);
#endif

PN potion_any_is_nil(Potion *, PN, PN);

void potion_dump_stack(Potion *);
/// length of the UTF-8 XID_Start (first) or XID_Continue character at s, else 0 (core/unicode.c)
int potion_uni_ident_len(const char *s, long n, int first);
/// NULL or a message about mixed scripts and confusables in the identifier
const char *potion_uni_ident_check(const char *name, int len);
PN potion_num_string(Potion *, PN, PN);
PN potion_gc_reserved(Potion *, PN, PN);
PN potion_gc_actual(Potion *, PN, PN);
PN potion_gc_fixed(Potion *, PN, PN);

PN potion_parse(Potion *, PN, char*);
PN potion_vm_proto(Potion *, PN, PN, ...);
PN potion_vm_class(Potion *, PN, PN);
PN potion_vm(Potion *, PN, PN, PN, PN_SIZE, PN * volatile);
PN potion_eval(Potion *, PN);
PN potion_run(Potion *, PN, int);
PN_F potion_jit_proto(Potion *, PN);

PN potion_class_find(Potion *, PN);
PNType potion_class_type(Potion *, PN);

int potion_debug_cmd(Potion *, const char *); ///< the :subs :classes :methods :b :B :bl commands of the debugger and the loops

/// C3 method resolution order, shared by the p5 (use mro 'c3') and p6 (multiple `is`) front ends.
#define PN_C3_MAX 64
/// returns the tuple of the direct parents of \a cls (any other value: no parents)
typedef PN (*PN_C3_PARENTS)(Potion *, PN cls, void *ud);
int potion_c3_linearize(Potion *, PN cls, PN_C3_PARENTS parents, void *ud, PN *out);

#endif
