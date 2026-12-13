/**\file lib/p5/p5ref.c
  p5 scalar references. Array and hash references are the tuple/table itself
  (so \@a aliases and [..]/{..} are fresh containers); a scalar reference must
  alias the variable: \$x compiles to p5mkref(sub { $x }), the closure captures
  $x in a box (a PNWeakRef, see vm.c OP_PROTO) and the reference object wraps
  that box. $$r reads, $$r = v writes it.

  (c) 2026 perl11.com */
#include <stdio.h>
#include "p5.h"

static PN p5_sref_vt;

/* p5mkref(closure): a SCALAR reference to the first variable the closure captured */
static PN p5_mkref(Potion *P, PN cl, PN self, PN c) {
  PN box = PN_NIL, ref;
  if (PN_IS_PTR(c) && PN_TYPE(c) == PN_TCLOSURE && ((struct PNClosure *)c)->extra >= 2)
    box = ((struct PNClosure *)c)->data[1];
  if (!PN_IS_REF(box)) /* not a captured variable (a lobby global: $a, $b, $,): a box with its value */
    box = potion_ref(P, PN_IS_PTR(c) && PN_TYPE(c) == PN_TCLOSURE ? PN_CLOSURE_CALL2(P, c, P->lobby, PN_NIL) : PN_NIL);
  ref = potion_object_new(P, PN_NIL, p5_sref_vt);
  ((struct PNObject *)ref)->ivars[0] = box;
  return ref;
}
/* p5mkvref(v): \"str" / \f(): a SCALAR (or REF) reference to a fresh box holding a copy of v */
static PN p5_mkvref(Potion *P, PN cl, PN self, PN v) {
  PN box = potion_ref(P, v), ref;
  ref = potion_object_new(P, PN_NIL, p5_sref_vt);
  ((struct PNObject *)ref)->ivars[0] = box;
  PN_TOUCH(ref);
  return ref;
}

static PN p5_deref(Potion *P, PN cl, PN self) {
  return PN_DEREF(((struct PNObject *)self)->ivars[0]);
}
static PN p5_assign(Potion *P, PN cl, PN self, PN v) {
  PN box = ((struct PNObject *)self)->ivars[0];
  PN_DEREF(box) = v;
  PN_TOUCH(box);
  return v;
}
static PN p5_sref_kind(Potion *P, PN self) { /* SCALAR, REF or GLOB: what the reference points to */
  PN v = PN_DEREF(((struct PNObject *)self)->ivars[0]);
  PNType t = PN_IS_PTR(v) ? PN_TYPE(v) : 0;
  if (p5_is_glob(P, v)) return PN_STR("GLOB"); /* $x = *foo; ref \$x */
  return (t == PN_TTUPLE || t == PN_TTABLE || t == PN_TCLOSURE || t == potion_class_type(P, p5_sref_vt))
    ? PN_STR("REF") : PN_STR("SCALAR");
}
static PN p5_sref_ref(Potion *P, PN cl, PN self) {
  PN blessed = p5_class_of(P, self);
  if (blessed != PN_NIL) return blessed; /* bless \$x, 'Class' */
  return p5_sref_kind(P, self);
}
/* \$x OP n: OP on the address */
#define P5_SREF_OP(fn, op) static PN fn(Potion *P, PN cl, PN self, PN n) { \
  return potion_send(PN_NUM((intptr_t)((struct PNObject *)potion_fwd(self))->uniq), PN_STR(op), n); }
P5_SREF_OP(p5_sref_add, "+")
P5_SREF_OP(p5_sref_sub, "-")
P5_SREF_OP(p5_sref_mul, "*")
P5_SREF_OP(p5_sref_div, "/")
static PN p5_sref_string(Potion *P, PN cl, PN self) { /* REF(0x..) / GLOB(0x..) like ref(), Class=SCALAR(0x..) when blessed */
  PN t = p5_sref_kind(P, self), cls = p5_class_of(P, self);
  char ty[16], cb[256]; /* potion_str_format allocates before it renders: no pointer into a GC string */
  snprintf(ty, sizeof ty, "%s", PN_STR_PTR(t));
  if (cls != PN_NIL) {
    snprintf(cb, sizeof cb, "%s", PN_STR_PTR(p5_tostr(P, cls)));
    return potion_str_format(P, "%s=%s(0x%lx)", cb, ty, (unsigned long)((struct PNObject *)potion_fwd(self))->uniq);
  }
  return potion_str_format(P, "%s(0x%lx)", ty, (unsigned long)((struct PNObject *)potion_fwd(self))->uniq);
}
/* is V a scalar reference (\$x, \"str")? */
int p5_is_sref(Potion *P, PN v) { return PN_IS_PTR(v) && PN_TYPE(v) == potion_class_type(P, p5_sref_vt); }

/* The one place that turns a p5 value into its string: print/say, join, '.', interpolation,
 * regex subjects, hash keys, file names, sort. Not a `string` method on the core types, that
 * would change core potion's output in every mode. Stringification hooks (overloaded "",
 * tied scalars, ...) belong in the T_OBJECT case before the generic `string` send. */
PN p5_tostr(Potion *P, PN v) {
  if (PN_IS_STR(v)) return v;
  if (v == PN_NIL) return PN_STR0;              /* undef: "" (perl only warns under -w) */
  if (v == PN_TRUE) return PN_STR("1");         /* comparison results are 1 and "" */
  if (v == PN_FALSE) return PN_STR0;
  if (!PN_IS_PTR(v)) return potion_send(v, PN_string); /* integers */
  if (p5_is_listret(v)) return p5_tostr(P, p5_listret_scalar(v)); /* "x" . f(): a sub's list result in scalar context */
  if (p5_class_of(P, v) != PN_NIL) { /* blessed: an overloaded "" */
    PN os = p5_overload_str(P, v);
    if (os != PN_NIL) return os;
  }
  switch (PN_TYPE(v)) {
  case PN_TCLOSURE: {
    PN cls = p5_class_of(P, v);
    if (cls != PN_NIL) {
      char cb[256];
      snprintf(cb, sizeof cb, "%s", PN_STR_PTR(cls)); /* copy: the alloc inside potion_str_format may move cls */
      return potion_str_format(P, "%s=CODE(0x%lx)", cb, (unsigned long)PN_UNIQ(v));
    }
    return potion_str_format(P, "CODE(0x%lx)", (unsigned long)PN_UNIQ(v)); /* each closure (clone) its own: not the shared proto */
  }
  /* the uniq, not the address: the collector moves objects, a reference must stringify the same before and
     after a collection (`$g ne $h` of two copies of one reference was true when a gc ran between them) */
  case PN_TTUPLE: { /* a list in a scalar is an array reference (arrays are flattened at parse time) */
    PN cls = p5_class_of(P, v);
    if (cls != PN_NIL) {
      char cb[256];
      snprintf(cb, sizeof cb, "%s", PN_STR_PTR(cls));
      return potion_str_format(P, "%s=ARRAY(0x%lx)", cb, (unsigned long)PN_UNIQ(v));
    }
    return potion_str_format(P, "ARRAY(0x%lx)", (unsigned long)PN_UNIQ(v));
  }
  case PN_TTABLE: {
    PN cls = p5_class_of(P, v);
    if (cls != PN_NIL) {
      char cb[256];
      snprintf(cb, sizeof cb, "%s", PN_STR_PTR(cls));
      return potion_str_format(P, "%s=HASH(0x%lx)", cb, (unsigned long)PN_UNIQ(v));
    }
    return potion_str_format(P, "HASH(0x%lx)", (unsigned long)PN_UNIQ(v));
  }
  default: /* doubles (%.15g, p5number.c), lists, hashes, objects: their `string` method */
    break;
  }
  return potion_send(v, PN_string);               /* objects: their own `string` method */
}

void p5_ref_init(Potion *P) {
  p5_sref_vt = potion_class(P, 0, 0, PN_TUP(PN_STR("box")));
  potion_gc_root(P, &p5_sref_vt); /* the class object moves with the collector */
  potion_method(P->lobby, "p5mkref", p5_mkref, "c=o");
  potion_method(P->lobby, "p5mkvref", p5_mkvref, "v=o");
  potion_method(p5_sref_vt, "p5deref", p5_deref, 0);
  potion_method(p5_sref_vt, "p5assign", p5_assign, "v=o");
  potion_method(p5_sref_vt, "ref", p5_sref_ref, 0);
  potion_method(p5_sref_vt, "string", p5_sref_string, 0);
  potion_method(p5_sref_vt, "+", p5_sref_add, "n=o"); /* \$x + 0, \$x <=> 1: the address, as SCALAR(0x..) shows it */
  potion_method(p5_sref_vt, "-", p5_sref_sub, "n=o");
  potion_method(p5_sref_vt, "*", p5_sref_mul, "n=o");
  potion_method(p5_sref_vt, "/", p5_sref_div, "n=o");
}
