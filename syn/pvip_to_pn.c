/* pvip_to_pn.c -- translate PVIPNode* (pvip/p6 AST) to PNSource (p2 AST)
 *
 * 70% of PVIP nodes map directly to existing PNSource AST nodes.
 * The remaining 30% (junctions, roles, regex, etc.) emit p6_*() runtime
 * calls that are resolved against libp6 at runtime.
 *
 * Exports: PN syntax_parse(Potion *P, PN src, const char *filename)
 *
 * (c) 2014 by perl11.com */

#ifndef P2
# define P2
#endif
#include "p2.h"
#include "internal.h"
#include "ast.h"
#include "asm.h"
#include "pvip.h"
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>

#define DBG_Pv(p) \
    if (P->flags & DEBUG_VERBOSE) \
      potion_p(P, p)
#define DBG_Pvi(p) \
    if (P->flags & (DEBUG_INSPECT|DEBUG_VERBOSE)) \
      potion_p(P, p)

/* local helpers — no G context here, so line text is PN_NIL */
#define LN  (node->line_number & ~PVIP_LN_FLAGS)
#define SRC(T,A)        potion_source(P, AST_##T, (A),    PN_NIL, PN_NIL, LN, PN_NIL)
/* the children are translated in source order: C leaves the order of function arguments
   open (gcc evaluates them right to left), and the translation has state, the WhateverCode
   parameters of `* - *` are numbered as their stars are reached */
#define SRC2(T,A,B)     ({ PN src2a_ = (A); PN src2b_ = (B); \
                           potion_source(P, AST_##T, src2a_, src2b_, PN_NIL, LN, PN_NIL); })
#define SRC3(T,A,B,C)   ({ PN src3a_ = (A); PN src3b_ = (B); PN src3c_ = (C); \
                           potion_source(P, AST_##T, src3a_, src3b_, src3c_, LN, PN_NIL); })
#define NC              (node->children.size)
#define CHILD(i)        pvip_to_pn(P, node->children.nodes[i])
#define EXPR(x)         SRC(EXPR, PN_TUP(x))
#define MSG(n,a)        SRC2(MSG, (n), (a))
#define CALL(n,a)       EXPR(MSG((n),(a)))
/* an argument list: a bare assignment in it is a named argument for the compiler (`f((my $x = 3))`, `+my @a = 1, 2`
 * called the function without the value), so it is wrapped in an expression. LISTRAW keeps the named arguments. */
#define LISTRAW(t)      SRC(LIST, (t))
#define LIST(t)         SRC(LIST, p6_wrap_assigns(P, (t)))
#define TUP2(a,b)       ({ PN _t = PN_TUP(a); PN_PUSH(_t, b); _t; })

static PN p6_wrap_assigns(Potion *P, PN t) {
  PN_SIZE i;
  if (!PN_IS_TUPLE(t)) return t;
  for (i = 0; i < PN_TUPLE_LEN(t); i++) {
    PN e = PN_TUPLE_AT(t, i);
    if (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_ASSIGN) {
      PN w = potion_source(P, AST_EXPR, PN_TUP(e), PN_NIL, PN_NIL, 1, PN_NIL);
      PN_TUPLE_AT(t, i) = w;
      PN_TOUCH(t);
    }
  }
  return t;
}
/* the assignment ASG of a `my` declaration DECL makes a local of its own sub (core/compile.c, AST_ASSIGN): it was
 * the variable of the same name of an enclosing sub or of the file, which a recursive call then overwrote */
static PN p6_local(PN asg) {
  PN l = (PN)PN_SRC(asg)->a[0];
  if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1) l = PN_TUPLE_AT(PN_S(l, 0), 0);
  if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MSG && PN_IS_STR(PN_S(l, 0)) && PN_STR_LEN(PN_S(l, 0)) > 2 && (PN_STR_PTR(PN_S(l, 0))[1] == '*' || PN_STR_PTR(PN_S(l, 0))[0] == '*')) return asg; /* my $*x: a global (p6_dyn_decls) */
  PN_SRC(asg)->a[2] = (struct PNSource *)PN_NUM(2);
  return asg;
}
static PN p6_decl(PVIPNode *decl, PN asg) { return decl->type == PVIP_NODE_MY ? p6_local(asg) : asg; }
static PN pvip_to_pn(Potion *P, PVIPNode *node);
/* the declared types of the scalars in scope (`my Even $x`), innermost last; "" for a variable without one that hides
 * an outer one */
static struct { char var[48], type[64]; } p6_tv[256];
static int p6_ntv;
static int p6_checked_type(const char *t, size_t n);
static void p6_tv_note(PVIPNode *ty, PVIPNode *v) {
  int typed = ty && ty->type == PVIP_NODE_IDENT && ty->pv && p6_checked_type(ty->pv->buf, ty->pv->len);
  if (!v || v->type != PVIP_NODE_VARIABLE || !v->pv || v->pv->len < 2 || v->pv->len >= sizeof p6_tv[0].var || v->pv->buf[0] != '$' || p6_ntv >= 256) return;
  if (!typed && !p6_ntv) return; /* nothing to hide */
  snprintf(p6_tv[p6_ntv].var, sizeof p6_tv[0].var, "%.*s", (int)v->pv->len, v->pv->buf);
  snprintf(p6_tv[p6_ntv++].type, sizeof p6_tv[0].type, "%.*s", typed ? (int)ty->pv->len : 0, typed ? ty->pv->buf : "");
}
static const char *p6_tv_type(PVIPNode *v) {
  int i;
  if (!p6_ntv || v->type != PVIP_NODE_VARIABLE || !v->pv) return NULL;
  for (i = p6_ntv - 1; i >= 0; i--)
    if (strlen(p6_tv[i].var) == v->pv->len && !memcmp(p6_tv[i].var, v->pv->buf, v->pv->len)) return p6_tv[i].type[0] ? p6_tv[i].type : NULL;
  return NULL;
}
static PN p6_enum_decl(Potion *P, PVIPNode *node);
static PN p6_multi_static(Potion *P, PN name, PVIPNode *argn);

/* p5/p2 locals are named with their sigil included (".local $x" vs "@x" are
 * distinct slots, see syntax-p5.y's scalar/listvar/funcvar rules) -- keep it,
 * don't strip it, or "my @a" and "my $a" alias the same local and corrupt
 * each other (observed as a got-a-Tuple-instead-of-a-Num infinite recursion
 * in potion_any_cmp). Name kept for caller-compat. */
/* the name of a variable: its text with the sigil, except for `&f`, which is the code variable `f`
 * (a sub is the local `f` too, so `f(..)` and `&f` work for both) */
/* `my &t` / a `&t` parameter: a bare `t;` calls the closure (Raku) instead of loading it */
static char p6_codelex[64][48];
static int p6_ncodelex;
static void p6_codelex_note(PVIPNode *v) {
  int i;
  if (!v || !v->pv || v->pv->len < 2 || v->pv->len >= 48 || v->pv->buf[0] != '&') return;
  for (i = 0; i < p6_ncodelex; i++) if (strlen(p6_codelex[i]) == v->pv->len - 1 && !memcmp(p6_codelex[i], v->pv->buf + 1, v->pv->len - 1)) return;
  if (p6_ncodelex < 64) { memcpy(p6_codelex[p6_ncodelex], v->pv->buf + 1, v->pv->len - 1); p6_codelex[p6_ncodelex++][v->pv->len - 1] = 0; }
}
static int p6_is_codelex(PVIPNode *n) {
  int i;
  if (!n || !n->pv) return 0;
  for (i = 0; i < p6_ncodelex; i++) if (strlen(p6_codelex[i]) == n->pv->len && !memcmp(p6_codelex[i], n->pv->buf, n->pv->len)) return 1;
  return 0;
}
/* enum types (NAME) and the literal keys of enums seen so far: `Day::Mon`, `Day(1)`, `X ~~ Mon` (Mon is no type name) */
static struct { char name[64]; char type; } *p6_ennames;
static int p6_nennames, p6_cennames, p6_enum_used;
static int p6_en_find(const char *s, size_t n, int type) {
  int i;
  if (type == 0 && ((n == 12 && (!memcmp(s, "LittleEndian", 12) || !memcmp(s, "NativeEndian", 12))) || (n == 9 && !memcmp(s, "BigEndian", 9)))) return 1; /* the core enum Endian */
  if (type == 1 && ((n == 6 && !memcmp(s, "Endian", 6)) || (n == 5 && !memcmp(s, "Order", 5)))) return 1;
  if (type == 0 && n == 4 && (!memcmp(s, "Less", 4) || !memcmp(s, "Same", 4) || !memcmp(s, "More", 4))) return 1; /* the core enum Order */
  for (i = 0; i < p6_nennames; i++)
    if (p6_ennames[i].type == type && strlen(p6_ennames[i].name) == n && !memcmp(p6_ennames[i].name, s, n)) return 1;
  return 0;
}
static void p6_en_note(const char *s, size_t n, int type) {
  if (n >= sizeof p6_ennames[0].name || p6_en_find(s, n, type)) return;
  if (p6_nennames == p6_cennames) {
    p6_cennames = p6_cennames ? p6_cennames * 2 : 64;
    p6_ennames = realloc(p6_ennames, p6_cennames * sizeof *p6_ennames);
    if (!p6_ennames) potion_allocation_error();
  }
  memcpy(p6_ennames[p6_nennames].name, s, n);
  p6_ennames[p6_nennames].name[n] = 0;
  p6_ennames[p6_nennames++].type = type;
}
/* the enum type S names: its name, or the last part of Class::Name for an enum declared in a class or module (a local
 * of the enclosing scope here); the position of that part + 1, or 0 */
static size_t p6_en_type(const char *s, size_t n) {
  size_t i;
  if (p6_en_find(s, n, 1)) return 1;
  for (i = n; i > 2; i--)
    if (s[i - 1] == ':' && s[i - 2] == ':') return p6_en_find(s + i, n - i, 1) ? i + 1 : 0;
  return 0;
}
/* Day::Mon: the length of the enum name in front of the last ::, or 0 */
static size_t p6_en_prefix(PVIPNode *n) {
  size_t i;
  if (!n || PVIP_node_category(n->type) != PVIP_CATEGORY_STRING || !n->pv) return 0;
  for (i = n->pv->len; i > 2; i--)
    if (n->pv->buf[i - 1] == ':' && n->pv->buf[i - 2] == ':') return p6_en_type(n->pv->buf, i - 2) ? i - 2 : 0;
  return 0;
}
/* a type whose values the run time can tell (p6_tfits): a subset, an enum, Int, Str, T:D */
static int p6_checked_type(const char *t, size_t n) {
  if (n >= 64) return 0;
  if (n > 2 && t[n - 2] == ':') return t[n - 1] == 'D' || p6_checked_type(t, n - 2);
  return (n == 3 && (!memcmp(t, "Int", 3) || !memcmp(t, "Str", 3))) || p6_en_find(t, n, 2) || (t[0] >= 'A' && t[0] <= 'Z' && memchr(t, ':', n));
}
/* the named subs seen so far: a bare `f` (no parentheses, no arguments) calls the sub, as a listop does in Raku;
 * the local `f` itself is the closure (`&f`) */
static char p6_subnames[512][48];
static int p6_nsubnames;
static void p6_subname_note(PVIPNode *v) {
  int i;
  if (!v || !v->pv || !v->pv->len || v->pv->len >= 48) return;
  for (i = 0; i < p6_nsubnames; i++) if (strlen(p6_subnames[i]) == v->pv->len && !memcmp(p6_subnames[i], v->pv->buf, v->pv->len)) return;
  if (p6_nsubnames < 512) { memcpy(p6_subnames[p6_nsubnames], v->pv->buf, v->pv->len); p6_subnames[p6_nsubnames++][v->pv->len] = 0; }
}
static int p6_is_subname(PVIPNode *n) {
  int i;
  if (!n || !n->pv) return 0;
  for (i = 0; i < p6_nsubnames; i++) if (strlen(p6_subnames[i]) == n->pv->len && !memcmp(p6_subnames[i], n->pv->buf, n->pv->len)) return 1;
  return 0;
}
/* state variables: `state $x` is a local of the outermost statement list of the translation unit (declared there,
 * p6_sthoist), which every closure sees as an upvalue; inside the block of the declaration the name $x means it
 * (p6_states, a stack the STATEMENTS case cuts back at its end). $__siN is its "initialised" flag. */
static struct { char name[64], hidden[80]; int id; } p6_states[128];
static int p6_nstates, p6_state_base, p6_state_seq, p6_stmts_depth;
static char p6_sthoist[256][80];
static int p6_nsthoist;
static const char *p6_state_find(const char *nm, size_t len, int from) {
  int i;
  for (i = p6_nstates - 1; i >= from; i--)
    if (strlen(p6_states[i].name) == len && !memcmp(p6_states[i].name, nm, len)) return p6_states[i].hidden;
  return NULL;
}
/* the entry of `state VAR` in the current block, made at its first mention */
static int p6_state_decl(PVIPNode *v) {
  int i;
  for (i = p6_nstates - 1; i >= p6_state_base; i--)
    if (strlen(p6_states[i].name) == v->pv->len && !memcmp(p6_states[i].name, v->pv->buf, v->pv->len)) return i;
  if (p6_nstates == 128 || v->pv->len >= 48 || p6_nsthoist + 2 > 256) return -1;
  i = p6_nstates++;
  p6_states[i].id = p6_state_seq++;
  snprintf(p6_states[i].name, sizeof p6_states[i].name, "%.*s", (int)v->pv->len, v->pv->buf);
  snprintf(p6_states[i].hidden, sizeof p6_states[i].hidden, "%c__st%d_%.*s", v->pv->buf[0], p6_states[i].id, (int)v->pv->len - 1, v->pv->buf + 1);
  snprintf(p6_sthoist[p6_nsthoist++], 80, "%s", p6_states[i].hidden);
  snprintf(p6_sthoist[p6_nsthoist++], 80, "$__si%d", p6_states[i].id);
  return i;
}
/* `my $x` in a block hides the $x of an enclosing block. The VM has one local per name in a sub, so a declaration that hides
 * another one of the same sub gets a name of its own ($x__s3) until its block ends. A sub has its own locals (p6_local);
 * its parameters hide the outer names too. p6_rn: the names in scope, innermost last */
static struct { char var[40], alias[52]; } p6_rn[1024];
static int p6_nrn, p6_rnbase, p6_rnblock; /* the first entry of the current sub, of the current block */
typedef struct { int n, base, block, loopd, lp, routd; } p6_rn_t;
static int p6_routd; /* > 0 inside a sub or method: `fail` returns from it */
static int p6_loopd;
enum { P6_LP_LOOP, P6_LP_GIVEN, P6_LP_BODY, P6_LP_ROUTINE, P6_LP_CATCH };
static int p6_lp_in(int kind);
static void p6_lp_out(int i);
static const char *p6_rn_find(const char *v, size_t n) {
  int i;
  for (i = p6_nrn - 1; i >= 0; i--) if (strlen(p6_rn[i].var) == n && !memcmp(p6_rn[i].var, v, n)) return p6_rn[i].alias;
  return NULL;
}
static int p6_rn_isvar(PVIPNode *v) {
  return v && v->type == PVIP_NODE_VARIABLE && v->pv && v->pv->len > 1 && v->pv->len < sizeof p6_rn[0].var && strchr("$@%", v->pv->buf[0])
         && (isalpha((unsigned char)v->pv->buf[1]) || (v->pv->buf[1] == '_' && v->pv->len > 2) || (unsigned char)v->pv->buf[1] >= 0x80);
}
static void p6_rn_push(PVIPNode *v, int own) {
  static int seq;
  if (!p6_rn_isvar(v) || p6_nrn >= 1024) return;
  snprintf(p6_rn[p6_nrn].var, sizeof p6_rn[0].var, "%.*s", (int)v->pv->len, v->pv->buf);
  if (own) snprintf(p6_rn[p6_nrn].alias, sizeof p6_rn[0].alias, "%.*s__s%d", (int)v->pv->len, v->pv->buf, ++seq);
  else strcpy(p6_rn[p6_nrn].alias, p6_rn[p6_nrn].var);
  p6_nrn++;
}
/* `my V` */
static void p6_rn_declare(PVIPNode *v) {
  int i;
  if (v && v->type == PVIP_NODE_VARGS && v->children.size > 0) v = v->children.nodes[0];
  if (v && v->type == PVIP_NODE_LIST) { for (i = 0; i < (int)v->children.size; i++) p6_rn_declare(v->children.nodes[i]); return; }
  if (!p6_rn_isvar(v) || (v->pv->len > 2 && v->pv->buf[1] == '*')) return;
  for (i = p6_nrn - 1; i >= p6_rnbase; i--)
    if (strlen(p6_rn[i].var) == v->pv->len && !memcmp(p6_rn[i].var, v->pv->buf, v->pv->len)) {
      if (i < p6_rnblock) p6_rn_push(v, 1);
      return;
    }
  p6_rn_push(v, 0);
}
/* the variables of a signature keep their names */
static void p6_rn_params(PVIPNode *n, int depth) {
  int i;
  if (!n || depth > 12) return;
  if (n->type == PVIP_NODE_VARIABLE) { p6_rn_push(n, 0); return; }
  if (n->type == PVIP_NODE_PARAM) {
    if (n->children.size > 1) p6_rn_params(n->children.nodes[1], depth + 1);
    if (n->children.size > 5) p6_rn_params(n->children.nodes[5], depth + 1);
  } else if (n->type == PVIP_NODE_PARAMS || n->type == PVIP_NODE_VARGS || n->type == PVIP_NODE_PAIR || n->type == PVIP_NODE_LIST)
    for (i = 0; i < (int)n->children.size; i++) p6_rn_params(n->children.nodes[i], depth + 1);
}
/* a `return` of the routine N belongs to (not one of a nested sub or block value) */
static int p6_has_return(PVIPNode *n) {
  int i;
  if (!n) return 0;
  if (n->type == PVIP_NODE_RETURN) return 1;
  if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN || n->type == PVIP_NODE_FUNC || n->type == PVIP_NODE_LAMBDA || n->type == PVIP_NODE_METHOD) return 0;
  for (i = 0; i < (int)n->children.size; i++) if (p6_has_return(n->children.nodes[i])) return 1;
  return 0;
}
/* f(:a, 1): the named arguments behind the positional ones (they are bound by name, a slot in front would shift the others) */
static void p6_named_last(PVIPNode *a) {
  int i, k = 0, n = a ? (int)a->children.size : 0, np = 0;
  PVIPNode *t[64];
  if (n < 2 || n > 64 || PVIP_node_category(a->type) != PVIP_CATEGORY_CHILDREN || a->children.nodes[0]->type != PVIP_NODE_PAIR) return;
  for (i = 0; i < n; i++) if (a->children.nodes[i]->type == PVIP_NODE_PAIR) t[np++] = a->children.nodes[i]; else a->children.nodes[k++] = a->children.nodes[i];
  for (i = 0; i < np; i++) a->children.nodes[k++] = t[i];
}
/* no argument, or only named ones */
static int p6_all_named(PVIPNode *a) {
  int i;
  for (i = 0; a && i < (int)a->children.size; i++) if (a->children.nodes[i]->type != PVIP_NODE_PAIR) return 0;
  return 1;
}
/* does the statement tree N modify the variable NAME ($x++, $x += 1, $x = .., $x ~~ s///, $_.=m)? */
static int p6_mutates(PVIPNode *n, const char *name, size_t len) {
  int i, asg = 0;
  if (!n || PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN) return 0;
  switch (n->type) {
  case PVIP_NODE_POSTINC: case PVIP_NODE_POSTDEC: case PVIP_NODE_PREINC: case PVIP_NODE_PREDEC: case PVIP_NODE_LIST_ASSIGNMENT: case PVIP_NODE_INPLACE_EXPR:
  case PVIP_NODE_INPLACE_ADD: case PVIP_NODE_INPLACE_SUB: case PVIP_NODE_INPLACE_MUL: case PVIP_NODE_INPLACE_DIV: case PVIP_NODE_INPLACE_MOD: case PVIP_NODE_INPLACE_POW:
  case PVIP_NODE_INPLACE_CONCAT_S: case PVIP_NODE_INPLACE_REPEAT_S: case PVIP_NODE_INPLACE_BIN_OR: case PVIP_NODE_INPLACE_BIN_AND: case PVIP_NODE_INPLACE_BIN_XOR:
  case PVIP_NODE_INPLACE_BLSHIFT: case PVIP_NODE_INPLACE_BRSHIFT: case PVIP_NODE_SUBST: asg = 1;
  default: break;
  }
  if (asg && n->children.size) {
    PVIPNode *v = n->children.nodes[0];
    if (v->type == PVIP_NODE_VARIABLE && v->pv && v->pv->len == len && !memcmp(v->pv->buf, name, len)) return 1;
  }
  if (n->type == PVIP_NODE_CHAIN && n->children.size == 2 && n->children.nodes[1]->type == PVIP_NODE_SMART_MATCH && n->children.nodes[1]->children.size == 1
      && n->children.nodes[1]->children.nodes[0]->type == PVIP_NODE_SUBST && n->children.nodes[0]->type == PVIP_NODE_VARIABLE
      && n->children.nodes[0]->pv->len == len && !memcmp(n->children.nodes[0]->pv->buf, name, len)) return 1;
  for (i = 0; i < (int)n->children.size; i++) if (p6_mutates(n->children.nodes[i], name, len)) return 1;
  return 0;
}
static PN p6_rawname(Potion *P, PVIPNode *v) { return v->pv->buf[0] == '&' ? PN_STRN(v->pv->buf + 1, v->pv->len - 1) : PN_STRN(v->pv->buf, v->pv->len); }
static p6_rn_t p6_rn_enter(PVIPNode *params) { /* a routine begins */
  p6_rn_t t;
  t.routd = p6_routd;
  t.n = p6_nrn; t.base = p6_rnbase; t.block = p6_rnblock;
  p6_rnbase = p6_rnblock = p6_nrn;
  t.loopd = p6_loopd;
  p6_loopd = 0;
  t.lp = p6_lp_in(P6_LP_ROUTINE);
  p6_rn_params(params, 0);
  return t;
}
static void p6_rn_leave(p6_rn_t t) { p6_routd = t.routd; p6_nrn = t.n; p6_rnbase = t.base; p6_rnblock = t.block; p6_lp_out(t.lp); p6_loopd = t.loopd; }

static PN strip_sigil(Potion *P, PVIPNode *node) {
  if (node->pv->len > 1 && node->pv->buf[0] == '&') return PN_STRN(node->pv->buf + 1, node->pv->len - 1);
  if (p6_nrn) {
    const char *a = p6_rn_find(node->pv->buf, node->pv->len);
    if (a && strlen(a) != node->pv->len) return PN_STRN((char *)a, strlen(a));
  }
  if (p6_nstates) {
    const char *h = p6_state_find(node->pv->buf, node->pv->len, 0);
    if (h) return PN_STRN((char *)h, strlen(h));
  }
  return PN_STRN(node->pv->buf, node->pv->len);
}

/* how many loops (while/until/loop/for) enclose the statement being translated, within the current block */
static int p6_loopd;
/* the loops around the statement being translated, innermost last: a loop, a given (left by the `next` of its when), or the border
 * of a routine. A next / last / redo that has to cross a given or an inner loop names its loop: the loop body then starts
 * with the marker __label_L<id> (core/compile.c potion_loop_target) */
static struct { char label[40]; int kind, id, used; } p6_lp[256];
static int p6_nlp;
static char p6_lp_label[40]; /* LABEL: in front of the loop */
static int p6_lp_in(int kind) {
  static int seq;
  int i = p6_nlp < 255 ? p6_nlp++ : 255;
  p6_lp[i].kind = kind; p6_lp[i].id = ++seq; p6_lp[i].used = 0;
  strcpy(p6_lp[i].label, kind == P6_LP_LOOP ? p6_lp_label : "");
  if (kind == P6_LP_LOOP) { p6_lp_label[0] = 0; p6_loopd++; }
  return i;
}
static void p6_lp_out(int i) { if (p6_lp[i].kind == P6_LP_LOOP) p6_loopd--; p6_nlp = i; }
/* BODY (a BLOCK) of the loop I with its marker, when something jumps to it by name */
static PN p6_lp_mark(Potion *P, PVIPNode *node, int i, PN body) {
  char b[24];
  PN st;
  PN_SIZE k;
  if (!p6_lp[i].used) return body;
  snprintf(b, sizeof b, "__label_L%d", p6_lp[i].id);
  st = PN_TUP(EXPR(MSG(PN_STRN(b, strlen(b)), PN_NIL)));
  if (PN_PART(body) == AST_BLOCK && PN_IS_TUPLE(PN_S(body, 0))) for (k = 0; k < PN_TUPLE_LEN(PN_S(body, 0)); k++) st = PN_PUSH(st, PN_TUPLE_AT(PN_S(body, 0), k));
  else st = PN_PUSH(st, body);
  return SRC(BLOCK, st);
}
/* the next / last / redo in a CATCH-wrapped body (a closure): the closure returns a box with the number of the jump, the
 * code behind the p6_catch call jumps */
static struct { PVIPNode *node; PN msg; } p6_cj[128];
static int p6_ncj;
/* next / last / redo: the jump, or nil when no loop of this routine takes it */
static PN p6_lp_jump(Potion *P, PVIPNode *node, PN msg) {
  PVIPNode *lb = node->children.size ? node->children.nodes[0] : NULL;
  int i, cross = 0, body = 0;
  for (i = p6_nlp - 1; i >= 0 && p6_lp[i].kind < P6_LP_ROUTINE; i--) {
    if (p6_lp[i].kind == P6_LP_BODY) { body = 1; continue; }
    if (body && (p6_lp[i].kind == P6_LP_LOOP || (node->line_number & PVIP_IS_WHEN)) && p6_ncj < 128) {
      p6_cj[p6_ncj].node = node; p6_cj[p6_ncj].msg = msg;
      return CALL(PN_return, LIST(PN_TUP(CALL(PN_STRN("p6_jbox", 7), LIST(PN_TUP(SRC(VALUE, PN_NUM(p6_ncj++))))))));
    }
    if (node->line_number & PVIP_IS_WHEN) return CALL(msg, PN_NIL); /* the end of a when */
    if (p6_lp[i].kind == P6_LP_LOOP && (!lb || (strlen(p6_lp[i].label) == lb->pv->len && !memcmp(p6_lp[i].label, lb->pv->buf, lb->pv->len)))) {
      char b[16];
      if (!cross) return CALL(msg, PN_NIL);
      p6_lp[i].used = 1;
      snprintf(b, sizeof b, "L%d", p6_lp[i].id);
      return CALL(msg, LIST(PN_TUP(SRC(VALUE, PN_STRN(b, strlen(b))))));
    }
    cross = 1;
  }
  return PN_NIL;
}
/* how many CATCH-wrapped bodies (p6_catch_wrap closures) enclose it, within the current routine: a `return`
 * there returns a box (p6_retbox) from the closure, which the code after p6_catch returns from the routine */
static int p6_catchd;
static int p6_has_catch(PVIPNode *node) {
  int i;
  for (i = 0; i < (int)node->children.size; i++)
    if (node->children.nodes[i]->type == PVIP_NODE_CATCH) return 1;
  return 0;
}

/* CATCH { HANDLER } in a block: the other statements of the block run as a closure under an eval frame,
 * and when they die the handler runs with $! and $_ set to the exception (p6_catch). The handler is a
 * once-loop so the `next` of `default { }` / `when X { }` leaves it; a handler that falls through
 * its end (no `when` matched) sets the unhandled flag it returns, and p6_catch rethrows. Limit:
 * `return` in the handler leaves only the handler. A `return` in the body returns a box (p6_catchd). */
static int p6_is_src(PN n);
static PN p6_catch_wrap(Potion *P, PN stmts, PVIPNode *node, int cj) { /* node: the CATCH node (the macros want this name) */
  static int ctr = 0;
  char nm[40];
  int n = snprintf(nm, sizeof nm, "__p6_catch_once_%d", ctr++);
  PN once = PN_STRN(nm, n);
  PN unhn = PN_STRCAT(nm, "_u"); /* the unhandled flag */
  PN topic = SRC2(ASSIGN, EXPR(MSG(PN_STRN("$_", 2), PN_NIL)), EXPR(MSG(PN_STRN("$!", 2), PN_NIL)));
  PN hb = PN_TUP(topic);
  PN hst, inner;
  hst = PN_TUP(SRC2(ASSIGN, EXPR(MSG(once, PN_NIL)), SRC(VALUE, PN_NUM(1))));
  PN_PUSH(hst, SRC2(ASSIGN, EXPR(MSG(unhn, PN_NIL)), SRC(VALUE, PN_NUM(0))));
  inner = PN_TUP(SRC2(ASSIGN, EXPR(MSG(once, PN_NIL)), SRC(VALUE, PN_NUM(0))));
  { /* the handler is its own closure: `next` of when/default returns from it (Nil: handled), also
     * inside a loop body, where it would compile to a `continue` */
    int saved_loopd = p6_loopd, lpb = p6_lp_in(P6_LP_CATCH);
    p6_loopd = 0;
    PN_PUSH(hb, pvip_to_pn(P, node->children.nodes[0]));
    p6_loopd = saved_loopd; p6_lp_out(lpb);
  }
  PN_PUSH(hb, SRC2(ASSIGN, EXPR(MSG(unhn, PN_NIL)), SRC(VALUE, PN_NUM(1))));
  PN_PUSH(inner, SRC(BLOCK, hb));
  PN_PUSH(hst, SRC3(MSG, PN_while, LIST(PN_TUP(EXPR(MSG(once, PN_NIL)))), SRC(BLOCK, inner)));
  PN_PUSH(hst, EXPR(MSG(unhn, PN_NIL)));
  /* the variables of the block are declared in front of the two closures, so that the handler sees them */
  PN res = PN_TUP0();
  { PN_SIZE k;
    for (k = 0; k < PN_TUPLE_LEN(stmts); k++) {
      PN st = PN_TUPLE_AT(stmts, k), e;
      if (p6_is_src(st) && PN_PART(st) == AST_EXPR && PN_IS_TUPLE(PN_S(st, 0)) && PN_TUPLE_LEN(PN_S(st, 0)) == 1) st = PN_TUPLE_AT(PN_S(st, 0), 0);
      if (!p6_is_src(st) || PN_PART(st) != AST_ASSIGN || (PN)PN_SRC(st)->a[2] != PN_NUM(2)) continue;
      e = PN_S(st, 0); /* EXPR(MSG name) */
      if (!p6_is_src(e) || PN_PART(e) != AST_EXPR || !PN_IS_TUPLE(PN_S(e, 0)) || PN_TUPLE_LEN(PN_S(e, 0)) != 1 || PN_PART(PN_TUPLE_AT(PN_S(e, 0), 0)) != AST_MSG) continue;
      PN_SRC(st)->a[2] = (struct PNSource *)PN_NIL;
      res = PN_PUSH(res, p6_local(SRC2(ASSIGN, EXPR(MSG(PN_S(PN_TUPLE_AT(PN_S(e, 0), 0), 0), PN_NIL)), SRC(VALUE, PN_NIL))));
    } }
  PN handler = SRC2(PROTO, LIST(PN_NIL), SRC(BLOCK, hst));
  PN body = SRC2(PROTO, LIST(PN_NIL), SRC(BLOCK, stmts));
  /* r = p6_catch(body, handler); a `return` in the body boxed its value: return it from the routine (still
   * boxed when this body is itself inside a wrapped one); else r is the value of the block */
  PN rv = PN_STRCAT(nm, "_r");
  res = PN_PUSH(res, SRC2(ASSIGN, EXPR(MSG(rv, PN_NIL)), CALL(PN_STRN("p6_catch", 8), LIST(PN_PUSH(PN_TUP(body), handler)))));
  PN retv = p6_catchd > 0 ? EXPR(MSG(rv, PN_NIL)) : CALL(PN_STRN("p6_retval", 9), LIST(PN_TUP(EXPR(MSG(rv, PN_NIL)))));
  PN_PUSH(res, SRC3(MSG, PN_if, LIST(PN_TUP(CALL(PN_STRN("p6_isret", 8), LIST(PN_TUP(EXPR(MSG(rv, PN_NIL))))))),
                    SRC(BLOCK, PN_TUP(CALL(PN_return, LIST(PN_TUP(retv)))))));
  { int j, n = p6_ncj;
    for (j = cj; j < n; j++) {
      PN jmp = p6_lp_jump(P, p6_cj[j].node, p6_cj[j].msg);
      if (jmp != PN_NIL) PN_PUSH(res, SRC3(MSG, PN_if, LIST(PN_TUP(CALL(PN_STRN("p6_isjmp", 8), LIST(TUP2(EXPR(MSG(rv, PN_NIL)), SRC(VALUE, PN_NUM(j))))))), SRC(BLOCK, PN_TUP(jmp))));
    } }
  PN_PUSH(res, EXPR(MSG(rv, PN_NIL)));
  return res;
}

/* emit a p6 runtime call: p6_name(children...) */
/* the grammars translated so far: (name, rules, name, rules ..) for `grammar B is A` */
static PN p6_grammars;
/* an argument of a call: a bare assignment there is a named argument for the compiler (the value is lost: `(my $x = 3) eqv 3`
 * called p6_eqv with one argument), so it is wrapped in an expression */
static PN p6_arg(Potion *P, PVIPNode *node, PN a) {
  return PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_ASSIGN ? EXPR(a) : a;
}
static PN p6_call(Potion *P, PVIPNode *node, const char *name) {
  PN args = PN_TUP0();
  int i;
  for (i = 0; i < NC; i++) PN_PUSH(args, p6_arg(P, node, CHILD(i)));
  return CALL(PN_STRN((char*)name, strlen(name)), LIST(args));
}
/* &[op] / &infix:<op> of a builtin op: -> $a, $b { [op] $a, $b } (p6_reduce folds two values with the op) */
static PN p6_numeq(Potion *P, PVIPNode *node, PN a, PN b);
/* A OP B with the builtin operator, or nil when OP is none of these */
static PN p6_builtin_infix(Potion *P, PVIPNode *node, const char *op, size_t n, PN a, PN b) {
  static const struct { const char *op, *fn; } fns[] = {
    { "~", "p6_concat" }, { "x", "p6_repeat" }, { "eq", "p6_streq" }, { "ne", "p6_strne" }, { "lt", "p6_strlt" },
    { "le", "p6_strle" }, { "gt", "p6_strgt" }, { "ge", "p6_strge" }, { "cmp", "p6_ocmp" }, { "leg", "p6_oleg" }, { NULL, NULL } };
  int k;
  for (k = 0; fns[k].op; k++)
    if (strlen(fns[k].op) == n && !memcmp(fns[k].op, op, n)) return CALL(PN_STRN((char *)fns[k].fn, strlen(fns[k].fn)), LIST(TUP2(a, b)));
  if (n == 1) switch (*op) {
    case '+': return SRC2(PLUS, a, b);
    case '-': return SRC2(MINUS, a, b);
    case '*': return SRC2(TIMES, a, b);
    case '/': return SRC2(DIV, a, b);
    case '%': return SRC2(REM, a, b);
    case '<': return SRC2(LT, a, b);
    case '>': return SRC2(GT, a, b);
  }
  if (n == 2) {
    if (!memcmp(op, "**", 2)) return SRC2(POW, a, b);
    if (!memcmp(op, "==", 2)) return p6_numeq(P, node, a, b);
    if (!memcmp(op, "!=", 2)) return SRC(NOT, p6_numeq(P, node, a, b));
    if (!memcmp(op, "<=", 2)) return SRC2(LTE, a, b);
    if (!memcmp(op, ">=", 2)) return SRC2(GTE, a, b);
  }
  if (n == 3 && !memcmp(op, "<=>", 3)) return CALL(PN_STRN("p6_ncmp", 7), LIST(TUP2(a, b)));
  return PN_NIL;
}
static int p6_in_list(const char *s, size_t n, const char **t);
static const char *p6_reduce_ops[] = { "+", "-", "*", "/", "**", "%", "~", "min", "max", "gcd", "lcm", "&&", "and", "||", "or",
                                       "<=", ">=", "<", ">", "==", "!=", "eq", "ne", "lt", "gt", "le", "ge", NULL };
static PN p6_metaop_fn(Potion *P, PVIPNode *node, const char *op, size_t len);
static int p6_is_setop(const char *op, size_t len) { /* (|) (elem) .., the signs of U+2208 .. U+228E, U+2296, U+2216, U+2261 .. */
  if (len > 1 && *op == '!') { op++; len--; }
  return (len >= 3 && op[0] == '(' && op[len - 1] == ')') || (len == 3 && (unsigned char)op[0] == 0xe2 && ((unsigned char)op[1] == 0x88 || (unsigned char)op[1] == 0x8a || (unsigned char)op[1] == 0x89)
         && strcmp(op, "\xe2\x88\x98"));
}
static PN p6_op_proto(Potion *P, PVIPNode *node, const char *op, int len) {
  int k;
  if (len > 3 && (!memcmp(op, "\xc2\xbb", 2) || !memcmp(op, "\xc2\xab", 2) || !memcmp(op, ">>", 2) || !memcmp(op, "<<", 2))) return p6_metaop_fn(P, node, op, (size_t)len); /* &[>>+<<] */
  if (p6_is_setop(op, (size_t)len)) return CALL(PN_STRN("p6_setfn", 8), LIST(PN_TUP(SRC(VALUE, PN_STRN((char *)op, len)))));
  for (k = 0; p6_reduce_ops[k]; k++) if (strlen(p6_reduce_ops[k]) == (size_t)len && !memcmp(p6_reduce_ops[k], op, (size_t)len)) break;
  if (!p6_reduce_ops[k]) { /* an operator of the grammar (not a user one): a closure of its own */
    static const char *t[] = { "eqv", "===", "=:=", "cmp", "leg", "<=>", "~~", "x", "xx", "div", "mod", "+&", "+|", "+^", "+<", "+>", "~&", "~|", "~^", "%%", "..", "..^", "^..", "^..^", "=>", "^^", "//", "...", "Z", "X", NULL };
    static int in;
    if (!in && p6_in_list(op, (size_t)len, t)) { PN r; in++; r = p6_metaop_fn(P, node, op, (size_t)len); in--; return r; }
    if (0) return p6_metaop_fn(P, node, op, (size_t)len);
  }
  PN a = EXPR(MSG(PN_STRN("$__ia", 5), PN_NIL)), b = EXPR(MSG(PN_STRN("$__ib", 5), PN_NIL));
  PN call = CALL(PN_STRN("p6_reduce", 9), LIST(TUP2(SRC(VALUE, PN_STRN((char *)op, len)), CALL(PN_STRN("p6_opargs", 9), LIST(TUP2(a, b))))));
  return EXPR(SRC2(PROTO, LIST(TUP2(PN_STRN("$__ia", 5), PN_STRN("$__ib", 5))), SRC(BLOCK, PN_TUP(call))));
}

/* emit a p6 runtime call: p6_name(text) -- for nodes built via
 * PVIP_node_new_string() (->pv set, no ->children array). Routing these
 * through p6_call() reads node->children.{size,nodes} off the same union
 * storage as ->pv and crashes on garbage; this reads the string instead. */
static PN p6_call_str(Potion *P, PVIPNode *node, const char *name) {
  PN arg = node->pv ? PN_STRN(node->pv->buf, node->pv->len) : PN_STRN("", 0);
  return CALL(PN_STRN((char*)name, strlen(name)), LIST(PN_TUP(SRC(VALUE, arg))));
}

/* translate a maybe-absent params node (grammar uses MAYBE(p), which
 * yields a NOP node rather than an empty PVIP_NODE_PARAMS when a sub/
 * method has '()' or no parens at all) into a proper PROTO sig LIST.
 * Feeding a NOP's translated shape straight to potion_sig_compile
 * corrupts/crashes it (PN_TUPLE_EACH over a non-tuple). */
static void p6_codelex_note(PVIPNode *v);
static void p6_codelex_params(PVIPNode *n, int depth) { /* the `&c` parameters of a signature */
  int i;
  if (!n || depth > 12) return;
  if (n->type == PVIP_NODE_VARIABLE) { p6_codelex_note(n); return; }
  if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN) return;
  for (i = 0; i < (int)n->children.size; i++) p6_codelex_params(n->children.nodes[i], depth + 1);
}
static PN pvip_params(Potion *P, PVIPNode *node) {
  if (!node || node->type != PVIP_NODE_PARAMS)
    return potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, 1, PN_NIL);
  p6_codelex_params(node, 0);
  return pvip_to_pn(P, node);
}

/* Attribute signature of every class translated so far, in `has` order. The VM
 * fills default arguments from the first unsupplied slot on, so a named
 * argument (`Foo.new(y => 4)`) that skips an earlier attribute would leave that
 * slot unset. Foo.new(...) therefore passes its pairs positionally whenever the
 * class is known at translate time. */
#define P6_MAXATTR 32
typedef struct {
  char name[48];
  int  kind;       /* 0 nil, 1 int, 2 string, 3 computed default (dexpr, only while parsing) */
  long iv;
  char sv[64];
  PVIPNode *dexpr;
} p6_attr_t;
#define P6_MAXPAR 8
typedef struct {
  char name[64];
  int n; p6_attr_t a[P6_MAXATTR];          /* all attributes, inherited and composed ones first */
  int np, parent[P6_MAXPAR];               /* `is` classes, as indices into p6_classes */
  int nr, role[P6_MAXPAR];                 /* `does` roles */
  int ctime;                               /* a subclass of Date (1) or DateTime (2) */
  int has_new;                             /* a `method new` of its own: Foo.new(..) calls it (1); multi candidates (2), one of them takes no or named arguments (4) */
} p6_class_t;
#define P6_MAXCLASS 256
static p6_class_t p6_classes[P6_MAXCLASS];
static int p6_nclasses;

static p6_class_t *p6_class_find(const char *name, size_t len) {
  int i;
  for (i = 0; i < p6_nclasses; i++)
    if (strlen(p6_classes[i].name) == len && !memcmp(p6_classes[i].name, name, len))
      return &p6_classes[i];
  return NULL;
}

/* the record of class NAME, created empty if it is not known yet (a parent or role
 * declared elsewhere) */
static p6_class_t *p6_class_ref(const char *name, size_t len) {
  p6_class_t *c = p6_class_find(name, len);
  if (!c) {
    if (p6_nclasses == P6_MAXCLASS || len >= sizeof(c->name)) return NULL;
    c = &p6_classes[p6_nclasses++];
    memcpy(c->name, name, len); c->name[len] = 0;
  }
  return c;
}

/* (re)start the record of class NAME */
static p6_class_t *p6_class_begin(const char *name, size_t len) {
  p6_class_t *c = p6_class_ref(name, len);
  if (c) c->n = c->np = c->nr = c->has_new = c->ctime = 0;
  return c;
}

/* the direct parents of the class record PN_NUM(index): the callback of the shared C3 */
static PN p6_c3_parents(Potion *P, PN id, void *ud) {
  p6_class_t *c = &p6_classes[PN_INT(id)];
  PN t = PN_TUP0();
  int i;
  for (i = 0; i < c->np; i++) t = PN_PUSH(t, PN_NUM(c->parent[i]));
  return t;
}

/* the ctor statement of attribute PN: `/x = x`; for a non-constant default D (kind 3, the ctor
 * param defaults to the PN_P5NOARG sentinel): `/x = (x == NOARG) ? D : x` */
static PN p6_noarg_init(Potion *P, PVIPNode *node, PN pn, PVIPNode *d) {
  PN cond = SRC2(EQ, EXPR(MSG(pn, PN_NIL)), SRC(VALUE, PN_P5NOARG));
  PN dexp = d ? pvip_to_pn(P, d) : SRC(VALUE, PN_NIL);
  PN br_t = SRC(BLOCK, PN_TUP(EXPR(dexp)));
  PN br_f = SRC(BLOCK, PN_TUP(EXPR(MSG(pn, PN_NIL))));
  PN ift = SRC3(MSG, PN_if, cond, br_t);
  PN iff = SRC3(MSG, PN_else, PN_NIL, br_f);
  return SRC2(ASSIGN, EXPR(SRC(PATH, pn)), SRC(EXPR, PN_PUSH(PN_TUP(ift), iff)));
}

/* append the attributes of SRC that REC does not have yet */
static void p6_inherit_attrs(Potion *P, PVIPNode *node, p6_class_t *rec, p6_class_t *src, PN sig, PN ctor) {
  int k, j;
  for (k = 0; k < src->n; k++) {
    p6_attr_t *at = &src->a[k];
    PN an;
    for (j = 0; j < rec->n; j++) if (!strcmp(rec->a[j].name, at->name)) break;
    if (j < rec->n) continue;
    if (rec->n >= P6_MAXATTR) potion_fatal("p6: too many attributes in a class");
    rec->a[rec->n++] = *at;
    an = PN_STRN(at->name, strlen(at->name));
    PN_PUSH(sig, an); PN_PUSH(sig, PN_NUM(':'));
    PN_PUSH(sig, at->kind == 1 ? PN_NUM(at->iv)
                 : at->kind == 2 ? PN_STRN(at->sv, at->iv)
                 : at->kind == 3 ? PN_P5NOARG : PN_NIL);
    if (at->kind == 3) PN_PUSH(ctor, p6_noarg_init(P, node, an, at->dexpr));
    else PN_PUSH(ctor, SRC2(ASSIGN, EXPR(SRC(PATH, an)), EXPR(MSG(an, PN_NIL))));
  }
}

static PN p6_attr_default(Potion *P, PVIPNode *node, p6_attr_t *at) {
  PN value = PN_NIL;
  if (at->kind == 1)
    value = PN_NUM(at->iv);
  else if (at->kind == 2)
    value = PN_STRN(at->sv, at->iv);
  else if (at->kind == 3)
    value = PN_P5NOARG;
  return SRC(VALUE, value);
}

/* `$.x` / `$!x` / `@.x` -> ivar name "x" (sigil and twigil dropped);
 * a plain `$x` keeps its name. */
static PN ivar_name(Potion *P, PVIPNode *v) {
  if (v->type == PVIP_NODE_ATTRIBUTE_VARIABLE && v->pv->len > 2)
    return PN_STRN(v->pv->buf + 2, v->pv->len - 2);
  return PN_STRN(v->pv->buf, v->pv->len);
}

/* obj.method(args): a message send is the EXPR tuple (obj, MSG(method[, args])),
 * same shape as syntax.y's `obj method (args)`. */
/* natives read garbage for omitted optional arguments: pad calls of the natives of libp6 (p6test.c, p6core.c) to their
 * full arity with undef. {name, arity as a function, arity as a method (without the invocant)} */
static PN p6_pad(Potion *P, const char *name, size_t len, PN args, int is_method) {
  static const struct { const char *n; int f, m; } tab[] = {
    {"ok",2,0},{"nok",2,0},{"pass",1,0},{"flunk",1,0},{"is",3,0},{"isnt",3,0},{"is-deeply",3,0},{"is_deeply",3,0},{"eqv",3,0},
    {"like",3,0},{"unlike",3,0},{"cmp-ok",4,0},{"cmp_ok",4,0},{"is-approx",3,0},{"isa-ok",3,0},{"isa_ok",3,0},{"skip",2,1},
    {"skip-rest",1,0},{"todo",2,0},{"lives-ok",2,0},{"dies-ok",2,0},{"lives_ok",2,0},{"EVAL",2,0},{"eval_dies_ok",2,0},{"eval_lives_ok",2,0},{"dies_ok",2,0},{"skip_rest",1,0},{"skip-rest",1,0},{"is_approx",3,0},{"done-testing",1,0},{"done_testing",1,0},
    {"p6_indirect",2,0},{"throws-like",6,0},{"fails-like",6,0},{"eval-lives-ok",2,0},{"eval-dies-ok",2,0},{"is-eqv",3,0},{"subtest",2,0},
    {"min",3,0},{"max",3,0},{"join",6,1},{"substr",3,2},{"index",3,2},{"tail",0,1},{"lines",2,1},{"head",0,1},{"rotate",0,1},{"sort",0,1},{0,0,0}
  };
  int i;
  for (i = 0; tab[i].n; i++)
    if (strlen(tab[i].n) == len && !memcmp(tab[i].n, name, len)) {
      int want = is_method ? tab[i].m : tab[i].f;
      if (!want) break;
      while ((int)PN_TUPLE_LEN(args) < want) args = PN_PUSH(args, potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, 0, PN_NIL));
      break;
    }
  return args;
}

/* the function forms grep(MATCHER, LIST...) / map(MATCHER, LIST...) are varargs in Raku:
 * every argument after the matcher is a list item (a bare array stays a nested element,
 * as in Raku), except a trailing `:flag` / `:!flag` — a pair whose value is the bare
 * true/false node only the colon rules produce (`v => 1` is still a list item).
 * With one list argument it is passed as is; with several the items are wrapped in a
 * tuple for the (matcher, list) natives. Returns the wrapped tuple (or the single list
 * argument itself), or PN_NIL for any other call shape. For grep, a trailing :k/:kv/:p
 * flag is decoded into *flag_out (1/2/3, 0 for :v or none) so the call site can pass it
 * to the (matcher, list, flag) native. */
static PN p6_wrap_matcher_args(Potion *P, const char *name, size_t nlen, PVIPNode *argn, int argc, int *flag_out) {
  if (flag_out) *flag_out = 0;
  if (argc < 3 || ((nlen != 4 || memcmp(name, "grep", 4)) && (nlen != 3 || memcmp(name, "map", 3))))
    return PN_NIL;
  int is_grep = nlen == 4 && !memcmp(name, "grep", 4);
  /* walk the flat args from the last backwards, counting the trailing :flag pairs */
  int last = argc - 1;
  while (last > 1) {
    PVIPNode *n = argn->children.nodes[last];
    if (n->type == PVIP_NODE_PAIR && n->children.size == 2 && n->children.nodes[0]
        && PVIP_node_category(n->children.nodes[0]->type) == PVIP_CATEGORY_STRING
        && (n->children.nodes[1]->type == PVIP_NODE_TRUE || n->children.nodes[1]->type == PVIP_NODE_FALSE)
        && n->children.nodes[1]->children.size == 0) {
      /* decode the innermost flag (closest to the list) */
      if (is_grep && flag_out && *flag_out == 0) {
        PVIPNode *key = n->children.nodes[0];
        if (key->pv->len == 1 && key->pv->buf[0] == 'k') *flag_out = 1;
        else if (key->pv->len == 2 && !memcmp(key->pv->buf, "kv", 2)) *flag_out = 2;
        else if (key->pv->len == 1 && key->pv->buf[0] == 'p') *flag_out = 3;
        /* :v and other flags: the default value list */
      }
      last--;
    }
    else
      break;
  }
  /* a single remaining item is the list itself: the generic path passes it as is,
   * unless a flag needs the (matcher, list, flag) native */
  if (last == 1) {
    if (!is_grep || !*flag_out)
      return PN_NIL;
    return pvip_to_pn(P, argn->children.nodes[1]);
  }
  PN items = PN_TUP0();
  int i;
  for (i = 1; i <= last; i++)
    items = PN_PUSH(items, pvip_to_pn(P, argn->children.nodes[i]));
  return items;
}

static PN pvip_send(Potion *P, PVIPNode *node, PN obj, PN method, PN args) {
  /* @a.push(x, y) / @a.unshift(x, y): the tuple methods take one value, so a chain of single pushes
   * (unshift in reverse order: x stays first); append / prepend with several arguments are the same
   * (raku flattens only a single argument) */
  if (PN_IS_STR(method) && args != PN_NIL && PN_TUPLE_LEN(args) > 1
      && (!strcmp(PN_STR_PTR(method), "push") || !strcmp(PN_STR_PTR(method), "unshift")
          || !strcmp(PN_STR_PTR(method), "append") || !strcmp(PN_STR_PTR(method), "prepend"))) {
    int rev = PN_STR_PTR(method)[0] == 'u' || (PN_STR_PTR(method)[0] == 'p' && PN_STR_PTR(method)[1] == 'r');
    PN_SIZE k, n = PN_TUPLE_LEN(args);
    method = PN_STR(rev ? "unshift" : "push");
    for (k = 0; k < n; k++)
      obj = pvip_send(P, node, obj, method, PN_TUP(PN_TUPLE_AT(args, rev ? n - 1 - k : k)));
    return obj;
  }
  if (PN_IS_STR(method)) args = p6_pad(P, PN_STR_PTR(method), PN_STR_LEN(method), args == PN_NIL ? PN_TUP0() : args, 1);
  PN msg = (args != PN_NIL && PN_TUPLE_LEN(args) > 0)
             ? potion_source(P, AST_MSG, method, LIST(args), PN_NIL, LN, PN_NIL)
             : potion_source(P, AST_MSG, method, PN_NIL, PN_NIL, LN, PN_NIL);
  if (PN_PART(obj) == AST_EXPR) {
    PN t = PN_S(obj, 0);
    PN_PUSH(t, msg);
    return obj;
  }
  return SRC(EXPR, TUP2(obj, msg));
}

/* NODE in boolean context (if/while/unless/until/!/?? conditions): an array or hash is true when it has
 * elements (a tuple or table value is always true for the VM), so `@a` becomes `@a.Bool`; `&&`, `||` and
 * `!` pass the context on to their operands */
/* ---- junctions: only a program that mentions any/all/none/one/Junction or uses | & as junction operators pays for them:
 * its conditions collapse a junction to a Bool (p6_jb) and its binary operators thread over junction operands
 * (p6_jt2: the operator is a closure over two parameters, called per eigenstate) ---- */
static int p6_junc_used;
static int p6_junc_word(const char *s, size_t n) {
  return (n == 3 && (!memcmp(s, "any", 3) || !memcmp(s, "all", 3) || !memcmp(s, "one", 3)))
      || (n == 4 && !memcmp(s, "none", 4)) || (n == 8 && !memcmp(s, "Junction", 8));
}
/* `my $i` variables that only ever get numbers: $i++ is a plain addition (inline in the JIT), else p6_succ. A name is
 * declared by a `my $x` and not bad: no assignment of something else than a number or a sum, no parameter, no \\$x */
static struct { char name[30]; char my, bad; } *p6_numv;
static int p6_nnumv, p6_cnumv;
static void p6_numv_set(PVIPNode *v, int my, int bad) {
  int i;
  if (!v || v->type != PVIP_NODE_VARIABLE || !v->pv || v->pv->len < 2 || v->pv->len >= 30 || v->pv->buf[0] != '$') return;
  for (i = 0; i < p6_nnumv; i++) if (strlen(p6_numv[i].name) == v->pv->len && !memcmp(p6_numv[i].name, v->pv->buf, v->pv->len)) break;
  if (i == p6_nnumv) {
    if (p6_nnumv == p6_cnumv) {
      void *nb = realloc(p6_numv, (size_t)(p6_cnumv + 64) * sizeof *p6_numv);
      if (!nb) potion_allocation_error();
      p6_numv = nb; p6_cnumv += 64;
    }
    memset(&p6_numv[i], 0, sizeof *p6_numv);
    memcpy(p6_numv[i].name, v->pv->buf, v->pv->len);
    p6_nnumv++;
  }
  p6_numv[i].my |= my; p6_numv[i].bad |= bad;
}
static int p6_isnumv(PVIPNode *v) {
  int i;
  if (v->type != PVIP_NODE_VARIABLE || !v->pv) return 0;
  for (i = 0; i < p6_nnumv; i++) if (strlen(p6_numv[i].name) == v->pv->len && !memcmp(p6_numv[i].name, v->pv->buf, v->pv->len)) return p6_numv[i].my && !p6_numv[i].bad;
  return 0;
}
static void p6_tree_numv(PVIPNode *n, int param) {
  int i, t;
  if (!n) return;
  t = n->type;
  if (t == PVIP_NODE_VARIABLE) { if (param) p6_numv_set(n, 0, 1); return; }
  if (PVIP_node_category(t) != PVIP_CATEGORY_CHILDREN) return;
  if (t == PVIP_NODE_PARAMS || t == PVIP_NODE_REF || t == PVIP_NODE_SUBST || t == PVIP_NODE_INPLACE_EXPR || t == PVIP_NODE_INPLACE_CONCAT_S || t == PVIP_NODE_INPLACE_REPEAT_S || t == PVIP_NODE_INPLACE_DIV) param = 1;
  if (t == PVIP_NODE_MY) {
    PVIPNode *v = n->children.size ? n->children.nodes[n->children.size - 1] : NULL;
    if (v && v->type == PVIP_NODE_VARIABLE) p6_numv_set(v, 1, param); else param = 1;
  }
  if ((t == PVIP_NODE_LIST_ASSIGNMENT || t == PVIP_NODE_BIND || t == PVIP_NODE_BINDAND_MAKE_READONLY) && n->children.size == 2) {
    PVIPNode *l = n->children.nodes[0];
    int k = n->children.nodes[1]->type;
    if (l->type == PVIP_NODE_MY && l->children.size) l = l->children.nodes[l->children.size - 1];
    if (!(k == PVIP_NODE_INT || k == PVIP_NODE_NUMBER || k == PVIP_NODE_ADD || k == PVIP_NODE_SUB || k == PVIP_NODE_MUL || k == PVIP_NODE_MOD || k == PVIP_NODE_INTEGER_DIVISION)) p6_numv_set(l, 0, 1);
  }
  for (i = 0; i < (int)n->children.size; i++) p6_tree_numv(n->children.nodes[i], param);
}
/* `our $x` of a package, module or class is the lobby global $Pkg::x: every $x in its body (also in the packages in it)
 * is renamed in the parse tree before the translation. An inner package goes first, so its own `our $x` wins. */
#define P6_OURMAX 64
static int p6_our_pkg(PVIPNode *n) {
  return (n->type == PVIP_NODE_MODULE || n->type == PVIP_NODE_PACKAGE || n->type == PVIP_NODE_CLASS || n->type == PVIP_NODE_ROLE) && n->children.size > 1
         && n->children.nodes[0] && n->children.nodes[0]->type != PVIP_NODE_NOP && PVIP_node_category(n->children.nodes[0]->type) == PVIP_CATEGORY_STRING && n->children.nodes[0]->pv;
}
static void p6_our_collect(PVIPNode *n, PVIPNode **v, int *nv) {
  int i;
  if (!n || PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN) return;
  for (i = 0; i < (int)n->children.size; i++) {
    PVIPNode *c = n->children.nodes[i];
    if (!c || p6_our_pkg(c)) continue;
    if (n->type == PVIP_NODE_OUR && c->type == PVIP_NODE_VARIABLE && c->pv && c->pv->len > 1 && strchr("$@%", c->pv->buf[0])
        && (isalpha((unsigned char)c->pv->buf[1]) || c->pv->buf[1] == '_') && *nv < P6_OURMAX) {
      size_t k;
      for (k = 0; k + 1 < c->pv->len && !(c->pv->buf[k] == ':' && c->pv->buf[k + 1] == ':'); k++) ;
      if (k + 1 >= c->pv->len) v[(*nv)++] = c;
    }
    p6_our_collect(c, v, nv);
  }
}
static void p6_our_rename(PVIPNode *n, char (*nm)[64], int nv, const char *pkg) {
  int i;
  if (!n) return;
  if (PVIP_node_category(n->type) == PVIP_CATEGORY_STRING) {
    if (n->type == PVIP_NODE_VARIABLE && n->pv)
      for (i = 0; i < nv; i++) if (strlen(nm[i]) == n->pv->len && !memcmp(nm[i], n->pv->buf, n->pv->len)) {
        PVIPString *s = PVIP_string_new();
        PVIP_string_concat(s, nm[i], 1);
        PVIP_string_concat(s, pkg, strlen(pkg));
        PVIP_string_concat(s, "::", 2);
        PVIP_string_concat(s, nm[i] + 1, strlen(nm[i]) - 1);
        PVIP_string_destroy(n->pv);
        n->pv = s;
        return;
      }
    return;
  }
  if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN) return;
  for (i = 0; i < (int)n->children.size; i++) p6_our_rename(n->children.nodes[i], nm, nv, pkg);
}
static void p6_our_walk(PVIPNode *n, const char *outer) {
  char pkg[200];
  int i;
  if (!n || PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN) return;
  if (!p6_our_pkg(n)) { for (i = 0; i < (int)n->children.size; i++) p6_our_walk(n->children.nodes[i], outer); return; }
  if (snprintf(pkg, sizeof pkg, "%s%s%.*s", outer, outer[0] ? "::" : "", (int)n->children.nodes[0]->pv->len, n->children.nodes[0]->pv->buf) >= (int)sizeof pkg) return;
  for (i = 1; i < (int)n->children.size; i++) p6_our_walk(n->children.nodes[i], pkg);
  { PVIPNode *v[P6_OURMAX]; char nm[P6_OURMAX][64]; int nv = 0, k = 0;
    for (i = 1; i < (int)n->children.size; i++) p6_our_collect(n->children.nodes[i], v, &nv);
    for (i = 0; i < nv; i++) if (v[i]->pv->len < 64) { memcpy(nm[k], v[i]->pv->buf, v[i]->pv->len); nm[k++][v[i]->pv->len] = 0; }
    if (k) for (i = 1; i < (int)n->children.size; i++) p6_our_rename(n->children.nodes[i], nm, k, pkg); }
}
static int p6_tree_junction(PVIPNode *n) {
  int i;
  if (!n) return 0;
  if (n->type == PVIP_NODE_JUNCTIVE_OR || n->type == PVIP_NODE_JUNCTIVE_AND || n->type == PVIP_NODE_JUNCTIVE_SAND || n->type == PVIP_NODE_JUNCTIVE_XOR) return 1;
  if (PVIP_node_category(n->type) == PVIP_CATEGORY_STRING)
    return n->type == PVIP_NODE_IDENT && n->pv && p6_junc_word(n->pv->buf, n->pv->len);
  if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN) return 0;
  for (i = 0; i < (int)n->children.size; i++) if (p6_tree_junction(n->children.nodes[i])) return 1;
  return 0;
}
/* an expression whose value is a Bool (or Nil) already */
static int p6_isbool(PVIPNode *n) {
  switch (n->type) {
  case PVIP_NODE_CHAIN: return !p6_junc_used;
  case PVIP_NODE_NOT: case PVIP_NODE_UNARY_BOOLEAN: case PVIP_NODE_SO: case PVIP_NODE_SMART_MATCH: case PVIP_NODE_NOT_SMART_MATCH: return 1;
  case PVIP_NODE_LOGICAL_AND: case PVIP_NODE_LOGICAL_OR: return n->children.size == 2 && p6_isbool(n->children.nodes[0]) && p6_isbool(n->children.nodes[1]);
  default: return 0;
  }
}
/* a truth value for the VM test: raku's empty list, hash and type object are false, "0" is true */
static PN p6_jwrap(Potion *P, PVIPNode *node, PN c) {
  return p6_isbool(node) ? c : CALL(PN_STRN("p6_jb", 5), LIST(PN_TUP(p6_arg(P, node, c))));
}
/* a || b, a && b, a // b (DOR) as a value: a when its raku truth (its definedness) decides, else b */
static PN p6_logical(Potion *P, PVIPNode *node, int is_and, int dor) {
  static int ctr;
  char tb[24];
  PN t, l = pvip_to_pn(P, node->children.nodes[0]), r = pvip_to_pn(P, node->children.nodes[1]), y, n;
  if (!dor && p6_isbool(node->children.nodes[0])) return is_and ? SRC2(AND, l, r) : SRC2(OR, l, r);
  snprintf(tb, sizeof tb, "__p6_l%d", ++ctr);
  t = PN_STRN(tb, strlen(tb));
  y = SRC(BLOCK, PN_TUP(EXPR(is_and ? r : EXPR(MSG(t, PN_NIL)))));
  n = SRC(BLOCK, PN_TUP(EXPR(is_and ? EXPR(MSG(t, PN_NIL)) : r)));
  l = p6_arg(P, node, SRC2(ASSIGN, EXPR(MSG(t, PN_NIL)), l));
  return SRC(EXPR, PN_PUSH(PN_TUP(SRC3(MSG, PN_if, EXPR(CALL(dor ? PN_STRN("p6_isdef", 8) : PN_STRN("p6_jb", 5), LIST(PN_TUP(l)))), y)), SRC3(MSG, PN_else, PN_NIL, n)));
}
/* an identifier on the right of ~~ (or as a parameter type) that names a type: Int, Foo; not an enum key (Mon, Day::Mon) */
static int p6_is_typeident(PVIPNode *n) {
  static const char *core[] = { "Int", "Str", "Num", "Rat", "Bool", "Hash", "Array", "List", "Any", "Mu", "Cool", "Numeric", NULL };
  int k;
  if (n->type != PVIP_NODE_IDENT || !n->pv || n->pv->len == 0 || n->pv->buf[0] < 'A' || n->pv->buf[0] > 'Z') return 0;
  if (p6_en_prefix(n)) return 0;
  if (!p6_en_find(n->pv->buf, n->pv->len, 0) || p6_en_find(n->pv->buf, n->pv->len, 1)) return 1;
  for (k = 0; core[k]; k++) if (strlen(core[k]) == n->pv->len && !memcmp(core[k], n->pv->buf, n->pv->len)) return 1;
  return p6_class_find(n->pv->buf, n->pv->len) != NULL;
}
static PN p6_cond(Potion *P, PVIPNode *node) {
  if (node->type == PVIP_NODE_VARIABLE && node->pv && node->pv->len > 1 && (node->pv->buf[0] == '@' || node->pv->buf[0] == '%'))
    return pvip_send(P, node, pvip_to_pn(P, node), PN_STR("Bool"), PN_NIL);
  if (node->type == PVIP_NODE_LOGICAL_AND && NC == 2)
    return SRC2(AND, p6_cond(P, node->children.nodes[0]), p6_cond(P, node->children.nodes[1]));
  if (node->type == PVIP_NODE_LOGICAL_OR && NC == 2)
    return SRC2(OR, p6_cond(P, node->children.nodes[0]), p6_cond(P, node->children.nodes[1]));
  if (node->type == PVIP_NODE_NOT && NC == 1)
    return SRC(NOT, p6_cond(P, node->children.nodes[0]));
  if (node->type == PVIP_NODE_REGEXP) /* a bare /re/ as a condition matches $_ */
    return CALL(PN_STRN("p6_smartmatch", 13), LIST(TUP2(EXPR(MSG(PN_STRN("$_", 2), PN_NIL)), pvip_to_pn(P, node))));
  return p6_jwrap(P, node, pvip_to_pn(P, node));
}
#define COND(i) p6_cond(P, node->children.nodes[i])
/* LHS op= RHS, LHS++: the store of the new value. An element (%h<k>, @a[i]) is put into its container; the value of
 * the store is the value stored */
/* the value V (of the expression E) assigned to the variable VAR: checked against its declared type */
static PN p6_tv_check(Potion *P, PVIPNode *node, PVIPNode *var, PVIPNode *e, PN v) {
  const char *t = p6_tv_type(var);
  if (!t) return v;
  if (!strncmp(t, "Int", 3) && (!t[3] || t[3] == ':') && e
      && (e->type == PVIP_NODE_INT || e->type == PVIP_NODE_ADD || e->type == PVIP_NODE_SUB || e->type == PVIP_NODE_MUL)) return v; /* a number */
  if (!strncmp(t, "Str", 3) && (!t[3] || t[3] == ':') && e && (e->type == PVIP_NODE_STRING || e->type == PVIP_NODE_STRING_CONCAT)) return v;
  return CALL(PN_STRN("p6_tcheck", 9), LIST(PN_PUSH(TUP2(p6_arg(P, node, v), SRC(VALUE, PN_STRN((char *)t, strlen(t)))),
                                                   SRC(VALUE, PN_STRN(var->pv->buf, var->pv->len)))));
}
/* the key of a subscript node; %h<a b c>: the list of the words */
static PN p6_atkeys(Potion *P, PVIPNode *node) {
  PVIPNode *kn = node->children.nodes[1];
  PN words = PN_TUP0();
  size_t i = 0, n;
  if (kn->type != PVIP_NODE_STRING || !kn->pv || !memchr(kn->pv->buf, ' ', kn->pv->len)) return p6_arg(P, node, pvip_to_pn(P, kn));
  for (n = kn->pv->len; i < n; ) {
    size_t st;
    while (i < n && kn->pv->buf[i] == ' ') i++;
    st = i;
    while (i < n && kn->pv->buf[i] != ' ') i++;
    if (i > st) words = PN_PUSH(words, SRC(VALUE, PN_STRN(kn->pv->buf + st, i - st)));
  }
  return SRC(LIST, words);
}
/* $obj.name = V: the accessor of an `is rw` attribute */
static int p6_is_accessor(PVIPNode *n) {
  return n->children.nodes[1]->type == PVIP_NODE_IDENT && (n->children.size == 2 || n->children.nodes[2]->children.size == 0);
}
static PN p6_setattr_call(Potion *P, PVIPNode *node, PVIPNode *lhs, PN rhs) {
  PVIPString *s = lhs->children.nodes[1]->pv;
  return CALL(PN_STRN("p6_setattr", 10), LIST(PN_PUSH(TUP2(pvip_to_pn(P, lhs->children.nodes[0]), SRC(VALUE, PN_STRN(s->buf, s->len))), p6_arg(P, node, rhs))));
}
/* the scalars declared with `my $x` or as a parameter of a sub: their value is one item in list context (`for $x`, `@a = $x`);
 * the variable of a `->` block or of a := binding is the value itself. By name, the last declaration counts. */
static struct { char n[48]; int item; } p6_itv[256];
static int p6_nitv;
static void p6_item_note(PVIPNode *v, int item) {
  int i;
  if (!v || v->type != PVIP_NODE_VARIABLE || !v->pv || v->pv->len < 2 || v->pv->len >= sizeof p6_itv[0].n || v->pv->buf[0] != '$') return;
  for (i = 0; i < p6_nitv; i++) if (strlen(p6_itv[i].n) == v->pv->len && !memcmp(p6_itv[i].n, v->pv->buf, v->pv->len)) { p6_itv[i].item = item; return; }
  if (p6_nitv == 256) return;
  memcpy(p6_itv[p6_nitv].n, v->pv->buf, v->pv->len); p6_itv[p6_nitv].n[v->pv->len] = 0;
  p6_itv[p6_nitv++].item = item;
}
static void p6_item_params(PVIPNode *ps, int item) {
  int i;
  for (i = 0; ps && ps->type == PVIP_NODE_PARAMS && i < (int)ps->children.size; i++)
    if (ps->children.nodes[i]->type == PVIP_NODE_PARAM && ps->children.nodes[i]->children.size > 1) p6_item_note(ps->children.nodes[i]->children.nodes[1], item);
}
/* N is a scalar container: $x, @a[0], %h<k>, $x or= LIST */
static int p6_is_item(PVIPNode *n) {
  int i;
  if (n->type == PVIP_NODE_VARIABLE && n->pv && n->pv->len > 1 && n->pv->buf[0] == '$') {
    for (i = 0; i < p6_nitv; i++) if (strlen(p6_itv[i].n) == n->pv->len && !memcmp(p6_itv[i].n, n->pv->buf, n->pv->len)) return p6_itv[i].item;
    return 0;
  }
  if (n->type == PVIP_NODE_INPLACE_EXPR) return p6_is_item(n->children.nodes[0]);
  if (n->type == PVIP_NODE_ATPOS && n->children.size == 2 && n->children.nodes[0]->type == PVIP_NODE_VARIABLE && n->children.nodes[0]->pv->buf[0] == '@')
    return n->children.nodes[1]->type == PVIP_NODE_INT;
  return 0;
}
/* a subscript that may be a slice or computed from the end: @a[1, 2], @a[*-1], @a[1..3], @a[@i] */
static int p6_slice_node(PVIPNode *x) {
  if (x->type == PVIP_NODE_INT) return 0;
  if (x->type == PVIP_NODE_VARIABLE && x->pv && x->pv->len > 0 && x->pv->buf[0] == '$') return 0;
  return 1;
}
/* how many elements a subscript names: of a LIST of plain ones, else 1 (-1: not known) */
static int p6_slice_width(PVIPNode *x) {
  if (x->type == PVIP_NODE_LIST) return (int)x->children.size;
  if (x->type == PVIP_NODE_RANGE && x->children.size == 2 && x->children.nodes[0]->type == PVIP_NODE_INT && x->children.nodes[1]->type == PVIP_NODE_INT)
    return x->children.nodes[1]->iv >= x->children.nodes[0]->iv ? (int)(x->children.nodes[1]->iv - x->children.nodes[0]->iv + 1) : 0;
  if (x->type == PVIP_NODE_RANGE || x->type == PVIP_NODE_WHATEVER || (x->type == PVIP_NODE_VARIABLE && x->pv && x->pv->buf[0] == '@')) return -1;
  return 1;
}
static PN p6_atkeys(Potion *P, PVIPNode *node);
/* the last statement of a routine or closure body: an if without an else whose conditions are false gives Empty */
static void p6_tailif(PVIPNode *n) {
  while (n && PVIP_node_category(n->type) == PVIP_CATEGORY_CHILDREN && n->children.size > 0) {
    int i;
    if (n->type == PVIP_NODE_STATEMENTS || n->type == PVIP_NODE_BLOCK) { n = n->children.nodes[n->children.size - 1]; continue; }
    if (n->type != PVIP_NODE_IF && n->type != PVIP_NODE_UNLESS) return;
    n->line_number |= PVIP_IS_RW;
    for (i = 1; i < (int)n->children.size; i++) {
      PVIPNode *b = n->children.nodes[i];
      if (b->type == PVIP_NODE_ELSE || b->type == PVIP_NODE_ELSIF) b = b->children.nodes[b->children.size - 1];
      p6_tailif(b);
    }
    return;
  }
}
/* the variables and constants the statements of a scope declare, and is one of them used in a sub of the scope */
typedef struct { PVIPString *v[256]; int n; } p6_scope_t;
static void p6_scope_add(p6_scope_t *s, PVIPNode *v) {
  int i;
  if (PVIP_node_category(v->type) == PVIP_CATEGORY_STRING) { if (v->pv && v->pv->len > 1 && s->n < 256) s->v[s->n++] = v->pv; return; }
  if (PVIP_node_category(v->type) == PVIP_CATEGORY_CHILDREN) for (i = 0; i < (int)v->children.size; i++) p6_scope_add(s, v->children.nodes[i]);
}
static void p6_scope_decls(p6_scope_t *s, PVIPNode *n) {
  int i;
  if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN) return;
  if (n->type == PVIP_NODE_CLASS || n->type == PVIP_NODE_ROLE) { if (n->children.size > 0) p6_scope_add(s, n->children.nodes[0]); return; } /* locals too */
  if (n->type == PVIP_NODE_ENUM) { p6_scope_add(s, n); return; }
  if (n->type == PVIP_NODE_FUNC || n->type == PVIP_NODE_LAMBDA || n->type == PVIP_NODE_BLOCK) return;
  if ((n->type == PVIP_NODE_MY || n->type == PVIP_NODE_OUR || n->type == PVIP_NODE_STATE) && n->children.size > 0 && n->children.nodes[n->children.size - 1]->type != PVIP_NODE_FUNC) p6_scope_add(s, n->children.nodes[n->children.size - 1]);
  for (i = 0; i < (int)n->children.size; i++) p6_scope_decls(s, n->children.nodes[i]);
}
static int p6_scope_used(const p6_scope_t *s, PVIPNode *n) {
  int i;
  if (PVIP_node_category(n->type) == PVIP_CATEGORY_CHILDREN) {
    for (i = 0; i < (int)n->children.size; i++) if (p6_scope_used(s, n->children.nodes[i])) return 1;
    return 0;
  }
  if (PVIP_node_category(n->type) != PVIP_CATEGORY_STRING || !n->pv) return 0;
  for (i = 0; i < s->n; i++) {
    size_t l = s->v[i]->len, k;
    if (n->type == PVIP_NODE_VARIABLE || n->type == PVIP_NODE_IDENT) { if (l == n->pv->len && !memcmp(s->v[i]->buf, n->pv->buf, l)) return 1; }
    else for (k = 0; k + l <= n->pv->len; k++) if (!memcmp(n->pv->buf + k, s->v[i]->buf, l)) return 1; /* in a string or regex */
  }
  return 0;
}
/* the dynamic variables ($*x) a statement list declares: globals, whose values are put back when the block is left
 * (p6_dynmark at its start, p6_dynpop at its end and at a return) */
static int p6_dynscope; /* the number of the outermost such block of the routine, 0: none */
static void p6_dyn_decls(Potion *P, PVIPNode *n, PN *names) {
  int i;
  if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN || n->type == PVIP_NODE_FUNC || n->type == PVIP_NODE_LAMBDA || n->type == PVIP_NODE_BLOCK || n->type == PVIP_NODE_STATEMENTS || n->type == PVIP_NODE_CLASS || n->type == PVIP_NODE_ROLE) return;
  if (n->type == PVIP_NODE_MY && n->children.size > 0) {
    PVIPNode *v = n->children.nodes[n->children.size - 1];
    for (i = 0; i < (v->type == PVIP_NODE_LIST ? (int)v->children.size : 1); i++) {
      PVIPNode *x = v->type == PVIP_NODE_LIST ? v->children.nodes[i] : v;
      if (x->type == PVIP_NODE_VARIABLE && x->pv && x->pv->len > 2 && x->pv->buf[1] == '*')
        *names = PN_PUSH(*names == PN_NIL ? PN_TUP0() : *names, potion_source(P, AST_VALUE, x->pv->buf[0] == '&' ? PN_STRN(x->pv->buf + 1, x->pv->len - 1) : PN_STRN(x->pv->buf, x->pv->len), PN_NIL, PN_NIL, 0, PN_NIL));
    }
  }
  for (i = 0; i < (int)n->children.size; i++) p6_dyn_decls(P, n->children.nodes[i], names);
}
static int p6_name_is(PVIPNode *n, const char *s);
#define P6_ELSE_EMPTY SRC3(MSG, PN_else, PN_NIL, SRC(BLOCK, PN_TUP(EXPR(CALL(PN_STRN("p6_empty", 8), LIST(PN_TUP(SRC(VALUE, PN_NIL))))))))
int p6_out_used;
/* $*OUT, $*CWD ..: what the program declared or assigned, else the built-in value */
static PN p6_dynb(Potion *P, PVIPNode *node, const char *name, PN dflt) { return CALL(PN_STRN("p6_dynb", 7), LIST(TUP2(potion_source(P, AST_VALUE, PN_STRN((char *)name, strlen(name)), PN_NIL, PN_NIL, 0, PN_NIL), dflt))); }
static int p6_is_multi(PVIPNode *n) { return n->type == PVIP_NODE_FUNCALL && n->children.size == 2 && p6_name_is(n->children.nodes[0], "p6_multi_at"); }
static PN p6_store(Potion *P, PVIPNode *node, PVIPNode *lhs, PN rhs) {
  if (p6_is_multi(lhs)) { /* @a[0; 1] = V */
    PVIPNode *a = lhs->children.nodes[1];
    PN args = PN_TUP(pvip_to_pn(P, a->children.nodes[0]));
    args = PN_PUSH(args, pvip_to_pn(P, a->children.nodes[1]));
    args = PN_PUSH(args, pvip_to_pn(P, a->children.nodes[3]));
    args = PN_PUSH(args, rhs);
    return CALL(PN_STRN("p6_multi_put", 12), LIST(args));
  }
  if ((lhs->type == PVIP_NODE_ATKEY || lhs->type == PVIP_NODE_ATPOS) && lhs->children.size == 2) {
    PN args = PN_TUP(pvip_to_pn(P, lhs->children.nodes[0]));
    args = PN_PUSH(args, lhs->type == PVIP_NODE_ATKEY ? p6_atkeys(P, lhs) : pvip_to_pn(P, lhs->children.nodes[1]));
    args = PN_PUSH(args, rhs);
    return lhs->type == PVIP_NODE_ATKEY ? CALL(PN_STRN("p6_putkey", 9), LIST(args)) : CALL(PN_STRN("p6_putpos", 9), LIST(args));
  }
  if (lhs->type == PVIP_NODE_METHODCALL && p6_is_accessor(lhs)) return p6_setattr_call(P, node, lhs, rhs);
  { const char *t = p6_tv_type(lhs); /* $x += 1: a sum of an Int is one */
    if (t && strncmp(t, "Int", 3) && strncmp(t, "Str", 3)) rhs = p6_tv_check(P, node, lhs, NULL, rhs); }
  return SRC2(ASSIGN, pvip_to_pn(P, lhs), rhs);
}
static PN p6_snippet(Potion *P, const char *src, size_t n);
/* the base operator OP of a metaoperator as a closure of two arguments: the p6 text `-> $__ia, $__ib { $__ia OP $__ib }`,
 * so every infix the grammar knows works as it does on its own */
/* has ($.a, $.b) is a STATEMENTS node of HAS nodes: spliced into the class body */
static PVIPNode *p6_flat_has(PVIPNode *st) {
  int i, k, n, q;
  for (i = 0; i < (int)st->children.size; i++) {
    PVIPNode *m = st->children.nodes[i];
    if (m->type != PVIP_NODE_STATEMENTS || !m->children.size || m->children.nodes[0]->type != PVIP_NODE_HAS) continue;
    n = (int)st->children.size; q = (int)m->children.size;
    st->children.nodes = realloc(st->children.nodes, sizeof(PVIPNode *) * (size_t)(n + q - 1));
    memmove(st->children.nodes + i + q, st->children.nodes + i + 1, sizeof(PVIPNode *) * (size_t)(n - i - 1));
    for (k = 0; k < q; k++) st->children.nodes[i + k] = m->children.nodes[k];
    st->children.size = n + q - 1;
    m->children.size = 0; /* the nodes have a new parent; M itself is not freed, it is tiny */
    i += q - 1;
  }
  return st;
}
static PN p6_metaop_fn(Potion *P, PVIPNode *node, const char *op, size_t len) {
  char src[128];
  int n = snprintf(src, sizeof src, "-> $__ia, $__ib { $__ia %.*s $__ib }", (int)len, op);
  PN fn = p6_snippet(P, src, (size_t)n);
  if (fn == PN_NIL) {
    potion_syntax_error(P, (struct PNSource *)SRC(VALUE, PN_NIL), "p6: the operator %.*s cannot be used in a metaoperator", (int)len, op);
    return SRC(VALUE, PN_NIL);
  }
  return fn;
}

/* p6 source text inside a regex (an interpolated variable, a code block, the replacement of s///) as the PN of its
 * first statement, nil on a parse error. The parse trees stay alive until syntax_parse ends (their strings are
 * referenced by the PN) */
static pvip_t **p6_snips;
static int p6_nsnips, p6_snips_cap;
static PN p6_snippet(Potion *P, const char *src, size_t n) {
  pvip_t *pv = pvip_new();
  PVIPString *err = NULL;
  PVIPNode *t = PVIP_parse_string(pv, src, (int)n, 0, &err);
  if (!t) { pvip_free(pv); return PN_NIL; }
  if (p6_nsnips == p6_snips_cap) {
    int c = p6_snips_cap ? p6_snips_cap * 2 : 16;
    pvip_t **nb = realloc(p6_snips, c * sizeof *nb);
    if (!nb) potion_allocation_error();
    p6_snips = nb;
    p6_snips_cap = c;
  }
  p6_snips[p6_nsnips++] = pv;
  if (t->type == PVIP_NODE_STATEMENTS && t->children.size > 0) t = t->children.nodes[0];
  return pvip_to_pn(P, t);
}
static PN p6_snippetf(Potion *P, const char *fmt, const char *a, size_t al) {
  size_t n = strlen(fmt) + al + 1;
  char *b = malloc(n);
  PN r;
  int l;
  if (!b) potion_allocation_error();
  l = snprintf(b, n, fmt, (int)al, a);
  r = p6_snippet(P, b, (size_t)l);
  free(b);
  return r;
}

/* the source of a regex with its interpolations replaced by \001 K N \001 placeholders (lib/p6/p6regex.c): $x
 * and @a (K v, a), <$x> <@a> <{ expr }> (r, A, r: as regex source), the code blocks { .. } <?{ .. }> <!{ .. }>
 * (c, q, n: closures called during the match). *vals gets the expressions of the values, a list */
static PN p6_rx_scan(Potion *P, PVIPNode *node, const char *s, size_t n, PN *vals) {
  PN out = PN_STR(""), v = PN_TUP0();
  char *b = malloc(n * 2 + 64);
  size_t i = 0, o = 0;
  int nv = 0;
  if (!b) potion_allocation_error();
#define RXPUT(c) (b[o++] = (c))
#define RXPH(kind) do { o += (size_t)sprintf(b + o, "\001%c%d\001", kind, nv++); } while (0)
  while (i < n) {
    char c = s[i];
    if (c == '\\' && i + 1 < n) { RXPUT(c); RXPUT(s[i + 1]); i += 2; continue; }
    if (c == '\'' || c == '"') { /* quoted text */
      RXPUT(c); i++;
      while (i < n && s[i] != c) { if (s[i] == '\\' && i + 1 < n) RXPUT(s[i++]); RXPUT(s[i++]); }
      if (i < n) RXPUT(s[i++]);
      continue;
    }
    if (c == '#') { while (i < n && s[i] != '\n') RXPUT(s[i++]); continue; }
    if (c == '<' && i + 1 < n && s[i + 1] == '[') { /* a class: no interpolation */
      while (i < n && s[i] != ']') { if (s[i] == '\\' && i + 1 < n) RXPUT(s[i++]); RXPUT(s[i++]); }
      continue;
    }
    if (c == '{' || (c == '<' && i + 2 < n && (s[i + 1] == '{' || ((s[i + 1] == '?' || s[i + 1] == '!') && s[i + 2] == '{')))) {
      /* a code block: { .. } <{ .. }> <?{ .. }> <!{ .. }> */
      int kind = c == '{' ? 'c' : s[i + 1] == '{' ? 'r' : s[i + 1] == '?' ? 'q' : 'n', d = 0;
      size_t st, en;
      if (c == '<') i += kind == 'r' ? 1 : 2;
      st = i + 1;
      do {
        if (s[i] == '{') d++;
        else if (s[i] == '}') d--;
        else if (s[i] == '\'' || s[i] == '"') { char q = s[i++]; while (i < n && s[i] != q) { if (s[i] == '\\') i++; i++; } }
        i++;
      } while (i < n && d);
      en = i - 1;
      if (c == '<' && i < n && s[i] == '>') i++;
      {
        PN sn = kind == 'r' ? p6_snippetf(P, "(%.*s)", s + st, en - st) : p6_snippetf(P, "sub { %.*s }", s + st, en - st);
        v = PN_PUSH(v, sn == PN_NIL ? SRC(VALUE, PN_NIL) : sn); /* p2 cannot parse it: no value */
      }
      RXPH(kind);
      continue;
    }
    if ((c == '$' || c == '@' || (c == '<' && i + 2 < n && (s[i + 1] == '$' || s[i + 1] == '@'))) ) {
      size_t j = c == '<' ? i + 2 : i + 1, st = c == '<' ? i + 1 : i;
      int sig = c == '<' ? s[i + 1] : c;
      if (j < n && (s[j] == '*' || s[j] == '!' || s[j] == '.') && j + 1 < n && (isalpha((unsigned char)s[j + 1]) || s[j + 1] == '_')) j++;
      if (j < n && (isalpha((unsigned char)s[j]) || s[j] == '_')) {
        while (j < n && (isalnum((unsigned char)s[j]) || s[j] == '_' || ((s[j] == '-' || s[j] == '\'') && j + 1 < n && isalpha((unsigned char)s[j + 1]))
                         || (s[j] == ':' && j + 2 < n && s[j + 1] == ':' && isalpha((unsigned char)s[j + 2])))) j += s[j] == ':' ? 2 : 1;
        if (c == '<' && (j >= n || s[j] != '>')) { RXPUT(s[i++]); continue; } /* <$x ..>: not one variable */
        {
          PN sn = p6_snippetf(P, "%.*s", s + st, j - st);
          v = PN_PUSH(v, CALL(PN_STRN("p6_rxv", 6), LIST(PN_TUP(sn == PN_NIL ? SRC(VALUE, PN_NIL) : sn))));
        }
        RXPH(c == '<' ? (sig == '@' ? 'A' : 'r') : (sig == '@' ? 'a' : 'v'));
        i = c == '<' ? j + 1 : j;
        continue;
      }
    }
    RXPUT(c);
    i++;
  }
#undef RXPUT
#undef RXPH
  out = PN_STRN(b, o);
  free(b);
  *vals = v;
  return out;
}
/* a regex value: p6_regexp(source) or, with interpolations, p6_regexpv(source, (values)) */
static PN p6_rx_literal(Potion *P, PVIPNode *node, const char *s, size_t n) {
  PN vals, src = p6_rx_scan(P, node, s, n, &vals);
  if (!PN_TUPLE_LEN(vals)) return CALL(PN_STRN("p6_regexp", 9), LIST(PN_TUP(SRC(VALUE, src))));
  return CALL(PN_STRN("p6_regexpv", 10), LIST(TUP2(SRC(VALUE, src), EXPR(SRC(LIST, vals)))));
}

/* s/pat/repl/, s:g:i{pat} = expr, S/../../ (the new string, the target is not changed), tr/abc/xyz/: the flags child
 * holds the adverbs (":g :i "), :__S and :__tr / :__TR mark the forms */
static PN p6_subst(Potion *P, PVIPNode *node, PVIPNode *target) {
  PN t = pvip_to_pn(P, target), args = PN_TUP0(), call, repl, vals = PN_TUP0(), pat;
  PVIPNode *pn = node->children.nodes[1], *rep = node->children.nodes[2], *fl = node->children.nodes[3];
  const char *f = fl->pv ? fl->pv->buf : "";
  size_t fn = fl->pv ? fl->pv->len : 0, k;
  int p5 = 0, nondestr = 0, tr = 0;
  char adv[256];
  size_t al = 0;
  for (k = 0; k < fn; ) { /* the adverbs: :name or :name(..), the markers */
    size_t st = k, e;
    if (f[k] != ':') { /* old style trailing flags: gi */
      if (isalpha((unsigned char)f[k]) && al + 4 < sizeof adv) { adv[al++] = ':'; adv[al++] = f[k]; adv[al++] = ' '; }
      k++;
      continue;
    }
    for (e = k + 1; e < fn && f[e] != ':' && f[e] != ' '; e++) if (f[e] == '(') { while (e < fn && f[e] != ')') e++; }
    k = e;
    while (k < fn && f[k] == ' ') k++;
    if ((e - st == 3 && !memcmp(f + st, ":P5", 3)) || (e - st == 6 && !memcmp(f + st, ":Perl5", 6))) p5 = 1;
    else if (e - st == 4 && !memcmp(f + st, ":__S", 4)) nondestr = 1;
    else if (e - st >= 5 && !memcmp(f + st, ":__", 3) && (f[st + 3] == 't' || f[st + 3] == 'T')) tr = f[st + 3];
    else if (al + (e - st) + 2 < sizeof adv) { memcpy(adv + al, f + st, e - st); al += e - st; adv[al++] = ' '; }
  }
  if (tr) { /* tr/from/to/: the characters of from become those of to; TR/// is the new string only */
    call = CALL(PN_STRN("p6_trans", 8), LIST(PN_PUSH(TUP2(t, SRC(VALUE, PN_STRN(pn->pv->buf, pn->pv->len))),
                                                     SRC(VALUE, PN_STRN(rep->pv->buf, rep->pv->len)))));
    return tr == 'T' ? call : SRC2(ASSIGN, t, call);
  }
  if (p5) pat = PN_STRN(pn->pv->buf, pn->pv->len);
  else {
    char *full = malloc(al + pn->pv->len + 1);
    if (!full) potion_allocation_error();
    memcpy(full, adv, al);
    memcpy(full + al, pn->pv->buf, pn->pv->len);
    pat = p6_rx_scan(P, node, full, al + pn->pv->len, &vals);
    free(full);
  }
  /* the replacement: s/../text/ is a double quoted string, s{..} = expr an expression; both per match */
  if (rep->type == PVIP_NODE_STRING && rep->pv) {
    char *e = malloc(rep->pv->len * 2 + 1);
    size_t i, o = 0;
    int depth = 0;
    if (!e) potion_allocation_error();
    for (i = 0; i < rep->pv->len; i++) { /* a double quoted string: its " escaped, not those inside { code } */
      if (rep->pv->buf[i] == '\\' && i + 1 < rep->pv->len) { e[o++] = rep->pv->buf[i++]; e[o++] = rep->pv->buf[i]; continue; }
      if (rep->pv->buf[i] == '{') depth++;
      else if (rep->pv->buf[i] == '}' && depth) depth--;
      else if (rep->pv->buf[i] == '"' && !depth) e[o++] = '\\';
      e[o++] = rep->pv->buf[i];
    }
    repl = p6_snippetf(P, "sub { \"%.*s\" }", e, o);
    free(e);
    if (repl == PN_NIL) repl = SRC(VALUE, PN_STRN(rep->pv->buf, rep->pv->len));
  } else repl = SRC2(PROTO, LIST(PN_NIL), SRC(BLOCK, PN_TUP(pvip_to_pn(P, rep))));
  args = PN_PUSH(args, t);
  args = PN_PUSH(args, SRC(VALUE, pat));
  args = PN_PUSH(args, EXPR(SRC(LIST, vals)));
  args = PN_PUSH(args, repl);
  args = PN_PUSH(args, SRC(VALUE, PN_NUM(p5)));
  call = CALL(PN_STRN("p6_subst", 8), LIST(args));
  if (nondestr) return call;
  if (target->type == PVIP_NODE_STRING || target->type == PVIP_NODE_INT || target->type == PVIP_NODE_NUMBER)
    return CALL(PN_STRN("p6_substret", 11), LIST(PN_TUP(call))); /* a literal cannot be changed (raku: an error) */
  /* the value of s///: its match (the list of them for :g), after the assignment of the new string */
  return CALL(PN_STRN("p6_substret", 11), LIST(PN_TUP(EXPR(SRC2(ASSIGN, t, call)))));
}

/* a variable or constant: safe to evaluate twice */
static int p6_simple_operand(PN e) {
  PN st, m;
  if (PN_PART(e) == AST_VALUE) return 1;
  if (PN_PART(e) != AST_EXPR) return 0;
  st = PN_S(e, 0);
  if (!PN_IS_TUPLE(st) || PN_TUPLE_LEN(st) != 1) return 0;
  m = PN_TUPLE_AT(st, 0);
  if (PN_PART(m) == AST_VALUE) return 1;
  return PN_PART(m) == AST_MSG && PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0));
}
/* a == b: the native EQ compares bit patterns, wrong for "4" == 4 and for two
 * equal doubles. For simple operands retry numerically (p5numeq, libp5). */
static PN p6_numeq(Potion *P, PVIPNode *node, PN a, PN b) {
  if (!p6_simple_operand(a) || !p6_simple_operand(b)) return CALL(PN_STRN("p5numeq", 7), LIST(TUP2(p6_arg(P, node, a), p6_arg(P, node, b))));
  return SRC2(OR, SRC2(EQ, a, b), CALL(PN_STRN("p5numeq", 7), LIST(TUP2(a, b))));
}

/* the class, method and parameter list of the method body being translated: callsame,
 * nextsame, callwith and SUPER:: need them. The nodes live as long as the parse. */
static char p6_cur_class[64], p6_cur_meth[64];
static PVIPNode *p6_cur_params;

/* the parameter variable of a named parameter pair: `:$x` is the pair ("x" => $x), the variable is
 * the value; any other pair (`:x($y)`) keeps its key node */
static PVIPNode *p6_pair_var(PVIPNode *pair) {
  PVIPNode *k = pair->children.nodes[0], *v = pair->children.size >= 2 ? pair->children.nodes[1] : NULL;
  if (v && v->pv && PVIP_node_category(v->type) == PVIP_CATEGORY_STRING && k->pv) {
    const char *b = v->pv->buf;
    size_t n = v->pv->len;
    while (n > 1 && (*b == '$' || *b == '@' || *b == '%' || *b == '&')) { b++; n--; }
    while (n > 1 && (*b == '.' || *b == '!' || *b == '*' || *b == '?' || *b == '^')) { b++; n--; }
    if (n == k->pv->len && !memcmp(b, k->pv->buf, n)) return v;
  }
  return k;
}

/* the variable node of a PARAM: `$x`, `:$x` (a pair), `*@x` */
static PVIPNode *p6_param_var(PVIPNode *p) {
  PVIPNode *vt = (p->type == PVIP_NODE_PARAM && p->children.size >= 2) ? p->children.nodes[1] : NULL;
  if (vt && vt->type == PVIP_NODE_VARGS && vt->children.size >= 1) vt = vt->children.nodes[0];
  if (vt && vt->type == PVIP_NODE_PAIR && vt->children.size >= 1) vt = p6_pair_var(vt);
  if (vt && vt->pv && (vt->type == PVIP_NODE_IDENT || vt->type == PVIP_NODE_VARIABLE
                       || vt->type == PVIP_NODE_ATTRIBUTE_VARIABLE || vt->type == PVIP_NODE_STRING))
    return vt;
  return NULL;
}

/* the arguments of the running method, as expressions */
static PN p6_own_args(Potion *P, PVIPNode *node) {
  PN args = PN_TUP0();
  if (p6_cur_params && p6_cur_params->type == PVIP_NODE_PARAMS) {
    int j;
    for (j = 0; j < (int)p6_cur_params->children.size; j++) {
      PVIPNode *v = p6_param_var(p6_cur_params->children.nodes[j]);
      if (v) PN_PUSH(args, EXPR(MSG(PN_STRN(v->pv->buf, v->pv->len), PN_NIL)));
    }
  }
  return args;
}

/* p6_callnext(self, Class, "meth", (args)): call the next method behind Class in the C3 order of
 * the class of self */
static PN p6_callnext_ast(Potion *P, PVIPNode *node, PN args) {
  PN a = PN_TUP(EXPR(MSG(PN_STRN("self", 4), PN_NIL)));
  PN_PUSH(a, EXPR(MSG(PN_STRN(p6_cur_class, strlen(p6_cur_class)), PN_NIL)));
  PN_PUSH(a, SRC(VALUE, PN_STRN(p6_cur_meth, strlen(p6_cur_meth))));
  PN_PUSH(a, LIST(args));
  return CALL(PN_STRN("p6_callnext", 11), LIST(a));
}

/* class traits (`class Foo is rw`) are not parent classes */
static int p6_is_trait(PVIPNode *id) {
  static const char *traits[] = { "rw", "export", "hidden", "repr", "readonly", "copy", "default", 0 };
  int i;
  for (i = 0; traits[i]; i++)
    if (strlen(traits[i]) == id->pv->len && !memcmp(traits[i], id->pv->buf, id->pv->len)) return 1;
  return 0;
}

/* ---- macros: macro NAME(params) { ... quasi { ... {{{ EXPR }}} ... } } ----
 * A macro is defined and compiled when its declaration is translated (translation runs in source
 * order). `quasi {..}` evaluates to the tuple (block ast, value of every unquote hole in pre-order).
 * A call of a macro is translated by running it at once with the asts of its arguments and splicing
 * the returned ast, in a copy of the quasi block, in place of the call. */
static PN p6_macros; /* (name, closure, ...) */
static int p6_is_src(PN n) { return PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE; }
static PN p6_ast_copy(Potion *P, PN n) {
  PN_SIZE i;
  if (PN_IS_TUPLE(n)) {
    PN t = PN_TUP0();
    for (i = 0; i < PN_TUPLE_LEN(n); i++) t = PN_PUSH(t, p6_ast_copy(P, PN_TUPLE_AT(n, i)));
    return t;
  }
  if (p6_is_src(n) && PN_PART(n) != AST_VALUE) {
    PN c = potion_source(P, PN_PART(n), PN_NIL, PN_NIL, PN_NIL, ((struct PNSource *)n)->loc.lineno, PN_NIL);
    int k;
    /* PN_TOUCH(c) after EVERY kid store, not just after the loop: each recursive copy allocates and
     * may collect. Once c is promoted to old it is only re-scanned while newly promoted, so a young
     * kid stored behind it would be freed unless c is in the write-barrier list (scanned every GC).
     * Same idiom as p5_ast_copy. */
    for (k = 0; k < 3; k++) { PN ck = p6_ast_copy(P, PN_S(n, k)); PN_SRC(c)->a[k] = PN_SRC(ck); PN_TOUCH(c); }
    PN_TOUCH(c);
    return c;
  }
  return n;
}
static int p6_is_hole(PN n) {
  return p6_is_src(n) && PN_PART(n) == AST_MSG && PN_IS_STR(PN_S(n, 0)) && !strcmp(PN_STR_PTR(PN_S(n, 0)), "p6unquote");
}
/* the holes of N in pre-order: with VALS == NIL their expression blocks are pushed to *out, else hole i is
 * overwritten by VALS[i] (an ast or a constant) */
static int p6_quasi_walk(Potion *P, PN n, PN *out, PN vals, int *pos) {
  int cnt = 0, k;
  PN_SIZE i;
  if (PN_IS_TUPLE(n)) {
    for (i = 0; i < PN_TUPLE_LEN(n); i++) cnt += p6_quasi_walk(P, PN_TUPLE_AT(n, i), out, vals, pos);
    return cnt;
  }
  if (!p6_is_src(n) || PN_PART(n) == AST_VALUE) return 0;
  if (p6_is_hole(n)) {
    if (vals == PN_NIL) *out = PN_PUSH(*out, PN_S(n, 2));
    else if (*pos < (int)PN_TUPLE_LEN(vals)) {
      PN v = PN_TUPLE_AT(vals, (*pos)++), r = p6_is_src(v) ? v : potion_source(P, AST_VALUE, v, PN_NIL, PN_NIL, 1, PN_NIL);
      n = potion_fwd(n); /* the potion_source above may have collected and moved n */
      PN_PART(n) = PN_PART(r);
      for (k = 0; k < 3; k++) PN_SRC(n)->a[k] = PN_SRC(PN_S(r, k));
      PN_TOUCH(n);
    }
    return 1;
  }
  for (k = 0; k < 3; k++) cnt += p6_quasi_walk(P, PN_S(n, k), out, vals, pos);
  return cnt;
}
/* the name without its sigil; the bytes are copied first: PN_STRN may collect and move NM */
static PN p6_unsigil(Potion *P, PN nm) {
  char buf[128];
  size_t n = PN_STR_LEN(nm) - 1;
  if (n >= sizeof buf) n = sizeof buf - 1;
  memcpy(buf, PN_STR_PTR(nm) + 1, n);
  return PN_STRN(buf, n);
}

/* the variable node of a PARAM (NULL for none); *named is set for a named parameter :$x. No allocation. */
static PVIPNode *p6_pvar(PVIPNode *pn, int *named) {
  PVIPNode *vt = pn->children.size >= 2 ? pn->children.nodes[1] : NULL;
  if (named) *named = 0;
  if (vt && vt->type == PVIP_NODE_VARGS && vt->children.size >= 1) vt = vt->children.nodes[0];
  if (vt && vt->type == PVIP_NODE_PAIR && vt->children.size >= 1 && vt->children.nodes[0]->type == PVIP_NODE_STRING && vt->children.nodes[0]->pv) {
    vt = p6_pair_var(vt);
    if (named) *named = 1;
  }
  if (vt && PVIP_node_category(vt->type) == PVIP_CATEGORY_STRING && vt->pv) return vt;
  return NULL;
}
/* `*%rest`: the slurpy hash of the named arguments */
static int p6_param_slurpy_hash(PVIPNode *pn) {
  PVIPNode *vt = pn->children.size >= 2 ? pn->children.nodes[1] : NULL;
  return vt && vt->type == PVIP_NODE_VARGS && vt->children.size >= 1 && vt->children.nodes[0]->pv && vt->children.nodes[0]->pv->len > 0 && vt->children.nodes[0]->pv->buf[0] == '%';
}
/* `*@rest` (1, flattens), `**@rest` (2, the arguments as they are), `+@rest` (3), `|c` (4, as 2): the slurpy array, else 0 */
static int p6_param_slurpy_pos(PVIPNode *pn) {
  PVIPNode *vt = pn->type == PVIP_NODE_PARAM && pn->children.size >= 2 ? pn->children.nodes[1] : NULL;
  if (!(vt && vt->type == PVIP_NODE_VARGS && vt->children.size >= 1 && vt->children.nodes[0]->pv && vt->children.nodes[0]->pv->len > 0)) return 0;
  if (vt->children.size >= 2 && vt->children.nodes[1]->type == PVIP_NODE_INT) return (int)vt->children.nodes[1]->iv;
  return vt->children.nodes[0]->pv->buf[0] == '@' ? 1 : 0;
}
/* the hidden parameters $__sv1.. behind a slurpy array: with its own slot the signature has 12 parameters, as many as a
 * call site is padded to with the missing-argument sentinel (P->p5args). More arguments are dropped. */
static int p6_slurpy_hidden(PVIPNode *params) {
  int i, n = (int)params->children.size, named = 0;
  for (i = 0; i < n; i++) {
    int nm = 0;
    if (params->children.nodes[i]->type != PVIP_NODE_PARAM) continue;
    p6_pvar(params->children.nodes[i], &nm);
    if (nm || p6_param_slurpy_hash(params->children.nodes[i])) named = 1;
  }
  n = 12 - n - named;
  return n < 0 ? 0 : n;
}
/* `@a?`, `%h?` without a default: '@' or '%', an empty Array or Hash when it is not passed */
static int p6_param_optagg(PVIPNode *pn) {
  int named = 0;
  PVIPNode *v;
  if (pn->type != PVIP_NODE_PARAM || pn->children.size < 4 || pn->children.nodes[2]->type != PVIP_NODE_NOP || pn->children.nodes[3]->type != PVIP_NODE_INT || !(pn->children.nodes[3]->iv & PVIP_FUNC_ATTR_OPTIONAL)) return 0;
  v = p6_pvar(pn, &named);
  return !named && v && v->type == PVIP_NODE_VARIABLE && v->pv && v->pv->len > 1 && (v->pv->buf[0] == '@' || v->pv->buf[0] == '%') ? v->pv->buf[0] : 0;
}
static int p6_has_slurpy_pos(PVIPNode *params) {
  int i;
  for (i = 0; i < (int)params->children.size; i++) if (params->children.nodes[i]->type == PVIP_NODE_PARAM && p6_param_slurpy_pos(params->children.nodes[i])) return 1;
  return 0;
}
/* `:$x!`: a required named parameter */
static int p6_param_required(PVIPNode *pn) {
  return pn->children.size >= 4 && pn->children.nodes[3]->type == PVIP_NODE_INT && (pn->children.nodes[3]->iv & PVIP_FUNC_ATTR_REQUIRED);
}
/* the bound name of a PARAM ("$x", "@r"), NIL for none */
static PN p6_param_name(Potion *P, PVIPNode *pn, int *named) {
  PVIPNode *vt = p6_pvar(pn, named);
  return vt ? PN_STRN(vt->pv->buf, vt->pv->len) : PN_NIL;
}

/* the sub-signature of a parameter (syn/syntax-p6.y p6_param_ss) */
static PVIPNode *p6_param_subsig(PVIPNode *pn) { return pn->type == PVIP_NODE_PARAM && pn->children.size >= 6 ? pn->children.nodes[5] : NULL; }
/* bind the parameters of the sub-signature SS to the parts of ARG: appends the statements to PRE and the names of the variables
 * to NAMES. TEST: append to PRE the conditions a multi candidate has to meet instead */
static PN p6_subsig_bind(Potion *P, PVIPNode *node, PVIPNode *ss, PN arg, PN pre, PN *names, int test) {
  int i, min = 0, npos = 0, any = 0, positional = 0;
  if (ss->type == PVIP_NODE_VARIABLE) { /* :key($k) */
    PN nm = p6_rawname(P, ss);
    if (test) return pre;
    if (names) *names = PN_PUSH(*names, nm);
    return PN_PUSH(pre, p6_local(SRC2(ASSIGN, EXPR(MSG(nm, PN_NIL)), arg)));
  }
  if (ss->type != PVIP_NODE_PARAMS) return pre;
  for (i = 0; i < (int)ss->children.size; i++) {
    PVIPNode *q = ss->children.nodes[i];
    int named = 0;
    if (q->type != PVIP_NODE_PARAM) continue;
    p6_pvar(q, &named);
    if (named || p6_param_slurpy_hash(q)) continue;
    positional = 1;
    if (p6_param_slurpy_pos(q)) { any = 1; continue; }
    npos++;
    if (q->children.nodes[2]->type == PVIP_NODE_NOP && !(q->children.nodes[3]->iv & PVIP_FUNC_ATTR_OPTIONAL)) min = npos;
  }
  if (positional || !ss->children.size)
    pre = PN_PUSH(pre, CALL(PN_STRN("p6_unpackn", 10), LIST(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(arg), SRC(VALUE, PN_NUM(min))), SRC(VALUE, PN_NUM(any ? -1 : npos))),
                                                                  SRC(VALUE, test ? PN_FALSE : PN_TRUE)))));
  npos = 0;
  for (i = 0; i < (int)ss->children.size; i++) {
    PVIPNode *q = ss->children.nodes[i], *ty, *sub;
    int named = 0;
    PN nm, var, val, key;
    if (q->type != PVIP_NODE_PARAM) continue;
    nm = p6_param_name(P, q, &named);
    ty = q->children.nodes[0];
    if (p6_param_slurpy_hash(q)) { if (!test && nm != PN_NIL) pre = PN_PUSH(pre, p6_local(SRC2(ASSIGN, EXPR(MSG(nm, PN_NIL)), CALL(PN_STRN("p6_tohash", 9), LIST(PN_TUP(arg)))))); continue; }
    if (nm == PN_NIL) { npos += !named; continue; }
    var = EXPR(MSG(nm, PN_NIL));
    if (p6_param_slurpy_pos(q)) {
      if (test) continue;
      val = CALL(PN_STRN("p6_unpackrest", 13), LIST(TUP2(arg, SRC(VALUE, PN_NUM(npos)))));
      if (names) *names = PN_PUSH(*names, nm);
      pre = PN_PUSH(pre, p6_local(SRC2(ASSIGN, var, val)));
      continue;
    }
    key = named ? SRC(VALUE, p6_unsigil(P, nm)) : SRC(VALUE, PN_NUM(npos));
    npos += !named;
    val = CALL(PN_STRN("p6_unpack", 9), LIST(TUP2(arg, key)));
    sub = p6_param_subsig(q);
    if (test) {
      if (ty->type == PVIP_NODE_IDENT && ty->pv) pre = PN_PUSH(pre, CALL(PN_STRN("p6_isarg", 8), LIST(TUP2(val, SRC(VALUE, PN_STRN(ty->pv->buf, ty->pv->len))))));
      if (sub) pre = p6_subsig_bind(P, node, sub, val, pre, NULL, 1);
      continue;
    }
    if (names) *names = PN_PUSH(*names, nm);
    pre = PN_PUSH(pre, p6_local(SRC2(ASSIGN, var, val)));
    if (q->children.nodes[2]->type != PVIP_NODE_NOP) /* a default */
      pre = PN_PUSH(pre, EXPR(SRC3(MSG, PN_if, LIST(PN_TUP(SRC(NOT, CALL(PN_STRN("p6_given", 8), LIST(PN_TUP(var)))))),
                                   SRC(BLOCK, PN_TUP(SRC2(ASSIGN, var, pvip_to_pn(P, q->children.nodes[2])))))));
    if (ty->type == PVIP_NODE_IDENT && ty->pv && PN_STR_PTR(nm)[0] == '$' && p6_checked_type(ty->pv->buf, ty->pv->len))
      pre = PN_PUSH(pre, CALL(PN_STRN("p6_pcheck", 9), LIST(PN_PUSH(TUP2(var, SRC(VALUE, PN_STRN(ty->pv->buf, ty->pv->len))), SRC(VALUE, nm)))));
    if (sub) pre = p6_subsig_bind(P, node, sub, var, pre, names, 0);
  }
  return pre;
}
/* `sub f($a, $b = 5)`: BODY starts with `$b = 5 unless $b was given` for every defaulted parameter */
static PN p6_with_defaults_x(Potion *P, PVIPNode *params, PN body, int named_pro) {
  PVIPNode *node = params; /* for the AST macros (line numbers) */
  PN pre = PN_TUP0();
  int i;
  PN sl_items = PN_NIL, sl_name = PN_NIL; /* the slots of a slurpy array `*@rest` */
  int sl_kind = 0;
  if (!params || params->type != PVIP_NODE_PARAMS || !p6_is_src(body) || PN_PART(body) != AST_BLOCK) return body;
  for (i = 0; i < (int)params->children.size && !sl_kind; i++) {
    PVIPNode *pn = params->children.nodes[i];
    if (pn->type == PVIP_NODE_PARAM && (sl_kind = p6_param_slurpy_pos(pn)) != 0) {
      int k, h = p6_slurpy_hidden(params);
      sl_name = p6_param_name(P, pn, NULL);
      if (sl_name == PN_NIL) { sl_kind = 0; break; }
      sl_items = PN_TUP(EXPR(MSG(sl_name, PN_NIL)));
      for (k = 1; k <= h; k++) {
        char b[16];
        int bl = snprintf(b, sizeof b, "$__sv%d", k);
        sl_items = PN_PUSH(sl_items, EXPR(MSG(PN_STRN(b, bl), PN_NIL)));
      }
    }
  }
  for (i = 0; i < (int)params->children.size; i++) { /* @a?: [] */
    int k = p6_param_optagg(params->children.nodes[i]), nmd = 0;
    PN nm = k ? p6_param_name(P, params->children.nodes[i], &nmd) : PN_NIL;
    if (k && nm != PN_NIL) pre = PN_PUSH(pre, SRC2(ASSIGN, EXPR(MSG(nm, PN_NIL)), CALL(PN_STRN("p6_optagg", 9), LIST(TUP2(EXPR(MSG(nm, PN_NIL)), SRC(VALUE, PN_BOOL(k == '%')))))));
  }
  if (named_pro) {
    PN slots = PN_TUP0(), posn = PN_NIL;
    for (i = 0; i < (int)params->children.size; i++) {
      int named = 0;
      PN nm = params->children.nodes[i]->type == PVIP_NODE_PARAM ? p6_param_name(P, params->children.nodes[i], &named) : PN_NIL;
      if (named || (params->children.nodes[i]->type == PVIP_NODE_PARAM && p6_param_slurpy_hash(params->children.nodes[i]) && nm != PN_NIL)) slots = PN_PUSH(slots, EXPR(MSG(nm, PN_NIL)));
      if (params->children.nodes[i]->type == PVIP_NODE_PARAM && p6_param_slurpy_hash(params->children.nodes[i]) && nm != PN_NIL) { /* sub f(%a?, *%rest): f(x => 1) lands in the slot of %a */
        int k;
        for (k = 0; k < i; k++) {
          int n2 = 0;
          PVIPNode *pk = params->children.nodes[k];
          PN nm2 = pk->type == PVIP_NODE_PARAM ? p6_param_name(P, pk, &n2) : PN_NIL;
          if (nm2 == PN_NIL || n2 || p6_param_slurpy_pos(pk) || p6_param_slurpy_hash(pk)) continue;
          slots = PN_PUSH(slots, EXPR(MSG(nm2, PN_NIL)));
          posn = posn == PN_NIL ? PN_TUP(nm2) : PN_PUSH(posn, nm2);
        }
      }
      if (params->children.nodes[i]->type == PVIP_NODE_PARAM && p6_param_slurpy_hash(params->children.nodes[i]) && nm != PN_NIL && !sl_kind) {
        int k, h = p6_slurpy_hidden(params);
        for (k = 1; k <= h; k++) {
          char b[16];
          int bl = snprintf(b, sizeof b, "$__hv%d", k);
          slots = PN_PUSH(slots, EXPR(MSG(PN_STRN(b, bl), PN_NIL)));
        }
      }
    }
    if (PN_TUPLE_LEN(slots) && sl_kind) { /* a named argument may land in a slot of the slurpy array */
      PN_SIZE q2;
      for (q2 = 0; q2 < PN_TUPLE_LEN(sl_items); q2++) slots = PN_PUSH(slots, PN_TUPLE_AT(sl_items, q2));
      sl_kind |= 8; /* and is no item of the array */
    }
    if (PN_TUPLE_LEN(slots)) {
      PN_SIZE q;
      PN nt = EXPR(MSG(PN_STRN("$__nt", 5), PN_NIL));
      slots = PN_PUSH(slots, nt);
      pre = PN_PUSH(pre, SRC2(ASSIGN, EXPR(MSG(PN_STRN("$__nt", 5), PN_NIL)), EXPR(LIST(slots))));
      for (i = 0; i < (int)params->children.size; i++) {
        int named = 0;
        PN nm = params->children.nodes[i]->type == PVIP_NODE_PARAM ? p6_param_name(P, params->children.nodes[i], &named) : PN_NIL;
        if (!named && params->children.nodes[i]->type == PVIP_NODE_PARAM && p6_param_slurpy_hash(params->children.nodes[i]) && nm != PN_NIL) {
          /* *%rest: the pairs whose name is no named parameter */
          PN known = PN_TUP0();
          int k2;
          for (k2 = 0; k2 < (int)params->children.size; k2++) {
            int n2 = 0;
            PN nm2 = params->children.nodes[k2]->type == PVIP_NODE_PARAM ? p6_param_name(P, params->children.nodes[k2], &n2) : PN_NIL;
            if (n2) known = PN_PUSH(known, SRC(VALUE, p6_unsigil(P, nm2)));
          }
          pre = PN_PUSH(pre, SRC2(ASSIGN, EXPR(MSG(nm, PN_NIL)), CALL(PN_STRN("p6_named", 8),
                LIST(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(SRC(VALUE, PN_NUM(2))), EXPR(LIST(known))), nt), SRC(VALUE, PN_NIL))))));
        }
        if (named) pre = PN_PUSH(pre, SRC2(ASSIGN, EXPR(MSG(nm, PN_NIL)), CALL(PN_STRN("p6_named", 8), LIST(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(SRC(VALUE, PN_NUM(0))), SRC(VALUE, p6_unsigil(P, nm))), nt), EXPR(MSG(nm, PN_NIL)))))));
        if (named && p6_param_required(params->children.nodes[i])) { /* :$x! must be passed */
          char msg[160];
          int ml = snprintf(msg, sizeof msg, "Required named parameter '%s' not passed", PN_STR_PTR(nm) + 1);
          pre = PN_PUSH(pre, SRC3(MSG, PN_if, LIST(PN_TUP(SRC(NOT, CALL(PN_STRN("p6_given", 8), LIST(PN_TUP(EXPR(MSG(nm, PN_NIL)))))))),
                SRC(BLOCK, PN_TUP(CALL(PN_STRN("p6_die", 6), LIST(PN_TUP(SRC(VALUE, PN_STRN(msg, ml)))))))));
        }
      }
      for (q = 0; posn != PN_NIL && q < PN_TUPLE_LEN(posn); q++) {
        PN v = EXPR(MSG(PN_TUPLE_AT(posn, q), PN_NIL));
        pre = PN_PUSH(pre, SRC2(ASSIGN, EXPR(MSG(PN_TUPLE_AT(posn, q), PN_NIL)), CALL(PN_STRN("p6_named", 8), LIST(PN_PUSH(PN_PUSH(TUP2(SRC(VALUE, PN_NUM(4)), v), SRC(VALUE, PN_BOOL(PN_STR_PTR(PN_TUPLE_AT(posn, q))[0] == '%'))), SRC(VALUE, PN_NIL))))));
      }
    }
  }
  if (sl_kind) /* @rest = p6_slurpy(kind, (@rest, $__sv1, ..)): the arguments that were given */
    pre = PN_PUSH(pre, SRC2(ASSIGN, EXPR(MSG(sl_name, PN_NIL)),
            CALL(PN_STRN("p6_slurpy", 9), LIST(TUP2(SRC(VALUE, PN_NUM(sl_kind)), EXPR(LIST(sl_items)))))));
  for (i = 0; i < (int)params->children.size; i++) {
    PVIPNode *pn = params->children.nodes[i];
    PN var, set, test;
    if (pn->type != PVIP_NODE_PARAM || pn->children.size < 3 || pn->children.nodes[2]->type == PVIP_NODE_NOP) continue;
    { PN pnm = p6_param_name(P, pn, NULL); if (pnm == PN_NIL) continue;
    var = potion_source(P, AST_MSG, pnm, PN_NIL, PN_NIL, 1, PN_NIL); }
    set = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, potion_source(P, AST_EXPR, PN_TUP(var), PN_NIL, PN_NIL, 1, PN_NIL),
            pvip_to_pn(P, pn->children.nodes[2]), PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL);
    test = potion_source(P, AST_NOT, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p6_given"),
             potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(var), PN_NIL, PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL), PN_NIL, 1, PN_NIL)),
             PN_NIL, PN_NIL, 1, PN_NIL), PN_NIL, PN_NIL, 1, PN_NIL);
    pre = PN_PUSH(pre, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_if, potion_source(P, AST_LIST, PN_TUP(test), PN_NIL, PN_NIL, 1, PN_NIL),
            potion_source(P, AST_BLOCK, PN_TUP(set), PN_NIL, PN_NIL, 1, PN_NIL), 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL));
  }
  for (i = 0; i < (int)params->children.size; i++) {
    PVIPNode *pn = params->children.nodes[i], *ss = p6_param_subsig(pn);
    PN pnm;
    if (ss && (pnm = p6_param_name(P, pn, NULL)) != PN_NIL) pre = p6_subsig_bind(P, node, ss, EXPR(MSG(pnm, PN_NIL)), pre, NULL, 0);
  }
  for (i = 0; i < (int)params->children.size; i++) { /* Int() $x, Str(Cool) $x: the parameter is coerced */
    PVIPNode *pn = params->children.nodes[i], *ty = pn->type == PVIP_NODE_PARAM && pn->children.size >= 2 ? pn->children.nodes[0] : NULL;
    const char *lp = ty && ty->type == PVIP_NODE_IDENT && ty->pv ? memchr(ty->pv->buf, '(', ty->pv->len) : NULL;
    int n = 0;
    PN pnm;
    if (!lp || ty->pv->buf[0] == '&' || (pnm = p6_param_name(P, pn, &n)) == PN_NIL) continue;
    pre = PN_PUSH(pre, SRC2(ASSIGN, EXPR(MSG(pnm, PN_NIL)), CALL(PN_STRN("p6_coerceto", 11), LIST(TUP2(EXPR(MSG(pnm, PN_NIL)), SRC(VALUE, PN_STRN(ty->pv->buf, lp - ty->pv->buf)))))));
  }
  if (PN_TUPLE_LEN(pre) == 0) return body;
  if (PN_IS_TUPLE(PN_S(body, 0))) for (i = 0; i < (int)PN_TUPLE_LEN(PN_S(body, 0)); i++) pre = PN_PUSH(pre, PN_TUPLE_AT(PN_S(body, 0), i));
  return potion_source(P, AST_BLOCK, pre, PN_NIL, PN_NIL, 1, PN_NIL);
}
static PN p6_with_defaults(Potion *P, PVIPNode *params, PN body) { return p6_with_defaults_x(P, params, body, 1); }

/* X ~~ .meth: the right side has X as its topic */
static PN p6_sm_topic(Potion *P, PVIPNode *node, PN l, PN r) {
  return CALL(PN_STRN("p6_smtopic", 10), LIST(TUP2(l, SRC2(PROTO, LIST(PN_TUP(PN_STRN("$_", 2))), SRC(BLOCK, PN_TUP(r))))));
}
/* does the code mention the topic $_ (not inside a nested lambda)? */
static int p6_mentions_topic(PVIPNode *n) {
  int i;
  if (!n) return 0;
  if (PVIP_node_category(n->type) == PVIP_CATEGORY_STRING)
    return n->type == PVIP_NODE_VARIABLE && n->pv && n->pv->len == 2 && !memcmp(n->pv->buf, "$_", 2);
  if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN || n->type == PVIP_NODE_LAMBDA) return 0;
  if (n->type == PVIP_NODE_IT_METHODCALL) return 1; /* .sum is $_.sum */
  for (i = 0; i < (int)n->children.size; i++) if (p6_mentions_topic(n->children.nodes[i])) return 1;
  return 0;
}
/* placeholder variables $^a $^b of a block (not those of nested blocks): the sorted, unique names */
static void p6_placeholders(PVIPNode *n, PN *names, Potion *P) {
  int i;
  if (!n) return;
  if (PVIP_node_category(n->type) == PVIP_CATEGORY_STRING) {
    if (n->type == PVIP_NODE_VARIABLE && n->pv && n->pv->len > 2 && strchr("$@%", n->pv->buf[0]) && n->pv->buf[1] == '^') {
      /* $^x is the parameter $x; the names sort by their text without sigil, $^a / $^b / $^c have none */
      char vb[64];
      int vl = snprintf(vb, sizeof vb, "%c%.*s", n->pv->buf[0], (int)n->pv->len - 2, n->pv->buf + 2);
      PN nm = PN_STRN(vb, vl);
      PN_SIZE k;
      for (k = 0; k < PN_TUPLE_LEN(*names); k++) {
        PN o = PN_TUPLE_AT(*names, k);
        const char *os = PN_STR_PTR(o);
        int c = strcmp(PN_STR_PTR(nm) + 1, strchr("$@%", os[0]) ? os + 1 : os);
        if (!c) return;
        if (c < 0) { /* insert before */
          PN t = PN_TUP0(); PN_SIZE j;
          for (j = 0; j < k; j++) t = PN_PUSH(t, PN_TUPLE_AT(*names, j));
          t = PN_PUSH(t, nm);
          for (j = k; j < PN_TUPLE_LEN(*names); j++) t = PN_PUSH(t, PN_TUPLE_AT(*names, j));
          *names = t; return;
        }
      }
      *names = PN_PUSH(*names, nm);
    }
    return;
  }
  if (n->type == PVIP_NODE_TW_A || n->type == PVIP_NODE_TW_B || n->type == PVIP_NODE_TW_C) { /* $^a $^b $^c: the parameters a b c */
    char c[2] = { n->type == PVIP_NODE_TW_A ? 'a' : n->type == PVIP_NODE_TW_B ? 'b' : 'c', 0 };
    PN nm = PN_STRN(c, 1);
    PN_SIZE k;
    for (k = 0; k < PN_TUPLE_LEN(*names); k++) if (!strcmp(PN_STR_PTR(PN_TUPLE_AT(*names, k)), c)) return;
    { PN t = PN_TUP0(); int done = 0;
      for (k = 0; k < PN_TUPLE_LEN(*names); k++) {
        const char *os = PN_STR_PTR(PN_TUPLE_AT(*names, k));
        if (!done && strcmp(os[0] == '$' ? os + 1 : os, c) > 0) { t = PN_PUSH(t, nm); done = 1; }
        t = PN_PUSH(t, PN_TUPLE_AT(*names, k));
      }
      if (!done) t = PN_PUSH(t, nm);
      *names = t; }
    return;
  }
  if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN || n->type == PVIP_NODE_LAMBDA) return;
  for (i = 0; i < (int)n->children.size; i++) p6_placeholders(n->children.nodes[i], names, P);
}
static PN p6_macro_find(const char *name, size_t len) {
  PN_SIZE i;
  if (!p6_macros) return PN_NIL;
  for (i = 0; i + 1 < PN_TUPLE_LEN(p6_macros); i += 2) {
    PN n = PN_TUPLE_AT(p6_macros, i);
    if (PN_STR_LEN(n) == len && !memcmp(PN_STR_PTR(n), name, len)) return PN_TUPLE_AT(p6_macros, i + 1);
  }
  return PN_NIL;
}
/* run the macro CL on the argument asts ARGS (a tuple) and return the ast to put in place of the call */
static PN p6_macro_expand(Potion *P, PN cl, PN args) {
  PN vargs = PN_TUP0(), call, v, blk, stmts, vals;
  PN_SIZE i;
  int pos = 0;
  for (i = 0; i < PN_TUPLE_LEN(args); i++)
    vargs = PN_PUSH(vargs, potion_source(P, AST_VALUE, PN_TUPLE_AT(args, i), PN_NIL, PN_NIL, 1, PN_NIL));
  call = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, cl, PN_NIL, PN_NIL, 1, PN_NIL)),
           potion_source(P, AST_MSG, PN_STR("p5callv"),
             potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST, vargs, PN_NIL, PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL),
             PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL);
  v = p2_eval(P, potion_source(P, AST_BLOCK, PN_TUP(call), PN_NIL, PN_NIL, 1, PN_NIL));
  if (PN_IS_TUPLE(v) && PN_TUPLE_LEN(v) >= 1 && p6_is_src(PN_TUPLE_AT(v, 0)) && PN_PART(PN_TUPLE_AT(v, 0)) == AST_BLOCK) {
    blk = p6_ast_copy(P, PN_TUPLE_AT(v, 0));
    vals = PN_TUP0();
    for (i = 1; i < PN_TUPLE_LEN(v); i++) vals = PN_PUSH(vals, PN_TUPLE_AT(v, i));
    p6_quasi_walk(P, blk, NULL, vals, &pos);
    stmts = PN_S(blk, 0);
    if (!PN_IS_TUPLE(stmts) || PN_TUPLE_LEN(stmts) == 0) return potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, 1, PN_NIL);
    if (PN_TUPLE_LEN(stmts) == 1) return PN_TUPLE_AT(stmts, 0);
    return potion_source(P, AST_CODE, stmts, PN_NIL, PN_NIL, 1, PN_NIL);
  }
  if (p6_is_src(v)) return v;
  return potion_source(P, AST_VALUE, v, PN_NIL, PN_NIL, 1, PN_NIL);
}

/* ---- multi sub NAME(TYPES) { } ----
 * All candidates of a name are merged into ONE sub with the optional parameters $__m0..: its body is an
 * if/elsif chain that tests the number of arguments (p6_given: not the p5 missing-argument sentinel) and the
 * types (p6_isa) of each candidate in declaration order, binds the candidate's own parameter names and
 * runs its body. Every multi declaration re-assigns the sub with all candidates seen so far. */
static PN p6_multis; /* (name, candidates, ...), candidates: tuple of (param names, type names, body, wheres, where descs, index) */
static PN p6_multis_last; /* (the candidate just added) */
#define P6_MULTI_MAX 8
static PN p6_multi_proto(Potion *P, PVIPNode *node, PN name, PVIPNode *params, PN body);
static PVIPNode *p6_proto_body[16];
static char p6_proto_name[16][64];
static int p6_nprotos;
static PN p6_star; /* what {*} in a proto body stands for: the dispatch chain */
static PVIPNode *p6_param_where(PVIPNode *pn);
static PN p6_where_desc(Potion *P, PVIPNode *w);
static PN p6_where_cond(Potion *P, PVIPNode *w, PN arg);
static PN p6_multi_sub(Potion *P, PVIPNode *node, PVIPNode *func, PN body) {
  PN name = PN_STRN(func->children.nodes[0]->pv->buf, func->children.nodes[0]->pv->len);
  PN merged = SRC2(ASSIGN, EXPR(MSG(name, PN_NIL)), p6_multi_proto(P, node, name, func->children.nodes[1], body));
  /* every candidate is also a sub of its own, `name:cN`: a call with literal arguments is bound to it at compile time */
  PN cand = PN_TUPLE_AT(p6_multis_last, 0);
  char cn[80];
  PN cname;
  snprintf(cn, sizeof cn, "%s:c%ld", PN_STR_PTR(name), (long)PN_INT(PN_TUPLE_AT(cand, 5)));
  cname = PN_STRN(cn, strlen(cn));
  return SRC(CODE, PN_PUSH(PN_PUSH(PN_TUP0(), merged),
           SRC2(ASSIGN, EXPR(MSG(cname, PN_NIL)), EXPR(SRC2(PROTO, pvip_params(P, func->children.nodes[1]), p6_with_defaults(P, func->children.nodes[1], body))))));
}
/* the merged sub (as an expression) of the multi candidate with these parameters and body, NAME is the key of the candidates */
static PN p6_multi_proto(Potion *P, PVIPNode *node, PN name, PVIPNode *params, PN body) {
  PN names = PN_TUP0(), types = PN_TUP0(), wheres = PN_TUP0(), descs = PN_TUP0(), nnames = PN_TUP0(), nreq = PN_TUP0(), nslots = PN_TUP0(), cands = PN_NIL, entry, chain = PN_NIL, sig = PN_TUP0(), pre = PN_TUP0();
  PN cands_sorted = PN_NIL;
  PN_SIZE i, k, nm = 0, idx = (PN_SIZE)-1;
  int maxn = 0, anyrest = 0;
  const char *mdot = strrchr(PN_STR_PTR(name), '.');
  int meth = mdot && mdot > PN_STR_PTR(name) && mdot[1]; /* "Class.name": a method send leaves a missing argument undef */
#define P6_GIVENF meth ? PN_STRN("p6_given", 8) : PN_STRN("p6_passed", 9)
  PN opts = PN_TUP0(), slurp = PN_NIL; /* which positionals are optional; the slurpy array *@rest */
  int slurpk = 0, anyslurp = 0;
  PN ssconds = PN_TUP0(); /* what the sub-signatures ask of the arguments */
  PN rest = PN_NIL; /* `*%o`: the named arguments the candidate does not declare */
  if (params && params->type == PVIP_NODE_PARAMS)
    for (i = 0; i < params->children.size; i++) {
      PVIPNode *pn = params->children.nodes[i];
      PVIPNode *ty = pn->children.size >= 1 ? pn->children.nodes[0] : NULL;
      int named = 0;
      PN pnm = p6_param_name(P, pn, &named);
      if (!named && pn->type == PVIP_NODE_PARAM && p6_param_slurpy_hash(pn)) { rest = pnm != PN_NIL ? pnm : PN_STRN("%_", 2); continue; }
      if (named) { nnames = PN_PUSH(nnames, pnm); if (p6_param_required(pn)) nreq = PN_PUSH(nreq, pnm); continue; }
      if (pn->type == PVIP_NODE_PARAM && (slurpk = p6_param_slurpy_pos(pn)) != 0) { slurp = pnm != PN_NIL ? pnm : PN_STRN("@_", 2); continue; }
      if (PN_TUPLE_LEN(names) >= P6_MULTI_MAX) continue;
      opts = PN_PUSH(opts, PN_BOOL(pn->type == PVIP_NODE_PARAM && pn->children.size >= 4
                                   && (pn->children.nodes[2]->type != PVIP_NODE_NOP || (pn->children.nodes[3]->type == PVIP_NODE_INT && (pn->children.nodes[3]->iv & PVIP_FUNC_ATTR_OPTIONAL)))));
      {
        PVIPNode *w = p6_param_where(pn);
        PVIPNode *lit = pn->children.size > 1 ? pn->children.nodes[1] : NULL;
        char ab[16];
        PN argv;
        snprintf(ab, sizeof ab, "$__m%d", (int)PN_TUPLE_LEN(names));
        argv = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STRN(ab, strlen(ab)), PN_NIL, PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL);
        if (lit && (lit->type == PVIP_NODE_INT || lit->type == PVIP_NODE_NUMBER || lit->type == PVIP_NODE_STRING)) {
          /* multi fib(1) { 1 }: a literal parameter matches that value; with the literal's type it is more specific
           * than a typed parameter (Int $n), so it is tried first */
          descs = PN_PUSH(descs, lit->type == PVIP_NODE_INT ? PN_PUSH(PN_TUP(PN_NUM('=')), PN_NUM((long)lit->iv)) : PN_NIL);
          wheres = PN_PUSH(wheres, CALL(PN_STRN("p6_smartmatch", 13), LIST(TUP2(argv, pvip_to_pn(P, lit)))));
          names = PN_PUSH(names, PN_STRN("$_", 2));
          types = PN_PUSH(types, lit->type == PVIP_NODE_INT ? PN_STRN("Int", 3) : lit->type == PVIP_NODE_STRING ? PN_STRN("Str", 3) : PN_STRN("", 0));
          continue;
        }
        if (p6_param_subsig(pn)) ssconds = p6_subsig_bind(P, node, p6_param_subsig(pn), argv, ssconds, NULL, 1);
        descs = PN_PUSH(descs, w ? p6_where_desc(P, w) : PN_NIL);
        wheres = PN_PUSH(wheres, w ? p6_where_cond(P, w, argv) : PN_NIL);
      }
      names = PN_PUSH(names, pnm != PN_NIL ? pnm : PN_STRN("$_", 2));
      types = PN_PUSH(types, ty && PVIP_node_category(ty->type) == PVIP_CATEGORY_STRING && ty->pv ? PN_STRN(ty->pv->buf, ty->pv->len) : PN_STRN("", 0));
    }
  body = p6_with_defaults_x(P, params, body, 0);
  if (!p6_multis) { p6_multis = PN_TUP0(); potion_gc_root(P, &p6_multis); potion_gc_root(P, &p6_multis_last); }
  for (i = 0; i + 1 < PN_TUPLE_LEN(p6_multis); i += 2) {
    PN n = PN_TUPLE_AT(p6_multis, i);
    if (PN_STR_LEN(n) == PN_STR_LEN(name) && !memcmp(PN_STR_PTR(n), PN_STR_PTR(name), PN_STR_LEN(n))) idx = i;
  }
  if (idx == (PN_SIZE)-1) { p6_multis = PN_PUSH(PN_PUSH(p6_multis, name), PN_TUP0()); idx = PN_TUPLE_LEN(p6_multis) - 2; }
  entry = PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(), names), types), body), wheres), descs), PN_NUM((long)PN_TUPLE_LEN(PN_TUPLE_AT(p6_multis, idx + 1)))), nnames), nreq);
  entry = PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(entry, rest), opts), slurp), PN_NUM(slurpk));
  entry = PN_PUSH(entry, ssconds);
  cands = PN_PUSH(PN_TUPLE_AT(p6_multis, idx + 1), entry);
  PN_TUPLE_AT(p6_multis, idx + 1) = cands; PN_TOUCH(p6_multis);
  p6_multis_last = PN_TUP(entry);
  for (k = 0; k < PN_TUPLE_LEN(cands); k++) if ((int)PN_TUPLE_LEN(PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 0)) > maxn) maxn = (int)PN_TUPLE_LEN(PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 0));
  for (k = 0; k < PN_TUPLE_LEN(cands); k++) {
    anyrest |= PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 8) != PN_NIL;
    anyslurp |= PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 10) != PN_NIL;
  }
  if (anyslurp) { /* as many slots as a call site is padded to */
    int nn = 1 + anyrest * 3;
    for (k = 0; k < PN_TUPLE_LEN(cands); k++) nn += (int)PN_TUPLE_LEN(PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 6));
    if (12 - nn > maxn) maxn = 12 - nn;
  }
  for (i = 0; (int)i < maxn; i++) {
    char b[16];
    snprintf(b, sizeof b, "$__m%d", (int)i);
    sig = PN_PUSH(PN_PUSH(PN_PUSH(sig, PN_STRN(b, strlen(b))), PN_NUM(':')), PN_P5NOARG);
  }
  for (k = 0; k < PN_TUPLE_LEN(cands); k++) { /* the named parameters of all candidates are slots of the merged sub too */
    PN cnn = PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 6);
    PN_SIZE q, r;
    for (q = 0; q < PN_TUPLE_LEN(cnn); q++) {
      int have = 0;
      for (r = 0; r < PN_TUPLE_LEN(nslots); r++)
        if (PN_STR_LEN(PN_TUPLE_AT(nslots, r)) == PN_STR_LEN(PN_TUPLE_AT(cnn, q)) && !memcmp(PN_STR_PTR(PN_TUPLE_AT(nslots, r)), PN_STR_PTR(PN_TUPLE_AT(cnn, q)), PN_STR_LEN(PN_TUPLE_AT(cnn, q)))) have = 1;
      if (!have) {
        nslots = PN_PUSH(nslots, PN_TUPLE_AT(cnn, q));
        sig = PN_PUSH(PN_PUSH(PN_PUSH(sig, PN_TUPLE_AT(cnn, q)), PN_NUM(':')), PN_P5NOARG);
      }
    }
  }
  { /* the most specific candidate first (a where clause counts 1, a type 2 per parameter), ties in declaration order */
    int nc = (int)PN_TUPLE_LEN(cands), order[64], sc[64], a, b2;
    if (nc > 64) nc = 64;
    for (a = 0; a < nc; a++) {
      PN ct = PN_TUPLE_AT(PN_TUPLE_AT(cands, a), 1), cw = PN_TUPLE_AT(PN_TUPLE_AT(cands, a), 3);
      PN_SIZE q;
      sc[a] = PN_TUPLE_AT(PN_TUPLE_AT(cands, a), 10) != PN_NIL ? -1 : 0; /* *@rest takes what the others leave */
      for (q = 0; q < PN_TUPLE_LEN(ct); q++) { if (PN_STR_LEN(PN_TUPLE_AT(ct, q))) sc[a] += 2 + p6_en_find(PN_STR_PTR(PN_TUPLE_AT(ct, q)), PN_STR_LEN(PN_TUPLE_AT(ct, q)), 2); if (PN_TUPLE_AT(cw, q) != PN_NIL) sc[a] += 1; }
      order[a] = a;
    }
    for (a = 1; a < nc; a++) { int v = order[a]; for (b2 = a - 1; b2 >= 0 && sc[order[b2]] < sc[v]; b2--) order[b2 + 1] = order[b2]; order[b2 + 1] = v; }
    cands_sorted = PN_TUP0();
    for (a = 0; a < nc; a++) cands_sorted = PN_PUSH(cands_sorted, PN_TUPLE_AT(cands, order[a]));
  }
  for (k = 0; k < PN_TUPLE_LEN(cands_sorted); k++) {
    PN cn = PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 0), ct = PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 1), cb = PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 2), cw = PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 3);
    PN cond = PN_NIL, stmts = PN_TUP0();
    nm = PN_TUPLE_LEN(cn);
    for (i = 0; (int)i < maxn; i++) {
      char b[16];
      PN arg, test;
      snprintf(b, sizeof b, "$__m%d", (int)i);
      arg = EXPR(MSG(PN_STRN(b, strlen(b)), PN_NIL));
      if (i < nm) {
        PN ty = PN_TUPLE_AT(ct, i);
        test = CALL(P6_GIVENF, LIST(PN_TUP(arg)));
        if (PN_STR_LEN(ty) && p6_en_find(PN_STR_PTR(ty), PN_STR_LEN(ty), 0) && !p6_en_find(PN_STR_PTR(ty), PN_STR_LEN(ty), 1)
            && !p6_class_find(PN_STR_PTR(ty), PN_STR_LEN(ty))) /* multi f(Mon) */
          test = SRC2(AND, test, CALL(PN_STRN("p6_smartmatch", 13), LIST(PN_PUSH(PN_TUP(arg), EXPR(MSG(ty, PN_NIL))))));
        else if (PN_STR_LEN(ty))
          test = SRC2(AND, test, CALL(meth ? PN_STRN("p6_isa", 6) : PN_STRN("p6_isarg", 8), LIST(PN_PUSH(PN_TUP(arg), SRC(VALUE, ty)))));
        if (PN_TUPLE_AT(cw, i) != PN_NIL) test = SRC2(AND, test, PN_TUPLE_AT(cw, i));
        if (PN_TUPLE_AT(PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 9), i) == PN_TRUE) test = SRC2(OR, SRC(NOT, CALL(P6_GIVENF, LIST(PN_TUP(arg)))), test); /* $y? / $y = 3 */
        stmts = PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(PN_TUPLE_AT(cn, i), PN_NIL)), arg));
      } else if (PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 10) != PN_NIL)
        continue;
      else
        test = SRC(NOT, CALL(P6_GIVENF, LIST(PN_TUP(arg))));
      cond = cond == PN_NIL ? test : SRC2(AND, cond, test);
    }
    for (i = 0; i < PN_TUPLE_LEN(PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 12)); i++) {
      PN sc1 = PN_TUPLE_AT(PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 12), i);
      cond = cond == PN_NIL ? sc1 : SRC2(AND, cond, sc1);
    }
    { /* named arguments: a candidate takes only the ones it declares; a declared one that was not given is undef */
      PN cnn = PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 6);
      PN_SIZE q, r;
      for (q = 0; q < PN_TUPLE_LEN(nslots); q++) {
        PN slot = PN_TUPLE_AT(nslots, q), sv = EXPR(MSG(slot, PN_NIL)), gv = CALL(PN_STRN("p6_given", 8), LIST(PN_TUP(sv)));
        int mine = 0;
        for (r = 0; r < PN_TUPLE_LEN(cnn); r++)
          if (PN_STR_LEN(PN_TUPLE_AT(cnn, r)) == PN_STR_LEN(slot) && !memcmp(PN_STR_PTR(PN_TUPLE_AT(cnn, r)), PN_STR_PTR(slot), PN_STR_LEN(slot))) mine = 1;
        if (mine) {
          PN creq = PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 7);
          for (r = 0; r < PN_TUPLE_LEN(creq); r++)
            if (PN_STR_LEN(PN_TUPLE_AT(creq, r)) == PN_STR_LEN(slot) && !memcmp(PN_STR_PTR(PN_TUPLE_AT(creq, r)), PN_STR_PTR(slot), PN_STR_LEN(slot)))
              { PN g2 = CALL(PN_STRN("p6_given", 8), LIST(PN_TUP(EXPR(MSG(slot, PN_NIL))))); cond = cond == PN_NIL ? g2 : SRC2(AND, cond, g2); } /* required: it must be given */
        }
        if (mine) stmts = PN_PUSH(stmts, SRC3(MSG, PN_if, LIST(PN_TUP(SRC(NOT, gv))), SRC(BLOCK, PN_TUP(SRC2(ASSIGN, EXPR(MSG(slot, PN_NIL)), SRC(VALUE, PN_NIL))))));
        else if (PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 8) == PN_NIL) cond = cond == PN_NIL ? SRC(NOT, gv) : SRC2(AND, cond, SRC(NOT, gv));
      }
      if (PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 8) != PN_NIL) {
        PN known = PN_TUP0();
        for (r = 0; r < PN_TUPLE_LEN(cnn); r++) known = PN_PUSH(known, SRC(VALUE, p6_unsigil(P, PN_TUPLE_AT(cnn, r))));
        stmts = PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 8), PN_NIL)), CALL(PN_STRN("p6_named", 8),
                  LIST(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(SRC(VALUE, PN_NUM(2))), EXPR(LIST(known))), EXPR(MSG(PN_STRN("$__nt", 5), PN_NIL))), SRC(VALUE, PN_NIL))))));
      }
    }
    if (PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 10) != PN_NIL) { /* @rest: the arguments after the candidate's own */
      PN items = PN_TUP0();
      for (i = nm; (int)i < maxn; i++) {
        char b[16];
        snprintf(b, sizeof b, "$__m%d", (int)i);
        items = PN_PUSH(items, CALL(PN_STRN("p6_slot", 7), LIST(PN_TUP(EXPR(MSG(PN_STRN(b, strlen(b)), PN_NIL))))));
      }
      stmts = PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 10), PN_NIL)),
                CALL(PN_STRN("p6_slurpy", 9), LIST(TUP2(SRC(VALUE, PN_TUPLE_AT(PN_TUPLE_AT(cands_sorted, k), 11)), EXPR(SRC(LIST, items)))))));
    }
    if (cond == PN_NIL) cond = SRC(VALUE, PN_NUM(1));
    if (PN_IS_TUPLE(PN_S(cb, 0))) for (i = 0; i < PN_TUPLE_LEN(PN_S(cb, 0)); i++) stmts = PN_PUSH(stmts, PN_TUPLE_AT(PN_S(cb, 0), i));
    if (chain == PN_NIL) chain = PN_TUP(SRC3(MSG, PN_if, LIST(PN_TUP(cond)), SRC(BLOCK, stmts)));
    else chain = PN_PUSH(chain, SRC3(MSG, PN_elsif, LIST(PN_TUP(cond)), SRC(BLOCK, stmts)));
  }
  { /* no candidate: a user infix:<==> leaves the other types to the builtin operator, else the call dies */
    char ns[64]; /* a copy: the nodes made below move the string */
    size_t nl = PN_STR_LEN(name);
    PN none = PN_NIL;
    snprintf(ns, sizeof ns, "%s", PN_STR_PTR(name));
    if (nl > 8 && nl < sizeof ns && !memcmp(ns, "infix:<", 7) && maxn == 2)
      none = p6_builtin_infix(P, node, ns + 7, nl - 8, EXPR(MSG(PN_STRN("$__m0", 5), PN_NIL)), EXPR(MSG(PN_STRN("$__m1", 5), PN_NIL)));
    if (none == PN_NIL) {
      PN args = PN_TUP0();
      for (i = 0; (int)i < maxn; i++) {
        char b[16];
        snprintf(b, sizeof b, "$__m%d", (int)i);
        args = PN_PUSH(args, EXPR(MSG(PN_STRN(b, strlen(b)), PN_NIL)));
      }
      { 
        PN na = TUP2(SRC(VALUE, name), EXPR(SRC(LIST, args)));
        na = PN_PUSH(na, meth ? SRC(VALUE, PN_NIL) : EXPR(MSG(name, PN_NIL)));
        na = PN_PUSH(na, meth ? EXPR(MSG(PN_STRN("self", 4), PN_NIL)) : SRC(VALUE, PN_NIL));
        na = PN_PUSH(na, meth ? EXPR(MSG(PN_STRN(PN_STR_PTR(name), (int)(strrchr(PN_STR_PTR(name), '.') - PN_STR_PTR(name))), PN_NIL)) : SRC(VALUE, PN_NIL));
        none = CALL(PN_STRN("p6_nomulti", 10), LIST(na)); }
    }
    if (chain != PN_NIL) chain = PN_PUSH(chain, SRC3(MSG, PN_else, PN_NIL, SRC(BLOCK, PN_TUP(none))));
  }
  if (PN_TUPLE_LEN(nslots) || anyrest) { /* named arguments: collect the pairs of all slots, bind them by name, strip them from the positionals */
    PN all = PN_TUP0(), names_t = PN_TUP0(), xsig = PN_TUP0(), nt = EXPR(MSG(PN_STRN("$__nt", 5), PN_NIL));
    PN_SIZE q;
    for (q = 0; (int)q < maxn; q++) {
      char b[16];
      snprintf(b, sizeof b, "$__m%d", (int)q);
      all = PN_PUSH(all, meth ? EXPR(MSG(PN_STRN(b, strlen(b)), PN_NIL)) : CALL(PN_STRN("p6_slot", 7), LIST(PN_TUP(EXPR(MSG(PN_STRN(b, strlen(b)), PN_NIL))))));
    }
    for (q = 0; q < PN_TUPLE_LEN(nslots); q++) {
      all = PN_PUSH(all, CALL(PN_STRN("p6_slot", 7), LIST(PN_TUP(EXPR(MSG(PN_TUPLE_AT(nslots, q), PN_NIL))))));
      names_t = PN_PUSH(names_t, SRC(VALUE, p6_unsigil(P, PN_TUPLE_AT(nslots, q))));
    }
    all = PN_PUSH(all, nt);
    for (q = 0; anyrest && maxn + (int)PN_TUPLE_LEN(nslots) + 1 + (int)q < 12; q++) { /* slots for the pairs of `*%o` */
      char b[16];
      snprintf(b, sizeof b, "$__x%d", (int)q);
      all = PN_PUSH(all, EXPR(MSG(PN_STRN(b, strlen(b)), PN_NIL)));
      xsig = PN_PUSH(PN_PUSH(PN_PUSH(xsig, PN_STRN(b, strlen(b))), PN_NUM(':')), PN_P5NOARG);
    }
    pre = PN_PUSH(pre, SRC2(ASSIGN, EXPR(MSG(PN_STRN("$__nt", 5), PN_NIL)), EXPR(LIST(all))));
    for (q = 0; q < PN_TUPLE_LEN(nslots); q++)
      pre = PN_PUSH(pre, SRC2(ASSIGN, EXPR(MSG(PN_TUPLE_AT(nslots, q), PN_NIL)),
        CALL(PN_STRN("p6_named", 8), LIST(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(SRC(VALUE, PN_NUM(0))), PN_TUPLE_AT(names_t, q)), nt), SRC(VALUE, PN_P5NOARG))))));
    for (q = 0; (int)q < maxn; q++) {
      char b[16];
      snprintf(b, sizeof b, "$__m%d", (int)q);
      pre = PN_PUSH(pre, SRC2(ASSIGN, EXPR(MSG(PN_STRN(b, strlen(b)), PN_NIL)),
        CALL(PN_STRN("p6_named", 8), LIST(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(SRC(VALUE, PN_NUM(3))), SRC(VALUE, PN_NUM(q))), nt), anyrest ? SRC(VALUE, PN_TRUE) : EXPR(LIST(names_t)))))));
    }
    sig = PN_PUSH(PN_PUSH(PN_PUSH(sig, PN_STRN("$__nt", 5)), PN_NUM(':')), PN_P5NOARG);
    for (q = 0; q < PN_TUPLE_LEN(xsig); q++) sig = PN_PUSH(sig, PN_TUPLE_AT(xsig, q));
  }
  { /* a proto body wraps the dispatch: {*} is the chain */
    int pi, found = -1;
    for (pi = 0; pi < p6_nprotos; pi++) if (!strcmp(p6_proto_name[pi], PN_STR_PTR(name))) found = pi;
    if (found >= 0) {
      PN pb;
      static int star_rooted;
      if (!star_rooted) { potion_gc_root(P, &p6_star); star_rooted = 1; }
      p6_star = SRC(EXPR, chain);
      pb = pvip_to_pn(P, p6_proto_body[found]);
      p6_star = PN_NIL;
      if (p6_is_src(pb) && (PN_PART(pb) == AST_BLOCK || PN_PART(pb) == AST_CODE) && PN_IS_TUPLE(PN_S(pb, 0))) {
        PN_SIZE q;
        for (q = 0; q < PN_TUPLE_LEN(PN_S(pb, 0)); q++) {
          PN e = PN_TUPLE_AT(PN_S(pb, 0), q);
          if (p6_is_src(e) && PN_PART(e) == AST_CODE && PN_IS_TUPLE(PN_S(e, 0))) {
            PN_SIZE r;
            for (r = 0; r < PN_TUPLE_LEN(PN_S(e, 0)); r++) pre = PN_PUSH(pre, PN_TUPLE_AT(PN_S(e, 0), r));
          } else pre = PN_PUSH(pre, e);
        }
      } else pre = PN_PUSH(pre, pb);
    } else pre = PN_PUSH(pre, SRC(EXPR, chain));
  }
  P->p5args = 1; /* the x86-64 JIT pads call sites with the missing-argument sentinel, as for p5 subs reading @_ */
  return EXPR(SRC2(PROTO, LIST(sig), SRC(BLOCK, pre)));
}

/* WhateverCode: an operator or method call with a bare * operand is a closure, one parameter per * */
static int p6_name_is(PVIPNode *n, const char *s);
int p6_is_term(const char *s, size_t n); /* syntax-p6.y */
static int p6_wc_in, p6_wc_n;
static int p6_wc_candidate(PVIPNode *n) {
  int i;
  if (n->type == PVIP_NODE_WHATEVER) return 1;
  switch (n->type) {
  case PVIP_NODE_ADD: case PVIP_NODE_SUB: case PVIP_NODE_MUL: case PVIP_NODE_DIV: case PVIP_NODE_MOD: case PVIP_NODE_POW:
  case PVIP_NODE_STRING_CONCAT: case PVIP_NODE_EQ: case PVIP_NODE_NE: case PVIP_NODE_LT: case PVIP_NODE_LE: case PVIP_NODE_GT:
  case PVIP_NODE_GE: case PVIP_NODE_STREQ: case PVIP_NODE_STRNE: case PVIP_NODE_CHAIN:
  case PVIP_NODE_IS_DIVISIBLE_BY: case PVIP_NODE_NOT_DIVISIBLE_BY: case PVIP_NODE_STRLT: case PVIP_NODE_STRGT:
  case PVIP_NODE_STRLE: case PVIP_NODE_STRGE: case PVIP_NODE_BLSHIFT: case PVIP_NODE_BRSHIFT: case PVIP_NODE_BIN_AND: case PVIP_NODE_BIN_OR:
  case PVIP_NODE_BIN_XOR: case PVIP_NODE_INTEGER_DIVISION: case PVIP_NODE_GCD: case PVIP_NODE_LCM: case PVIP_NODE_CMP: case PVIP_NODE_NUM_CMP:
  case PVIP_NODE_LEG: case PVIP_NODE_REPEAT_S: case PVIP_NODE_UNARY_MINUS: case PVIP_NODE_UNARY_PLUS: case PVIP_NODE_UNARY_UPTO: case PVIP_NODE_STRINGIFY:
  case PVIP_NODE_UNARY_BITWISE_NEGATION: case PVIP_NODE_UNARY_BOOLEAN: case PVIP_NODE_NOT: case PVIP_NODE_SO:
    /* a star anywhere in the operator chain makes the whole chain one closure: * + 1 > 3, *.chars > 2 */
    for (i = 0; i < (int)n->children.size; i++) if (p6_wc_candidate(n->children.nodes[i])) return 1;
    return 0;
  case PVIP_NODE_METHODCALL:
    return n->children.size > 0 && p6_wc_candidate(n->children.nodes[0]);
  case PVIP_NODE_FUNCALL: /* * (|) 3 */
    return n->children.size == 2 && p6_name_is(n->children.nodes[0], "p6_setop")
           && (p6_wc_candidate(n->children.nodes[1]->children.nodes[1]->children.nodes[0]) || p6_wc_candidate(n->children.nodes[1]->children.nodes[1]->children.nodes[1]));
  case PVIP_NODE_ATPOS: case PVIP_NODE_ATKEY: /* *[0], *<a>; the star of @a[*-1] is a closure of its own */
    return n->children.size == 2 && p6_wc_candidate(n->children.nodes[0]);
  default: return 0;
  }
}

/* `where EXPR` on a parameter, as a condition on the argument ARG (an expression). Compile time work:
 * a WhateverCode (`* > 5`) is inlined with the star replaced by ARG, not made a closure; a literal is an
 * equality test, a type name a type test; a block or any other expression runs with $_ bound to ARG. */
static PN p6_wc_arg;
static PN p6_where_cond(Potion *P, PVIPNode *w, PN arg) {
  PN topic = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STRN("$_", 2), PN_NIL, PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL);
  PN stmts, body;
  if (p6_wc_candidate(w)) {
    int save = p6_wc_in;
    PN sa = p6_wc_arg, r;
    static int wc_rooted;
    if (!wc_rooted) { potion_gc_root(P, &p6_wc_arg); wc_rooted = 1; }
    p6_wc_in = 2; p6_wc_arg = arg;
    r = pvip_to_pn(P, w);
    p6_wc_in = save; p6_wc_arg = sa;
    return r;
  }
  if (w->type == PVIP_NODE_RANGE || w->type == PVIP_NODE_REGEXP || w->type == PVIP_NODE_PERL5_REGEXP)
    return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p6_smartmatch"),
             potion_source(P, AST_LIST, PN_PUSH(PN_TUP(arg), pvip_to_pn(P, w)), PN_NIL, PN_NIL, 1, PN_NIL), PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL);
  if (w->type == PVIP_NODE_INT || w->type == PVIP_NODE_NUMBER)
    return potion_source(P, AST_EQ, arg, pvip_to_pn(P, w), PN_NIL, 1, PN_NIL);
  if (w->type == PVIP_NODE_STRING)
    return potion_source(P, AST_EQ, arg, pvip_to_pn(P, w), PN_NIL, 1, PN_NIL);
  if (w->type == PVIP_NODE_IDENT && w->pv && !p6_is_typeident(w) && (p6_en_prefix(w) || p6_en_find(w->pv->buf, w->pv->len, 0)))
    return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p6_smartmatch"),
             potion_source(P, AST_LIST, PN_PUSH(PN_TUP(arg), pvip_to_pn(P, w)), PN_NIL, PN_NIL, 1, PN_NIL), PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL);
  if (w->type == PVIP_NODE_IDENT && w->pv)
    return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p6_isa"),
             potion_source(P, AST_LIST, PN_PUSH(PN_TUP(arg), potion_source(P, AST_VALUE, PN_STRN(w->pv->buf, w->pv->len), PN_NIL, PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL),
             PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL);
  stmts = PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, topic, arg, PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL));
  if ((w->type == PVIP_NODE_LAMBDA || w->type == PVIP_NODE_BLOCK) && w->children.size > 0) {
    PVIPNode *b = w->children.nodes[w->children.size - 1];
    body = pvip_to_pn(P, b);
    if (p6_is_src(body) && PN_PART(body) == AST_BLOCK && PN_IS_TUPLE(PN_S(body, 0))) {
      PN_SIZE k;
      for (k = 0; k < PN_TUPLE_LEN(PN_S(body, 0)); k++) stmts = PN_PUSH(stmts, PN_TUPLE_AT(PN_S(body, 0), k));
    } else stmts = PN_PUSH(stmts, body);
  } else
    stmts = PN_PUSH(stmts, pvip_to_pn(P, w));
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5do"), PN_NIL,
           potion_source(P, AST_BLOCK, stmts, PN_NIL, PN_NIL, 1, PN_NIL), 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL);
}
/* a where clause the compiler can evaluate for a literal argument: `* > 5`, `* < 0`, `* == 3`, ... as
 * (opcode char, number); PN_NIL for any other clause */
static PN p6_where_desc(Potion *P, PVIPNode *w) {
  PVIPNode *l = NULL, *c = NULL, *r = NULL;
  int op = 0;
  if (w->type == PVIP_NODE_CHAIN && w->children.size == 2 && w->children.nodes[0]->type == PVIP_NODE_WHATEVER) {
    PVIPNode *o = w->children.nodes[1];
    if (o->children.size == 1 && o->children.nodes[0]->type == PVIP_NODE_INT) { l = w->children.nodes[0]; c = o; r = o->children.nodes[0]; }
  } else if (w->children.size == 2 && w->children.nodes[0]->type == PVIP_NODE_WHATEVER && w->children.nodes[1]->type == PVIP_NODE_INT) {
    l = w->children.nodes[0]; c = w; r = w->children.nodes[1];
  }
  if (!l) return PN_NIL;
  switch (c->type) {
  case PVIP_NODE_GT: op = '>'; break; case PVIP_NODE_LT: op = '<'; break;
  case PVIP_NODE_GE: op = 'g'; break; case PVIP_NODE_LE: op = 'l'; break;
  case PVIP_NODE_EQ: op = '='; break; case PVIP_NODE_NE: op = '!'; break;
  default: return PN_NIL;
  }
  return PN_PUSH(PN_PUSH(PN_TUP0(), PN_NUM(op)), PN_NUM((long)r->iv));
}
/* the where child of a PARAM, or NULL */
static PVIPNode *p6_param_where(PVIPNode *pn) {
  return pn->type == PVIP_NODE_PARAM && pn->children.size >= 5 && pn->children.nodes[4]->type == PVIP_NODE_WHERE &&
         pn->children.nodes[4]->children.size > 0 ? pn->children.nodes[4]->children.nodes[0] : NULL;
}
/* a plain sub / method: BODY starts with a check of the where clauses of the parameters */
static PN p6_with_wheres(Potion *P, PVIPNode *params, PN body) {
  PVIPNode *node = params; /* for the AST macros */
  PN pre = PN_TUP0();
  int i;
  if (!params || params->type != PVIP_NODE_PARAMS || !p6_is_src(body) || PN_PART(body) != AST_BLOCK) return body;
  for (i = 0; i < (int)params->children.size; i++) {
    PVIPNode *pn = params->children.nodes[i], *w = p6_param_where(pn);
    PN arg, cond, fail;
    PVIPNode *ty = pn->type == PVIP_NODE_PARAM && pn->children.size >= 2 ? pn->children.nodes[0] : NULL;
    if (ty && ty->type == PVIP_NODE_IDENT && ty->pv && pn->children.nodes[1]->type == PVIP_NODE_VARIABLE && p6_checked_type(ty->pv->buf, ty->pv->len)) {
      int named = 0;
      PN pnm = p6_param_name(P, pn, &named);
      if (!named && pnm != PN_NIL && PN_STR_PTR(pnm)[0] == '$') /* sub f(Even $x) */
        pre = PN_PUSH(pre, CALL(PN_STRN("p6_pcheck", 9), LIST(PN_PUSH(TUP2(EXPR(MSG(pnm, PN_NIL)), SRC(VALUE, PN_STRN(ty->pv->buf, ty->pv->len))), SRC(VALUE, pnm)))));
    }
    if (!w || pn->children.size < 2) continue;
    { PN pnm = p6_param_name(P, pn, NULL); if (pnm == PN_NIL) continue;
    arg = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, pnm, PN_NIL, PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL); }
    cond = p6_where_cond(P, w, arg);
    fail = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p6_die"),
             potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, PN_STRN("Constraint type check failed", 28), PN_NIL, PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL), PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL);
    pre = PN_PUSH(pre, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_if,
           potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_NOT, cond, PN_NIL, PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL),
           potion_source(P, AST_BLOCK, PN_TUP(fail), PN_NIL, PN_NIL, 1, PN_NIL), 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL));
  }
  if (PN_TUPLE_LEN(pre) == 0) return body;
  if (PN_IS_TUPLE(PN_S(body, 0))) for (i = 0; i < (int)PN_TUPLE_LEN(PN_S(body, 0)); i++) pre = PN_PUSH(pre, PN_TUPLE_AT(PN_S(body, 0), i));
  return potion_source(P, AST_BLOCK, pre, PN_NIL, PN_NIL, 1, PN_NIL);
}

/* A call of a multi sub with literal arguments is bound at compile time when the candidates seen so far decide it:
 * the first (most specific) candidate whose arity, parameter types and foldable where clauses accept the
 * literals, with no earlier candidate that has a where clause we cannot evaluate. NIL when undecided. */
static PN p6_multi_static(Potion *P, PN name, PVIPNode *argn) {
  PN cands = PN_NIL, sorted;
  PN_SIZE i, k, nc;
  int argc = argn ? (int)argn->children.size : 0, a, order[64], sc[64], b2;
  for (a = 0; a < p6_nprotos; a++) if (!strcmp(p6_proto_name[a], PN_STR_PTR(name))) return PN_NIL; /* a proto wraps every call */
  if (!p6_multis || argc > P6_MULTI_MAX) return PN_NIL;
  for (i = 0; i + 1 < PN_TUPLE_LEN(p6_multis); i += 2)
    if (PN_STR_LEN(PN_TUPLE_AT(p6_multis, i)) == PN_STR_LEN(name) && !memcmp(PN_STR_PTR(PN_TUPLE_AT(p6_multis, i)), PN_STR_PTR(name), PN_STR_LEN(name)))
      cands = PN_TUPLE_AT(p6_multis, i + 1);
  if (cands == PN_NIL) return PN_NIL;
  for (k = 0; k < PN_TUPLE_LEN(cands); k++) /* named parameters are bound by the merged sub */
    if (PN_TUPLE_LEN(PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 6))) return PN_NIL;
  for (k = 0; k < PN_TUPLE_LEN(cands); k++) { /* so are *%o, *@rest and optional parameters */
    PN cd9 = PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 9);
    if (PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 8) != PN_NIL || PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 10) != PN_NIL) return PN_NIL;
    for (i = 0; i < PN_TUPLE_LEN(cd9); i++) if (PN_TUPLE_AT(cd9, i) == PN_TRUE) return PN_NIL;
  }
  for (a = 0; a < argc; a++) {
    int t = argn->children.nodes[a]->type;
    if (t != PVIP_NODE_INT && t != PVIP_NODE_NUMBER && t != PVIP_NODE_STRING) return PN_NIL;
  }
  nc = PN_TUPLE_LEN(cands);
  if (nc > 64) return PN_NIL;
  for (k = 0; k < nc; k++) { /* the order of the run time chain */
    PN ct = PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 1), cw = PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 3);
    PN_SIZE q;
    sc[k] = 0;
    for (q = 0; q < PN_TUPLE_LEN(ct); q++) { if (PN_STR_LEN(PN_TUPLE_AT(ct, q))) sc[k] += 2 + p6_en_find(PN_STR_PTR(PN_TUPLE_AT(ct, q)), PN_STR_LEN(PN_TUPLE_AT(ct, q)), 2); if (PN_TUPLE_AT(cw, q) != PN_NIL) sc[k] += 1; }
    order[k] = (int)k;
  }
  for (a = 1; a < (int)nc; a++) { int v = order[a]; for (b2 = a - 1; b2 >= 0 && sc[order[b2]] < sc[v]; b2--) order[b2 + 1] = order[b2]; order[b2 + 1] = v; }
  (void)sorted;
  for (k = 0; k < nc; k++) {
    PN cand = PN_TUPLE_AT(cands, order[k]);
    PN cn = PN_TUPLE_AT(cand, 0), ct = PN_TUPLE_AT(cand, 1), cw = PN_TUPLE_AT(cand, 3), cd = PN_TUPLE_AT(cand, 4);
    int ok = (int)PN_TUPLE_LEN(cn) == argc, unknown = 0;
    for (a = 0; ok && a < argc; a++) {
      PVIPNode *an = argn->children.nodes[a];
      PN ty = PN_TUPLE_AT(ct, a), wd = PN_TUPLE_AT(cd, a);
      const char *t = PN_STR_PTR(ty);
      if (PN_STR_LEN(ty)) {
        int lit_int = an->type == PVIP_NODE_INT, lit_num = an->type != PVIP_NODE_STRING, lit_str = an->type == PVIP_NODE_STRING;
        if (!strcmp(t, "Int")) ok = lit_int;
        else if (!strcmp(t, "Num") || !strcmp(t, "Numeric") || !strcmp(t, "Rat")) ok = lit_num;
        else if (!strcmp(t, "Str")) ok = lit_str;
        else if (!strcmp(t, "Any") || !strcmp(t, "Mu")) ok = 1;
        else if (p6_en_find(t, PN_STR_LEN(ty), 2) || p6_en_find(t, PN_STR_LEN(ty), 0)) return PN_NIL; /* a subset or an enum value: at run time */
        else ok = 0;
      }
      if (ok && PN_TUPLE_AT(cw, a) != PN_NIL) {
        if (wd != PN_NIL && an->type == PVIP_NODE_INT) {
          long v = (long)an->iv, c = PN_INT(PN_TUPLE_AT(wd, 1));
          switch (PN_INT(PN_TUPLE_AT(wd, 0))) {
          case '>': ok = v > c; break; case '<': ok = v < c; break; case 'g': ok = v >= c; break;
          case 'l': ok = v <= c; break; case '=': ok = v == c; break; case '!': ok = v != c; break;
          }
        } else unknown = 1;
      }
    }
    if (unknown) return PN_NIL; /* a clause only the run time can decide comes before */
    if (ok) {
      char cname[80];
      PN args = PN_TUP0();
      snprintf(cname, sizeof cname, "%s:c%ld", PN_STR_PTR(name), (long)PN_INT(PN_TUPLE_AT(cand, 5)));
      for (a = 0; a < argc; a++) args = PN_PUSH(args, pvip_to_pn(P, argn->children.nodes[a]));
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STRN(cname, strlen(cname)), potion_source(P, AST_LIST, args, PN_NIL, PN_NIL, 1, PN_NIL), PN_NIL, 1, PN_NIL)), PN_NIL, PN_NIL, 1, PN_NIL);
    }
  }
  return PN_NIL;
}

/* ---- NativeCall: `sub f(int32, Str --> num64) is native('m') { * }`, the native types as values ---- */

/* `use NativeCall` was seen: the native type names (int32, Pointer, CArray[..]) are values */
static int p6_nativecall;

static int p6_name_is(PVIPNode *n, const char *s) {
  return n && PVIP_node_category(n->type) == PVIP_CATEGORY_STRING && n->pv
      && n->pv->len == strlen(s) && !memcmp(n->pv->buf, s, n->pv->len);
}
static int p6_in_list(const char *s, size_t n, const char **l) {
  int i;
  for (i = 0; l[i]; i++) if (strlen(l[i]) == n && !memcmp(l[i], s, n)) return 1;
  return 0;
}
static int p6_is_ntype(const char *s, size_t n) {
  static const char *t[] = { "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64", "byte",
    "long", "ulong", "longlong", "ulonglong", "size_t", "ssize_t", "num32", "num64", "bool", "Pointer", "CArray", "void", 0 };
  return p6_in_list(s, n, t);
}
/* a type libp6 knows by its name (the native ones, Str, Int, Num, Bool, Pointer[..], CArray[..]); any other is a class */
static int p6_is_bufname(const char *s, size_t n) {
  static const char *t[] = { "Blob", "Buf", "utf8", "utf16", "utf32", "buf8", "buf16", "buf32", "buf64", "blob8", "blob16", "blob32", "blob64", 0 };
  return p6_in_list(s, n, t);
}
static int p6_is_grammar(const char *s, size_t n) {
  PN_SIZE k;
  for (k = 0; p6_grammars && k + 1 < PN_TUPLE_LEN(p6_grammars); k += 2)
    if (PN_STR_LEN(PN_TUPLE_AT(p6_grammars, k)) == n && !memcmp(PN_STR_PTR(PN_TUPLE_AT(p6_grammars, k)), s, n)) return 1;
  return 0;
}
/* the core types with a type object made by p6_coretype */
#include "../lib/p6/p6names.h"
static int p6_is_coretype(PVIPNode *n) {
  if (n->type == PVIP_NODE_IDENT && n->pv && ((n->pv->len > 3 && !memcmp(n->pv->buf, "X::", 3)) || (n->pv->len > 4 && !memcmp(n->pv->buf, "CX::", 4)))) return !p6_class_find(n->pv->buf, n->pv->len);
  static const char *t[] = { "Mu", "Pair", "Range", "List", "Array", "Hash", "Map", "Seq", "Slip", "Cool", "Real", "Numeric", "Rational", "Code", "Block", "Sub", "Method", "Submethod", "Routine", "Macro",
    "Whatever", "HyperWhatever", "WhateverCode", "Junction", "Match", "Exception", "Failure", "Complex", "Rat", "FatRat", "Stringy", "Positional", "Associative", "Iterable", "Iterator", "Callable", "Date", "DateTime",
    "Dateish", "Duration", "Instant", "Version", "Signature", "Parameter", "Capture", "Proc", "Promise", "Channel", "Supply", "Supplier", "Lock", "Thread", "Semaphore", "Scheduler", "Attribute", "Backtrace", "Scalar",
    "Variable", "Label", "IntStr", "NumStr", "RatStr", "ComplexStr", "Allomorph", "Setty", "Baggy", "Mixy", "QuantHash", "Grammar", "Tap", "IO", "Cursor", "Encoding", "array", NULL };
  return n->type == PVIP_NODE_IDENT && n->pv && (p6_in_list(n->pv->buf, n->pv->len, t) || p6_name_is(n, "ObjAt") || p6_name_is(n, "ValueObjAt") || (memchr(n->pv->buf, ':', n->pv->len) && p6_in_list(n->pv->buf, n->pv->len, p6_core_names))) && !p6_class_find(n->pv->buf, n->pv->len) && !p6_en_find(n->pv->buf, n->pv->len, 1) && !p6_is_grammar(n->pv->buf, n->pv->len);
}
static int p6_is_setname(PVIPNode *n) {
  return p6_name_is(n, "Set") || p6_name_is(n, "SetHash") || p6_name_is(n, "Bag") || p6_name_is(n, "BagHash") || p6_name_is(n, "Mix") || p6_name_is(n, "MixHash");
}
static int p6_is_uniname(PVIPNode *n) { return p6_name_is(n, "Uni") || p6_name_is(n, "NFC") || p6_name_is(n, "NFD") || p6_name_is(n, "NFKC") || p6_name_is(n, "NFKD"); }
static int p6_known_type(const char *s, size_t n) {
  static const char *t[] = { "Str", "Int", "Num", "num", "int", "Bool", "Buf", "Blob", "buf8", "blob8", "Any", "Mu", 0 };
  if (p6_is_ntype(s, n) || p6_in_list(s, n, t)) return 1;
  return (n > 8 && !memcmp(s, "Pointer[", 8)) || (n > 7 && !memcmp(s, "CArray[", 7));
}

/* the text of a type node: int32, Str, CArray[int32] (an IDENT, or CArray[..] as an ATPOS), without a smiley (:D) */
static size_t p6_type_text(PVIPNode *t, char *b, size_t sz) {
  size_t n;
  b[0] = 0;
  if (!t || sz < 4) return 0;
  if (t->type == PVIP_NODE_ATPOS && t->children.size == 2) {
    n = p6_type_text(t->children.nodes[0], b, sz - 2);
    b[n++] = '[';
    n += p6_type_text(t->children.nodes[1], b + n, sz - n - 1);
    b[n++] = ']';
    b[n] = 0;
    return n;
  }
  if (PVIP_node_category(t->type) != PVIP_CATEGORY_STRING || !t->pv) return 0;
  n = t->pv->len < sz - 1 ? t->pv->len : sz - 1;
  memcpy(b, t->pv->buf, n);
  if (n > 2 && b[n - 2] == ':' && (b[n - 1] == 'D' || b[n - 1] == 'U' || b[n - 1] == '_')) n -= 2;
  b[n] = 0;
  return n;
}

/* the class a type names (the element class of CArray[Point]), as an expression; false for the known types (not nil:
 * these go into list literals, and a p6 list drops its nil elements, which shifted the later entries).
 * A callback type "&(Point,int32-->Str)" gives the list (return class, argument classes..). */
static PN p6_type_class(Potion *P, PVIPNode *node, const char *s, size_t n) {
  const char *lb = n ? memchr(s, '[', n) : NULL;
  if (n > 2 && s[0] == '&' && s[1] == '(' && s[n - 1] == ')') {
    PN args = PN_TUP0(), ret = SRC(VALUE, PN_FALSE);
    size_t i = 2, st = 2, end = n - 1;
    int depth = 0;
    for (; i <= end; i++) {
      if (i < end && s[i] == '[') depth++;
      else if (i < end && s[i] == ']') depth--;
      else if (i == end || (depth == 0 && (s[i] == ',' || (i + 2 < end && !memcmp(s + i, "-->", 3))))) {
        if (i > st) args = PN_PUSH(args, p6_type_class(P, node, s + st, i - st));
        if (i < end && s[i] == '-') { ret = p6_type_class(P, node, s + i + 3, end - i - 3); break; }
        st = i + 1;
      }
    }
    return LIST(PN_PUSH(PN_TUP(ret), EXPR(SRC(LIST, args))));
  }
  if (lb && s[n - 1] == ']') return p6_type_class(P, node, lb + 1, n - (size_t)(lb - s) - 2);
  if (!n || p6_known_type(s, n) || (n == 2 && !memcmp(s, "Mu", 2))) return SRC(VALUE, PN_FALSE);
  return EXPR(MSG(PN_STRN((char *)s, n), PN_NIL));
}

/* the trait `is NAME(..)` of a FUNC node (its 6th child is the trait list), else NULL */
static PVIPNode *p6_func_trait(PVIPNode *f, const char *name) {
  PVIPNode *tl = f->children.size > 5 ? f->children.nodes[5] : NULL;
  int i;
  if (!tl || tl->type != PVIP_NODE_LIST) return NULL;
  for (i = 0; i < (int)tl->children.size; i++) {
    PVIPNode *t = tl->children.nodes[i];
    if (t->type == PVIP_NODE_PAIR && t->children.size == 2 && p6_name_is(t->children.nodes[0], name)) return t;
  }
  return NULL;
}

/* the native subs translated so far with `is rw` parameters: a call writes those arguments back */
static struct { char name[64]; long rw; } p6_nsubs[256];
static int p6_nnsubs;
static long p6_native_rw(const char *s, size_t n) {
  int i;
  for (i = p6_nnsubs - 1; i >= 0; i--)
    if (strlen(p6_nsubs[i].name) == n && !memcmp(p6_nsubs[i].name, s, n)) return p6_nsubs[i].rw;
  return 0;
}

/* sub NAME(TYPE [$x] [is rw], .. --> TYPE) is native(LIB [, VERSION]) [is symbol('c')] { * }:
 *   NAME = p6_native(lib, version, symbol, return type, its class, (param types), (their classes), rw mask)
 * libp6 (p6native.c) resolves the library and the symbol at the first call and converts the values */
static PN p6_native_sub(Potion *P, PVIPNode *node, PVIPNode *nat) {
  PVIPNode *nm = node->children.nodes[0], *ps = node->children.nodes[1];
  PVIPNode *rt = node->children.size > 4 ? node->children.nodes[4] : NULL;
  PVIPNode *la = nat->children.nodes[1], *sy = p6_func_trait(node, "symbol");
  PN name = PN_STRN(nm->pv->buf, nm->pv->len), sym = name, lib, ver = SRC(VALUE, PN_NIL);
  PN names = PN_TUP0(), classes = PN_TUP0(), args;
  char tb[160];
  size_t tl;
  long rw = 0;
  int i;
  if (la->type == PVIP_NODE_NOP) lib = SRC(VALUE, PN_NIL);
  else if (la->type == PVIP_NODE_LIST && la->children.size >= 1) {
    PVIPNode *vn = la->children.size > 1 ? la->children.nodes[1] : NULL;
    lib = pvip_to_pn(P, la->children.nodes[0]);
    if (vn && vn->type == PVIP_NODE_IDENT && vn->pv && vn->pv->len > 1 && vn->pv->buf[0] == 'v')
      ver = SRC(VALUE, PN_STRN(vn->pv->buf + 1, vn->pv->len - 1)); /* v6: libfoo.so.6 */
    else if (vn) ver = pvip_to_pn(P, vn);
  } else lib = pvip_to_pn(P, la);
  if (sy && sy->children.nodes[1]->type == PVIP_NODE_STRING && sy->children.nodes[1]->pv)
    sym = PN_STRN(sy->children.nodes[1]->pv->buf, sy->children.nodes[1]->pv->len);
  for (i = 0; ps && ps->type == PVIP_NODE_PARAMS && i < (int)ps->children.size; i++) {
    PVIPNode *p = ps->children.nodes[i];
    tl = p->type == PVIP_NODE_PARAM && p->children.size > 0 ? p6_type_text(p->children.nodes[0], tb, sizeof tb) : 0;
    names = PN_PUSH(names, SRC(VALUE, PN_STRN(tb, tl)));
    classes = PN_PUSH(classes, p6_type_class(P, node, tb, tl));
    if (p->type == PVIP_NODE_PARAM && p->children.size > 3 && (p->children.nodes[3]->iv & PVIP_FUNC_ATTR_IS_RW) && i < 62)
      rw |= 1L << i;
  }
  if (rw && p6_nnsubs < 256 && nm->pv->len < sizeof p6_nsubs[0].name) {
    memcpy(p6_nsubs[p6_nnsubs].name, nm->pv->buf, nm->pv->len);
    p6_nsubs[p6_nnsubs].name[nm->pv->len] = 0;
    p6_nsubs[p6_nnsubs++].rw = rw;
  }
  tl = rt ? p6_type_text(rt, tb, sizeof tb) : 0;
  args = PN_TUP(lib);
  args = PN_PUSH(args, ver);
  args = PN_PUSH(args, SRC(VALUE, sym));
  args = PN_PUSH(args, SRC(VALUE, PN_STRN(tb, tl)));
  args = PN_PUSH(args, p6_type_class(P, node, tb, tl));
  args = PN_PUSH(args, LIST(names));
  args = PN_PUSH(args, LIST(classes));
  args = PN_PUSH(args, SRC(VALUE, PN_NUM(rw)));
  return SRC2(ASSIGN, EXPR(MSG(name, PN_NIL)), CALL(PN_STRN("p6_native", 9), LIST(args)));
}

/* f($x) of a native sub with `is rw` parameters: it returns (result, rw values..); the variables get theirs.
 * A closure, so that the call is one expression: { my r = f(args); $x = r.at(1); ..; r.at(0) }() */
static PN p6_native_rwcall(Potion *P, PVIPNode *node, PN fname, PVIPNode *argn, long rw) {
  PN args = PN_TUP0(), stmts = PN_TUP0(), r = PN_STRN("__p6nr", 6);
  int i, k = 1, argc = (int)argn->children.size;
  for (i = 0; i < argc; i++) args = PN_PUSH(args, pvip_to_pn(P, argn->children.nodes[i]));
  stmts = PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(r, PN_NIL)), EXPR(MSG(fname, LIST(args)))));
  for (i = 0; i < argc && i < 62; i++)
    if ((rw >> i) & 1) {
      PVIPNode *v = argn->children.nodes[i];
      if (v->type == PVIP_NODE_VARIABLE && v->pv)
        stmts = PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(strip_sigil(P, v), PN_NIL)),
                                    pvip_send(P, node, EXPR(MSG(r, PN_NIL)), PN_STRN("at", 2), PN_TUP(SRC(VALUE, PN_NUM(k))))));
      k++;
    }
  stmts = PN_PUSH(stmts, pvip_send(P, node, EXPR(MSG(r, PN_NIL)), PN_STRN("at", 2), PN_TUP(SRC(VALUE, PN_NUM(0)))));
  return CALL(PN_STRN("p6_callv", 8), LIST(TUP2(EXPR(SRC2(PROTO, LIST(PN_NIL), SRC(BLOCK, stmts))), EXPR(SRC(LIST, PN_TUP0())))));
}

/* class Foo is repr('CStruct') { has int32 $.x; .. }: PAIR("repr", "CStruct") in the is-list, else NULL */
static PVIPNode *p6_class_repr(PVIPNode *isn) {
  int j;
  if (!isn || isn->type != PVIP_NODE_LIST) return NULL;
  for (j = 0; j < (int)isn->children.size; j++) {
    PVIPNode *t = isn->children.nodes[j];
    if (t->type == PVIP_NODE_PAIR && t->children.size == 2 && p6_name_is(t->children.nodes[0], "repr")
        && t->children.nodes[1]->type == PVIP_NODE_STRING && t->children.nodes[1]->pv)
      return t->children.nodes[1];
  }
  return NULL;
}

/* ---- modules: `use Foo;` loads Foo.rakumod / Foo.pm6 / Foo.pm and imports its `is export` subs ----
 * The module file runs once, in a closure of its own (its subs are its lexicals), which returns its exports
 * (name, value, ..): p6_modinit(name, closure) keeps that list, every `use` site assigns the imported names
 * from it. Classes are always imported (Raku's are package scoped), an `our sub` of `unit module Foo` is also
 * the global Foo::name. */
static char p6_cur_pkg[128];     /* the package of `unit module Foo;` / `module Foo { }`, for `our sub` */
static char *p6_libdir[32];      /* `use lib 'dir'`, the last one is searched first */
static int p6_nlibdir;
typedef struct { char name[64]; char tags[96]; int cls; } p6_exp_t;
typedef struct { char name[128]; int failed, has_export; int nexp; p6_exp_t exp[128]; } p6_mod_t;
static p6_mod_t *p6_mods[128];
static int p6_nmods;
/* the parse trees of the modules live until the program is translated (class defaults point into them) */
static pvip_t *p6_mod_pvip[128];
static char *p6_mod_path[128];
static int p6_nmod_pvip;

static PVIPNode *p6_parse_src(Potion *P, pvip_t *pvip, PN src, PVIPString **error);

static int p6_builtin_module(const char *s, size_t n) {
  static const char *b[] = { "Test", "NativeCall", "nqp", "strict", "soft", "fatal", "isms", "experimental", "worries",
    "variables", "trace", "newline", "precompilation", "invocant", "attributes", "parameters", "dynamic-scope",
    "p6", 0 }; /* use p6; starting a p6 file (the whole-file form) is the pragma, no module */
  if (n >= 2 && s[0] == 'v' && s[1] >= '0' && s[1] <= '9') return 1;  /* use v6.d */
  if (n >= 6 && !memcmp(s, "MONKEY", 6)) return 1;                       /* use MONKEY-SEE-NO-EVAL */
  return p6_in_list(s, n, b);
}

static char *p6_try_module(const char *dir, const char *rel) {
  static const char *ext[] = { ".rakumod", ".pm6", ".pm", 0 };
  char path[1024];
  struct stat st;
  int e;
  for (e = 0; ext[e]; e++) {
    snprintf(path, sizeof path, "%s/%s%s", dir, rel, ext[e]);
    if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) return strdup(path);
    /* a distribution root has its modules in lib/ (raku: use lib 'packages/Test-Helpers') */
    snprintf(path, sizeof path, "%s/lib/%s%s", dir, rel, ext[e]);
    if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) return strdup(path);
  }
  return NULL;
}

/* the file of module Foo::Bar: Foo/Bar.rakumod (.pm6, .pm) in the `use lib` dirs, RAKULIB, PERL6LIB, then -I */
static char *p6_find_module(Potion *P, const char *name) {
  static const char *envs[] = { "RAKULIB", "PERL6LIB", 0 };
  static const char *ext[] = { ".rakumod", ".pm6", ".pm", 0 };
  char rel[512], *r;
  size_t o = 0;
  int i, e;
  for (; *name && o < sizeof rel - 1; name++) {
    if (name[0] == ':' && name[1] == ':') { rel[o++] = '/'; name++; }
    else rel[o++] = *name;
  }
  rel[o] = 0;
  for (i = p6_nlibdir - 1; i >= 0; i--)
    if ((r = p6_try_module(p6_libdir[i], rel))) return r;
  for (e = 0; envs[e]; e++) {
    const char *v = getenv(envs[e]);
    while (v && *v) {
      const char *c = strchr(v, ',');
      size_t n = c ? (size_t)(c - v) : strlen(v);
      char dir[1024];
      while (n && (*v == ' ')) { v++; n--; }
      snprintf(dir, sizeof dir, "%.*s", (int)n, v);
      if (n && (r = p6_try_module(dir, rel))) return r;
      v = c ? c + 1 : NULL;
    }
  }
  for (e = 0; ext[e]; e++) {
    char f[600];
    snprintf(f, sizeof f, "%s%s", rel, ext[e]);
    if ((r = potion_find_require(P, f))) return r;
  }
  return NULL;
}

static void p6_mod_add(p6_mod_t *m, const char *s, size_t n, const char *tags, int cls) {
  int i;
  if (n >= sizeof m->exp[0].name || m->nexp >= 128) return;
  for (i = 0; i < m->nexp; i++) if (strlen(m->exp[i].name) == n && !memcmp(m->exp[i].name, s, n)) return; /* multi candidates */
  memcpy(m->exp[m->nexp].name, s, n);
  m->exp[m->nexp].name[n] = 0;
  snprintf(m->exp[m->nexp].tags, sizeof m->exp[0].tags, "%s", tags);
  m->exp[m->nexp++].cls = cls;
}

/* the tags of `is export(:a, :b)` as ",a,b," ("" for a plain `is export`: the DEFAULT tag) */
static void p6_tags(PVIPNode *n, char *b, size_t sz) {
  size_t o = strlen(b);
  int i;
  if (!n) return;
  if (n->type == PVIP_NODE_PAIR && n->children.size == 2 && n->children.nodes[0]->pv) {
    if (!o && sz > 1) b[o++] = ',';
    snprintf(b + o, sz - o, "%.*s,", (int)n->children.nodes[0]->pv->len, n->children.nodes[0]->pv->buf);
    return;
  }
  if (n->type == PVIP_NODE_LIST || n->type == PVIP_NODE_EXPORT || n->type == PVIP_NODE_ARGS)
    for (i = 0; i < (int)n->children.size; i++) p6_tags(n->children.nodes[i], b, sz);
}

/* the exports of a module: `is export` subs (also multi, my and our ones), all named classes, roles, grammars */
/* the literal keys of the list of an enum declaration; *dyn: it has items whose keys only the runtime knows */
#define P6_ENUM_LOCALS 40 /* more keys than this are lobby globals, not locals (registers) */
static int p6_enum_keys(PVIPNode *l, PVIPNode **keys, int max, int *dyn) {
  int i, n = 0, isl = l->type == PVIP_NODE_LIST;
  *dyn = 0;
  for (i = 0; i < (isl ? (int)l->children.size : 1); i++) {
    PVIPNode *k = isl ? l->children.nodes[i] : l;
    if (k->type == PVIP_NODE_PAIR && k->children.size > 0) k = k->children.nodes[0];
    if ((k->type == PVIP_NODE_STRING || k->type == PVIP_NODE_IDENT) && k->pv && k->pv->len && n < max) keys[n++] = k;
    else *dyn = 1;
  }
  return n;
}
static void p6_collect_exports(p6_mod_t *m, PVIPNode *st) {
  int i;
  if (!st) return;
  if (st->type != PVIP_NODE_STATEMENTS) {
    if (st->type == PVIP_NODE_BLOCK && st->children.size > 0) p6_collect_exports(m, st->children.nodes[0]);
    return;
  }
  for (i = 0; i < (int)st->children.size; i++) {
    PVIPNode *f = st->children.nodes[i];
    if ((f->type == PVIP_NODE_MULTI || f->type == PVIP_NODE_OUR || f->type == PVIP_NODE_NOP) && f->children.size == 1 && PVIP_node_category(f->type) == PVIP_CATEGORY_CHILDREN) f = f->children.nodes[0]; /* NOP: proto sub f(|) is export {*} */
    if (f->type == PVIP_NODE_MY && f->children.size == 2 && f->children.nodes[1]->type == PVIP_NODE_FUNC) f = f->children.nodes[1];
    if (f->type == PVIP_NODE_SUBSET && f->children.nodes[3]->type == PVIP_NODE_EXPORT) {
      char tags[96] = "";
      p6_tags(f->children.nodes[3], tags, sizeof tags);
      p6_mod_add(m, f->children.nodes[0]->pv->buf, f->children.nodes[0]->pv->len, tags, 0);
      continue;
    }
    if (f->type == PVIP_NODE_ENUM && f->children.size == 3 && f->children.nodes[2]->type == PVIP_NODE_EXPORT) { /* enum Day is export <..>: the type and its keys */
      char tags[96] = "";
      PVIPNode *keys[128];
      int k, dyn, nk = p6_enum_keys(f->children.nodes[1], keys, 128, &dyn);
      p6_tags(f->children.nodes[2], tags, sizeof tags);
      if (PVIP_node_category(f->children.nodes[0]->type) == PVIP_CATEGORY_STRING && f->children.nodes[0]->pv)
        p6_mod_add(m, f->children.nodes[0]->pv->buf, f->children.nodes[0]->pv->len, tags, 0);
      if (nk <= P6_ENUM_LOCALS) for (k = 0; k < nk; k++) p6_mod_add(m, keys[k]->pv->buf, keys[k]->pv->len, tags, 0);
      continue;
    }
    if (f->type == PVIP_NODE_FUNC && f->children.size >= 3 && PVIP_node_category(f->children.nodes[0]->type) == PVIP_CATEGORY_STRING
        && f->children.nodes[0]->pv && f->children.nodes[2]->type == PVIP_NODE_EXPORT) {
      char tags[96] = "";
      p6_tags(f->children.nodes[2], tags, sizeof tags);
      p6_mod_add(m, f->children.nodes[0]->pv->buf, f->children.nodes[0]->pv->len, tags, 0);
    } else if (f->type == PVIP_NODE_FUNC && f->children.size >= 3 && p6_name_is(f->children.nodes[0], "EXPORT")) {
      /* sub EXPORT(..): called at every use site with its positional arguments, returns the symbols to import */
      m->has_export = 1;
      p6_mod_add(m, "EXPORT", 6, ",__EXPORT__,", 0);
    } else if ((f->type == PVIP_NODE_CLASS || f->type == PVIP_NODE_ROLE || f->type == PVIP_NODE_GRAMMAR)
               && f->children.size > 0 && PVIP_node_category(f->children.nodes[0]->type) == PVIP_CATEGORY_STRING && f->children.nodes[0]->pv)
      p6_mod_add(m, f->children.nodes[0]->pv->buf, f->children.nodes[0]->pv->len, "", 1);
    else if (f->type == PVIP_NODE_MODULE && f->children.size == 2)
      p6_collect_exports(m, f->children.nodes[1]);
  }
}

/* the module file as a closure returning its exports, or nil when it cannot be read or parsed */
static PN p6_load_module(Potion *P, PVIPNode *node, p6_mod_t *mod, char *path) {
  FILE *fp = fopen(path, "rb");
  char *buf, savepkg[sizeof p6_cur_pkg];
  long len;
  pvip_t *pv;
  PVIPString *err = NULL;
  PVIPNode *tree;
  PN code, stmts, ex = PN_TUP0();
  int i, lpb, saved_loopd = p6_loopd;
  if (!fp) { free(path); return PN_NIL; }
  fseek(fp, 0, SEEK_END);
  len = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  buf = malloc(len > 0 ? (size_t)len + 1 : 1);
  if (!buf) potion_allocation_error();
  len = (long)fread(buf, 1, len > 0 ? (size_t)len : 0, fp);
  fclose(fp);
  pv = pvip_new();
  pvip_set_filename(pv, path); /* $?FILE of the module; path lives as long as the tree */
  tree = p6_parse_src(P, pv, PN_STRN(buf, len), &err);
  if ((err || !tree) && (strstr(path, ".rakumod") || strstr(path, ".pm6"))) {
    /* retry without the top-level chunks that do not parse yet (a long module as Test::Util); a .pm is perl 5 */
    char *keep = malloc((size_t)len + 1);
    long o = 0, cs = 0, i2;
    int depth = 0, pod = 0, dropped = 0, kept = 0;
    if (!keep) potion_allocation_error();
    pvip_free(pv);
    pv = pvip_new();
    pvip_set_filename(pv, path);
    for (i2 = 0; i2 <= len; i2++) {
      int eol = i2 == len || buf[i2] == '\n';
      if (!eol) continue;
      {
        long ls = i2; /* the line is buf[lb, i2) */
        long lb = ls;
        const char *l;
        int blank = 1;
        while (lb > 0 && buf[lb - 1] != '\n') lb--;
        l = buf + lb;
        { long k; for (k = 0; k < i2 - lb; k++) if (l[k] != ' ' && l[k] != '\t' && l[k] != '\r') { blank = 0; break; } }
        if (!strncmp(l, "=begin", 6)) pod = 1;
        if (!strncmp(l, "=end", 4)) pod = 0;
        if (!pod) { long k; for (k = 0; k < i2 - lb; k++) depth += l[k] == '{' ? 1 : l[k] == '}' ? -1 : 0; }
        if ((blank && depth <= 0 && !pod) || i2 == len) {
          long ce = i2 == len ? len : i2 + 1;
          PVIPNode *t2;
          PVIPString *e2 = NULL;
          pvip_t *pv2 = pvip_new();
          pvip_set_filename(pv2, path);
          t2 = p6_parse_src(P, pv2, PN_STRN(buf + cs, ce - cs), &e2); /* the chunk alone: linear */
          pvip_free(pv2);
          if (!e2 && t2) { memcpy(keep + o, buf + cs, (size_t)(ce - cs)); o += ce - cs; kept++; }
          else { dropped++; if (getenv("P2_P6_DROPDEBUG")) fprintf(stderr, "dropped chunk at byte %ld: %.70s\n", cs, buf + cs); }
          cs = ce; depth = 0;
        }
      }
    }
    keep[o] = 0;
    err = NULL;
    if (kept) tree = p6_parse_src(P, pv, PN_STRN(keep, o), &err);
    free(keep);
    if (!kept || err || !tree) { tree = NULL; if (!err) err = (PVIPString *)1; }
    else { err = NULL; fprintf(stderr, "p2: %s: %d top-level chunks cannot be parsed yet and are left out\n", path, dropped); }
  }
  free(buf);
  if (err || !tree) {
    fprintf(stderr, "p2: %s cannot be parsed yet, `use %s` is ignored\n", path, mod->name);
    pvip_free(pv);
    free(path);
    return PN_NIL;
  }
  if (p6_nmod_pvip < 128) { p6_mod_pvip[p6_nmod_pvip] = pv; p6_mod_path[p6_nmod_pvip++] = path; }
  p6_collect_exports(mod, tree);
  memcpy(savepkg, p6_cur_pkg, sizeof savepkg);
  p6_cur_pkg[0] = 0;
  p6_loopd = 0;
  lpb = p6_lp_in(P6_LP_ROUTINE);
  { /* the candidates of the module's multi subs are its own: a call in the importing file must not be bound
     * statically to a candidate sub (name:cN) that only exists inside the module */
    PN saved_multis = p6_multis, saved_last = p6_multis_last;
    code = pvip_to_pn(P, tree);
    p6_multis = saved_multis;
    p6_multis_last = saved_last;
  }
  p6_lp_out(lpb);
  p6_loopd = saved_loopd;
  memcpy(p6_cur_pkg, savepkg, sizeof savepkg);
  stmts = (p6_is_src(code) && PN_PART(code) == AST_CODE) ? PN_S(code, 0) : PN_TUP(code);
  if (!PN_IS_TUPLE(stmts)) stmts = PN_TUP0();
  for (i = 0; i < mod->nexp; i++) {
    PN en = PN_STRN(mod->exp[i].name, strlen(mod->exp[i].name));
    ex = PN_PUSH(ex, SRC(VALUE, en));
    ex = PN_PUSH(ex, EXPR(MSG(en, PN_NIL)));
  }
  stmts = PN_PUSH(stmts, LIST(ex));
  return EXPR(SRC2(PROTO, LIST(PN_NIL), SRC(BLOCK, stmts)));
}

/* use NAME [import list] / need NAME: load the module once, then assign the imported names in this scope */
static PN p6_use(Potion *P, PVIPNode *node, int import) {
  PVIPNode *nm = node->children.nodes[0], *args = NULL;
  PN nop = EXPR(SRC(VALUE, PN_NIL)), proto = SRC(VALUE, PN_NIL), stmts, t = PN_STRN("__p6mod", 7);
  p6_mod_t *mod = NULL;
  char want[256] = "";
  int i, all = 0;
  for (i = 1; i < (int)NC; i++) if (node->children.nodes[i]->type == PVIP_NODE_ARGS) args = node->children.nodes[i];
  if (PVIP_node_category(nm->type) != PVIP_CATEGORY_STRING || !nm->pv) return nop;
  if (p6_name_is(nm, "lib")) {
    /* use lib 'dir', 'dir2' / use lib $*PROGRAM.parent(2).add('lib'): the translation of the following uses needs the
     * directories now, so an expression is run here, at translation time (like a macro) */
    PVIPNode *l = args && args->children.size ? args->children.nodes[0] : NULL;
    int n = l && l->type == PVIP_NODE_LIST ? (int)l->children.size : l ? 1 : 0, lit = 1;
    PN dirs = PN_TUP0();
    for (i = 0; i < n; i++) {
      PVIPNode *d = l->type == PVIP_NODE_LIST ? l->children.nodes[i] : l;
      if (d->type == PVIP_NODE_STRING && d->pv) dirs = PN_PUSH(dirs, PN_STRN(d->pv->buf, d->pv->len));
      else lit = 0;
    }
    if (!lit) {
      PN vn = pvip_to_pn(P, l);
      PN v = p2_eval(P, SRC(BLOCK, PN_TUP(vn)));
      PN_SIZE k;
      dirs = PN_TUP0();
      if (!PN_IS_TUPLE(v)) v = v == PN_NIL ? PN_TUP0() : PN_TUP(v);
      for (k = 0; k < PN_TUPLE_LEN(v); k++) {
        PN d = PN_TUPLE_AT(v, k);
        if (d != PN_NIL) dirs = PN_PUSH(dirs, PN_IS_STR(d) ? d : potion_send(d, PN_string));
      }
    }
    for (i = 0; i < (int)PN_TUPLE_LEN(dirs) && p6_nlibdir < 32; i++) {
      PN d = PN_TUPLE_AT(dirs, i);
      char *s;
      if (!PN_IS_STR(d)) continue;
      s = strdup(PN_STR_PTR(d));
      if (!s) potion_allocation_error();
      p6_libdir[p6_nlibdir++] = s;
    }
    return nop;
  }
  if (p6_name_is(nm, "NativeCall")) { p6_nativecall = 1; return nop; }
  if (p6_builtin_module(nm->pv->buf, nm->pv->len)) return nop;
  for (i = 0; i < p6_nmods; i++)
    if (strlen(p6_mods[i]->name) == nm->pv->len && !memcmp(p6_mods[i]->name, nm->pv->buf, nm->pv->len)) mod = p6_mods[i];
  if (!mod) {
    char *path;
    if (nm->pv->len >= sizeof mod->name || p6_nmods >= 128) return nop;
    mod = calloc(1, sizeof *mod);
    if (!mod) potion_allocation_error();
    memcpy(mod->name, nm->pv->buf, nm->pv->len);
    p6_mods[p6_nmods++] = mod; /* before the translation: a cycle of uses ends here */
    path = p6_find_module(P, mod->name);
    if (!path) {
      fprintf(stderr, "p2: cannot find module %s (use lib, RAKULIB, -I), `use %s` is ignored\n", mod->name, mod->name);
      mod->failed = 1;
      return nop;
    }
    proto = p6_load_module(P, node, mod, path);
    if (proto == PN_NIL) { mod->failed = 1; return nop; }
  }
  if (mod->failed) return nop;
  stmts = PN_TUP(SRC2(ASSIGN, EXPR(MSG(t, PN_NIL)),
                      CALL(PN_STRN("p6_modinit", 10), LIST(TUP2(SRC(VALUE, PN_STRN(mod->name, strlen(mod->name))), proto)))));
  if (import) {
    PVIPNode *al = args && args->children.size ? args->children.nodes[0] : NULL;
    int npos = 0, defaults;
    p6_tags(args, want, sizeof want); /* use Foo :ALL / :tag */
    all = strstr(want, ",ALL,") != NULL;
    for (i = 0; al && i < (al->type == PVIP_NODE_LIST ? (int)al->children.size : 1); i++)
      npos += (al->type == PVIP_NODE_LIST ? al->children.nodes[i] : al)->type != PVIP_NODE_PAIR;
    /* the positional arguments of the use go to sub EXPORT: then the `is export` subs come only with :DEFAULT */
    defaults = want[0] ? strstr(want, ",DEFAULT,") != NULL : !(mod->has_export && npos);
    for (i = 0; i < mod->nexp; i++) {
      p6_exp_t *e = &mod->exp[i];
      int take;
      if (strstr(e->tags, ",__EXPORT__,")) continue;
      take = e->cls || all || strstr(e->tags, ",MANDATORY,");
      if (!take && defaults) take = !e->tags[0] || strstr(e->tags, ",DEFAULT,");
      if (!take && want[0]) {
        char *tg = e->tags;
        while (!take && tg && *tg) { /* any tag of the sub that was asked for */
          char one[64], *c = strchr(tg + 1, ',');
          if (!c) break;
          snprintf(one, sizeof one, ",%.*s,", (int)(c - tg - 1), tg + 1);
          take = strstr(want, one) != NULL;
          tg = c;
        }
      }
      if (take) {
        PN en = PN_STRN(e->name, strlen(e->name));
        stmts = PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(en, PN_NIL)),
                                    CALL(PN_STRN("p6_modget", 9), LIST(TUP2(EXPR(MSG(t, PN_NIL)), SRC(VALUE, en))))));
      }
    }
    if (mod->has_export) { /* sub EXPORT(positional arguments of the use): its symbols become globals */
      PN pos = PN_TUP0();
      int n = al && al->type == PVIP_NODE_LIST ? (int)al->children.size : al ? 1 : 0;
      for (i = 0; i < n; i++) {
        PVIPNode *a = al->type == PVIP_NODE_LIST ? al->children.nodes[i] : al;
        if (a->type != PVIP_NODE_PAIR) pos = PN_PUSH(pos, pvip_to_pn(P, a));
      }
      stmts = PN_PUSH(stmts, CALL(PN_STRN("p6_modexport", 12), LIST(TUP2(EXPR(MSG(t, PN_NIL)), EXPR(SRC(LIST, pos))))));
    }
  }
  return SRC(CODE, stmts);
}

/* enum NAME LIST: NAME = p6_enum("NAME", (LIST), global), KEY = p6_enumat(NAME, "KEY") for each literal key; the value is
 * NAME. Without a name the value is the Map of the keys and the keys are globals. */
static PN p6_enum_decl(Potion *P, PVIPNode *node) {
  PVIPNode *nm = node->children.nodes[0], *l = node->children.nodes[1], *keys[128];
  int i, dyn, nk = p6_enum_keys(l, keys, 128, &dyn);
  int named = PVIP_node_category(nm->type) == PVIP_CATEGORY_STRING && nm->pv;
  PN name, stmts, type, list = EXPR(SRC(LIST, PN_TUP(pvip_to_pn(P, l))));
  p6_enum_used = 1;
  if (!named || nk > P6_ENUM_LOCALS) dyn = 1;
  for (i = 0; i < nk; i++) p6_en_note(keys[i]->pv->buf, keys[i]->pv->len, 0);
  if (!named) return CALL(PN_STRN("p6_enum", 7), LIST(PN_PUSH(TUP2(SRC(VALUE, PN_NIL), list), SRC(VALUE, PN_TRUE))));
  p6_en_note(nm->pv->buf, nm->pv->len, 1);
  name = PN_STRN(nm->pv->buf, nm->pv->len);
  type = CALL(PN_STRN("p6_enum", 7), LIST(PN_PUSH(TUP2(SRC(VALUE, name), list), SRC(VALUE, dyn ? PN_TRUE : PN_FALSE))));
  stmts = PN_TUP(p6_local(SRC2(ASSIGN, EXPR(MSG(name, PN_NIL)), type)));
  if (!dyn)
    for (i = 0; i < nk; i++) {
      PN k = PN_STRN(keys[i]->pv->buf, keys[i]->pv->len);
      stmts = PN_PUSH(stmts, p6_local(SRC2(ASSIGN, EXPR(MSG(k, PN_NIL)), CALL(PN_STRN("p6_enumat", 9), LIST(TUP2(EXPR(MSG(name, PN_NIL)), SRC(VALUE, k)))))));
    }
  stmts = PN_PUSH(stmts, EXPR(MSG(name, PN_NIL)));
  return SRC(CODE, stmts);
}

static PN pvip_to_pn(Potion *P, PVIPNode *node) {
  static PVIPNode *routine;
  if ((node->type == PVIP_NODE_FUNC || node->type == PVIP_NODE_LAMBDA) && routine != node) { /* a routine: its names are its own */
    p6_rn_t t = p6_rn_enter(node->type == PVIP_NODE_FUNC ? (NC >= 2 ? node->children.nodes[1] : NULL) : NC > 1 ? node->children.nodes[0] : NULL);
    PN r;
    if (node->type == PVIP_NODE_FUNC) p6_routd++;
    routine = node;
    r = pvip_to_pn(P, node);
    p6_rn_leave(t);
    return r;
  }
  routine = NULL;
  if (p6_wc_in && (node->line_number & PVIP_IS_RW) && p6_wc_candidate(node)) { /* *.substr(1, *-1): the star of an argument is a closure of its own */
    int save = p6_wc_in;
    PN r;
    node->line_number &= ~PVIP_IS_RW;
    p6_wc_in = 0;
    r = pvip_to_pn(P, node);
    p6_wc_in = save;
    return r;
  }
  if (!p6_wc_in && node->type != PVIP_NODE_WHATEVER && p6_wc_candidate(node)) {
    PN r, sig = PN_TUP0();
    int k;
    p6_wc_in = 1; p6_wc_n = 0;
    r = pvip_to_pn(P, node);
    p6_wc_in = 0;
    if (p6_wc_n > 0) {
      for (k = 0; k < p6_wc_n; k++) { char b[16]; snprintf(b, sizeof b, "$__w%d", k); sig = PN_PUSH(sig, PN_STRN(b, strlen(b))); }
      return SRC2(PROTO, LIST(sig), SRC(BLOCK, PN_TUP(r)));
    }
    return r;
  }
  if (!node) return PN_NIL;
  if (p6_junc_used && !p6_wc_in && NC == 2) {
    int t = node->type, smart = 0, ok = 0;
    PVIPNode **ls = NULL, **rs = NULL;
    if (t == PVIP_NODE_ADD || t == PVIP_NODE_SUB || t == PVIP_NODE_MUL || t == PVIP_NODE_DIV || t == PVIP_NODE_MOD
        || t == PVIP_NODE_POW || t == PVIP_NODE_STRING_CONCAT || t == PVIP_NODE_EQ || t == PVIP_NODE_NE || t == PVIP_NODE_LT
        || t == PVIP_NODE_LE || t == PVIP_NODE_GT || t == PVIP_NODE_GE || t == PVIP_NODE_STREQ || t == PVIP_NODE_STRNE
        || t == PVIP_NODE_STRLT || t == PVIP_NODE_STRLE || t == PVIP_NODE_STRGT || t == PVIP_NODE_STRGE
        || t == PVIP_NODE_CMP || t == PVIP_NODE_NUM_CMP || t == PVIP_NODE_SMART_MATCH || t == PVIP_NODE_IS_DIVISIBLE_BY) {
      ls = &node->children.nodes[0]; rs = &node->children.nodes[1]; smart = t == PVIP_NODE_SMART_MATCH; ok = 1;
    } else if (t == PVIP_NODE_CHAIN && PVIP_node_category(node->children.nodes[1]->type) == PVIP_CATEGORY_CHILDREN
               && node->children.nodes[1]->children.size == 1) { /* a == b is CHAIN[a, EQ(b)] */
      PVIPNode *op = node->children.nodes[1];
      int o = op->type;
      if (o == PVIP_NODE_EQ || o == PVIP_NODE_NE || o == PVIP_NODE_LT || o == PVIP_NODE_LE || o == PVIP_NODE_GT || o == PVIP_NODE_GE
          || o == PVIP_NODE_STREQ || o == PVIP_NODE_STRNE || o == PVIP_NODE_STRLT || o == PVIP_NODE_STRLE || o == PVIP_NODE_STRGT
          || o == PVIP_NODE_STRGE || o == PVIP_NODE_CMP || o == PVIP_NODE_NUM_CMP
          || (o == PVIP_NODE_SMART_MATCH && op->children.nodes[0]->type != PVIP_NODE_SUBST && op->children.nodes[0]->type != PVIP_NODE_IDENT)) {
        ls = &node->children.nodes[0]; rs = &op->children.nodes[0]; smart = o == PVIP_NODE_SMART_MATCH; ok = 1;
      }
    }
    if (ok && (*ls)->type != PVIP_NODE_WHATEVER && (*rs)->type != PVIP_NODE_WHATEVER) {
      static PVIPString sa = { (char *)"$__ja", 5, 6 }, sb = { (char *)"$__jb", 5, 6 };
      static PVIPNode va, vb;
      PVIPNode *l = *ls, *r = *rs;
      if (l != &va) { /* not the operator we are threading right now */
        PN a, b, op, f;
        va.type = vb.type = PVIP_NODE_VARIABLE;
        va.pv = &sa; vb.pv = &sb;
        a = pvip_to_pn(P, l);
        b = pvip_to_pn(P, r);
        *ls = &va; *rs = &vb;
        op = pvip_to_pn(P, node);
        *ls = l; *rs = r;
        f = SRC2(PROTO, LIST(TUP2(PN_STRN("$__ja", 5), PN_STRN("$__jb", 5))), SRC(BLOCK, PN_TUP(op)));
        return CALL(PN_STRN(smart ? "p6_jt2c" : "p6_jt2", smart ? 7 : 6), LIST(PN_PUSH(TUP2(a, b), f)));
      }
    }
  }
  if (p6_catchd && (node->type == PVIP_NODE_FUNC || node->type == PVIP_NODE_LAMBDA || node->type == PVIP_NODE_METHOD
                    || node->type == PVIP_NODE_SUBMETHOD || node->type == PVIP_NODE_CLASS)) {
    int saved = p6_catchd; /* a routine's own `return` leaves the routine: not boxed for an enclosing CATCH body */
    PN r;
    p6_catchd = 0;
    r = pvip_to_pn(P, node);
    p6_catchd = saved;
    return r;
  }

  switch (node->type) {

  /* --- literals --- */
  case PVIP_NODE_INT:
    if (node->iv >= ((int64_t)1 << 62) || node->iv < -((int64_t)1 << 62))
      return SRC(VALUE, potion_big_from_i64(P, node->iv));
    return SRC(VALUE, PN_NUM(node->iv));
  case PVIP_NODE_BIGINT:
    /* PVIPString is length-delimited; mp_read_radix requires a terminating NUL. */
    return SRC(VALUE, potion_big_from_str(P, PVIP_string_c_str(node->pv), 10));
  case PVIP_NODE_NUMBER: return SRC(VALUE, potion_double(P, node->nv));
  case PVIP_NODE_STRING: {
    PN s = PN_STRN(node->pv->buf, node->pv->len);
    size_t i;
    for (i = 0; i < node->pv->len && (unsigned char)node->pv->buf[i] < 0xcc; i++) { }
    if (i < node->pv->len && PN_IS_CLOSURE(potion_bind(P, P->lobby, PN_STR("p6_nfc")))) s = potion_send(P->lobby, PN_STR("p6_nfc"), s); /* a mark (from U+0300 on): NFC */
    return SRC(VALUE, s);
  }
  case PVIP_NODE_TRUE:   return SRC(VALUE, PN_TRUE);
  case PVIP_NODE_FALSE:  return SRC(VALUE, PN_FALSE);
  case PVIP_NODE_UNDEF:  return SRC(VALUE, PN_NIL);
  case PVIP_NODE_PI:     return p6_call(P, node, "p6_pi");
  case PVIP_NODE_E:      return p6_call(P, node, "p6_e");

  /* --- statement containers --- */
  case PVIP_NODE_STATEMENTS: {
    PN stmts = PN_TUP0();
    PVIPNode *catchn = NULL;
    int i, st_save = p6_nstates, st_base = p6_state_base, tv_save = p6_ntv, rn_save = p6_nrn, rn_block = p6_rnblock;
    p6_rnblock = p6_nrn;
    p6_state_base = p6_nstates;
    p6_stmts_depth++;
    /* the named subs of this scope exist from its start (a sub may call one defined after it): `name = nil` first,
     * so the body compiled earlier finds the local, and `name = sub` later writes through its box */
    for (i = 0; i < NC; i++) {
      PVIPNode *f = node->children.nodes[i];
      if ((f->type == PVIP_NODE_MY || f->type == PVIP_NODE_OUR) && f->children.size > 0) f = f->children.nodes[f->children.size - 1];
      { PVIPNode *g = f; /* multi sub f / proto sub f: the name is a sub too */
        if ((g->type == PVIP_NODE_MULTI || g->type == PVIP_NODE_NOP) && PVIP_node_category(g->type) == PVIP_CATEGORY_CHILDREN && g->children.size == 1) g = g->children.nodes[0];
        if (g->type == PVIP_NODE_FUNC && g->children.size >= 4 && PVIP_node_category(g->children.nodes[0]->type) == PVIP_CATEGORY_STRING
            && g->children.nodes[0]->pv) p6_subname_note(g->children.nodes[0]); }
      if (f->type == PVIP_NODE_FUNC && f->children.size >= 4 && PVIP_node_category(f->children.nodes[0]->type) == PVIP_CATEGORY_STRING
          && f->children.nodes[0]->pv && NC > 1)
        PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(PN_STRN(f->children.nodes[0]->pv->buf, f->children.nodes[0]->pv->len), PN_NIL)),
                            SRC(VALUE, PN_NIL)));
    }
    PN dyn = PN_NIL, dynv = PN_NIL;
    int dyn_save = p6_dynscope;
    if (p6_stmts_depth > 1) for (i = 0; i < NC; i++) p6_dyn_decls(P, node->children.nodes[i], &dyn);
    if (dyn != PN_NIL) {
      static int seq;
      char b[24];
      int bl = snprintf(b, sizeof b, "$__dyn%d", ++seq);
      dynv = PN_STRN(b, bl);
      if (!p6_dynscope) p6_dynscope = seq;
      PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(dynv, PN_NIL)), CALL(PN_STRN("p6_dynmark", 10), LIST(PN_TUP(EXPR(LIST(dyn)))))));
    }
    /* a sub that uses no variable of this scope is defined before the first statement: it may be called above its text */
    PN front = PN_NIL;
    long npre = (long)PN_TUPLE_LEN(stmts);
    p6_scope_t *scope = NULL;
    int has_catch = p6_has_catch(node);
    int cj = p6_ncj, lpc = has_catch ? p6_lp_in(P6_LP_BODY) : 0;
    for (i = 0; i < NC && !scope; i++) {
      PVIPNode *f = node->children.nodes[i];
      if (f->type == PVIP_NODE_MY && f->children.size > 0) f = f->children.nodes[f->children.size - 1];
      if (f->type == PVIP_NODE_FUNC) scope = malloc(sizeof *scope);
    }
    if (scope) { /* now: the translation changes the declaration nodes */
      scope->n = 0;
      for (i = 0; i < NC; i++) p6_scope_decls(scope, node->children.nodes[i]);
    }
    p6_catchd += has_catch;
    for (i = 0; i < NC; i++) {
      PVIPNode *st = node->children.nodes[i];
      if (st->type == PVIP_NODE_CATCH) { catchn = st; continue; }
      { PVIPNode *f = st;
        if (f->type == PVIP_NODE_MY && f->children.size > 0) f = f->children.nodes[f->children.size - 1];
        if (NC > 1 && f->type == PVIP_NODE_FUNC && f->children.size >= 4 && PVIP_node_category(f->children.nodes[0]->type) == PVIP_CATEGORY_STRING && f->children.nodes[0]->pv && !p6_func_trait(f, "native")) {
          if (scope && scope->n < 256 && !p6_scope_used(scope, f)) {
            PN d = pvip_to_pn(P, st);
            if (front == PN_NIL) front = PN_TUP0();
            front = PN_PUSH(front, d);
            continue;
          }
        } }
      if ((st->type == PVIP_NODE_MODULE || st->type == PVIP_NODE_PACKAGE) && st->children.size == 2 && st->children.nodes[1]->type == PVIP_NODE_BLOCK) {
        /* module Foo { .. }: its statements are part of this scope (`our sub` in it is also Foo::name) */
        PVIPNode *blk = st->children.nodes[1], *pk = st->children.nodes[0];
        char savepkg[sizeof p6_cur_pkg];
        memcpy(savepkg, p6_cur_pkg, sizeof savepkg);
        if (pk->pv) snprintf(p6_cur_pkg, sizeof p6_cur_pkg, "%.*s", (int)pk->pv->len, pk->pv->buf);
        if (blk->children.size > 0) {
          PN inner = pvip_to_pn(P, blk->children.nodes[0]);
          if (p6_is_src(inner) && PN_PART(inner) == AST_CODE && PN_IS_TUPLE(PN_S(inner, 0))) {
            PN_SIZE k;
            for (k = 0; k < PN_TUPLE_LEN(PN_S(inner, 0)); k++) PN_PUSH(stmts, PN_TUPLE_AT(PN_S(inner, 0), k));
          } else PN_PUSH(stmts, inner);
        }
        memcpy(p6_cur_pkg, savepkg, sizeof savepkg);
        continue;
      }
      PVIPNode *v = (st->type == PVIP_NODE_MY && st->children.size >= 2 && !(st->line_number & PVIP_IS_WHEN))
                    ? st->children.nodes[1] : NULL;
      if (v) { p6_tv_note(st->children.nodes[0], v); p6_rn_declare(v); }
      if (v && v->type == PVIP_NODE_VARIABLE && v->pv && v->pv->len > 1
          && (v->pv->buf[0] == '@' || v->pv->buf[0] == '%')) {
        /* a bare `my @a;` / `my %h;` is an empty array / hash, not undef */
        PN init = v->pv->buf[0] == '@' ? LIST(PN_NIL)
                  : EXPR(SRC(MSG, PN_STRN("table", 5)));
        if (v->pv->buf[0] == '%')
          init = SRC(EXPR, PN_PUSH(PN_TUP(LIST(PN_NIL)), MSG(PN_STRN("table", 5), PN_NIL)));
        PN_PUSH(stmts, p6_decl(st, SRC2(ASSIGN, EXPR(MSG(strip_sigil(P, v), PN_NIL)), init)));
      } else if (v && v->type == PVIP_NODE_VARIABLE && v->pv && v->pv->len > 1 && v->pv->buf[0] == '$'
                 && (v->pv->buf[1] == '*' || (v->pv->buf[1] >= 'a' && v->pv->buf[1] <= 'z') || (v->pv->buf[1] >= 'A' && v->pv->buf[1] <= 'Z') || v->pv->buf[1] == '_')) {
        /* a bare `my $x;` declares the local as undef. Without the store the statement was the message `$x` to the
         * lobby and the first read (`$x //= 3`) saw whatever the register held: undef on x86-64, not on macOS arm64 */
        PN_PUSH(stmts, p6_decl(st, SRC2(ASSIGN, EXPR(MSG(strip_sigil(P, v), PN_NIL)), SRC(VALUE, PN_NIL))));
      } else
        PN_PUSH(stmts, pvip_to_pn(P, st));
    }
    if (front != PN_NIL) { /* behind the `name = nil` of all the subs */
      PN all = PN_TUP0();
      PN_SIZE q, n0 = (PN_SIZE)npre;
      for (q = 0; q < n0; q++) all = PN_PUSH(all, PN_TUPLE_AT(stmts, q));
      for (q = 0; q < PN_TUPLE_LEN(front); q++) all = PN_PUSH(all, PN_TUPLE_AT(front, q));
      for (q = n0; q < PN_TUPLE_LEN(stmts); q++) all = PN_PUSH(all, PN_TUPLE_AT(stmts, q));
      stmts = all;
    }
    free(scope);
    if (dyn != PN_NIL) { /* the value of the block is its last statement */
      PNType lt = NC ? node->children.nodes[NC - 1]->type : PVIP_NODE_FOR;
      PN_SIZE n = PN_TUPLE_LEN(stmts);
      p6_dynscope = dyn_save;
      if (lt == PVIP_NODE_FOR || lt == PVIP_NODE_WHILE || lt == PVIP_NODE_UNTIL || lt == PVIP_NODE_LOOP || lt == PVIP_NODE_IF || lt == PVIP_NODE_UNLESS || lt == PVIP_NODE_RETURN || lt == PVIP_NODE_MY || lt == PVIP_NODE_STATEMENTS || lt == PVIP_NODE_CATCH)
        PN_PUSH(stmts, CALL(PN_STRN("p6_dynpop", 9), LIST(TUP2(EXPR(MSG(dynv, PN_NIL)), SRC(VALUE, PN_NIL)))));
      else {
        PN all = PN_TUP0();
        PN_SIZE q;
        for (q = 0; q + 1 < n; q++) all = PN_PUSH(all, PN_TUPLE_AT(stmts, q));
        stmts = PN_PUSH(all, CALL(PN_STRN("p6_dynpop", 9), LIST(TUP2(EXPR(MSG(dynv, PN_NIL)), p6_arg(P, node, PN_TUPLE_AT(stmts, n - 1))))));
      }
    }
    p6_catchd -= has_catch;
    if (has_catch) p6_lp_out(lpc);
    if (catchn) stmts = p6_catch_wrap(P, stmts, catchn, cj);
    p6_nstates = st_save;
    p6_ntv = tv_save;
    p6_nrn = rn_save;
    p6_rnblock = rn_block;
    p6_state_base = st_base;
    if (--p6_stmts_depth == 0 && p6_nsthoist) { /* the state variables of the unit are locals of its outermost scope */
      PN all = PN_TUP0();
      PN_SIZE q;
      for (i = 0; i < p6_nsthoist; i++)
        all = PN_PUSH(all, SRC2(ASSIGN, EXPR(MSG(PN_STRN(p6_sthoist[i], strlen(p6_sthoist[i])), PN_NIL)), SRC(VALUE, PN_NIL)));
      for (q = 0; q < PN_TUPLE_LEN(stmts); q++) all = PN_PUSH(all, PN_TUPLE_AT(stmts, q));
      stmts = all;
      p6_nsthoist = 0;
    }
    return SRC(CODE, stmts);
  }
  case PVIP_NODE_STATE: {
    /* state $x: the variable; a bare `state @a` / `state %h` starts as an empty list / hash (once) */
    PVIPNode *v = node->children.nodes[0];
    int e = v->pv ? p6_state_decl(v) : -1;
    PN h;
    if (e < 0) return pvip_to_pn(P, v);
    h = PN_STRN(p6_states[e].hidden, strlen(p6_states[e].hidden));
    if (NC == 1 && (v->pv->buf[0] == '@' || v->pv->buf[0] == '%')) {
      char fb[24];
      int fl = snprintf(fb, sizeof fb, "$__si%d", p6_states[e].id);
      PN flag = PN_STRN(fb, fl);
      PN init = v->pv->buf[0] == '@' ? LIST(PN_NIL) : SRC(EXPR, PN_PUSH(PN_TUP(LIST(PN_NIL)), MSG(PN_STRN("table", 5), PN_NIL)));
      PN once = SRC(BLOCK, TUP2(SRC2(ASSIGN, EXPR(MSG(flag, PN_NIL)), SRC(VALUE, PN_NUM(1))), SRC2(ASSIGN, EXPR(MSG(h, PN_NIL)), init)));
      return SRC(CODE, TUP2(EXPR(SRC3(MSG, PN_if, LIST(PN_TUP(SRC(NOT, EXPR(MSG(flag, PN_NIL))))), once)), EXPR(MSG(h, PN_NIL))));
    }
    return EXPR(MSG(h, PN_NIL));
  }
  case PVIP_NODE_BLOCK: {
    PN stmts = PN_TUP0();
    PVIPNode *catchn = NULL;
    int i, has_catch = p6_has_catch(node);
    int cj = p6_ncj, lpc = has_catch ? p6_lp_in(P6_LP_BODY) : 0;
    p6_catchd += has_catch;
    for (i = 0; i < NC; i++) {
      if (node->children.nodes[i]->type == PVIP_NODE_CATCH) { catchn = node->children.nodes[i]; continue; }
      PN_PUSH(stmts, CHILD(i));
    }
    p6_catchd -= has_catch;
    if (has_catch) p6_lp_out(lpc);
    if (catchn) stmts = p6_catch_wrap(P, stmts, catchn, cj);
    return SRC(BLOCK, stmts);
  }
  case PVIP_NODE_LIST:
  case PVIP_NODE_ARRAY: {
    PN items = PN_TUP0();
    int i;
    if (NC == 1 && node->type == PVIP_NODE_ARRAY) { /* [1..3], [@a], [f()]: a single list is the contents, not an item */
      PVIPNode *c = node->children.nodes[0];
      if (c->type == PVIP_NODE_RANGE || c->type == PVIP_NODE_UNARY_UPTO || c->type == PVIP_NODE_SEQUENCE || c->type == PVIP_NODE_METAOP || c->type == PVIP_NODE_Z || c->type == PVIP_NODE_X
          || (c->type == PVIP_NODE_VARIABLE && c->pv && c->pv->buf[0] == '@'))
        return CALL(PN_STRN("p6l_newarray", 12), LIST(PN_TUP(CHILD(0))));
    }
    for (i = 0; i < NC; i++) {
      PVIPNode *c = node->children.nodes[i];
      if (NC > 1 && c->type == PVIP_NODE_UNARY_FLATTEN_OBJECT && c->children.size == 1) { /* (1, |@a, 9): spliced at run time */
        items = PN_PUSH(items, CALL(PN_STRN("p6_slip", 7), LIST(PN_TUP(pvip_to_pn(P, c->children.nodes[0])))));
      } else items = PN_PUSH(items, p6_arg(P, node, CHILD(i))); /* (my $x = 2, 3): the value of the assignment, no table entry */
    }
    return node->type == PVIP_NODE_ARRAY ? CALL(PN_STRN("p6_arr", 6), LIST(PN_TUP(EXPR(LIST(items))))) : LIST(items);
  }
  case PVIP_NODE_HASH: {
    /* {a => 1, b => 2}: a table made at run time from the pairs */
    PN pairs = PN_TUP0();
    int i;
    for (i = 0; i < NC; i++) PN_PUSH(pairs, CHILD(i));
    return CALL(PN_STRN("p6_hash", 7), LIST(PN_TUP(EXPR(LIST(pairs)))));
  }
  case PVIP_NODE_NOP:
    if (NC == 1 && node->children.nodes[0]->type == PVIP_NODE_FUNC && node->children.nodes[0]->children.size >= 4
        && node->children.nodes[0]->children.nodes[0]->pv && p6_nprotos < 16) { /* proto sub NAME(..) { ..; {*} } wraps the multi dispatch */
      PVIPNode *f = node->children.nodes[0];
      snprintf(p6_proto_name[p6_nprotos], sizeof p6_proto_name[0], "%.*s", (int)f->children.nodes[0]->pv->len, f->children.nodes[0]->pv->buf);
      p6_proto_body[p6_nprotos++] = f->children.nodes[3];
    }
    return SRC(MSG, PN_STRN("nop", 3));

  /* --- arithmetic (direct AST mapping) --- */
  case PVIP_NODE_ADD: return SRC2(PLUS,  CHILD(0), CHILD(1));
  case PVIP_NODE_SUB: return SRC2(MINUS, CHILD(0), CHILD(1));
  case PVIP_NODE_MUL: return SRC2(TIMES, CHILD(0), CHILD(1));
  case PVIP_NODE_DIV: return SRC2(DIV,   CHILD(0), CHILD(1));
  case PVIP_NODE_MOD: return SRC2(REM,   CHILD(0), CHILD(1));
  case PVIP_NODE_POW: return SRC2(POW,   CHILD(0), CHILD(1));

  case PVIP_NODE_UNARY_PLUS:  return p6_call(P, node, "p6_plus"); /* numify (a grammar match by its text) */
  case PVIP_NODE_UNARY_MINUS: return SRC2(MINUS, SRC(VALUE, PN_NUM(0)), CHILD(0));

  /* --- comparisons --- */
  case PVIP_NODE_EQ:  { PN a = CHILD(0); return p6_numeq(P, node, a, CHILD(1)); }
  case PVIP_NODE_NE:  { PN a = CHILD(0); return SRC(NOT, p6_numeq(P, node, a, CHILD(1))); }
  case PVIP_NODE_LT:  return SRC2(LT,  CHILD(0), CHILD(1));
  case PVIP_NODE_LE:  return SRC2(LTE, CHILD(0), CHILD(1));
  case PVIP_NODE_GT:  return SRC2(GT,  CHILD(0), CHILD(1));
  case PVIP_NODE_GE:  return SRC2(GTE, CHILD(0), CHILD(1));
  case PVIP_NODE_CMP: return CALL(PN_STRN("p6_ocmp", 7), LIST(TUP2(CHILD(0), CHILD(1))));
  case PVIP_NODE_NUM_CMP: return p6_call(P, node, "p6_ncmp");

  /* --- logic --- */
  case PVIP_NODE_LOGICAL_AND: return p6_logical(P, node, 1, 0);
  case PVIP_NODE_LOGICAL_OR:  return p6_logical(P, node, 0, 0);
  case PVIP_NODE_NOT:         return SRC(NOT, COND(0));

  /* --- bitwise --- */
  case PVIP_NODE_BIN_AND:               return p6_call(P, node, "p6_bwand");
  case PVIP_NODE_BIN_OR:                return p6_call(P, node, "p6_bwor");
  case PVIP_NODE_BIN_XOR:               return p6_call(P, node, "p6_bwxor");
  case PVIP_NODE_BLSHIFT:               return p6_call(P, node, "p6_shl");
  case PVIP_NODE_BRSHIFT:               return p6_call(P, node, "p6_shr");
  case PVIP_NODE_UNARY_BITWISE_NEGATION:return p6_call(P, node, "p6_bwnot");

  /* --- inplace ops (expand to assign + op) --- */
  case PVIP_NODE_INPLACE_EXPR:
    { int lt = node->children.nodes[0]->type; /* 1 or= f(): nothing to store into */
      if (lt == PVIP_NODE_INT || lt == PVIP_NODE_NUMBER || lt == PVIP_NODE_STRING || (lt == PVIP_NODE_IDENT && p6_is_typeident(node->children.nodes[0]))) return CHILD(1); }
    return p6_store(P, node, node->children.nodes[0], CHILD(1));
  case PVIP_NODE_INPLACE_ADD:    return p6_store(P, node, node->children.nodes[0],SRC2(PLUS, CHILD(0),CHILD(1)));
  case PVIP_NODE_INPLACE_SUB:    return p6_store(P, node, node->children.nodes[0],SRC2(MINUS,CHILD(0),CHILD(1)));
  case PVIP_NODE_INPLACE_MUL:    return p6_store(P, node, node->children.nodes[0],SRC2(TIMES,CHILD(0),CHILD(1)));
  case PVIP_NODE_INPLACE_DIV:    return p6_store(P, node, node->children.nodes[0],SRC2(DIV,  CHILD(0),CHILD(1)));
  case PVIP_NODE_INPLACE_POW:    return p6_store(P, node, node->children.nodes[0],SRC2(POW,  CHILD(0),CHILD(1)));
  case PVIP_NODE_INPLACE_MOD:    return p6_store(P, node, node->children.nodes[0],SRC2(REM,  CHILD(0),CHILD(1)));
  case PVIP_NODE_INPLACE_BIN_OR: return p6_store(P, node, node->children.nodes[0],p6_call(P, node, "p6_bwor"));
  case PVIP_NODE_INPLACE_BIN_AND:return p6_store(P, node, node->children.nodes[0],p6_call(P, node, "p6_bwand"));
  case PVIP_NODE_INPLACE_BIN_XOR:return p6_store(P, node, node->children.nodes[0],p6_call(P, node, "p6_bwxor"));
  case PVIP_NODE_INPLACE_BLSHIFT:return p6_store(P, node, node->children.nodes[0], p6_call(P, node, "p6_shl"));
  case PVIP_NODE_INPLACE_BRSHIFT:return p6_store(P, node, node->children.nodes[0], p6_call(P, node, "p6_shr"));

  /* --- variables --- */
  case PVIP_NODE_IDENT:
    if (node->pv && node->pv->len > 3 && node->pv->buf[node->pv->len - 2] == ':' && strchr("DU_", node->pv->buf[node->pv->len - 1]) && isalnum((unsigned char)node->pv->buf[node->pv->len - 3])) { /* Date:D as a value: the core type */
      node->pv->len -= 2;
      if (!p6_is_coretype(node)) node->pv->len += 2;
    }
    if (node->pv && p6_is_coretype(node)) return CALL(PN_STRN("p6_coretype", 11), LIST(PN_TUP(SRC(VALUE, PN_STRN(node->pv->buf, node->pv->len)))));
    if (node->pv && p6_is_setname(node) && !p6_class_find(node->pv->buf, node->pv->len)) return CALL(PN_STRN("p6_settype", 10), LIST(PN_TUP(SRC(VALUE, PN_STRN(node->pv->buf, node->pv->len)))));
    if (node->pv && p6_is_uniname(node) && !p6_class_find(node->pv->buf, node->pv->len)) return CALL(PN_STRN("p6_unitype", 10), LIST(PN_TUP(SRC(VALUE, PN_STRN(node->pv->buf, node->pv->len)))));
    if (node->pv && p6_is_bufname(node->pv->buf, node->pv->len) && !p6_class_find(node->pv->buf, node->pv->len)) /* buf8: its class */
      return CALL(PN_STRN("p6_bufclass", 11), LIST(PN_TUP(SRC(VALUE, PN_STRN(node->pv->buf, node->pv->len)))));
    if (p6_nativecall && node->pv && p6_is_ntype(node->pv->buf, node->pv->len)) /* int32, Pointer: a native type object */
      return CALL(PN_STRN("p6_ntype", 8), LIST(PN_PUSH(TUP2(SRC(VALUE, PN_STRN(node->pv->buf, node->pv->len)),
                                                             SRC(VALUE, PN_NIL)), SRC(VALUE, PN_NIL))));
    if (p6_cur_class[0] && node->pv && ((node->pv->len == 8 && !memcmp(node->pv->buf, "callsame", 8))
                                        || (node->pv->len == 8 && !memcmp(node->pv->buf, "nextsame", 8)))) {
      /* the next method of the same name with the arguments of this one */
      PN call = p6_callnext_ast(P, node, p6_own_args(P, node));
      return node->pv->buf[0] == 'n' ? CALL(PN_return, LIST(PN_TUP(call))) : call;
    }
    { size_t en = p6_en_prefix(node); /* Day::Mon */
      size_t et = en ? p6_en_type(node->pv->buf, en) - 1 : 0;
      if (en) return CALL(PN_STRN("p6_enumat", 9), LIST(TUP2(EXPR(MSG(PN_STRN(node->pv->buf + et, en - et), PN_NIL)),
                                                             SRC(VALUE, PN_STRN(node->pv->buf + en + 2, node->pv->len - en - 2))))); }
    if (node->pv && p6_nennames && p6_en_type(node->pv->buf, node->pv->len) > 1 && !p6_class_find(node->pv->buf, node->pv->len)) {
      size_t et = p6_en_type(node->pv->buf, node->pv->len) - 1; /* Class::Day */
      return EXPR(MSG(PN_STRN(node->pv->buf + et, node->pv->len - et), PN_NIL));
    }
    if (node->pv && node->pv->len == 3 && !p6_is_subname(node)) { /* Inf, NaN: the float values */
      if (!memcmp(node->pv->buf, "Inf", 3)) return SRC(VALUE, potion_double(P, HUGE_VAL));
      if (!memcmp(node->pv->buf, "NaN", 3)) return SRC(VALUE, potion_double(P, (double)NAN));
    }
    if (p6_name_is(node, "Empty")) return CALL(PN_STRN("p6_empty", 8), LIST(PN_TUP(SRC(VALUE, PN_NIL))));
    if (p6_name_is(node, "IterationEnd")) return SRC(VALUE, PN_NIL); /* what an exhausted iterator gives */
    if (p6_is_codelex(node) || p6_is_subname(node)) /* my &t = {..}; t;  sub f {..}; say f; */
      return CALL(PN_STRN("p6_callv", 8), LIST(TUP2(EXPR(MSG(strip_sigil(P, node), PN_NIL)), EXPR(SRC(LIST, PN_TUP0())))));
    return EXPR(MSG(strip_sigil(P, node), PN_NIL));
  case PVIP_NODE_VARIABLE:
    if (node->pv && node->pv->len > 2 && strchr("$@%", node->pv->buf[0]) && node->pv->buf[1] == '^') { /* $^x is the block's $x */
      char vb[64];
      int vl = snprintf(vb, sizeof vb, "%c%.*s", node->pv->buf[0], (int)node->pv->len - 2, node->pv->buf + 2);
      return EXPR(MSG(PN_STRN(vb, vl), PN_NIL));
    }
    if (node->pv && node->pv->len > 9 && !memcmp(node->pv->buf, "&infix:<", 8) && node->pv->buf[node->pv->len - 1] == '>')
      /* &infix:<+>: a user operator sub if there is one, else the builtin op as a closure */
      return CALL(PN_STRN("p6_funcref", 10), LIST(TUP2(EXPR(MSG(strip_sigil(P, node), PN_NIL)),
                                                       p6_op_proto(P, node, node->pv->buf + 8, node->pv->len - 9))));
    if (node->pv && node->pv->len > 1 && node->pv->buf[0] == '$' && node->pv->buf[1] >= '0' && node->pv->buf[1] <= '9')
      /* $0, $1: the groups of the last regex match */
      return CALL(PN_STRN("p6_capture", 10), LIST(PN_TUP(SRC(VALUE, PN_NUM(strtol(node->pv->buf + 1, NULL, 10))))));
    return EXPR(MSG(strip_sigil(P, node), PN_NIL));

  case PVIP_NODE_MY: {
    /* grammar: PVIP_node_new_children2(MY, MAYBE(type), variable)
     * children[0] = optional type (NOP if absent), children[1] = variable
     * For list form "my ($a,$b)": children[0] = variable list (NC==1) */
    PVIPNode *var_node = (NC >= 2) ? node->children.nodes[1]
                                   : node->children.nodes[0];
    p6_rn_declare(var_node);
    p6_item_note(var_node, 1);
    if (var_node->type != PVIP_NODE_LIST && PVIP_node_category(var_node->type) != PVIP_CATEGORY_STRING)
      return pvip_to_pn(P, var_node); /* my sub f {..}, my (Int $x, ..) forms: translate the declaration itself */
    if (var_node->type == PVIP_NODE_LIST) {
      /* my ($a, $b, ...): emit an AST_LIST of declared-var exprs; the
       * enclosing LIST_ASSIGNMENT (if any) destructures it positionally. */
      PN items = PN_TUP0();
      int i;
      for (i = 0; i < var_node->children.size; i++)
        PN_PUSH(items, EXPR(MSG(strip_sigil(P, var_node->children.nodes[i]), PN_NIL)));
      return LIST(items);
    }
    PN name = strip_sigil(P, var_node);
    p6_codelex_note(var_node);
    if ((node->line_number & PVIP_IS_RW) && var_node->pv && var_node->pv->len > 1 && (var_node->pv->buf[0] == '@' || var_node->pv->buf[0] == '%')) /* f(my @a): an empty array, not undef */
      return EXPR(SRC2(ASSIGN, EXPR(MSG(name, PN_NIL)), var_node->pv->buf[0] == '@' ? LIST(PN_NIL) : SRC(EXPR, PN_PUSH(PN_TUP(LIST(PN_NIL)), MSG(PN_STRN("table", 5), PN_NIL)))));
    return EXPR(MSG(name, PN_NIL));
  }
  case PVIP_NODE_LIST_ASSIGNMENT: {
    if (node->children.nodes[0]->type == PVIP_NODE_OUR && node->children.nodes[0]->children.size == 1) node->children.nodes[0] = node->children.nodes[0]->children.nodes[0];
    /* destructuring: my ($a,$b,...) = EXPR  or  ($a,$b,...) = EXPR
     * No multi-target assign in the underlying VM: stash EXPR in a temp
     * and bind each var positionally via p6_atpos. */
    PVIPNode *lhs = node->children.nodes[0];
    PVIPNode *vars = NULL;
    { PVIPNode *in = lhs->type == PVIP_NODE_LIST && lhs->children.size == 1 ? lhs->children.nodes[0] : lhs;
      if (in->type == PVIP_NODE_LIST_ASSIGNMENT && in->children.nodes[0]->type != PVIP_NODE_MY) { /* ($c = 3) = 4: both are stored, in turn */
        PN first = p6_arg(P, node, pvip_to_pn(P, in));
        PVIPNode *keep = node->children.nodes[0];
        PN second;
        node->children.nodes[0] = in->children.nodes[0];
        second = p6_arg(P, node, pvip_to_pn(P, node));
        node->children.nodes[0] = keep;
        return CALL(PN_STRN("p6_second", 9), LIST(TUP2(first, second)));
      } }
    if (lhs->type == PVIP_NODE_MY) p6_rn_declare(lhs->children.nodes[lhs->children.size - 1]);
    if (lhs->type == PVIP_NODE_STATE && lhs->children.size == 1 && lhs->children.nodes[0]->pv) {
      /* state $x = INIT: assigned once, when the declaration is reached the first time */
      PVIPNode *v = lhs->children.nodes[0];
      int e = p6_state_decl(v);
      p6_rn_push(v, 0);
      if (e >= 0) {
        char fb[24];
        int fl = snprintf(fb, sizeof fb, "$__si%d", p6_states[e].id);
        PN flag = PN_STRN(fb, fl), h = PN_STRN(p6_states[e].hidden, strlen(p6_states[e].hidden));
        PN rhs = CHILD(1), once;
        if (v->pv->buf[0] == '%') rhs = CALL(PN_STRN("p6_tohash", 9), LIST(PN_TUP(rhs)));
        else if (v->pv->buf[0] == '@') rhs = CALL(PN_STRN("p6_aslist", 9), LIST(PN_TUP(rhs)));
        once = SRC(BLOCK, TUP2(SRC2(ASSIGN, EXPR(MSG(flag, PN_NIL)), SRC(VALUE, PN_NUM(1))), SRC2(ASSIGN, EXPR(MSG(h, PN_NIL)), rhs)));
        return SRC(CODE, TUP2(EXPR(SRC3(MSG, PN_if, LIST(PN_TUP(SRC(NOT, EXPR(MSG(flag, PN_NIL))))), once)), EXPR(MSG(h, PN_NIL))));
      }
    }
    if (lhs->type == PVIP_NODE_MY)
      vars = (lhs->children.size >= 2) ? lhs->children.nodes[1] : lhs->children.nodes[0];
    else if (lhs->type == PVIP_NODE_LIST)
      vars = lhs;
    if (vars && vars->type == PVIP_NODE_LIST) {
      static int tmpctr = 0;
      char tmpname[32];
      int n = snprintf(tmpname, sizeof(tmpname), "__p6_destr_%d", tmpctr++);
      PN tmp = PN_STRN(tmpname, n);
      PN stmts = PN_TUP(SRC2(ASSIGN, EXPR(MSG(tmp, PN_NIL)), CHILD(1)));
      int i, pos = 0;
      for (i = 0; i < vars->children.size; i++) {
        PN nm;
        PVIPNode *vn = vars->children.nodes[i];
        if (vn->type == PVIP_NODE_VARGS && vn->children.size >= 1) vn = vn->children.nodes[0]; /* *@rest */
        if (vn->type == PVIP_NODE_MY && vn->children.size) vn = vn->children.nodes[vn->children.size - 1];
        if (vn->type == PVIP_NODE_ATPOS || vn->type == PVIP_NODE_ATKEY || vn->type == PVIP_NODE_METHODCALL) { /* ($x, @a[1, 2], %h<k>) = LIST */
          int w = vn->children.size == 2 && vn->type != PVIP_NODE_METHODCALL ? p6_slice_width(vn->children.nodes[1]) : 1;
          PN at = SRC(VALUE, PN_NUM(pos)), tv = EXPR(MSG(tmp, PN_NIL));
          if (vn->type == PVIP_NODE_METHODCALL && !p6_is_accessor(vn)) { pos++; continue; }
          PN_PUSH(stmts, p6_store(P, node, vn, w < 0 ? CALL(PN_STRN("p6_rest", 7), LIST(TUP2(tv, at))) : w == 1 ? CALL(PN_STRN("p6_atpos", 8), LIST(TUP2(tv, at)))
                                                 : CALL(PN_STRN("p6_part", 7), LIST(PN_PUSH(TUP2(tv, at), SRC(VALUE, PN_NUM(w)))))));
          pos = w < 0 ? 1 << 30 : pos + w;
          continue;
        }
        if (PVIP_node_category(vn->type) != PVIP_CATEGORY_STRING) { pos++; continue; }
        if (lhs->type == PVIP_NODE_MY) p6_item_note(vn, 1);
        nm = strip_sigil(P, vn);
        /* my ($a, @b) = LIST: an array takes the rest */
        PN idxcall = vn->type == PVIP_NODE_VARIABLE && vn->pv->len > 1 && (vn->pv->buf[0] == '@' || vn->pv->buf[0] == '%')
                       ? CALL(vn->pv->buf[0] == '%' ? PN_STRN("p6_resthash", 11) : PN_STRN("p6_rest", 7), LIST(TUP2(EXPR(MSG(tmp, PN_NIL)), SRC(VALUE, PN_NUM(pos)))))
                       : CALL(PN_STRN("p6_atpos", 8), LIST(TUP2(EXPR(MSG(tmp, PN_NIL)), SRC(VALUE, PN_NUM(pos)))));
        pos = vn->type == PVIP_NODE_VARIABLE && vn->pv->len > 1 && vn->pv->buf[0] != '$' ? 1 << 30 : pos + 1; /* an array takes the rest */
        PN_PUSH(stmts, p6_decl(lhs, SRC2(ASSIGN, EXPR(MSG(nm, PN_NIL)), idxcall)));
      }
      return SRC(CODE, stmts);
    }
    if (lhs->type == PVIP_NODE_METHODCALL && p6_is_accessor(lhs)) return p6_setattr_call(P, node, lhs, CHILD(1));
    if (p6_is_multi(lhs)) return p6_store(P, node, lhs, p6_arg(P, node, CHILD(1)));
    if (lhs->type == PVIP_NODE_ATPOS && lhs->children.size == 2) {
      if (p6_slice_node(lhs->children.nodes[1])) return p6_store(P, node, lhs, p6_arg(P, node, CHILD(1)));
      /* @a[i] = v: put grows the array up to i */
      PN args = PN_TUP(pvip_to_pn(P, lhs->children.nodes[1]));
      PN_PUSH(args, CHILD(1));
      return pvip_send(P, node, pvip_to_pn(P, lhs->children.nodes[0]), PN_STRN("put", 3), args);
    }
    if (lhs->type == PVIP_NODE_ATKEY && lhs->children.size == 2) {
      /* %h<k> = v / %h{k} = v */
      PN args = PN_TUP(pvip_to_pn(P, lhs->children.nodes[0]));
      PN_PUSH(args, p6_atkeys(P, lhs));
      PN_PUSH(args, CHILD(1));
      return CALL(PN_STRN("p6_putkey", 9), LIST(args));
    }
    { /* %h = LIST: a real table; @a = EXPR: a one-element list when EXPR is not */
      PVIPNode *hv = lhs->type == PVIP_NODE_MY ? (lhs->children.size >= 2 ? lhs->children.nodes[1] : lhs->children.nodes[0]) : lhs;
      if (hv->type == PVIP_NODE_VARIABLE && hv->pv && hv->pv->len > 1) {
        if (hv->pv->buf[0] == '%')
          return p6_decl(lhs, SRC2(ASSIGN, CHILD(0), CALL(PN_STRN("p6_hashasg", 10), LIST(PN_TUP(p6_arg(P, node, CHILD(1)))))));
        if (hv->pv->buf[0] == '@' && p6_is_item(node->children.nodes[1])) /* @a = $x: one element */
          return p6_decl(lhs, SRC2(ASSIGN, CHILD(0), CALL(PN_STRN("p6_aslist", 9), LIST(PN_TUP(CALL(PN_STRN("p6_item1", 8), LIST(PN_TUP(p6_arg(P, node, CHILD(1))))))))));
        if (hv->pv->buf[0] == '@')
          /* p5aslist: a tuple passes through, a scalar becomes a one-element list
           * (Raku: @a = $x / @a = 42 / @a = f() all give one element for a scalar) */
          return p6_decl(lhs, SRC2(ASSIGN, CHILD(0), CALL(PN_STRN("p6_aslist", 9), LIST(PN_TUP(p6_arg(P, node, CHILD(1)))))));
      }
    }
    { PVIPNode *tv = lhs->type == PVIP_NODE_MY ? (lhs->children.size >= 2 ? lhs->children.nodes[1] : lhs->children.nodes[0]) : lhs;
      PN l = CHILD(0), rv = CHILD(1);
      if (lhs->type == PVIP_NODE_MY && lhs->children.size >= 2) p6_tv_note(lhs->children.nodes[0], tv);
      if (lhs->type == PVIP_NODE_MY) p6_item_note(tv, 1);
      return p6_decl(lhs, SRC2(ASSIGN, l, p6_tv_check(P, node, tv, node->children.nodes[1], rv))); }
  }

  /* --- inc/dec --- */
  /* AST_INC only knows plain locals: $x++ is $x = $x + 1, the value of a postfix form is the old one */
  case PVIP_NODE_PREINC: case PVIP_NODE_PREDEC: case PVIP_NODE_POSTINC: case PVIP_NODE_POSTDEC: {
    int up = node->type == PVIP_NODE_PREINC || node->type == PVIP_NODE_POSTINC;
    PN st;
    if (p6_isnumv(node->children.nodes[0])) { /* the value of the postfix form is the old one: the new one less 1 */
      PN one = SRC(VALUE, PN_NUM(1));
      st = p6_store(P, node, node->children.nodes[0], up ? SRC2(PLUS, CHILD(0), one) : SRC2(MINUS, CHILD(0), one));
      if (node->type == PVIP_NODE_PREINC || node->type == PVIP_NODE_PREDEC) return st;
      return up ? SRC2(MINUS, st, SRC(VALUE, PN_NUM(1))) : SRC2(PLUS, st, SRC(VALUE, PN_NUM(1)));
    }
    st = p6_store(P, node, node->children.nodes[0], p6_call(P, node, up ? "p6_succ" : "p6_pred"));
    if (node->type == PVIP_NODE_PREINC || node->type == PVIP_NODE_PREDEC) return st;
    return CALL(PN_STRN("p6_wasval", 9), LIST(TUP2(CHILD(0), p6_arg(P, node, st))));
  }

  /* --- functions / closures --- */
  case PVIP_NODE_PARAMS: {
    PN params = PN_TUP0();
    int i, nnamed = 0;
    for (i = 0; i < NC; i++) {
      PVIPNode *pn = node->children.nodes[i];
      PN name = CHILD(i);
      int named = 0;
      params = PN_PUSH(params, name);
      if (pn->type == PVIP_NODE_PARAM) p6_pvar(pn, &named);
      if (pn->type == PVIP_NODE_PARAM && pn->children.size >= 2) p6_tv_note(pn->children.nodes[0], pn->children.nodes[1]);
      if (pn->type == PVIP_NODE_PARAM && p6_param_slurpy_hash(pn)) named = 1;
      if (named) nnamed++;
      if (named || p6_param_optagg(pn) || (pn->type == PVIP_NODE_PARAM && pn->children.size >= 3 && pn->children.nodes[2]->type != PVIP_NODE_NOP)) {
        /* $b = 5: an optional parameter, the default is set by the prologue (p6_with_defaults) */
        params = PN_PUSH(params, PN_NUM(':')); params = PN_PUSH(params, PN_P5NOARG);
        P->p5args = 1;
        if (pn->type == PVIP_NODE_PARAM && p6_param_slurpy_hash(pn) && !p6_has_slurpy_pos(node)) { /* *%rest: slots for more named arguments */
          int k, h = p6_slurpy_hidden(node);
          for (k = 1; k <= h; k++) {
            char b[16];
            int bl = snprintf(b, sizeof b, "$__hv%d", k);
            params = PN_PUSH(params, PN_STRN(b, bl)); params = PN_PUSH(params, PN_NUM(':')); params = PN_PUSH(params, PN_P5NOARG);
          }
        }
      } else if (pn->type == PVIP_NODE_PARAM && p6_param_slurpy_pos(pn)) {
        /* *@rest: its own slot and the hidden ones take the rest of the arguments, the prologue collects them */
        int k, h = p6_slurpy_hidden(node);
        params = PN_PUSH(params, PN_NUM(':')); params = PN_PUSH(params, PN_P5NOARG);
        for (k = 1; k <= h; k++) {
          char b[16];
          int bl = snprintf(b, sizeof b, "$__sv%d", k);
          params = PN_PUSH(params, PN_STRN(b, bl)); params = PN_PUSH(params, PN_NUM(':')); params = PN_PUSH(params, PN_P5NOARG);
        }
        P->p5args = 1;
      }
    }
    if (nnamed) { /* the slot that collects a named argument too many */
      PN_PUSH(params, PN_STRN("$__nt", 5)); params = PN_PUSH(params, PN_NUM(':')); params = PN_PUSH(params, PN_P5NOARG);
    }
    return LIST(params);
  }
  case PVIP_NODE_ARGS: {
    PN args = PN_TUP0();
    int i;
    for (i = 0; i < NC; i++) PN_PUSH(args, p6_arg(P, node, CHILD(i)));
    return LIST(args);
  }
  case PVIP_NODE_MACRO: {
    PN name = PN_STRN(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len);
    PN params = pvip_params(P, node->children.nodes[1]);
    PN body = CHILD(2);
    PN cl = p2_eval(P, SRC(BLOCK, PN_TUP(EXPR(SRC2(PROTO, params, body)))));
    if (!p6_macros) { p6_macros = PN_TUP0(); potion_gc_root(P, &p6_macros); }
    p6_macros = PN_PUSH(PN_PUSH(p6_macros, name), cl);
    return EXPR(SRC(VALUE, PN_NIL));
  }
  case PVIP_NODE_UNQUOTE:
    /* a hole of the enclosing quasi, the value is computed when the macro runs */
    return potion_source(P, AST_MSG, PN_STR("p6unquote"), PN_NIL, SRC(BLOCK, PN_TUP(CHILD(0))), LN, PN_NIL);
  case PVIP_NODE_QUASI: {
    PN blk = CHILD(0), holes = PN_TUP0(), items;
    PN_SIZE i;
    int pos = 0;
    p6_quasi_walk(P, blk, &holes, PN_NIL, &pos);
    items = PN_TUP(SRC(VALUE, blk));
    for (i = 0; i < PN_TUPLE_LEN(holes); i++) {
      PN hs = PN_S(PN_TUPLE_AT(holes, i), 0);
      items = PN_PUSH(items, PN_IS_TUPLE(hs) && PN_TUPLE_LEN(hs) ? PN_TUPLE_AT(hs, 0) : SRC(VALUE, PN_NIL));
    }
    return EXPR(SRC(LIST, items));
  }
  case PVIP_NODE_FUNC: {
    if (p6_dynscope) { /* a routine of its own */
      int s = p6_dynscope;
      PN f;
      p6_dynscope = 0;
      f = pvip_to_pn(P, node);
      p6_dynscope = s;
      return f;
    }
    if (NC >= 4) p6_tailif(node->children.nodes[3]);
    if (NC > 1) p6_item_params(node->children.nodes[1], 1);
    /* grammar: children4(FUNC, name, params, export_or_NOP, body) [+ return type, trait list] */
    if (NC >= 4 && PVIP_node_category(node->children.nodes[0]->type) != PVIP_CATEGORY_STRING) /* anonymous: sub (..) { .. } */
      return EXPR(SRC2(PROTO, pvip_params(P, node->children.nodes[1]), p6_with_wheres(P, node->children.nodes[1], p6_with_defaults(P, node->children.nodes[1], CHILD(3)))));
    { PVIPNode *nat = p6_func_trait(node, "native");
      if (nat) return p6_native_sub(P, node, nat); }
    PN name   = PN_STRN(node->children.nodes[0]->pv->buf,
                        node->children.nodes[0]->pv->len);
    int tv_save = p6_ntv;
    PN params = pvip_params(P, node->children.nodes[1]);
    PN body   = p6_with_wheres(P, node->children.nodes[1], p6_with_defaults(P, node->children.nodes[1], CHILD(3)));
    p6_ntv = tv_save;
    return SRC2(ASSIGN, EXPR(MSG(name, PN_NIL)), EXPR(SRC2(PROTO, params, body)));
  }
  case PVIP_NODE_LAMBDA: {
    p6_tailif(node->children.nodes[NC > 1 ? 1 : 0]);
    /* { $_ * 2 }: a block without a signature that uses the topic takes it as its argument */
    PN phs = PN_TUP0();
    PN params;
    int tv_save = p6_ntv;
    if (NC > 1) p6_item_params(node->children.nodes[0], 0);
    if (NC == 1) p6_placeholders(node->children.nodes[0], &phs, P);
    params = NC > 1 ? pvip_params(P, node->children.nodes[0])
           : PN_TUPLE_LEN(phs) ? LIST(phs)
           : !(node->line_number & PVIP_OUTER_TOPIC) && p6_mentions_topic(node->children.nodes[0]) ? LIST(PN_TUP(PN_STRN("$_", 2))) : LIST(PN_NIL);
    PN body   = p6_with_defaults(P, NC > 1 ? node->children.nodes[0] : NULL, NC > 1 ? CHILD(1) : CHILD(0));
    if (!(p6_is_src(body) && PN_PART(body) == AST_BLOCK)) body = SRC(BLOCK, PN_TUP(body)); /* { a => 1; }: the body is one expression */
    if (NC > 1) body = p6_with_wheres(P, node->children.nodes[0], body);
    p6_ntv = tv_save;
    return SRC2(PROTO, params, body);
  }
  case PVIP_NODE_FUNCALL: {
    PVIPNode *fn = node->children.nodes[0];
    if (NC > 1 && !p6_name_is(fn, "p6_but") /* my @a does R: the node is the target of the store too */ && PVIP_node_category(node->children.nodes[1]->type) == PVIP_CATEGORY_CHILDREN) {
      int mi;
      for (mi = 0; mi < (int)node->children.nodes[1]->children.size; mi++)
        if (node->children.nodes[1]->children.nodes[mi]->type == PVIP_NODE_MY) node->children.nodes[1]->children.nodes[mi]->line_number |= PVIP_IS_RW;
    }
    if (PVIP_node_category(fn->type) != PVIP_CATEGORY_STRING /* a call of an expression: $f(..), (..)(..), &f(..) */
        || (fn->type == PVIP_NODE_VARIABLE && fn->pv && fn->pv->len > 1 && (fn->pv->buf[0] == '&' || (fn->pv->buf[0] == '$' && NC > 1 && node->children.nodes[1]->children.size == 0))) || fn->type == PVIP_NODE_QTEXT
        || (fn->type == PVIP_NODE_ATTRIBUTE_VARIABLE && fn->pv && fn->pv->buf[0] == '&')
        || (fn->type == PVIP_NODE_IDENT && fn->pv && fn->pv->len > 8 && !memcmp(fn->pv->buf, "infix:<", 7))) {
      PN cargs = PN_TUP0();
      PVIPNode *can = NC > 1 ? node->children.nodes[1] : NULL;
      int ci;
      for (ci = 0; can && ci < (int)can->children.size; ci++) cargs = PN_PUSH(cargs, pvip_to_pn(P, can->children.nodes[ci]));
      if (fn->type == PVIP_NODE_IDENT) /* infix:<+>(a, b): a user operator sub, else the builtin one */
        return CALL(PN_STRN("p6_callv", 8), LIST(TUP2(CALL(PN_STRN("p6_funcref", 10), LIST(TUP2(EXPR(MSG(PN_STRN(fn->pv->buf, fn->pv->len), PN_NIL)),
                    p6_op_proto(P, node, fn->pv->buf + 7, fn->pv->len - 8)))), EXPR(SRC(LIST, cargs)))));
      if (PN_TUPLE_LEN(cargs) == 0) /* a bare block { .. $_ .. } called without argument sees the topic */
        return CALL(PN_STRN("p6_callv0", 9), LIST(TUP2(pvip_to_pn(P, fn), EXPR(MSG(PN_STRN("$_", 2), PN_NIL)))));
      return CALL(PN_STRN("p6_callv", 8), LIST(TUP2(pvip_to_pn(P, fn), EXPR(SRC(LIST, cargs)))));
    }
    if (p6_name_is(fn, "die") && !p6_is_subname(fn)) { /* die LIST: a string, an exception, any other value is the payload of an X::AdHoc */
      PVIPNode *an = NC > 1 ? node->children.nodes[1] : NULL;
      PN fargs = PN_TUP0();
      int k;
      for (k = 0; an && k < (int)an->children.size; k++) fargs = PN_PUSH(fargs, p6_arg(P, node, pvip_to_pn(P, an->children.nodes[k])));
      return CALL(PN_STRN("p6_dief", 7), LIST(PN_TUP(EXPR(SRC(LIST, fargs)))));
    }
    if (p6_name_is(fn, "fail") && !p6_is_subname(fn)) { /* fail LIST: the routine returns a Failure */
      PVIPNode *an = NC > 1 ? node->children.nodes[1] : NULL;
      PN fargs = PN_TUP0(), val;
      int k;
      for (k = 0; an && k < (int)an->children.size; k++) fargs = PN_PUSH(fargs, p6_arg(P, node, pvip_to_pn(P, an->children.nodes[k])));
      val = CALL(PN_STRN("p6_failure", 10), LIST(PN_TUP(EXPR(SRC(LIST, fargs)))));
      if (!p6_routd) return CALL(PN_STRN("p6_throwf", 9), LIST(PN_TUP(val)));
      return CALL(PN_return, LIST(PN_TUP(p6_catchd > 0 ? CALL(PN_STRN("p6_retbox", 9), LIST(PN_TUP(val))) : val)));
    }
    if (p6_is_subname(fn) || (fn->pv->len > 8 && memchr(fn->pv->buf, '<', fn->pv->len))) p6_named_last(NC > 1 ? node->children.nodes[1] : NULL);
    /* children[1] is an ARGS/LIST node; flatten it so we don't emit
     * a nested list(list(...)) */
    PVIPNode *argn = NC > 1 ? node->children.nodes[1] : NULL;
    int argc = argn ? argn->children.size : 0;
    { /* these call their block without an argument */
      static const char *c0[] = { "lives-ok", "dies-ok", "lives_ok", "dies_ok", "throws-like", "fails-like", "subtest", "gather", "p6_ff", NULL };
      int k, i;
      for (k = 0; argc && c0[k]; k++)
        if (p6_name_is(fn, c0[k]))
          for (i = 0; i < argc; i++)
            if (argn->children.nodes[i]->type == PVIP_NODE_LAMBDA) argn->children.nodes[i]->line_number |= PVIP_OUTER_TOPIC;
    }
    if (argc > 6 && p6_name_is(fn, "join") && !p6_is_subname(fn)) { /* join SEP, LIST: more items than the native has parameters */
      PN items = PN_TUP0();
      int k;
      for (k = 1; k < argc; k++) items = PN_PUSH(items, p6_arg(P, node, pvip_to_pn(P, argn->children.nodes[k])));
      items = TUP2(pvip_to_pn(P, argn->children.nodes[0]), EXPR(SRC(LIST, items)));
      return CALL(PN_STRN("join", 4), LIST(p6_pad(P, "join", 4, items, 0)));
    }
    if (argc == 1 && (p6_name_is(fn, "Date") || p6_name_is(fn, "DateTime")) && !p6_class_find(fn->pv->buf, fn->pv->len)) /* Date($x) */
      return CALL(PN_STRN("p6_dcoerce", 10), LIST(TUP2(SRC(VALUE, PN_NUM(fn->pv->len == 4 ? 1 : 2)), p6_arg(P, node, pvip_to_pn(P, argn->children.nodes[0])))));
    if (argc == 1 && (p6_name_is(fn, "Int") || p6_name_is(fn, "Num") || p6_name_is(fn, "Str") || p6_name_is(fn, "Bool"))
        && !p6_class_find(fn->pv->buf, fn->pv->len)) /* Int(x): the coercion method x.Int */
      return pvip_send(P, node, pvip_to_pn(P, argn->children.nodes[0]), PN_STRN(fn->pv->buf, fn->pv->len), PN_NIL);
    if (argc == 1 && p6_en_find(fn->pv->buf, fn->pv->len, 1) && !p6_is_subname(fn)) /* Day(1) */
      return CALL(PN_STRN("p6_enumco", 9), LIST(TUP2(EXPR(MSG(PN_STRN(fn->pv->buf, fn->pv->len), PN_NIL)), pvip_to_pn(P, argn->children.nodes[0]))));
    PN fname = fn->type == PVIP_NODE_VARIABLE ? strip_sigil(P, fn) : PN_STRN(fn->pv->buf, fn->pv->len);
    int i;
    if (p6_junc_used && p6_junc_word(fn->pv->buf, fn->pv->len) && fn->pv->len < 8 && !p6_class_find(fn->pv->buf, fn->pv->len)) {
      PN jargs = PN_TUP0(); /* any(1, 2): the junction of the (flattened) arguments */
      for (i = 0; i < argc; i++) jargs = PN_PUSH(jargs, pvip_to_pn(P, argn->children.nodes[i]));
      return CALL(PN_STRN("p6_junction", 11), LIST(TUP2(SRC(VALUE, PN_STRN(fn->pv->buf, fn->pv->len)), EXPR(SRC(LIST, jargs)))));
    }
    {
      PN mcl = p6_macro_find(fn->pv->buf, fn->pv->len);
      if (mcl != PN_NIL) { /* a macro call: expanded now */
        PN margs = PN_TUP0();
        for (i = 0; i < argc; i++) margs = PN_PUSH(margs, pvip_to_pn(P, argn->children.nodes[i]));
        return p6_macro_expand(P, mcl, margs);
      }
    }
    { long rw = argc ? p6_native_rw(fn->pv->buf, fn->pv->len) : 0;
      if (rw) return p6_native_rwcall(P, node, fname, argn, rw); }
    if (p6_nativecall && argc >= 1 && (p6_name_is(fn, "nativecast") || p6_name_is(fn, "nativesizeof"))
        && argn->children.nodes[0]->type == PVIP_NODE_IDENT) {
      /* nativecast(Str, $p) / nativesizeof(Point): the type is an argument, a native type object (p6_ntype) */
      char tb[160];
      size_t tl = p6_type_text(argn->children.nodes[0], tb, sizeof tb);
      PN a = PN_TUP(CALL(PN_STRN("p6_ntype", 8), LIST(PN_PUSH(TUP2(SRC(VALUE, PN_STRN(tb, tl)), SRC(VALUE, PN_NIL)),
                                                            p6_type_class(P, node, tb, tl)))));
      for (i = 1; i < argc; i++) a = PN_PUSH(a, pvip_to_pn(P, argn->children.nodes[i]));
      return CALL(fname, LIST(a));
    }
    if (fn->pv->len == 5 && !memcmp(fn->pv->buf, "first", 5) && argc >= 2) {
      /* first(MATCHER, LIST.., :end, :k): p6_first_fn spreads the slips and takes the colon pair flags */
      PN items = PN_TUP0();
      long mask = 0;
      for (i = 1; i < argc; i++) {
        PVIPNode *a = argn->children.nodes[i];
        int slip = a->type == PVIP_NODE_UNARY_FLATTEN_OBJECT;
        if (slip && i - 1 < 62) mask |= 1L << (i - 1);
        items = PN_PUSH(items, pvip_to_pn(P, slip ? a->children.nodes[0] : a));
      }
      return CALL(PN_STRN("p6_first_fn", 11), LIST(PN_PUSH(TUP2(pvip_to_pn(P, argn->children.nodes[0]), EXPR(SRC(LIST, items))),
                                                          SRC(VALUE, PN_NUM(mask)))));
    }
    if ((p6_name_is(fn, "set") || p6_name_is(fn, "bag") || p6_name_is(fn, "mix")) && !p6_is_subname(fn)) { /* set(1, 2) */
      PN items = PN_TUP0();
      for (i = 0; i < argc; i++) items = PN_PUSH(items, pvip_to_pn(P, argn->children.nodes[i]));
      return CALL(PN_STRN("p6_setnew", 9), LIST(TUP2(SRC(VALUE, p6_name_is(fn, "set") ? PN_STRN("Set", 3) : p6_name_is(fn, "bag") ? PN_STRN("Bag", 3) : PN_STRN("Mix", 3)), EXPR(SRC(LIST, items)))));
    }
    { /* f(a, |@b): a call with slips spreads them at run time (p6_slipcall) */
      long mask = 0;
      for (i = 0; i < argc && i < 62; i++)
        if (argn->children.nodes[i]->type == PVIP_NODE_UNARY_FLATTEN_OBJECT) mask |= 1L << i;
      if (mask) {
        PN items = PN_TUP0(), lobfn;
        for (i = 0; i < argc; i++) {
          PVIPNode *a = argn->children.nodes[i];
          items = PN_PUSH(items, (mask >> i) & 1 ? pvip_to_pn(P, a->children.nodes[0]) : CALL(PN_STRN("p6_slot", 7), LIST(PN_TUP(p6_arg(P, node, pvip_to_pn(P, a))))));
        }
        /* a lobby function (sprintf, a native) is found by name at run time; a sub is the local's value */
        lobfn = potion_bind(P, P->lobby, potion_str(P, PN_STR_PTR(fname)));
        return CALL(PN_STRN("p6_slipcall", 11), LIST(PN_PUSH(PN_PUSH(TUP2(SRC(VALUE, fname),
                      PN_IS_CLOSURE(lobfn) ? SRC(VALUE, PN_NIL) : EXPR(MSG(fname, PN_NIL))),
                      EXPR(SRC(LIST, items))), SRC(VALUE, PN_NUM(mask)))));
      }
    }
    if (argc && !p6_is_subname(fn) && ((fn->pv->len == 4 && !memcmp(fn->pv->buf, "lazy", 4))
                                       || (fn->pv->len == 5 && !memcmp(fn->pv->buf, "eager", 5)))) {
      /* lazy LIST / eager LIST: the list (all lists are eager here) */
      PN items = PN_TUP0();
      if (argc == 1) return p6_arg(P, node, pvip_to_pn(P, argn->children.nodes[0]));
      for (i = 0; i < argc; i++) items = PN_PUSH(items, p6_arg(P, node, pvip_to_pn(P, argn->children.nodes[i])));
      return EXPR(SRC(LIST, items));
    }
    { /* sum(1, 2, 3), sort(@a), elems((1, 2)): the function form of a list method (unless the program has a sub of the name) */
      static const char *lf[] = { "sum", "sort", "elems", "unique", "flat", "squish", "repeated", "minmax", "min", "max", "list", "pick", "roll", "zip", "cross", NULL };
      int k;
      for (k = 0; lf[k]; k++)
        if (strlen(lf[k]) == fn->pv->len && !memcmp(lf[k], fn->pv->buf, fn->pv->len) && !p6_is_subname(fn)
            && ((lf[k][0] == 'm' && argc > 1) || (lf[k][0] == 'l' && argc) || ((lf[k][0] == 'p' || lf[k][0] == 'r') && lf[k][1] != 'e' && argc > 1) || !PN_IS_CLOSURE(potion_bind(P, P->lobby, potion_str(P, lf[k]))))) {
          PN items = PN_TUP0();
          for (i = 0; i < argc; i++) items = PN_PUSH(items, p6_arg(P, node, pvip_to_pn(P, argn->children.nodes[i])));
          return CALL(PN_STRN("p6_listfn", 9), LIST(TUP2(SRC(VALUE, fname), EXPR(SRC(LIST, items)))));
        }
    }
    { PN st = p6_multi_static(P, fname, argn); if (st != PN_NIL) return st; }
    if (p6_cur_class[0] && ((fn->pv->len == 8 && !memcmp(fn->pv->buf, "callwith", 8))
                            || (fn->pv->len == 8 && !memcmp(fn->pv->buf, "nextwith", 8)))) {
      /* callwith(args): the next method of the same name with these arguments */
      PN args = PN_TUP0();
      PN call;
      for (i = 0; i < argc; i++) PN_PUSH(args, pvip_to_pn(P, argn->children.nodes[i]));
      call = p6_callnext_ast(P, node, args);
      return fn->pv->buf[0] == 'n' ? CALL(PN_return, LIST(PN_TUP(call))) : call;
    }
    /* one argument math builtins are messages on the number (libp5): sqrt(x) */
    if (argc == 1 && fn->pv->len <= 4) {
      static const char *math[] = { "sqrt", "sin", "cos", "exp", "log", "int", "hex", "oct", 0 };
      for (i = 0; math[i]; i++)
        if (strlen(math[i]) == fn->pv->len && !memcmp(math[i], fn->pv->buf, fn->pv->len))
          return pvip_send(P, node, pvip_to_pn(P, argn->children.nodes[0]), fname, PN_NIL);
    }
    /* list builtins are messages on the array: push @a, x  =>  @a.push(x); shift @a  =>  @a.shift */
    if (argc >= 1 && fn->pv->len <= 7) {
      static const char *lst[] = { "push", "unshift", "append", "prepend", "pop", "shift", "elems", 0 };
      for (i = 0; lst[i]; i++)
        if (strlen(lst[i]) == fn->pv->len && !memcmp(lst[i], fn->pv->buf, fn->pv->len)) {
          PN rest = PN_TUP0();
          int k;
          if (i >= 4 && argc != 1) break;
          for (k = 1; k < argc; k++) rest = PN_PUSH(rest, pvip_to_pn(P, argn->children.nodes[k]));
          return pvip_send(P, node, pvip_to_pn(P, argn->children.nodes[0]), fname, PN_TUPLE_LEN(rest) ? rest : PN_NIL);
        }
    }
    /* IO builtins are messages on the value, as in the p5 grammar:
     * say "x"  =>  expr ("x", msg("say")) */
    if (p6_out_used && !p6_is_subname(fn) && (p6_name_is(fn, "say") || p6_name_is(fn, "print") || p6_name_is(fn, "put") || p6_name_is(fn, "note") || p6_name_is(fn, "printf"))) { /* the program may have an $*OUT */
      PN items = PN_TUP0();
      for (i = 0; i < argc; i++) {
        PVIPNode *a = argn->children.nodes[i];
        PN v = p6_arg(P, node, pvip_to_pn(P, a));
        if ((p6_name_is(fn, "say") || p6_name_is(fn, "note")) && a->type == PVIP_NODE_VARIABLE && a->pv && a->pv->len > 1 && a->pv->buf[0] == '@') v = CALL(PN_STRN("p6_gistof", 9), LIST(TUP2(v, SRC(VALUE, PN_TRUE))));
        items = PN_PUSH(items, v);
      }
      return CALL(PN_STRN("p6_outfn", 8), LIST(TUP2(SRC(VALUE, PN_STRN(fn->pv->buf, fn->pv->len)), EXPR(SRC(LIST, items)))));
    }
    if ((fn->pv->len == 3 && !memcmp(fn->pv->buf, "put", 3)) ||
        (fn->pv->len == 5 && !memcmp(fn->pv->buf, "print", 5))) {
      /* print / put ARGS: the Str of each argument (a list: the items joined by a space), put adds a newline */
      PN stmts = PN_TUP0();
      for (i = 0; i < argc; i++) {
        PN t = PN_TUP(CALL(PN_STRN("p6_stringify", 12), LIST(PN_TUP(pvip_to_pn(P, argn->children.nodes[i])))));
        PN_PUSH(t, MSG(PN_STRN("print", 5), PN_NIL));
        PN_PUSH(stmts, SRC(EXPR, t));
      }
      if (fn->pv->len == 3) {
        PN t = PN_TUP(SRC(VALUE, PN_STRN("\n", 1)));
        PN_PUSH(t, MSG(PN_STRN("print", 5), PN_NIL));
        PN_PUSH(stmts, SRC(EXPR, t));
      }
      if (argc == 0 && fn->pv->len == 5) return PN_NIL; /* print() with no args: nop */
      return SRC(CODE, stmts);
    }
    if (fn->pv->len == 3 && !memcmp(fn->pv->buf, "say", 3)) {
      int is_say = 1;
      if (argc == 0) {
        if (!is_say) return PN_NIL;     /* print() with no args: nop */
        PN t = PN_TUP(SRC(VALUE, PN_STRN("", 0)));
        PN_PUSH(t, MSG(fname, PN_NIL)); /* say(): just the newline */
        return SRC(EXPR, t);
      }
      if (argc == 1 && is_say) {
        PVIPNode *a0 = argn->children.nodes[0];
        if (a0->type == PVIP_NODE_ARRAY || (a0->type == PVIP_NODE_VARIABLE && a0->pv && a0->pv->len > 1 && a0->pv->buf[0] == '@'))
          return CALL(PN_STRN("p6_say_arr", 10), LIST(PN_TUP(pvip_to_pn(P, a0)))); /* say @a / say [1, 2]: "[1 2]" */
        PN t = PN_TUP(pvip_to_pn(P, a0));
        PN_PUSH(t, MSG(fname, PN_NIL));
        return SRC(EXPR, t);
      }
      /* multiple args (or print): print each, say appends a newline */
      {
        PN stmts = PN_TUP0();
        for (i = 0; i < argc; i++) {
          PVIPNode *a = argn->children.nodes[i];
          PN v = pvip_to_pn(P, a), t;
          if (a->type != PVIP_NODE_STRING && a->type != PVIP_NODE_STRING_CONCAT && a->type != PVIP_NODE_INT) /* the gist of each item */
            v = CALL(PN_STRN("p6_gistof", 9), LIST(TUP2(v, SRC(VALUE, PN_BOOL(a->type == PVIP_NODE_ARRAY || (a->type == PVIP_NODE_VARIABLE && a->pv && a->pv->len > 1 && a->pv->buf[0] == '@'))))));
          t = PN_TUP(v);
          PN_PUSH(t, MSG(PN_STRN("print", 5), PN_NIL));
          PN_PUSH(stmts, SRC(EXPR, t));
        }
        if (is_say) {
          PN t = PN_TUP(SRC(VALUE, PN_STRN("", 0)));
          PN_PUSH(t, MSG(PN_STRN("say", 3), PN_NIL));
          PN_PUSH(stmts, SRC(EXPR, t));
        }
        return SRC(CODE, stmts);
      }
    }
    {
      PN args = PN_TUP0();
      int flag = 0;
      PN wrapped = p6_wrap_matcher_args(P, fn->pv->buf, fn->pv->len, argn, argc, &flag);
      if (wrapped != PN_NIL) { /* grep(MATCHER, LIST...) / map: wrap the list items */
        PN m = pvip_to_pn(P, argn->children.nodes[0]);
        if (flag) { /* grep(..., :k/:kv/:p): emit it as the list method send @l.grep(M, :k),
                     * reusing the proven EXPR(TUP2(recv, MSG)) shape. A hand-rolled
                     * (matcher, list, flag) lobby arg tuple instead clobbered an adjacent
                     * GC tuple at compile time (deterministic segfault). The flag is a
                     * p6_pair CALL node (as PVIP_NODE_PAIR translates it), never a bare
                     * runtime tuple: an AST-list element that is a runtime value
                     * mis-binds the optional named flag at call assembly. */
          PN keystr = SRC(VALUE, PN_STRN(flag == 1 ? "k" : flag == 2 ? "kv" : "p", flag == 1 ? 1 : flag == 2 ? 2 : 1));
          PN pair = CALL(PN_STRN("p6_pair", 7), LIST(TUP2(keystr, PN_TRUE)));
          PN args2 = TUP2(m, pair);
          /* the receiver must be an AST expression: a single list arg is one (a var read),
           * but several items are the bare wrapped tuple, which needs a LIST node */
          PN recv = PN_IS_TUPLE(wrapped) ? LIST(wrapped) : wrapped;
          return SRC(EXPR, TUP2(recv, MSG(PN_STRN("grep", 4), LIST(args2))));
        }
        return CALL(fname, LIST(TUP2(m, LIST(wrapped))));
      }
      for (i = 0; i < argc; i++)
        PN_PUSH(args, pvip_to_pn(P, argn->children.nodes[i]));
      args = p6_pad(P, fn->pv->buf, fn->pv->len, args, 0);
      if (!PN_TUPLE_LEN(args)) { /* Foo::f(): a global sub (our sub), called without an argument list */
        size_t q;
        for (q = 0; q + 1 < fn->pv->len; q++)
          if (fn->pv->buf[q] == ':' && fn->pv->buf[q + 1] == ':') return EXPR(MSG(fname, PN_NIL));
      }
      return CALL(fname, LIST(args));
    }
  }
  case PVIP_NODE_METHODCALL: {
    PVIPNode *mn = node->children.nodes[1];
    if (p6_wc_in && NC > 2 && PVIP_node_category(node->children.nodes[2]->type) == PVIP_CATEGORY_CHILDREN) {
      int wi;
      for (wi = 0; wi < (int)node->children.nodes[2]->children.size; wi++)
        if (p6_wc_candidate(node->children.nodes[2]->children.nodes[wi])) node->children.nodes[2]->children.nodes[wi]->line_number |= PVIP_IS_RW;
    }
    if (NC > 2 && !p6_name_is(mn, "push") && !p6_name_is(mn, "append") && !p6_name_is(mn, "unshift") && !p6_name_is(mn, "prepend")) p6_named_last(node->children.nodes[2]);
    if (p6_name_is(mn, "WHAT") && (NC < 3 || node->children.nodes[2]->type == PVIP_NODE_NOP || node->children.nodes[2]->children.size == 0))
      return CALL(PN_STRN("p6_what", 7), LIST(PN_TUP(CHILD(0)))); /* X.WHAT: the type object, printed "(Int)" */
    if (p6_name_is(mn, "new") && node->children.nodes[0]->type == PVIP_NODE_IDENT && node->children.nodes[0]->pv
        && p6_en_find(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len, 1)
        && !p6_class_find(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len)) /* dies */
      return pvip_send(P, node, CHILD(0), PN_STRN("p6_ennew", 8), PN_NIL);
    if (p6_name_is(mn, "endian") && p6_name_is(node->children.nodes[0], "Kernel")) /* Kernel.endian */
      return EXPR(MSG(PN_STRN("p6_endian", 9), LIST(PN_TUP(SRC(VALUE, PN_NIL)))));
    if (p6_out_used && (p6_name_is(mn, "say") || p6_name_is(mn, "print") || p6_name_is(mn, "put") || p6_name_is(mn, "note"))
        && (NC < 3 || node->children.nodes[2]->type == PVIP_NODE_NOP || node->children.nodes[2]->children.size == 0)) /* X.say */
      return CALL(PN_STRN("p6_outm", 7), LIST(TUP2(SRC(VALUE, PN_STRN(mn->pv->buf, mn->pv->len)), p6_arg(P, node, CHILD(0)))));
    if (p6_name_is(mn, "WHICH") && (NC < 3 || node->children.nodes[2]->type == PVIP_NODE_NOP || node->children.nodes[2]->children.size == 0))
      return CALL(PN_STRN("p6_which", 8), LIST(PN_TUP(p6_arg(P, node, CHILD(0)))));
    if (p6_name_is(mn, "defined") && (NC < 3 || node->children.nodes[2]->type == PVIP_NODE_NOP || node->children.nodes[2]->children.size == 0))
      return CALL(PN_STRN("p6_isdef", 8), LIST(PN_TUP(CHILD(0))));
    if ((p6_name_is(mn, "raku") || p6_name_is(mn, "perl"))
        && (NC < 3 || node->children.nodes[2]->type == PVIP_NODE_NOP || node->children.nodes[2]->children.size == 0)) {
      PVIPNode *r0 = node->children.nodes[0];
      if (r0->type == PVIP_NODE_ARRAY || (r0->type == PVIP_NODE_VARIABLE && r0->pv && r0->pv->len > 1 && r0->pv->buf[0] == '@'))
        return CALL(PN_STRN("p6_raku_arr", 11), LIST(PN_TUP(CHILD(0)))); /* @a.raku: "[1, 2]" */
    }
    if (p6_nativecall && p6_name_is(mn, "new") && node->children.nodes[0]->type == PVIP_NODE_ATPOS
        && p6_name_is(node->children.nodes[0]->children.nodes[0], "CArray")) {
      /* CArray[int32].new(1, 2, 3): the values as one list (a native method cannot count its optional arguments) */
      PN vals = PN_TUP0();
      PVIPNode *argn = NC > 2 ? node->children.nodes[2] : NULL;
      int i;
      for (i = 0; argn && i < (int)argn->children.size; i++) vals = PN_PUSH(vals, pvip_to_pn(P, argn->children.nodes[i]));
      return CALL(PN_STRN("p6_carray_new", 13), LIST(TUP2(CHILD(0), EXPR(SRC(LIST, vals)))));
    }
    if (NC > 2 && mn->type == PVIP_NODE_IDENT && PVIP_node_category(node->children.nodes[2]->type) == PVIP_CATEGORY_CHILDREN && !p6_name_is(mn, "new") && !p6_name_is(mn, "push")
        && !p6_name_is(mn, "append") && !p6_name_is(mn, "unshift") && !p6_name_is(mn, "prepend") && !p6_name_is(mn, "bless") && !p6_name_is(mn, "comb")
        && !p6_name_is(mn, "split") && !p6_name_is(mn, "subst") && !p6_name_is(mn, "match") && !p6_name_is(mn, "trans")) { /* $o.m(|@a, |%h): spread at run time */
      PVIPNode *an = node->children.nodes[2];
      int i, slip = 0;
      for (i = 0; i < (int)an->children.size; i++) slip |= an->children.nodes[i]->type == PVIP_NODE_UNARY_FLATTEN_OBJECT;
      if (slip) {
        PN margs = PN_TUP0();
        for (i = 0; i < (int)an->children.size; i++) margs = PN_PUSH(margs, p6_arg(P, node, pvip_to_pn(P, an->children.nodes[i])));
        return CALL(PN_STRN("p6_safecall", 11), LIST(PN_PUSH(TUP2(CHILD(0), SRC(VALUE, PN_STRN(mn->pv->buf, mn->pv->len))), EXPR(SRC(LIST, margs)))));
      }
    }
    if (p6_name_is(mn, "new")) { /* Array.new(..), Array[Int].new */
      PVIPNode *tn = node->children.nodes[0], *argn = NC > 2 ? node->children.nodes[2] : NULL;
      char tb[128] = "";
      if (tn->type == PVIP_NODE_IDENT && (p6_is_coretype(tn) || ((p6_name_is(tn, "Int") || p6_name_is(tn, "Num") || p6_name_is(tn, "Str")) && !p6_class_find(tn->pv->buf, tn->pv->len)))) snprintf(tb, sizeof tb, "%.*s", (int)tn->pv->len, tn->pv->buf);
      else if (tn->type == PVIP_NODE_ATPOS && tn->children.size == 2 && p6_is_coretype(tn->children.nodes[0])) p6_type_text(tn, tb, sizeof tb);
      if (*tb) {
        PN vals = PN_TUP0();
        int i;
        for (i = 0; argn && i < (int)argn->children.size; i++) {
          PVIPNode *c = argn->children.nodes[i];
          int fl = c->type == PVIP_NODE_UNARY_FLATTEN_OBJECT && c->children.size == 1; /* Date.new(|%args) */
          PN v = pvip_to_pn(P, fl ? c->children.nodes[0] : c);
          vals = PN_PUSH(vals, fl ? CALL(PN_STRN("p6_slip", 7), LIST(PN_TUP(v))) : p6_arg(P, node, v));
        }
        return CALL(PN_STRN("p6_corenew", 10), LIST(TUP2(SRC(VALUE, PN_STRN(tb, strlen(tb))), EXPR(SRC(LIST, vals)))));
      }
    }
    if (p6_name_is(mn, "EVAL") && (NC == 2 || node->children.nodes[2]->children.size == 0)) /* "..".EVAL */
      return CALL(PN_STRN("EVAL", 4), LIST(TUP2(p6_arg(P, node, CHILD(0)), SRC(VALUE, PN_NIL))));
    if (p6_name_is(mn, "new") && node->children.nodes[0]->type == PVIP_NODE_IDENT && (p6_is_uniname(node->children.nodes[0]) || p6_is_setname(node->children.nodes[0]))
        && !p6_class_find(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len)) { /* Uni.new(0x44, 0x307), Set.new(1, 2) */
      PN vals = PN_TUP0();
      PVIPNode *argn = NC > 2 ? node->children.nodes[2] : NULL;
      int i;
      for (i = 0; argn && i < (int)argn->children.size; i++) vals = PN_PUSH(vals, pvip_to_pn(P, argn->children.nodes[i]));
      return CALL(p6_is_setname(node->children.nodes[0]) ? PN_STRN("p6_setnew", 9) : PN_STRN("p6_uni_new", 10), LIST(TUP2(SRC(VALUE, PN_STRN(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len)),
                                                       EXPR(SRC(LIST, vals)))));
    }
    if (p6_name_is(mn, "new") && node->children.nodes[0]->type == PVIP_NODE_IDENT
        && p6_is_bufname(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len)
        && !p6_class_find(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len)) {
      /* Buf.new(1, 2, 3) / blob8.new(..): a byte buffer (lib/p6/p6native.c), the values as one list */
      PN vals = PN_TUP0();
      PVIPNode *argn = NC > 2 ? node->children.nodes[2] : NULL;
      int i;
      for (i = 0; argn && i < (int)argn->children.size; i++) vals = PN_PUSH(vals, pvip_to_pn(P, argn->children.nodes[i]));
      return CALL(PN_STRN("p6_buf_new", 10), LIST(TUP2(SRC(VALUE, PN_STRN(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len)),
                                                    EXPR(SRC(LIST, vals)))));
    }
    if (p6_name_is(mn, "new") && node->children.nodes[0]->type == PVIP_NODE_IDENT
        && (p6_name_is(node->children.nodes[0], "Map") || p6_name_is(node->children.nodes[0], "Hash"))
        && !p6_class_find(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len)) {
      /* Map.new(k => v, ..) / Map.new(k, v, ..) / Map.new(@pairs): a table (p6_tohash) */
      PN vals = PN_TUP0();
      PVIPNode *argn = NC > 2 ? node->children.nodes[2] : NULL;
      int i, n = argn ? (int)argn->children.size : 0;
      if (n == 1 && argn->children.nodes[0]->type != PVIP_NODE_PAIR)
        return CALL(PN_STRN("p6_tohash", 9), LIST(PN_TUP(pvip_to_pn(P, argn->children.nodes[0]))));
      for (i = 0; i < n; i++) vals = PN_PUSH(vals, pvip_to_pn(P, argn->children.nodes[i]));
      return CALL(PN_STRN("p6_tohash", 9), LIST(PN_TUP(EXPR(SRC(LIST, vals)))));
    }
    if (NC > 2 && node->children.nodes[2]->children.size >= 1
        && (p6_name_is(mn, "subst") || p6_name_is(mn, "match") || p6_name_is(mn, "comb") || p6_name_is(mn, "trans") || p6_name_is(mn, "splice")
            || (p6_name_is(mn, "split") && (node->children.nodes[2]->children.nodes[0]->type == PVIP_NODE_REGEXP
                                            || node->children.nodes[2]->children.nodes[0]->type == PVIP_NODE_PERL5_REGEXP)))) {
      /* $s.subst(/re/ or 'text', $repl, :g), .match, .comb, .split(/re/), .trans: the arguments as one list
       * (lib/p6/p6regex.c) */
      PN vals = PN_TUP0();
      PVIPNode *argn = node->children.nodes[2];
      int i;
      const char *fn = p6_name_is(mn, "subst") ? "p6_substm" : p6_name_is(mn, "match") ? "p6_matchm"
                     : p6_name_is(mn, "comb") ? "p6_combm" : p6_name_is(mn, "split") ? "p6_splitm"
                     : p6_name_is(mn, "splice") ? "p6_splicem" : "p6_transm";
      for (i = 0; i < (int)argn->children.size; i++) vals = PN_PUSH(vals, pvip_to_pn(P, argn->children.nodes[i]));
      return CALL(PN_STRN((char *)fn, strlen(fn)), LIST(TUP2(pvip_to_pn(P, node->children.nodes[0]), EXPR(SRC(LIST, vals)))));
    }
    if ((p6_name_is(mn, "new") || p6_name_is(mn, "today") || p6_name_is(mn, "now")) && node->children.nodes[0]->type == PVIP_NODE_IDENT) { /* a class that is a Date or DateTime */
      PVIPNode *cn = node->children.nodes[0], *argn = NC > 2 ? node->children.nodes[2] : NULL;
      p6_class_t *rec = p6_class_find(cn->pv->buf, cn->pv->len);
      if (rec && rec->ctime && !rec->has_new) {
        PN cargs = PN_TUP0(), vals = PN_TUP0();
        int i, k, n = argn ? (int)argn->children.size : 0;
        for (k = 0; k < rec->n; k++) { /* its own attributes: named arguments or the defaults */
          PVIPNode *v = NULL;
          for (i = 0; i < n; i++) {
            PVIPNode *a = argn->children.nodes[i];
            if (a->type == PVIP_NODE_PAIR && a->children.size == 2 && a->children.nodes[0]->pv && p6_name_is(a->children.nodes[0], rec->a[k].name)) v = a->children.nodes[1];
          }
          cargs = PN_PUSH(cargs, v ? pvip_to_pn(P, v) : p6_attr_default(P, node, &rec->a[k]));
        }
        for (i = 0; i < n; i++) {
          PVIPNode *a = argn->children.nodes[i];
          vals = PN_PUSH(vals, p6_arg(P, node, pvip_to_pn(P, a)));
        }
        return CALL(PN_STRN("p6d_subinit", 11), LIST(PN_PUSH(TUP2(CALL(strip_sigil(P, cn), LIST(cargs)), EXPR(SRC(LIST, vals))), SRC(VALUE, p6_name_is(mn, "new") ? PN_FALSE : PN_TRUE))));
      }
    }
    if (PVIP_node_category(mn->type) == PVIP_CATEGORY_STRING && mn->pv && mn->pv->len == 3 && !memcmp(mn->pv->buf, "new", 3)
        && node->children.nodes[0]->type == PVIP_NODE_IDENT && !p6_name_is(node->children.nodes[0], "self")
        && (p6_class_find(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len) || !(islower((unsigned char)node->children.nodes[0]->pv->buf[0]) || p6_is_term(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len)))) { /* not a sigilless variable */
      /* Foo.new(args) == Foo(args): calling a class object instantiates it */
      PVIPNode *cn = node->children.nodes[0];
      p6_class_t *rec = p6_class_find(cn->pv->buf, cn->pv->len);
      if (rec && rec->has_new && !(rec->has_new == 2 && p6_all_named(NC > 2 ? node->children.nodes[2] : NULL))) { /* a class with its own `method new`: that method, the class is the invocant */
        PN a = PN_TUP(EXPR(MSG(strip_sigil(P, cn), PN_NIL))), margs = PN_TUP0();
        PVIPNode *argn = NC > 2 ? node->children.nodes[2] : NULL;
        int i;
        for (i = 0; argn && i < (int)argn->children.size; i++) margs = PN_PUSH(margs, pvip_to_pn(P, argn->children.nodes[i]));
        PN_PUSH(a, EXPR(MSG(strip_sigil(P, cn), PN_NIL)));
        PN_PUSH(a, SRC(VALUE, PN_STRN("new", 3)));
        PN_PUSH(a, LIST(margs));
        return CALL(PN_STRN("p6_calldirect", 13), LIST(a));
      }
      PN args = PN_TUP0();
      if (NC > 2) {
        PVIPNode *argn = node->children.nodes[2];
        int i, k, haspair = 0;
        for (i = 0; i < (int)argn->children.size; i++)
          if (argn->children.nodes[i]->type == PVIP_NODE_PAIR) haspair = 1;
        if (haspair && rec) {
          /* Named arguments become a complete positional constructor call.
           * Supplying every slot avoids the x86 JIT's compile-time default
           * lookup, which cannot identify the runtime callee reliably. */
          PVIPNode *val[P6_MAXATTR] = {0};
          for (i = 0; i < (int)argn->children.size; i++) {
            PVIPNode *a = argn->children.nodes[i];
            if (a->type != PVIP_NODE_PAIR || a->children.size != 2
                || !a->children.nodes[0]->pv) goto named_fallback;
            PVIPNode *key = a->children.nodes[0];
            for (k = 0; k < rec->n; k++)
              if (strlen(rec->a[k].name) == key->pv->len
                  && !memcmp(rec->a[k].name, key->pv->buf, key->pv->len)) break;
            if (k == rec->n) goto named_fallback;
            val[k] = a->children.nodes[1];
          }
          for (k = 0; k < rec->n; k++)
            PN_PUSH(args, val[k] ? pvip_to_pn(P, val[k])
                                 : p6_attr_default(P, node, &rec->a[k]));
          return CALL(strip_sigil(P, cn), LIST(args));
        }
      named_fallback:
        args = PN_TUP0();
        for (i = 0; i < (int)argn->children.size; i++) {
          PVIPNode *a = argn->children.nodes[i];
          if (a->type == PVIP_NODE_PAIR && a->children.size == 2
              && a->children.nodes[0]->pv) {
            /* key => v becomes a named argument */
            PVIPNode *key = a->children.nodes[0];
            PN_PUSH(args, SRC2(ASSIGN, EXPR(MSG(PN_STRN(key->pv->buf, key->pv->len), PN_NIL)),
                               pvip_to_pn(P, a->children.nodes[1])));
          } else
            PN_PUSH(args, pvip_to_pn(P, a));
        }
        if (!haspair && rec) {
          int supplied = (int)PN_TUPLE_LEN(args);
          for (k = supplied; k < rec->n; k++)
            PN_PUSH(args, p6_attr_default(P, node, &rec->a[k]));
        }
      } else if (rec) {
        int k;
        for (k = 0; k < rec->n; k++)
          PN_PUSH(args, p6_attr_default(P, node, &rec->a[k]));
      }
      return CALL(strip_sigil(P, node->children.nodes[0]), LISTRAW(args)); /* key => v pairs are named arguments here */
    }
    if (PVIP_node_category(node->children.nodes[1]->type) != PVIP_CATEGORY_STRING || node->children.nodes[1]->type == PVIP_NODE_VARIABLE || node->children.nodes[1]->type == PVIP_NODE_QTEXT) { /* .$name(..), ."$x"(..) */
      PN dargs = PN_TUP0();
      int di;
      if (NC > 2) for (di = 0; di < (int)node->children.nodes[2]->children.size; di++) dargs = PN_PUSH(dargs, pvip_to_pn(P, node->children.nodes[2]->children.nodes[di]));
      return CALL(PN_STRN("p6_dynmeth", 10), LIST(PN_PUSH(TUP2(CHILD(0), CHILD(1)), EXPR(SRC(LIST, dargs)))));
    }
    PN obj    = CHILD(0);
    PN method = PN_STRN(node->children.nodes[1]->pv->buf,
                        node->children.nodes[1]->pv->len);
    PN args = PN_TUP0();
    if (NC > 2) {
      PVIPNode *argn = node->children.nodes[2];
      int i;
      if (argn->type == PVIP_NODE_ARGS || argn->type == PVIP_NODE_LIST)
        for (i = 0; i < (int)argn->children.size; i++)
          PN_PUSH(args, pvip_to_pn(P, argn->children.nodes[i]));
      else PN_PUSH(args, pvip_to_pn(P, argn));
    }
    {
      /* obj.Class::m(args) calls the method of that class, obj.SUPER::m(args) the next one
       * behind the class of the running method (p6_calldirect / p6_callnext) */
      const char *mb = node->children.nodes[1]->pv->buf; /* the pvip buffer, the GC moves PN strings */
      size_t ml = node->children.nodes[1]->pv->len, cut = 0, q;
      for (q = 0; q + 1 < ml; q++) if (mb[q] == ':' && mb[q + 1] == ':') cut = q;
      if (cut > 0) {
        PN mname = PN_STRN((char *)mb + cut + 2, ml - cut - 2);
        PN a = PN_TUP(obj);
        if (cut == 5 && !memcmp(mb, "SUPER", 5) && p6_cur_class[0]) {
          PN_PUSH(a, EXPR(MSG(PN_STRN(p6_cur_class, strlen(p6_cur_class)), PN_NIL)));
          PN_PUSH(a, SRC(VALUE, mname)); PN_PUSH(a, LIST(args));
          return CALL(PN_STRN("p6_callnext", 11), LIST(a));
        }
        PN_PUSH(a, EXPR(MSG(PN_STRN((char *)mb, cut), PN_NIL)));
        PN_PUSH(a, SRC(VALUE, mname)); PN_PUSH(a, LIST(args));
        return CALL(PN_STRN("p6_calldirect", 13), LIST(a));
      }
    }
    return pvip_send(P, node, obj, method, args);
  }
  case PVIP_NODE_IT_METHODCALL: {
    /* .method(...)  ==  $_.method(...)  (implicit topic invocant) */
    PN obj    = EXPR(MSG(PN_STRN("$_", 2), PN_NIL));
    if (p6_name_is(node->children.nodes[0], "WHAT") && NC == 1) return CALL(PN_STRN("p6_what", 7), LIST(PN_TUP(obj)));
    PN method = PN_STRN(node->children.nodes[0]->pv->buf,
                        node->children.nodes[0]->pv->len);
    PN args = PN_TUP0();
    if (NC > 1) {
      PVIPNode *argn = node->children.nodes[1];
      int i;
      for (i = 0; i < (int)argn->children.size; i++)
        PN_PUSH(args, pvip_to_pn(P, argn->children.nodes[i]));
    }
    return pvip_send(P, node, obj, method, args);
  }
  case PVIP_NODE_RETURN: {
    PN val = NC > 0 ? CHILD(0) : SRC(VALUE, PN_NIL);
    if (p6_dynscope) { /* leaves a block with dynamic variables */
      char b[24];
      int bl = snprintf(b, sizeof b, "$__dyn%d", p6_dynscope);
      val = CALL(PN_STRN("p6_dynpop", 9), LIST(TUP2(EXPR(MSG(PN_STRN(b, bl), PN_NIL)), p6_arg(P, node, val))));
    }
    if (p6_catchd > 0) /* inside a CATCH-wrapped body: leave its closure with the boxed value */
      return CALL(PN_return, LIST(PN_TUP(CALL(PN_STRN("p6_retbox", 9), LIST(PN_TUP(val))))));
    return CALL(PN_return, LIST(PN_TUP(val)));
  }

  /* --- control flow --- */
  case PVIP_NODE_IF: {
    int i, empty = (node->line_number & PVIP_IS_RW) && node->children.nodes[NC - 1]->type != PVIP_NODE_ELSE;
    PN result = SRC3(MSG, PN_if, LIST(PN_TUP(empty ? EXPR(COND(0)) : COND(0))), CHILD(1));
    if (NC == 2 && !empty) return result;
    /* if / elsif.. / else: one EXPR of the message tuple (as p5's ifstmt and the ternary), so that the else branch
     * runs and the value of the statement is the value of the branch taken */
    result = PN_TUP(result);
    for (i = 2; i < NC; i++) result = PN_PUSH(result, CHILD(i));
    if (empty) result = PN_PUSH(result, P6_ELSE_EMPTY);
    return SRC(EXPR, result);
  }
  case PVIP_NODE_ELSIF:
    return SRC3(MSG, PN_elsif, LIST(PN_TUP(COND(0))), CHILD(1));
  case PVIP_NODE_ELSE:
    return SRC3(MSG, PN_else, PN_NIL, CHILD(0));
  case PVIP_NODE_UNLESS: {
    PN result = SRC3(MSG, PN_if, LIST(PN_TUP(SRC(NOT, COND(0)))), CHILD(1));
    if (node->line_number & PVIP_IS_RW) return SRC(EXPR, PN_PUSH(PN_TUP(result), P6_ELSE_EMPTY));
    return result;
  }
  case PVIP_NODE_QTEXT: {
    PN q = p6_snippet(P, node->pv->buf, node->pv->len);
    if (q != PN_NIL) return q;
    potion_syntax_error(P, (struct PNSource *)SRC(VALUE, PN_NIL), "p6: cannot parse the string %.60s", node->pv->buf);
    return SRC(VALUE, PN_NIL);
  }
  case PVIP_NODE_LABEL: /* NAME: for .. */
    if (node->children.nodes[0]->pv->len < sizeof p6_lp_label) {
      memcpy(p6_lp_label, node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len);
      p6_lp_label[node->children.nodes[0]->pv->len] = 0;
    }
    return CHILD(1);
  case PVIP_NODE_LOOP: {
    /* loop (INIT; COND; STEP) BLOCK  =>  INIT; first = 1; while (1) { if (first) first = 0 else STEP; COND or break; BLOCK }:
     * `next` runs STEP. The body has a block of its own */
    static int ctr;
    PVIPNode *cn = node->children.nodes[1], *sn = node->children.nodes[2];
    PN body, st = PN_TUP0(), stmts = PN_TUP0(), first;
    char fb[24];
    int l, rn = p6_nrn, rb = p6_rnblock;
    snprintf(fb, sizeof fb, "__p6_first%d", ++ctr);
    first = PN_STRN(fb, strlen(fb));
    p6_rnblock = p6_nrn; /* loop (my $i = 0; ..) */
    if (node->children.nodes[0]->type != PVIP_NODE_NOP) stmts = PN_PUSH(stmts, CHILD(0));
    if (sn->type != PVIP_NODE_NOP) {
      stmts = PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(first, PN_NIL)), SRC(VALUE, PN_TRUE)));
      st = PN_PUSH(st, EXPR(SRC3(MSG, PN_if, LIST(PN_TUP(SRC(NOT, EXPR(MSG(first, PN_NIL))))), SRC(BLOCK, PN_TUP(CHILD(2))))));
      st = PN_PUSH(st, SRC2(ASSIGN, EXPR(MSG(first, PN_NIL)), SRC(VALUE, PN_FALSE)));
    }
    if (cn->type != PVIP_NODE_NOP) st = PN_PUSH(st, EXPR(SRC3(MSG, PN_if, LIST(PN_TUP(SRC(NOT, COND(1)))), SRC(BLOCK, PN_TUP(CALL(PN_break, PN_NIL))))));
    l = p6_lp_in(P6_LP_LOOP);
    body = CHILD(3);
    st = PN_PUSH(st, EXPR(MSG(PN_STRN("__redo", 6), PN_NIL)));
    st = PN_PUSH(st, body);
    stmts = PN_PUSH(stmts, EXPR(SRC3(MSG, PN_while, LIST(PN_TUP(SRC(VALUE, PN_NUM(1)))), p6_lp_mark(P, node, l, SRC(BLOCK, st)))));
    p6_lp_out(l);
    p6_nrn = rn; p6_rnblock = rb;
    return SRC(CODE, stmts);
  }
  case PVIP_NODE_WHILE:
  case PVIP_NODE_UNTIL: {
    PN c = COND(0), body, r;
    int l;
    if (node->type == PVIP_NODE_UNTIL) c = SRC(NOT, c);
    l = p6_lp_in(P6_LP_LOOP);
    body = CHILD(1);
    if (NC > 2) { /* repeat { .. } while COND: the first round without the test */
      static int ctr;
      char fb[24];
      PN first, w;
      snprintf(fb, sizeof fb, "__p6_rep%d", ++ctr);
      first = PN_STRN(fb, strlen(fb));
      body = p6_lp_mark(P, node, l, SRC(BLOCK, TUP2(SRC2(ASSIGN, EXPR(MSG(first, PN_NIL)), SRC(VALUE, PN_FALSE)), body)));
      w = SRC3(MSG, PN_while, LIST(PN_TUP(SRC2(OR, EXPR(MSG(first, PN_NIL)), c))), body);
      p6_lp_out(l);
      return SRC(CODE, TUP2(SRC2(ASSIGN, EXPR(MSG(first, PN_NIL)), SRC(VALUE, PN_TRUE)), EXPR(w)));
    }
    r = SRC3(MSG, PN_while, LIST(PN_TUP(c)), p6_lp_mark(P, node, l, body));
    p6_lp_out(l);
    return r;
  }
  case PVIP_NODE_FOR: {
    /* for SRC { BODY }  or  for SRC -> $a, $b, ... { BODY }
     * No native iterator protocol in the VM yet: desugar to an indexed
     * while-loop over the (eagerly materialized) source list, binding
     * either the implicit topic $_ or the pointy-block params. */
    PVIPNode *src_node  = node->children.nodes[0];
    PVIPNode *body_node = node->children.nodes[1];
    PVIPNode *stmts_node;
    PN varnames = PN_TUP0(), ssbind = PN_TUP0(), ssnames = PN_TUP0();
    if (body_node->type == PVIP_NODE_LAMBDA) {
      if (body_node->children.size > 1) p6_codelex_params(body_node->children.nodes[0], 0);
      PVIPNode *params_node = body_node->children.nodes[0];
      if (params_node && params_node->type == PVIP_NODE_PARAMS) {
        int i;
        for (i = 0; i < (int)params_node->children.size; i++) {
          PVIPNode *p = params_node->children.nodes[i];
          PVIPNode *vt = (p->type == PVIP_NODE_PARAM && p->children.size >= 2)
                         ? p->children.nodes[1] : NULL;
          PVIPNode *pss = p6_param_subsig(p);
          if (pss) { /* -> (:$key, :$value), -> [$a, *@b], -> $p ($x): the names of the parts, bound below */
            PN nm = p6_param_name(P, p, NULL);
            if (nm == PN_NIL) nm = PN_STRN("$_", 2);
            ssbind = p6_subsig_bind(P, node, pss, EXPR(MSG(nm, PN_NIL)), ssbind, &ssnames, 0);
            PN_PUSH(varnames, nm);
          } else if (vt && vt->type == PVIP_NODE_LIST) { /* -> ($a, $b): one item per round, unpacked */
            PN grp = PN_TUP0();
            int j;
            for (j = 0; j < (int)vt->children.size; j++) {
              PVIPNode *c = vt->children.nodes[j];
              PN_PUSH(grp, (c && PVIP_node_category(c->type) == PVIP_CATEGORY_STRING && c->pv)
                           ? p6_rawname(P, c) : PN_STRN("$_", 2));
            }
            PN_PUSH(varnames, grp);
          } else {
            PN_PUSH(varnames, (vt && PVIP_node_category(vt->type) == PVIP_CATEGORY_STRING && vt->pv)
                              ? p6_rawname(P, vt) : PN_STRN("$_", 2));
          }
        }
      }
      stmts_node = (body_node->children.size > 1) ? body_node->children.nodes[1]
                                                    : body_node->children.nodes[0];
    } else {
      stmts_node = body_node;
    }
    if (PN_TUPLE_LEN(varnames) == 0) PN_PUSH(varnames, PN_STRN("$_", 2));

    PN src, body;
    int lp;
    if (src_node->type == PVIP_NODE_METHODCALL && p6_name_is(src_node->children.nodes[1], "values") && (src_node->children.size < 3 || src_node->children.nodes[2]->type == PVIP_NODE_NOP || src_node->children.nodes[2]->children.size == 0)
        && src_node->children.nodes[0]->type == PVIP_NODE_VARIABLE && src_node->children.nodes[0]->pv && src_node->children.nodes[0]->pv->len > 1 && src_node->children.nodes[0]->pv->buf[0] == '@')
      src_node = node->children.nodes[0] = src_node->children.nodes[0]; /* for @a.values {..}: the elements of @a */
    if (src_node->type == PVIP_NODE_RANGE && src_node->children.size == 2) /* for 1..$n: an integer range is counted, not built */
      src = CALL(PN_STRN("p6_for_range", 12), LIST(TUP2(pvip_to_pn(P, src_node->children.nodes[0]), pvip_to_pn(P, src_node->children.nodes[1]))));
    else if (src_node->type == PVIP_NODE_UNARY_UPTO && src_node->children.size == 1)
      src = CALL(PN_STRN("p6_for_upto", 11), LIST(PN_TUP(pvip_to_pn(P, src_node->children.nodes[0]))));
    else if (p6_is_item(src_node) || src_node->type == PVIP_NODE_PAIR) /* for $x, for a => 1: one round, whatever $x holds */
      src = CALL(PN_STRN("p6_item1", 8), LIST(PN_TUP(pvip_to_pn(P, src_node))));
    else
      src = pvip_to_pn(P, src_node);
    if (body_node->type == PVIP_NODE_LAMBDA && body_node->children.size > 1) p6_item_params(body_node->children.nodes[0], 0);
    lp = p6_lp_in(node->line_number & PVIP_IS_WHEN ? P6_LP_GIVEN : P6_LP_LOOP);
    { int n = p6_nrn; /* the loop variables keep their names (saved and restored below) */
      if (body_node->type == PVIP_NODE_LAMBDA && body_node->children.size > 1) p6_rn_params(body_node->children.nodes[0], 0);
      body = pvip_to_pn(P, stmts_node);
      p6_nrn = n; }

    static int forctr = 0;
    char arrname[32], idxname[32];
    int an = snprintf(arrname, sizeof(arrname), "__p6_for_arr_%d", forctr);
    int in_ = snprintf(idxname, sizeof(idxname), "__p6_for_i_%d", forctr);
    forctr++;
    PN arrv = PN_STRN(arrname, an);
    PN idxv = PN_STRN(idxname, in_);
    long nvars = PN_TUPLE_LEN(varnames), k;

    PN stmts = PN_TUP(SRC2(ASSIGN, EXPR(MSG(arrv, PN_NIL)), src));
    PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(idxv, PN_NIL)), SRC(VALUE, PN_NUM(0))));

    /* the loop variables belong to the loop: the ones of the same name around it (the $_ of an outer loop) are saved
     * and restored, those of an enclosing sub are not touched (p6_local) */
    PN restore = PN_TUP0();
    for (k = 0; k < nvars; k++) {
      PN g = PN_TUPLE_AT(varnames, k);
      long j, gn = PN_IS_TUPLE(g) ? (long)PN_TUPLE_LEN(g) : 1;
      for (j = 0; j < gn; j++) {
        char sb[40];
        int sl = snprintf(sb, sizeof sb, "__p6_for_s_%d_%d_%d", forctr, (int)k, (int)j);
        PN sv = PN_STRN(sb, sl), vn = PN_IS_TUPLE(g) ? PN_TUPLE_AT(g, j) : g;
        PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(sv, PN_NIL)), EXPR(MSG(vn, PN_NIL))));
        PN ra = SRC2(ASSIGN, EXPR(MSG(vn, PN_NIL)), EXPR(MSG(sv, PN_NIL)));
        PN_SRC(ra)->a[2] = (struct PNSource *)PN_NUM(3); /* a new variable: a closure of the last round keeps its own */
        PN_PUSH(restore, ra);
      }
    }

    for (k = 0; k < (long)PN_TUPLE_LEN(ssnames); k++) {
      char sb[40];
      int sl = snprintf(sb, sizeof sb, "__p6_for_q_%d_%d", forctr, (int)k);
      PN sv = PN_STRN(sb, sl), ra;
      PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(sv, PN_NIL)), EXPR(MSG(PN_TUPLE_AT(ssnames, k), PN_NIL))));
      ra = SRC2(ASSIGN, EXPR(MSG(PN_TUPLE_AT(ssnames, k), PN_NIL)), EXPR(MSG(sv, PN_NIL)));
      PN_SRC(ra)->a[2] = (struct PNSource *)PN_NUM(3);
      PN_PUSH(restore, ra);
    }

    PN loopstmts = PN_TUP0(), after = PN_TUP0(), wbv[2] = { PN_NIL, PN_NIL };
    int mask = 0;
    { /* for @a { $_++ }: the loop variable is the element; it is stored back by the loop test */
      PVIPNode *sn = src_node;
      int scal = 0, j;
      if (sn->type == PVIP_NODE_LIST && sn->children.size == 1) sn = sn->children.nodes[0];
      if (sn->type == PVIP_NODE_METHODCALL && sn->children.size == 2 && p6_name_is(sn->children.nodes[1], "values")) sn = sn->children.nodes[0];
      if (sn->type == PVIP_NODE_LIST && sn->children.size > 1)
        for (scal = 1, j = 0; j < (int)sn->children.size; j++) if (sn->children.nodes[j]->type != PVIP_NODE_VARIABLE || sn->children.nodes[j]->pv->buf[0] != '$') scal = 0;
      if (scal || (sn->type == PVIP_NODE_VARIABLE && sn->pv->len > 1 && sn->pv->buf[0] == '@'))
        for (k = 0; k < nvars; k++) {
          PN nm = PN_TUPLE_AT(varnames, k);
          if (!PN_IS_STR(nm) || !p6_mutates(stmts_node, PN_STR_PTR(nm), PN_STR_LEN(nm))) continue;
          if (body_node->type == PVIP_NODE_LAMBDA && !(body_node->line_number & PVIP_IS_RW)) { /* -> $x is rw; the others are readonly or a copy */
            PVIPNode *ps = body_node->children.nodes[0], *p = ps && ps->type == PVIP_NODE_PARAMS && k < (long)ps->children.size ? ps->children.nodes[k] : NULL;
            if (!p || p->type != PVIP_NODE_PARAM || p->children.size < 4 || !(p->children.nodes[3]->iv & PVIP_FUNC_ATTR_IS_RW)) continue;
          }
          if (k < 2) { mask |= 1 << k; wbv[k] = EXPR(MSG(nm, PN_NIL));
            PN_PUSH(stmts, p6_local(SRC2(ASSIGN, EXPR(MSG(nm, PN_NIL)), SRC(VALUE, PN_NIL)))); /* the loop test reads it: a local from here on */
          }
        }
      if (scal && mask)
        for (j = 0; j < (int)sn->children.size; j++)
          after = PN_PUSH(after, SRC2(ASSIGN, pvip_to_pn(P, sn->children.nodes[j]), CALL(PN_STRN("p6_atpos", 8), LIST(TUP2(EXPR(MSG(arrv, PN_NIL)), SRC(VALUE, PN_NUM(j)))))));
    }
    for (k = 0; k < nvars; k++) {
      PN nm  = PN_TUPLE_AT(varnames, k);
      PN off = k == 0 ? EXPR(MSG(idxv, PN_NIL))
                       : SRC2(PLUS, EXPR(MSG(idxv, PN_NIL)), SRC(VALUE, PN_NUM(k)));
      PN idxcall = CALL(PN_STRN("p6_atpos", 8),
                         LIST(TUP2(EXPR(MSG(arrv, PN_NIL)), off)));
      if (PN_IS_TUPLE(nm)) { /* a group: bind the elements of the item */
        long j;
        for (j = 0; j < PN_TUPLE_LEN(nm); j++) {
          PN item = CALL(PN_STRN("p6_atpos", 8), LIST(TUP2(idxcall, SRC(VALUE, PN_NUM(j)))));
          PN_PUSH(loopstmts, p6_local(SRC2(ASSIGN, EXPR(MSG(PN_TUPLE_AT(nm, j), PN_NIL)), item)));
        }
      } else {
        PN_PUSH(loopstmts, p6_local(SRC2(ASSIGN, EXPR(MSG(nm, PN_NIL)), idxcall)));
      }
    }
    for (k = 0; k < (long)PN_TUPLE_LEN(ssbind); k++) PN_PUSH(loopstmts, PN_TUPLE_AT(ssbind, k));
    /* advance before the body: `next` (continue) jumps to the loop test and
     * must not skip the increment */
    PN_PUSH(loopstmts, SRC2(ASSIGN, EXPR(MSG(idxv, PN_NIL)),
                             SRC2(PLUS, EXPR(MSG(idxv, PN_NIL)), SRC(VALUE, PN_NUM(nvars)))));
    PN_PUSH(loopstmts, EXPR(MSG(PN_STRN("__redo", 6), PN_NIL)));
    PN_PUSH(loopstmts, body);
    PN loopbody = p6_lp_mark(P, node, lp, SRC(BLOCK, loopstmts));
    p6_lp_out(lp);
    PN wbcall = PN_NIL, cond = SRC2(LT, EXPR(MSG(idxv, PN_NIL)),
                   CALL(PN_STRN("p6_elems", 8), LIST(PN_TUP(EXPR(MSG(arrv, PN_NIL))))));
    if (mask) { /* p6_for_wb(list, next index, variables, mask, $x, $y): stores them, gives the number of elements */
      PN wa = TUP2(EXPR(MSG(arrv, PN_NIL)), EXPR(MSG(idxv, PN_NIL)));
      wa = PN_PUSH(wa, SRC(VALUE, PN_NUM(nvars))); wa = PN_PUSH(wa, SRC(VALUE, PN_NUM(mask)));
      wa = PN_PUSH(wa, wbv[0] != PN_NIL ? wbv[0] : SRC(VALUE, PN_NUM(0))); wa = PN_PUSH(wa, wbv[1] != PN_NIL ? wbv[1] : SRC(VALUE, PN_NUM(0)));
      wbcall = CALL(PN_STRN("p6_for_wb", 9), LIST(wa));
      cond = SRC2(LT, EXPR(MSG(idxv, PN_NIL)), wbcall);
    }
    PN_PUSH(stmts, SRC3(MSG, PN_while, LIST(PN_TUP(cond)), loopbody));
    if (mask) PN_PUSH(stmts, wbcall); /* `last` left the loop without its test */
    for (k = 0; k < (long)PN_TUPLE_LEN(after); k++) PN_PUSH(stmts, PN_TUPLE_AT(after, k));
    for (k = 0; k < (long)PN_TUPLE_LEN(restore); k++) PN_PUSH(stmts, PN_TUPLE_AT(restore, k));
    PN_PUSH(stmts, SRC(VALUE, PN_NIL)); /* the value of the statement, not the restored topic */
    return SRC(CODE, stmts);
  }
  case PVIP_NODE_LAST: {
    PN j = p6_lp_jump(P, node, PN_break);
    if (j != PN_NIL) return j;
    /* in a block called by grep/map: stop the iteration, the block gives Nil */
    return SRC(CODE, TUP2(CALL(PN_STRN("p6_last", 7), LIST(PN_NIL)), CALL(PN_return, LIST(PN_TUP(SRC(VALUE, PN_NIL))))));
  }
  case PVIP_NODE_NEXT: {
    PN j = p6_lp_jump(P, node, PN_continue);
    if (j == PN_NIL && ((node->line_number & PVIP_IS_WHEN) || (p6_nlp && p6_lp[p6_nlp - 1].kind == P6_LP_CATCH)))
      return CALL(PN_return, LIST(PN_TUP(SRC(VALUE, PN_NIL)))); /* the handler of a CATCH: handled */
    return j != PN_NIL ? j : CALL(PN_return, LIST(PN_TUP(CALL(PN_STRN("p6_empty", 8), LIST(PN_TUP(SRC(VALUE, PN_NIL))))))); /* the block gives nothing for this element */
  }

  case PVIP_NODE_GRAMMAR: {
    /* A Raku grammar is compiled immediately after its declaration, before
     * later functions can reference it. p6_grammar receives immutable rule
     * triples (kind, name, body) and returns the PNSyntax object assigned to
     * the grammar's global name. */
    { /* an enum in its body is declared in front of it (Grammar::Enum::key) */
      PVIPNode *gl = NC > 1 ? node->children.nodes[1] : NULL;
      PN enums = PN_TUP0();
      int gi, gk = 0;
      for (gi = 0; gl && gl->type == PVIP_NODE_LIST && gi < (int)gl->children.size; gi++) {
        if (gl->children.nodes[gi]->type == PVIP_NODE_ENUM) enums = PN_PUSH(enums, pvip_to_pn(P, gl->children.nodes[gi]));
        else gl->children.nodes[gk++] = gl->children.nodes[gi];
      }
      if (PN_TUPLE_LEN(enums)) {
        gl->children.size = gk;
        if (gk) enums = PN_PUSH(enums, pvip_to_pn(P, node));
        return SRC(CODE, enums);
      }
    }
    PVIPNode *name_node = node->children.nodes[0];
    PVIPNode *rules_node = node->children.nodes[1];
    PN name = PN_STRN(name_node->pv->buf, name_node->pv->len);
    PN rules = PN_TUP0();
    PN args;
    int i;
    for (i = 0; i < (int)rules_node->children.size; i++) {
      PVIPNode *rule = rules_node->children.nodes[i];
      PN triple;
      if (!rule || rule->type != PVIP_NODE_GRAMMAR_RULE ||
          rule->children.size != 3) continue;
      triple = PN_TUP(PN_STRN(rule->children.nodes[0]->pv->buf,
                              rule->children.nodes[0]->pv->len));
      PN_PUSH(triple, PN_STRN(rule->children.nodes[1]->pv->buf,
                             rule->children.nodes[1]->pv->len));
      PN_PUSH(triple, PN_STRN(rule->children.nodes[2]->pv->buf,
                             rule->children.nodes[2]->pv->len));
      PN_PUSH(rules, triple);
    }
    /* grammar B is A: the rules of A (declared earlier in this process) that B does not define come first */
    if (!p6_grammars) { p6_grammars = PN_TUP0(); potion_gc_root(P, &p6_grammars); }
    if (NC > 2 && node->children.nodes[2]->pv) {
      PN pname = PN_STRN(node->children.nodes[2]->pv->buf, node->children.nodes[2]->pv->len), merged = PN_TUP0();
      PN_SIZE k, j;
      for (k = 0; k + 1 < PN_TUPLE_LEN(p6_grammars); k += 2)
        if (PN_TUPLE_AT(p6_grammars, k) == pname || (PN_STR_LEN(PN_TUPLE_AT(p6_grammars, k)) == PN_STR_LEN(pname) &&
            !memcmp(PN_STR_PTR(PN_TUPLE_AT(p6_grammars, k)), PN_STR_PTR(pname), PN_STR_LEN(pname)))) {
          PN prules = PN_TUPLE_AT(p6_grammars, k + 1);
          for (j = 0; j < PN_TUPLE_LEN(prules); j++) {
            PN pt = PN_TUPLE_AT(prules, j), pn = PN_TUPLE_AT(pt, 1);
            int over = 0;
            PN_SIZE m;
            for (m = 0; m < PN_TUPLE_LEN(rules); m++) {
              PN rn = PN_TUPLE_AT(PN_TUPLE_AT(rules, m), 1);
              if (PN_STR_LEN(rn) == PN_STR_LEN(pn) && !memcmp(PN_STR_PTR(rn), PN_STR_PTR(pn), PN_STR_LEN(pn))) over = 1;
            }
            if (!over) PN_PUSH(merged, pt);
          }
        }
      for (k = 0; k < PN_TUPLE_LEN(rules); k++) PN_PUSH(merged, PN_TUPLE_AT(rules, k));
      rules = merged;
    }
    PN_PUSH(p6_grammars, name);
    PN_PUSH(p6_grammars, rules);
    args = PN_TUP(SRC(VALUE, name));
    PN_PUSH(args, SRC(VALUE, rules));
    return SRC2(ASSIGN, EXPR(MSG(name, PN_NIL)),
                CALL(PN_STRN("p6_grammar", 10), LIST(args)));
  }

  /* --- OOP --- */
  case PVIP_NODE_ROLE:
  case PVIP_NODE_CLASS: {
    /* grammar: children3(CLASS, MAYBE(name), MAYBE(is-does-list), body) and
     * children2(ROLE, name, body). A role is translated like a class: its
     * methods are copied into the classes that `does` it (p6_compose).
     * Potion classes: the class block is the constructor (ivars `/x = ..`),
     * methods are assigned on the class object after it: `Foo m = (): ..`.
     * So `has` statements go into the constructor body, `method`s are
     * emitted as `Foo name = proto` after the class assignment. */
    int is_role = node->type == PVIP_NODE_ROLE;
    PVIPNode *name_node = node->children.nodes[0];
    PVIPNode *isn = is_role ? (NC > 2 ? node->children.nodes[2] : NULL) : NC > 1 ? node->children.nodes[1] : NULL;
    PVIPNode *body = is_role ? (NC > 1 ? node->children.nodes[1] : NULL)
                             : (NC > 2 ? node->children.nodes[2] : NULL);
    static int anon_seq;
    char anon_b[40];
    int anon_l;
    if (name_node && PVIP_node_category(name_node->type) != PVIP_CATEGORY_STRING) name_node = NULL; /* NOP: class { .. } */
    anon_l = snprintf(anon_b, sizeof anon_b, "__p6_anon_class%d", name_node ? 0 : ++anon_seq);
    PN name = (name_node && name_node->pv)
               ? PN_STRN(name_node->pv->buf, name_node->pv->len)
               : PN_STRN(anon_b, anon_l);
    PN ctor = PN_TUP0();
    PN sig = PN_TUP0();
    p6_class_t *rec = (name_node && name_node->pv)
      ? p6_class_begin(name_node->pv->buf, name_node->pv->len) : NULL;
    PN meths = PN_TUP0(), bsubs = PN_TUP0(), enums = PN_TUP0();
    PN parent = PN_NIL;
    p6_class_t *crec = rec;
    PN lin[PN_C3_MAX];
    PVIPNode *coreparent = NULL;
    int rw_class = 0, nlin = 1, self_idx = rec ? (int)(rec - p6_classes) : -1;
    if (isn && isn->type == PVIP_NODE_LIST) {
      /* `is Base [is Other] [does Role]`: the first `is` class is the Potion
       * parent; all of them make up the C3 order, which p6_compose resolves
       * at runtime. A derived Potion class runs only its own constructor, so
       * the subclass flattens the attributes of its ancestors (base first) and
       * of its roles in front of its own: Child.new(x => 1) must set the
       * parent's ivars itself. */
      int j;
      for (j = 0; j < (int)isn->children.size; j++) {
        PVIPNode *t = isn->children.nodes[j];
        PVIPNode *id = (t->children.size > 0) ? t->children.nodes[0] : NULL;
        p6_class_t *pr;
        if (t->type == PVIP_NODE_PAIR && p6_name_is(id, "rw")) rw_class = 1;
        if (!id || !id->pv) continue;
        if ((t->type == PVIP_NODE_IS || t->type == PVIP_NODE_DOES) && (p6_is_coretype(id) || p6_name_is(id, "Any"))) { /* is Cool, does Real, is Exception */
          if (!coreparent && parent == PN_NIL && !p6_name_is(id, "Any") && !p6_name_is(id, "Mu")) { coreparent = id; if (crec) crec->ctime = p6_name_is(id, "Date") ? 1 : p6_name_is(id, "DateTime") ? 2 : 0; }
          continue;
        }
        if (t->type == PVIP_NODE_IS && !p6_is_trait(id)) {
          if (parent == PN_NIL) parent = PN_STRN(id->pv->buf, id->pv->len);
          pr = p6_class_ref(id->pv->buf, id->pv->len);
          if (rec && pr && rec->np < P6_MAXPAR) rec->parent[rec->np++] = (int)(pr - p6_classes);
        } else if (t->type == PVIP_NODE_DOES) {
          pr = p6_class_ref(id->pv->buf, id->pv->len);
          if (is_role && pr && pr == rec) {
            potion_syntax_error(P, (struct PNSource *)SRC(VALUE, PN_NIL), "p6: role %s cannot compose itself", rec->name);
            return SRC(VALUE, PN_NIL);
          }
          if (rec && pr && rec->nr < P6_MAXPAR) rec->role[rec->nr++] = (int)(pr - p6_classes);
        }
      }
    }
    if (rec) {
      int k;
      lin[0] = PN_NUM(self_idx);
      if (rec->np) {
        nlin = potion_c3_linearize(P, PN_NUM(self_idx), p6_c3_parents, NULL, lin);
        if (nlin < 0) { /* catchable by throws-like / try (the p5 eval frame hook), fatal otherwise */
          potion_syntax_error(P, (struct PNSource *)SRC(VALUE, PN_NIL), "p6: inconsistent class hierarchy, the C3 merge failed");
          return SRC(VALUE, PN_NIL);
        }
      }
      for (k = nlin - 1; k >= 1; k--) p6_inherit_attrs(P, node, rec, &p6_classes[PN_INT(lin[k])], sig, ctor);
      for (k = 0; k < rec->nr; k++) p6_inherit_attrs(P, node, rec, &p6_classes[rec->role[k]], sig, ctor);
    }
    PVIPNode *build = NULL;
    if (body && body->type == PVIP_NODE_BLOCK && body->children.size > 0
        && body->children.nodes[0]->type == PVIP_NODE_STATEMENTS) {
      PVIPNode *st = p6_flat_has(body->children.nodes[0]);
      int i;
      for (i = 0; i < (int)st->children.size; i++) {
        PVIPNode *m = st->children.nodes[i];
        if (m->type == PVIP_NODE_SUBSET || m->type == PVIP_NODE_ENUM || (m->type == PVIP_NODE_MY && m->children.size == 1 && m->children.nodes[0]->type == PVIP_NODE_ENUM)) {
          enums = PN_PUSH(enums, pvip_to_pn(P, m)); /* declared in front of the class: the constructor would do it for every object */
          continue;
        }
        if (m->type == PVIP_NODE_HAS) {
          PVIPNode *v = m->children.nodes[0];
          PVIPNode *d = m->children.size > 1 ? m->children.nodes[1] : NULL;
          if (v && v->pv) {
            /* has $.x = d  ==>  optional ctor param `x := d` (flat name, ':',
             * default triple like syntax.y's sig), body `/x = x`, so
             * Foo.new(x => v) overrides the default. Only constant defaults
             * fit a signature; others initialize the ivar unconditionally. */
            PN pn = ivar_name(P, v);
            if (v->type == PVIP_NODE_ATTRIBUTE_VARIABLE && v->pv->len > 2 && v->pv->buf[1] == '.') {
              /* `has $.x` also makes the accessor method `x`: self.x, $obj.x */
              PN acc = SRC(CODE, PN_TUP(EXPR(SRC(PATH, pn))));
              PN_PUSH(meths, SRC2(ASSIGN, SRC(EXPR, TUP2(MSG(name, PN_NIL), MSG(pn, PN_NIL))),
                                  EXPR(SRC2(PROTO, pvip_params(P, NULL), acc))));
              if ((m->line_number & PVIP_IS_RW) || rw_class || v->pv->buf[0] != '$') /* an array or hash attribute can always be assigned */
                PN_PUSH(meths, CALL(PN_STRN("p6_rwattr", 9), LIST(TUP2(EXPR(MSG(name, PN_NIL)), SRC(VALUE, pn)))));
            }
            PN dv = PN_NIL;
            int konst = 1;
            if (d && d->type != PVIP_NODE_NOP) {
              if (d->type == PVIP_NODE_INT) {
                if (d->iv >= ((int64_t)1 << 62) || d->iv < -((int64_t)1 << 62)) konst = 0;
                else dv = PN_NUM(d->iv);
              }
              else if (d->type == PVIP_NODE_STRING) dv = PN_STRN(d->pv->buf, d->pv->len);
              else konst = 0;
            }
            if (konst) {
              if (rec && rec->n < P6_MAXATTR) {
                p6_attr_t *at = &rec->a[rec->n++];
                size_t l = PN_STR_LEN(pn);
                memset(at, 0, sizeof(*at));
                memcpy(at->name, PN_STR_PTR(pn), l < sizeof(at->name) - 1 ? l : sizeof(at->name) - 1);
                if (d && d->type == PVIP_NODE_INT) { at->kind = 1; at->iv = (long)d->iv; }
                else if (d && d->type == PVIP_NODE_STRING && d->pv->len < sizeof(at->sv)) {
                  at->kind = 2; memcpy(at->sv, d->pv->buf, d->pv->len);
                  at->iv = (long)d->pv->len;
                }
              } else rec = NULL;
              PN_PUSH(sig, pn); PN_PUSH(sig, PN_NUM(':')); PN_PUSH(sig, dv);
              PN_PUSH(ctor, SRC2(ASSIGN, EXPR(SRC(PATH, pn)), EXPR(MSG(pn, PN_NIL))));
            } else {
              /* a non-constant default is computed unless the caller passes the attribute:
               * the ctor param defaults to the "no argument" sentinel */
              if (rec && rec->n < P6_MAXATTR) {
                p6_attr_t *at = &rec->a[rec->n++];
                size_t l = PN_STR_LEN(pn);
                memset(at, 0, sizeof(*at));
                memcpy(at->name, PN_STR_PTR(pn), l < sizeof(at->name) - 1 ? l : sizeof(at->name) - 1);
                at->kind = 3; at->dexpr = d;
              } else rec = NULL;
              PN_PUSH(sig, pn); PN_PUSH(sig, PN_NUM(':')); PN_PUSH(sig, PN_P5NOARG);
              PN_PUSH(ctor, p6_noarg_init(P, d, pn, d));
            }
          }
        } else if (m->type == PVIP_NODE_MULTI && m->children.size == 1 && m->children.nodes[0]->type == PVIP_NODE_METHOD
                   && m->children.nodes[0]->children.nodes[0]->pv) {
          /* multi method NAME(TYPES) { }: the candidates of the class and name are merged into one method */
          PVIPNode *mm = m->children.nodes[0];
          PN mname = PN_STRN(mm->children.nodes[0]->pv->buf, mm->children.nodes[0]->pv->len);
          int has_sig = mm->children.size > 2;
          PN mbody, key, lhs;
          p6_rn_t rnt;
          {
            char sc[64], sm[64]; PVIPNode *sp = p6_cur_params;
            memcpy(sc, p6_cur_class, sizeof sc); memcpy(sm, p6_cur_meth, sizeof sm);
            if (name_node && name_node->pv && name_node->pv->len < sizeof p6_cur_class && mm->children.nodes[0]->pv->len < sizeof p6_cur_meth) {
              memcpy(p6_cur_class, name_node->pv->buf, name_node->pv->len); p6_cur_class[name_node->pv->len] = 0;
              memcpy(p6_cur_meth, mm->children.nodes[0]->pv->buf, mm->children.nodes[0]->pv->len); p6_cur_meth[mm->children.nodes[0]->pv->len] = 0;
              p6_cur_params = has_sig ? mm->children.nodes[1] : NULL;
            }
            rnt = p6_rn_enter(has_sig ? mm->children.nodes[1] : NULL);
            p6_routd++;
            mbody = pvip_to_pn(P, mm->children.nodes[has_sig ? 2 : 1]);
            memcpy(p6_cur_class, sc, sizeof sc); memcpy(p6_cur_meth, sm, sizeof sm); p6_cur_params = sp;
          }
          if (crec && PN_STR_LEN(mname) == 3 && !memcmp(PN_STR_PTR(mname), "new", 3)) { /* multi method new: the default constructor stays for named arguments */
            PVIPNode *ps = has_sig ? mm->children.nodes[1] : NULL;
            int pk, nm = !ps || !ps->children.size;
            for (pk = 0; ps && pk < (int)ps->children.size; pk++) {
              PVIPNode *pv = ps->children.nodes[pk];
              if (pv->type == PVIP_NODE_PARAM && pv->children.size > 1 && pv->children.nodes[1]->type == PVIP_NODE_PAIR) nm = 1;
            }
            crec->has_new |= nm ? 6 : 2;
          }
          key = PN_STRCAT(PN_STR_PTR(name), "."); key = PN_STRCAT(PN_STR_PTR(key), PN_STR_PTR(mname));
          lhs = SRC(EXPR, TUP2(MSG(name, PN_NIL), MSG(mname, PN_NIL)));
          PN_PUSH(meths, SRC2(ASSIGN, lhs, p6_multi_proto(P, node, key, has_sig ? mm->children.nodes[1] : NULL, mbody)));
          p6_rn_leave(rnt);
        } else if ((m->type == PVIP_NODE_METHOD || m->type == PVIP_NODE_SUBMETHOD)
                   && m->children.nodes[0]->pv) {
          PN mname = PN_STRN(m->children.nodes[0]->pv->buf, m->children.nodes[0]->pv->len);
          if (crec && m->type == PVIP_NODE_METHOD && m->children.nodes[0]->pv->len == 3 && !memcmp(m->children.nodes[0]->pv->buf, "new", 3))
            crec->has_new = 1;
          int has_sig = m->children.size > 2;
          PN params = has_sig ? pvip_params(P, m->children.nodes[1])
                              : pvip_params(P, NULL);
          PN mbody;
          {
            const char *pc = p6_cur_class, *pm = p6_cur_meth; /* a nested class restores the outer one */
            char sc[64], sm[64]; PVIPNode *sp = p6_cur_params;
            memcpy(sc, pc, sizeof sc); memcpy(sm, pm, sizeof sm);
            if (name_node && name_node->pv && name_node->pv->len < sizeof p6_cur_class
                && m->children.nodes[0]->pv->len < sizeof p6_cur_meth) {
              memcpy(p6_cur_class, name_node->pv->buf, name_node->pv->len); p6_cur_class[name_node->pv->len] = 0;
              memcpy(p6_cur_meth, m->children.nodes[0]->pv->buf, m->children.nodes[0]->pv->len);
              p6_cur_meth[m->children.nodes[0]->pv->len] = 0;
              p6_cur_params = has_sig ? m->children.nodes[1] : NULL;
            }
            { p6_rn_t rnt = p6_rn_enter(has_sig ? m->children.nodes[1] : NULL);
              p6_routd = PN_STR_LEN(mname) == 5 && !memcmp(PN_STR_PTR(mname), "BUILD", 5) ? 0 : p6_routd + 1; /* fail in BUILD: .new fails */
              mbody = p6_with_wheres(P, has_sig ? m->children.nodes[1] : NULL, p6_with_defaults(P, has_sig ? m->children.nodes[1] : NULL, pvip_to_pn(P, m->children.nodes[has_sig ? 2 : 1])));
              p6_rn_leave(rnt); }
            memcpy(p6_cur_class, sc, sizeof sc); memcpy(p6_cur_meth, sm, sizeof sm); p6_cur_params = sp;
          }
          PN lhs = SRC(EXPR, TUP2(MSG(name, PN_NIL), MSG(mname, PN_NIL)));
          PN_PUSH(meths, SRC2(ASSIGN, lhs, EXPR(SRC2(PROTO, params, mbody))));
          if (m->type == PVIP_NODE_SUBMETHOD && m->children.nodes[0]->pv->len == 5
              && !memcmp(m->children.nodes[0]->pv->buf, "BUILD", 5)) build = m;
        } else if (m->type == PVIP_NODE_FUNC || m->type == PVIP_NODE_LIST_ASSIGNMENT
                   || ((m->type == PVIP_NODE_MY || m->type == PVIP_NODE_OUR || m->type == PVIP_NODE_MULTI)
                       && m->children.size > 0 && m->children.nodes[m->children.size - 1]->type == PVIP_NODE_FUNC)) {
          /* a sub or constant of the class body: a lexical of the enclosing scope, made after the class (a native
           * sub there may return the class), seen by the methods */
          bsubs = PN_PUSH(bsubs, pvip_to_pn(P, m));
        }
      }
    }
    if (build) {
      /* submethod BUILD(:$y): runs at the end of the ctor, on the new object; its parameters
       * that name an attribute get the ctor argument, all others undef */
      PN bargs = PN_TUP0();
      PVIPNode *bp = build->children.size > 2 ? build->children.nodes[1] : NULL;
      if (bp && bp->type == PVIP_NODE_PARAMS) {
        int j, k;
        for (j = 0; j < (int)bp->children.size; j++) {
          PVIPNode *p = bp->children.nodes[j];
          PVIPNode *vt = (p->type == PVIP_NODE_PARAM && p->children.size >= 2) ? p->children.nodes[1] : NULL;
          PN arg = SRC(VALUE, PN_NIL);
          if (vt && vt->type == PVIP_NODE_PAIR && vt->children.size >= 1) vt = p6_pair_var(vt); /* :$y */
          if (vt && (vt->type == PVIP_NODE_IDENT || vt->type == PVIP_NODE_VARIABLE
                     || vt->type == PVIP_NODE_ATTRIBUTE_VARIABLE || vt->type == PVIP_NODE_STRING)
              && vt->pv && vt->pv->len > 1)
            for (k = 0; crec && k < crec->n; k++)
              if (strlen(crec->a[k].name) == vt->pv->len - 1 && !memcmp(crec->a[k].name, vt->pv->buf + 1, vt->pv->len - 1)) {
                arg = EXPR(MSG(PN_STRN(crec->a[k].name, strlen(crec->a[k].name)), PN_NIL));
                break;
              }
          PN_PUSH(bargs, arg);
        }
      }
      PN_PUSH(ctor, pvip_send(P, build, EXPR(MSG(PN_STRN("self", 4), PN_NIL)), PN_STRN("BUILD", 5), bargs));
    }
    PVIPNode *repr = is_role ? NULL : p6_class_repr(isn);
    if (repr) { /* is repr('CStruct') / 'CPointer' / 'CUnion': the C address of an object is a hidden attribute, and the
                 * object whose memory it shares (the struct of an embedded HAS field), which must stay alive */
      PN_PUSH(ctor, SRC2(ASSIGN, EXPR(SRC(PATH, PN_STRN("__cptr", 6))), SRC(VALUE, PN_NIL)));
      PN_PUSH(ctor, SRC2(ASSIGN, EXPR(SRC(PATH, PN_STRN("__cowner", 8))), SRC(VALUE, PN_NIL)));
    }
    PN cblk = SRC(BLOCK, ctor);
    PN cls  = SRC3(MSG, PN_class, LIST(sig), cblk);
    PN stmts = PN_TUP0();
    PN_PUSH(stmts, SRC2(ASSIGN, EXPR(MSG(name, PN_NIL)),
                        parent == PN_NIL && coreparent ? SRC(EXPR, TUP2(MSG(PN_STRN("p6_coretype", 11), LIST(PN_TUP(SRC(VALUE, PN_STRN(coreparent->pv->buf, coreparent->pv->len))))), cls)) :
                        parent == PN_NIL ? EXPR(cls) : SRC(EXPR, TUP2(MSG(parent, PN_NIL), cls))));
    /* the vtable knows its name: .^name */
    PN_PUSH(stmts, CALL(PN_STRN("p6_classname", 12), LIST(TUP2(EXPR(MSG(name, PN_NIL)), SRC(VALUE, name)))));
    { int i; for (i = 0; i < (int)PN_TUPLE_LEN(bsubs); i++) PN_PUSH(stmts, PN_TUPLE_AT(bsubs, i)); }
    if (PN_TUPLE_LEN(enums)) {
      PN all = PN_TUP0();
      int i;
      for (i = 0; i < (int)PN_TUPLE_LEN(enums); i++) all = PN_PUSH(all, PN_TUPLE_AT(enums, i));
      for (i = 0; i < (int)PN_TUPLE_LEN(stmts); i++) all = PN_PUSH(all, PN_TUPLE_AT(stmts, i));
      stmts = all;
    }
    { int i; for (i = 0; i < (int)PN_TUPLE_LEN(meths); i++) PN_PUSH(stmts, PN_TUPLE_AT(meths, i)); }
    if (repr) { /* p6_repr(Class, kind, (field names), (field types), (field classes)): the C layout of the attributes */
      PN fn = PN_TUP0(), ft = PN_TUP0(), fc = PN_TUP0(), args;
      char tb[160];
      if (body && body->type == PVIP_NODE_BLOCK && body->children.size > 0 && body->children.nodes[0]->type == PVIP_NODE_STATEMENTS) {
        PVIPNode *st = body->children.nodes[0];
        int i;
        for (i = 0; i < (int)st->children.size; i++) {
          PVIPNode *m = st->children.nodes[i];
          if (m->type == PVIP_NODE_HAS && m->children.size > 0 && m->children.nodes[0]->pv) {
            size_t tl = m->children.size > 2 ? p6_type_text(m->children.nodes[2], tb, sizeof tb) : 0;
            PN tname = PN_STRN(tb, tl);
            if (m->children.size > 3 && m->children.nodes[3]->type == PVIP_NODE_INT && m->children.nodes[3]->iv) {
              /* HAS Inner $.in: "HAS:Inner"; HAS int32 @.a[3] is CArray: "HAS:int32:3" (embedded in the struct) */
              long fl = (long)m->children.nodes[3]->iv;
              char eb[200];
              int el = fl >> 1 ? snprintf(eb, sizeof eb, "HAS:%.*s:%ld", (int)tl, tb, fl >> 1) : snprintf(eb, sizeof eb, "HAS:%.*s", (int)tl, tb);
              tname = PN_STRN(eb, el);
            }
            fn = PN_PUSH(fn, SRC(VALUE, ivar_name(P, m->children.nodes[0])));
            ft = PN_PUSH(ft, SRC(VALUE, tname));
            fc = PN_PUSH(fc, p6_type_class(P, node, tb, tl));
          }
        }
      }
      args = PN_TUP(EXPR(MSG(name, PN_NIL)));
      args = PN_PUSH(args, SRC(VALUE, PN_STRN(repr->pv->buf, repr->pv->len)));
      args = PN_PUSH(args, LIST(fn));
      args = PN_PUSH(args, LIST(ft));
      args = PN_PUSH(args, LIST(fc));
      PN_PUSH(stmts, CALL(PN_STRN("p6_repr", 7), LIST(args)));
    }
    if (crec && crec->np >= 1) {
      /* the C3 order of the class, for callsame/SUPER:: of the objects of this class */
      PN mro = PN_TUP0(), args;
      int k;
      for (k = 1; k < nlin; k++)
        PN_PUSH(mro, EXPR(MSG(PN_STRN(p6_classes[PN_INT(lin[k])].name, strlen(p6_classes[PN_INT(lin[k])].name)), PN_NIL)));
      args = PN_TUP(EXPR(MSG(name, PN_NIL)));
      PN_PUSH(args, LIST(mro));
      PN_PUSH(stmts, CALL(PN_STRN("p6_mro", 6), LIST(args)));
    }
    if (crec && (crec->np > 1 || crec->nr > 0)) {
      /* Behind the first parent the Potion class chain is single. The other
       * classes of the C3 order (`is A is B`) and the composed roles (`does R`)
       * are copied into the class at runtime: p6_compose(Class, (mro...), (roles...)),
       * after the own methods, so these win. */
      PN mro = PN_TUP0(), rls = PN_TUP0(), args;
      int k;
      if (crec->np > 1)
        for (k = 1; k < nlin; k++)
          PN_PUSH(mro, EXPR(MSG(PN_STRN(p6_classes[PN_INT(lin[k])].name, strlen(p6_classes[PN_INT(lin[k])].name)), PN_NIL)));
      for (k = 0; k < crec->nr; k++)
        PN_PUSH(rls, EXPR(MSG(PN_STRN(p6_classes[crec->role[k]].name, strlen(p6_classes[crec->role[k]].name)), PN_NIL)));
      args = PN_TUP(EXPR(MSG(name, PN_NIL)));
      PN_PUSH(args, LIST(mro));
      PN_PUSH(args, LIST(rls));
      PN_PUSH(stmts, CALL(PN_STRN("p6_compose", 10), LIST(args)));
    }
    PN_PUSH(stmts, EXPR(MSG(name, PN_NIL))); /* the value of the declaration is the class: class { .. }.new, $x but role { .. } */
    return SRC(CODE, stmts);
  }
  case PVIP_NODE_METHOD: {
    /* method outside a class body: plain named sub */
    PN name   = PN_STRN(node->children.nodes[0]->pv->buf,
                        node->children.nodes[0]->pv->len);
    PN params = NC > 2 ? pvip_params(P, node->children.nodes[1]) : LIST(PN_NIL);
    PN body   = NC > 2 ? CHILD(2) : CHILD(1);
    return SRC2(ASSIGN, EXPR(MSG(name, PN_NIL)), EXPR(SRC2(PROTO, params, body)));
  }

  /* --- misc direct mappings --- */
  case PVIP_NODE_DIE:  return p6_call(P, node, "p6_die");
  case PVIP_NODE_USE:  return p6_use(P, node, 1);
  case PVIP_NODE_REDO: { PN j = p6_lp_jump(P, node, PN_redo); return j != PN_NIL ? j : SRC(VALUE, PN_NIL); }

  case PVIP_NODE_PAIR:
    if (NC == 2 && node->children.nodes[0]->type == PVIP_NODE_IDENT && node->children.nodes[0]->pv) {
      /* a => 1: a bareword key is the string "a" */
      PVIPNode *k = node->children.nodes[0];
      return CALL(PN_STRN("p6_pair", 7), LIST(TUP2(SRC(VALUE, PN_STRN(k->pv->buf, k->pv->len)), CHILD(1))));
    }
    return p6_call(P, node, "p6_pair");
  case PVIP_NODE_ATPOS:
    if (p6_nativecall && NC == 2 && node->children.nodes[0]->type == PVIP_NODE_IDENT
        && (p6_name_is(node->children.nodes[0], "CArray") || p6_name_is(node->children.nodes[0], "Pointer"))) {
      /* CArray[int32] / Pointer[Point]: the type object of a native array or pointer of that element type */
      char tb[160];
      size_t tl = p6_type_text(node->children.nodes[1], tb, sizeof tb);
      PN outer = PN_STRN(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len);
      return CALL(PN_STRN("p6_ntype", 8), LIST(PN_PUSH(TUP2(SRC(VALUE, outer), SRC(VALUE, PN_STRN(tb, tl))),
                                                     p6_type_class(P, node, tb, tl))));
    }
    if (NC == 2 && p6_is_coretype(node->children.nodes[0]) && node->children.nodes[1]->type == PVIP_NODE_IDENT) { /* Array[Int] */
      char tb[128];
      p6_type_text(node, tb, sizeof tb);
      return CALL(PN_STRN("p6_coretype", 11), LIST(PN_TUP(SRC(VALUE, PN_STRN(tb, strlen(tb))))));
    }
    if (NC == 2 && node->children.nodes[0]->type == PVIP_NODE_IDENT && (p6_name_is(node->children.nodes[0], "Buf") || p6_name_is(node->children.nodes[0], "Blob"))) {
      char tb[80], nb[96]; /* Buf[int16]: the class */
      p6_type_text(node->children.nodes[1], tb, sizeof tb);
      snprintf(nb, sizeof nb, "%s[%s]", p6_name_is(node->children.nodes[0], "Buf") ? "Buf" : "Blob", tb);
      return CALL(PN_STRN("p6_bufclass", 11), LIST(PN_TUP(SRC(VALUE, PN_STRN(nb, strlen(nb))))));
    }
    /* @a[i] reads element i (negative counts from the end, beyond: undef) */
    { PVIPNode *ix = node->children.nodes[1];
      if (ix->type == PVIP_NODE_FUNCALL && ix->children.size == 2 && p6_name_is(ix->children.nodes[0], "lazy"))
        return CALL(PN_STRN("p6_lazyidx", 10), LIST(TUP2(CHILD(0), CHILD(1)))); }
    return CALL(PN_STRN("p6_index", 8), LIST(TUP2(CHILD(0), CHILD(1))));
  case PVIP_NODE_SUBADV: return CALL(PN_STRN("p6_subadv", 9), LIST(PN_PUSH(PN_PUSH(PN_TUP(CHILD(0)), p6_atkeys(P, node)), CHILD(2))));
  case PVIP_NODE_ATKEY: {
    return CALL(PN_STRN("p6_atkey", 8), LIST(TUP2(CHILD(0), p6_atkeys(P, node))));
  }
  case PVIP_NODE_CONDITIONAL: {
    /* c ?? a !! b: only the chosen branch may run (a native call would
     * evaluate both, and a recursive `$n < 2 ?? $n !! f($n-1)` never ends).
     * Same shape as the p5 ternary: EXPR(if c {a}, else {b}). */
    /* the condition must not be a bare constant VALUE: the compiler's
     * constant-if folding (core/compile.c) compiles only the chosen branch
     * and drops the condition register, but the paired else is a separate
     * node that re-tests a stale condition register (ifconst is not shared
     * across the if/else pair). Wrapping the condition in EXPR forces the
     * dynamic path (condition loaded to reg+1, else re-tests it) — same
     * shape as the p5 ternary condition. */
    PN cond = EXPR(COND(0));
    PN br_t = SRC(BLOCK, PN_TUP(EXPR(CHILD(1))));
    PN br_f = SRC(BLOCK, PN_TUP(EXPR(CHILD(2))));
    PN ift = SRC3(MSG, PN_if, cond, br_t);
    PN iff = SRC3(MSG, PN_else, PN_NIL, br_f);
    return SRC(EXPR, PN_PUSH(PN_TUP(ift), iff));
  }
  case PVIP_NODE_WITH_EXPR:
  case PVIP_NODE_WITHOUT_EXPR: {
    /* (EXPR with COND) / (EXPR without COND): COND defined? EXPR with $_ = COND : Nil */
    PN th = SRC2(PROTO, LIST(PN_TUP(PN_STRN("$_", 2))), SRC(BLOCK, PN_TUP(CHILD(1))));
    return CALL(PN_STRN(node->type == PVIP_NODE_WITH_EXPR ? "p6_with" : "p6_without",
                        node->type == PVIP_NODE_WITH_EXPR ? 7 : 10), LIST(TUP2(CHILD(0), th)));
  }
  case PVIP_NODE_IF_EXPR:
  case PVIP_NODE_UNLESS_EXPR: {
    /* (EXPR if COND) / (EXPR unless COND) as a value: EXPR when the
     * condition holds, Empty otherwise. Same if/else value shape as
     * the ternary, with the else branch an empty slip. The condition is wrapped in
     * EXPR (not a bare constant VALUE) to avoid the compiler's constant-if
     * folding (see PVIP_NODE_CONDITIONAL). */
    PN cond = (node->type == PVIP_NODE_UNLESS_EXPR) ? SRC(NOT, COND(0)) : COND(0);
    PN br_t = SRC(BLOCK, PN_TUP(EXPR(CHILD(1))));
    PN br_f = SRC(BLOCK, PN_TUP(EXPR(CALL(PN_STRN("p6_empty", 8), LIST(PN_TUP(SRC(VALUE, PN_NIL))))))); /* Empty */
    PN ift = SRC3(MSG, PN_if, EXPR(cond), br_t);
    PN iff = SRC3(MSG, PN_else, PN_NIL, br_f);
    return SRC(EXPR, PN_PUSH(PN_TUP(ift), iff));
  }

  case PVIP_NODE_STRING_CONCAT:    p6_tailif(node->children.nodes[0]); p6_tailif(node->children.nodes[NC - 1]); return p6_call(P, node, "p6_concat"); /* "{ X if C }" */
  case PVIP_NODE_STRINGIFY:        return p6_call(P, node, "p6_stringify");
  case PVIP_NODE_INPLACE_CONCAT_S: return p6_store(P, node, node->children.nodes[0], p6_call(P, node, "p6_concat"));
  case PVIP_NODE_REPEAT_S:         return p6_call(P, node, "p6_repeat");
  case PVIP_NODE_INPLACE_REPEAT_S: return p6_store(P, node, node->children.nodes[0], p6_call(P, node, "p6_repeat"));

  case PVIP_NODE_STREQ: return p6_call(P, node, "p6_streq");
  case PVIP_NODE_STRNE: return p6_call(P, node, "p6_strne");
  case PVIP_NODE_STRLT: return p6_call(P, node, "p6_strlt");
  case PVIP_NODE_STRLE: return p6_call(P, node, "p6_strle");
  case PVIP_NODE_STRGT: return p6_call(P, node, "p6_strgt");
  case PVIP_NODE_STRGE: return p6_call(P, node, "p6_strge");

  case PVIP_NODE_DOR:           return p6_logical(P, node, 0, 1);
  case PVIP_NODE_LOGICAL_XOR:   return p6_call(P, node, "p6_xor");
  case PVIP_NODE_UNARY_BOOLEAN: return p6_call(P, node, "p6_bool");
  case PVIP_NODE_SO:            return p6_call(P, node, "p6_so");

  case PVIP_NODE_INTEGER_DIVISION: return p6_call(P, node, "p6_intdiv");
  case PVIP_NODE_GCD:              return p6_call(P, node, "p6_gcd");
  case PVIP_NODE_LCM:              return p6_call(P, node, "p6_lcm");
  case PVIP_NODE_IS_DIVISIBLE_BY:  return p6_call(P, node, "p6_divisible");
  case PVIP_NODE_NOT_DIVISIBLE_BY: return p6_call(P, node, "p6_not_divisible");

  case PVIP_NODE_RAND: return CALL(PN_STRN("p6_rand", 7), PN_NIL);
  case PVIP_NODE_NOW:  return CALL(PN_STRN("p6_now",  6), PN_NIL);
  case PVIP_NODE_TIME: return CALL(PN_STRN("p6_time", 7), PN_NIL);

  case PVIP_NODE_BEGIN: return p6_call(P, node, "p6_begin");
  case PVIP_NODE_END:   return p6_call(P, node, "p6_end");

  /* --- p6-specific (30%): emit runtime calls into libp6 --- */
  case PVIP_NODE_RANGE:    /* a ^.. b, a ..^ b, a ^..^ b: the third child says which end is excluded */
    return p6_call(P, node, node->children.size == 3 ? "p6_range_x" : "p6_range");
  case PVIP_NODE_REDUCE: {
    /* [op] LIST: the operators p6_reduce knows by name; any other one, and the triangle form [\op], folds a closure */
    PVIPNode *on = node->children.nodes[0];
    const char **known = p6_reduce_ops;
    if (NC == 2 && on->type == PVIP_NODE_STRING && on->pv) {
      int tri = on->pv->len > 1 && on->pv->buf[0] == '\\', k, isknown = 0;
      const char *ob = on->pv->buf + tri;
      size_t ol = on->pv->len - tri;
      for (k = 0; known[k]; k++) if (strlen(known[k]) == ol && !memcmp(known[k], ob, ol)) isknown = 1;
      if (!tri && p6_is_setop(ob, ol)) isknown = 1; /* p6_reduce hands all the operands to p6_setop */
      if (!tri && ol == 1 && ob[0] == ',') /* [,] LIST is the list */
        return CALL(PN_STRN("p6_aslist", 9), LIST(PN_TUP(CHILD(1))));
      if (tri || !isknown)
        return CALL(PN_STRN("p6_reduce_fn", 12), LIST(PN_PUSH(PN_PUSH(TUP2(p6_metaop_fn(P, node, ob, ol), CHILD(1)), SRC(VALUE, PN_NUM(tri))), SRC(VALUE, PN_STRN((char *)ob, ol)))));
    }
    return p6_call(P, node, "p6_reduce");
  }
  case PVIP_NODE_METAOP: { /* (kind, op, a, b): a Xop b, a Zop b, a Rop b, a >>op<< b */
    PVIPNode *kn = node->children.nodes[0], *on = node->children.nodes[1];
    PN fn = PN_NIL;
    PVIPNode *ln = node->children.nodes[2];
    if (kn->pv->buf[0] == 'h' && on->pv->len > 3 && on->pv->buf[0] == '[' && on->pv->buf[1] == '&') { /* a >>[&op]<< b */
      fn = p6_snippet(P, on->pv->buf + 1, on->pv->len - 2);
      if (fn != PN_NIL && ln->type == PVIP_NODE_VARIABLE && ln->pv && ln->pv->len > 1 && strchr("$@%", ln->pv->buf[0])) { /* &[+=] is only known at run time to assign */
        static int seq;
        char tb[24];
        int tl = snprintf(tb, sizeof tb, "$__hy%d", ++seq);
        PN tv = EXPR(MSG(PN_STRN(tb, tl), PN_NIL)), var = EXPR(MSG(strip_sigil(P, ln), PN_NIL)), call;
        call = CALL(PN_STRN("p6_metaop", 9), LIST(PN_PUSH(PN_PUSH(PN_PUSH(TUP2(SRC(VALUE, PN_STRN(kn->pv->buf, kn->pv->len)),
                 SRC(VALUE, PN_STRN(on->pv->buf, on->pv->len))), fn), pvip_to_pn(P, ln)), p6_arg(P, node, pvip_to_pn(P, node->children.nodes[3])))));
        return SRC(CODE, PN_PUSH(TUP2(SRC2(ASSIGN, tv, call),
                 SRC2(ASSIGN, var, CALL(PN_STRN("p6_hkeep", 8), LIST(PN_PUSH(TUP2(p6_snippet(P, on->pv->buf + 1, on->pv->len - 2), EXPR(MSG(strip_sigil(P, ln), PN_NIL))), EXPR(MSG(PN_STRN(tb, tl), PN_NIL))))))),
                 EXPR(MSG(PN_STRN(tb, tl), PN_NIL))));
      }
    }
    if (fn == PN_NIL) fn = p6_metaop_fn(P, node, on->pv->buf, on->pv->len);
    PN a = pvip_to_pn(P, ln), b = pvip_to_pn(P, node->children.nodes[3]);
    return CALL(PN_STRN("p6_metaop", 9), LIST(PN_PUSH(PN_PUSH(PN_PUSH(TUP2(SRC(VALUE, PN_STRN(kn->pv->buf, kn->pv->len)),
                  SRC(VALUE, PN_STRN(on->pv->buf, on->pv->len))), fn), a), b)));
  }
  case PVIP_NODE_INFIXREF: { /* &[op] */
    PVIPNode *on = node->children.nodes[0];
    { static const char *cmp[] = { "==", "!=", "<=", ">=", "===", "!==", "=:=", "!===", "!=:=", "=", ":=", "(<=)", "(>=)", "(==)", NULL };
      if (on->pv->len > 1 && on->pv->buf[on->pv->len - 1] == '=' && !p6_in_list(on->pv->buf, on->pv->len, cmp)) /* &[+=] */
        return CALL(PN_STRN("p6_asgop", 8), LIST(PN_TUP(p6_op_proto(P, node, on->pv->buf, on->pv->len - 1)))); }
    if (on->pv->len > 1 && strchr("RXZ[", on->pv->buf[0])) return p6_metaop_fn(P, node, on->pv->buf, on->pv->len);
    return p6_op_proto(P, node, on->pv->buf, on->pv->len);
  }
  case PVIP_NODE_CHAIN: {
    /* In pvip, `a == b` becomes CHAIN[INT(a), EQ(INT(b))].
     * The operator sub-node is partial: it has only the right operand.
     * For a simple 2-element chain, unwrap to a direct binary AST node. */
    if (NC == 2 && node->children.nodes[1]->children.size == 1) {
      PVIPNode *op    = node->children.nodes[1];
      PN l, r;
      if (op->type == PVIP_NODE_SMART_MATCH && op->children.size == 1 && op->children.nodes[0]->type == PVIP_NODE_SUBST) /* $x ~~ s/a/b/ */
        return p6_subst(P, op->children.nodes[0], node->children.nodes[0]);
      l = p6_arg(P, node, pvip_to_pn(P, node->children.nodes[0]));
      r = p6_arg(P, node, pvip_to_pn(P, op->children.nodes[0]));
      switch (op->type) {
        case PVIP_NODE_EQ:  return p6_numeq(P, node, l, r);
        case PVIP_NODE_NE:  return SRC(NOT, p6_numeq(P, node, l, r));
        case PVIP_NODE_LT:  return SRC2(LT,  l, r);
        case PVIP_NODE_LE:  return SRC2(LTE, l, r);
        case PVIP_NODE_GT:  return SRC2(GT,  l, r);
        case PVIP_NODE_GE:  return SRC2(GTE, l, r);
        case PVIP_NODE_CMP: return CALL(PN_STRN("p6_ocmp", 7), LIST(TUP2(l, r)));
        case PVIP_NODE_NUM_CMP: return CALL(PN_STRN("p6_ncmp", 7), LIST(TUP2(l, r)));
        /* string comparison and identity operators: emit p6_* call with both operands */
        case PVIP_NODE_STREQ: return CALL(PN_STRN("p6_streq", 8), LIST(TUP2(l, r)));
        case PVIP_NODE_STRNE: return CALL(PN_STRN("p6_strne", 8), LIST(TUP2(l, r)));
        case PVIP_NODE_STRLT: return CALL(PN_STRN("p6_strlt", 8), LIST(TUP2(l, r)));
        case PVIP_NODE_STRLE: return CALL(PN_STRN("p6_strle", 8), LIST(TUP2(l, r)));
        case PVIP_NODE_STRGT: return CALL(PN_STRN("p6_strgt", 8), LIST(TUP2(l, r)));
        case PVIP_NODE_STRGE: return CALL(PN_STRN("p6_strge", 8), LIST(TUP2(l, r)));
        case PVIP_NODE_SMART_MATCH:
          if (p6_is_typeident(op->children.nodes[0])) /* X ~~ Int: a type test */
            return CALL(PN_STRN("p6_isa", 6), LIST(TUP2(l, SRC(VALUE, PN_STRN(op->children.nodes[0]->pv->buf, op->children.nodes[0]->pv->len)))));
          if (op->children.nodes[0]->type == PVIP_NODE_IT_METHODCALL) return p6_sm_topic(P, node, l, r);
          return CALL(PN_STRN("p6_smartmatch", 13), LIST(TUP2(l, r)));
        case PVIP_NODE_NOT_SMART_MATCH: return CALL(PN_STRN("p6_not_smartmatch", 17), LIST(TUP2(l, r)));
        case PVIP_NODE_EQV: return CALL(PN_STRN("p6_eqv", 6), LIST(TUP2(l, r)));
        case PVIP_NODE_VALUE_IDENTITY:     return CALL(PN_STRN("p6_val_eq", 9), LIST(TUP2(l, r)));
        case PVIP_NODE_CONTAINER_IDENTITY: return CALL(PN_STRN("p6_ref_eq", 9), LIST(TUP2(l, r)));
        default: break;
      }
    }
    if (NC > 2) { /* 5 < $x < 25: (5 < $x) && ($x < 25); the middle operands are evaluated twice */
      int i, ok = 1;
      PN acc = PN_NIL;
      for (i = 1; i < NC; i++)
        if (node->children.nodes[i]->children.size != 1) ok = 0;
      if (ok) {
        for (i = 1; i < NC; i++) {
          PVIPNode tmp = *node, *pair[2];
          PN link;
          pair[0] = i == 1 ? node->children.nodes[0] : node->children.nodes[i - 1]->children.nodes[0];
          pair[1] = node->children.nodes[i];
          tmp.children.size = 2;
          tmp.children.nodes = pair;
          link = pvip_to_pn(P, &tmp);
          acc = i == 1 ? link : SRC2(AND, acc, link);
        }
        return acc;
      }
    }
    return p6_call(P, node, "p6_chain");
  }
  case PVIP_NODE_SEQUENCE: { /* SEEDS ... END: p6_seq(seeds, end, inf); `*` / Inf as the end is the inf flag */
    PVIPNode *e = node->children.nodes[1];
    int inf = e->type == PVIP_NODE_WHATEVER || (e->type == PVIP_NODE_IDENT && e->pv && e->pv->len == 3 && !memcmp(e->pv->buf, "Inf", 3));
    return CALL(PN_STRN("p6_seq", 6), LIST(PN_PUSH(PN_PUSH(TUP2(CHILD(0), inf ? SRC(VALUE, PN_NIL) : CHILD(1)), SRC(VALUE, inf ? PN_TRUE : PN_FALSE)),
                                                   SRC(VALUE, NC > 2 ? PN_TRUE : PN_FALSE))));
  }
  case PVIP_NODE_MINMAX:   return p6_call(P, node, "p6_minmax");
  case PVIP_NODE_Z:
  case PVIP_NODE_X:
    if (NC > 2) { /* a Z b Z c: one zip of three lists */
      PN ls = PN_TUP0();
      int k;
      for (k = 0; k < NC; k++) ls = PN_PUSH(ls, CHILD(k));
      return CALL(PN_STRN(node->type == PVIP_NODE_Z ? "p6_zipl" : "p6_crossl", node->type == PVIP_NODE_Z ? 7 : 9), LIST(PN_TUP(EXPR(SRC(LIST, ls)))));
    }
    return p6_call(P, node, node->type == PVIP_NODE_Z ? "p6_zip" : "p6_cross");

  case PVIP_NODE_SUBST:
    return p6_subst(P, node, node->children.nodes[0]);
  case PVIP_NODE_SMART_MATCH:
    if (NC == 2 && node->children.nodes[1]->type == PVIP_NODE_SUBST) /* $x ~~ s/a/b/ */
      return p6_subst(P, node->children.nodes[1], node->children.nodes[0]);
    if (NC == 2 && p6_is_typeident(node->children.nodes[1])) /* X ~~ Int: a type test */
      return CALL(PN_STRN("p6_isa", 6), LIST(TUP2(CHILD(0), SRC(VALUE, PN_STRN(node->children.nodes[1]->pv->buf, node->children.nodes[1]->pv->len)))));
    if (NC == 2 && node->children.nodes[1]->type == PVIP_NODE_IT_METHODCALL) return p6_sm_topic(P, node, CHILD(0), CHILD(1));
    return p6_call(P, node, "p6_smartmatch");
  case PVIP_NODE_NOT_SMART_MATCH: return p6_call(P, node, "p6_not_smartmatch");
  case PVIP_NODE_REGEXP:          return p6_rx_literal(P, node, node->pv ? node->pv->buf : "", node->pv ? node->pv->len : 0);
  case PVIP_NODE_GRAMMAR_RULE: /* my regex name { .. } outside a grammar (also token, rule) */
    if (NC == 3 && node->children.nodes[0]->pv && node->children.nodes[1]->pv && node->children.nodes[2]->pv) {
      PN vals, body = p6_rx_scan(P, node, node->children.nodes[2]->pv->buf, node->children.nodes[2]->pv->len, &vals);
      return CALL(PN_STRN("p6_rx_decl", 10), LIST(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(
        SRC(VALUE, PN_STRN(node->children.nodes[0]->pv->buf, node->children.nodes[0]->pv->len))),
        SRC(VALUE, PN_STRN(node->children.nodes[1]->pv->buf, node->children.nodes[1]->pv->len))),
        SRC(VALUE, body)), EXPR(SRC(LIST, vals)))));
    }
    return SRC(VALUE, PN_NIL);
  case PVIP_NODE_PERL5_REGEXP:    return p6_call_str(P, node, "p6_rx_p5");

  case PVIP_NODE_WHATEVER:
    if (p6_star != PN_NIL) return p6_star;
    if (p6_wc_in == 2) return p6_wc_arg; /* where * > 5: the star is the argument */
    if (p6_wc_in) { char b[16]; snprintf(b, sizeof b, "$__w%d", p6_wc_n++); return EXPR(MSG(PN_STRN(b, strlen(b)), PN_NIL)); }
    return CALL(PN_STRN("p6_whatever", 11), PN_NIL);
  case PVIP_NODE_STUB:                 return CALL(PN_STRN("p6_stub",     8),  PN_NIL);
  case PVIP_NODE_UNARY_UPTO:           return p6_call(P, node, "p6_upto");
  case PVIP_NODE_UNARY_FLATTEN_OBJECT: return p6_call(P, node, "p6_slip"); /* |@a as the value of a block: a slip */

  case PVIP_NODE_JUNCTIVE_XOR:  return p6_call(P, node, "p6_junc_xor");
  case PVIP_NODE_DO_EXPR: { /* do { .. }: the block as a closure, called at once (a return/next inside belongs to the closure) */
    int saved_loopd = p6_loopd, lpb = p6_lp_in(P6_LP_ROUTINE);
    PN body;
    p6_loopd = 0;
    p6_tailif(node->children.nodes[0]);
    body = CHILD(0);
    p6_lp_out(lpb);
    p6_loopd = saved_loopd;
    if (!(p6_is_src(body) && PN_PART(body) == AST_BLOCK)) body = SRC(BLOCK, PN_TUP(body));
    return CALL(PN_STRN("p6_do", 5), LIST(PN_TUP(SRC2(PROTO, LIST(PN_NIL), body))));
  }
  case PVIP_NODE_JUNCTIVE_AND:  return p6_call(P, node, "p6_junc_and");
  case PVIP_NODE_JUNCTIVE_OR:   return p6_call(P, node, "p6_junc_or");
  case PVIP_NODE_JUNCTIVE_SAND: return p6_call(P, node, "p6_junc_sand");

  case PVIP_NODE_IS:        return p6_call(P, node, "p6_is");
  case PVIP_NODE_DOES:      return p6_call(P, node, "p6_does");
  case PVIP_NODE_HAS:       return p6_call(P, node, "p6_has");
  case PVIP_NODE_SUBMETHOD: return p6_call(P, node, "p6_submethod");
  case PVIP_NODE_MULTI:
    if (NC == 1 && node->children.nodes[0]->type == PVIP_NODE_FUNC && node->children.nodes[0]->children.size >= 4)
      {
        p6_rn_t t = p6_rn_enter(node->children.nodes[0]->children.nodes[1]);
        p6_routd++;
        PN r = p6_multi_sub(P, node, node->children.nodes[0], pvip_to_pn(P, node->children.nodes[0]->children.nodes[3]));
        p6_rn_leave(t);
        return r;
      }
    return p6_call(P, node, "p6_multi");
  case PVIP_NODE_AUGMENT:   return p6_call(P, node, "p6_augment");
  case PVIP_NODE_EXPORT:    return p6_call(P, node, "p6_export");
  case PVIP_NODE_IS_COPY:   return p6_call(P, node, "p6_is_copy");
  case PVIP_NODE_IS_RW:     return p6_call(P, node, "p6_is_rw");
  case PVIP_NODE_IS_REF:    return p6_call(P, node, "p6_is_ref");
  case PVIP_NODE_KEEP:      return p6_call(P, node, "p6_keep");
  case PVIP_NODE_UNDO:      return p6_call(P, node, "p6_undo");
  case PVIP_NODE_NEED:      return p6_use(P, node, 0);
  case PVIP_NODE_PACKAGE:   return p6_call(P, node, "p6_package");
  case PVIP_NODE_MODULE:
    /* unit module Foo; / module Foo; (the block form is spliced into its scope by STATEMENTS) */
    if (NC >= 1 && PVIP_node_category(node->children.nodes[0]->type) == PVIP_CATEGORY_STRING && node->children.nodes[0]->pv)
      snprintf(p6_cur_pkg, sizeof p6_cur_pkg, "%.*s", (int)node->children.nodes[0]->pv->len, node->children.nodes[0]->pv->buf);
    if (NC == 2 && node->children.nodes[1]->type == PVIP_NODE_BLOCK && node->children.nodes[1]->children.size > 0)
      return pvip_to_pn(P, node->children.nodes[1]->children.nodes[0]);
    return EXPR(SRC(VALUE, PN_NIL));
  case PVIP_NODE_ENUM:      return p6_enum_decl(P, node);
  case PVIP_NODE_SUBSET: { /* NAME = p6_subset("NAME", base name, where value) */
    PVIPNode *nm = node->children.nodes[0], *b = node->children.nodes[1], *w = node->children.nodes[2];
    PN name = PN_STRN(nm->pv->buf, nm->pv->len), base = PN_FALSE, wv;
    if (b->type == PVIP_NODE_IDENT && b->pv) base = PN_STRN(b->pv->buf, b->pv->len);
    wv = w->type == PVIP_NODE_NOP ? SRC(VALUE, PN_FALSE) : p6_arg(P, node, pvip_to_pn(P, w));
    p6_en_note(nm->pv->buf, nm->pv->len, 2);
    return SRC(CODE, TUP2(p6_local(SRC2(ASSIGN, EXPR(MSG(name, PN_NIL)), CALL(PN_STRN("p6_subset", 9), LIST(PN_PUSH(TUP2(SRC(VALUE, name), SRC(VALUE, base)), wv))))),
                          EXPR(MSG(name, PN_NIL))));
  }

  case PVIP_NODE_TRY: { /* try BLOCK: the block is a closure, called under an eval frame by p6_try */
    int ret = p6_has_return(node->children.nodes[0]), cd = p6_catchd;
    PN body, params = LIST(PN_NIL);
    if (ret) p6_catchd++; /* a return leaves the routine: boxed, tested behind the try */
    body = CHILD(0);
    p6_catchd = cd;
    if (ret) {
      static int rctr;
      char nb[32];
      PN rv = PN_STRN(nb, snprintf(nb, sizeof nb, "__p6_try_r%d", rctr++)), st;
      if (!(p6_is_src(body) && PN_PART(body) == AST_BLOCK)) body = SRC(BLOCK, PN_TUP(body));
      st = PN_TUP(SRC2(ASSIGN, EXPR(MSG(rv, PN_NIL)), CALL(PN_STRN("p6_try", 6), LIST(PN_PUSH(PN_TUP(SRC2(PROTO, params, body)), SRC(VALUE, PN_NIL))))));
      { PN retv = cd > 0 ? EXPR(MSG(rv, PN_NIL)) : CALL(PN_STRN("p6_retval", 9), LIST(PN_TUP(EXPR(MSG(rv, PN_NIL)))));
        PN_PUSH(st, SRC3(MSG, PN_if, LIST(PN_TUP(CALL(PN_STRN("p6_isret", 8), LIST(PN_TUP(EXPR(MSG(rv, PN_NIL))))))),
                         SRC(BLOCK, PN_TUP(CALL(PN_return, LIST(PN_TUP(retv))))))); }
      PN_PUSH(st, EXPR(MSG(rv, PN_NIL)));
      return SRC(CODE, st);
    }
    if (!(p6_is_src(body) && PN_PART(body) == AST_BLOCK)) body = SRC(BLOCK, PN_TUP(body));
    return CALL(PN_STRN("p6_try", 6), LIST(PN_PUSH(PN_TUP(SRC2(PROTO, params, body)), SRC(VALUE, PN_NIL))));
  }
  case PVIP_NODE_REF:   return p6_call(P, node, "p6_ref");
  case PVIP_NODE_BIND:
  case PVIP_NODE_BINDAND_MAKE_READONLY:
    /* a := b, a ::= b: there are no containers to bind, the variable gets the value (it was a no-op: the variable
     * stayed undef). Not an alias: a later change of b is not seen through a. */
    { PVIPNode *l = node->children.nodes[0], *v = l->type == PVIP_NODE_MY ? (l->children.size >= 2 ? l->children.nodes[1] : l->children.nodes[0]) : l;
      if (v->type == PVIP_NODE_VARIABLE && v->pv && v->pv->len > 1 && (v->pv->buf[0] == '@' || v->pv->buf[0] == '%')) /* @b := @a: the same array */
        return p6_decl(l, SRC2(ASSIGN, CHILD(0), p6_arg(P, node, CHILD(1)))); }
    node->type = PVIP_NODE_LIST_ASSIGNMENT;
    { PN bn = pvip_to_pn(P, node);
      PVIPNode *l = node->children.nodes[0];
      p6_item_note(l->type == PVIP_NODE_MY ? l->children.nodes[l->children.size - 1] : l, 0);
      return bn; }
  case PVIP_NODE_LOGICAL_ANDTHEN: { /* a andthen b: b with $_ = a when a is defined, else Empty; notandthen: the reverse */
    PN th = SRC2(PROTO, LIST(PN_TUP(PN_STRN("$_", 2))), SRC(BLOCK, PN_TUP(CHILD(1))));
    return NC > 2 ? CALL(PN_STRN("p6_notandthen", 13), LIST(TUP2(CHILD(0), th))) : CALL(PN_STRN("p6_andthen", 10), LIST(TUP2(CHILD(0), th)));
  }
  case PVIP_NODE_VALUE_IDENTITY:        return p6_call(P, node, "p6_val_eq");
  case PVIP_NODE_CONTAINER_IDENTITY:    return p6_call(P, node, "p6_ref_eq");
  case PVIP_NODE_EQV:                   return p6_call(P, node, "p6_eqv");
  case PVIP_NODE_LEG:                   return p6_call(P, node, "p6_oleg");

  case PVIP_NODE_COMPLEX:              return CALL(PN_STRN("p6_complex", 10), LIST(PN_PUSH(PN_TUP(SRC(VALUE, PN_NUM(0))), SRC(VALUE, potion_double(P, node->nv))))); /* 3i */
  case PVIP_NODE_SCALAR_DEREF:         return p6_call(P, node, "p6_scalar_deref");
  case PVIP_NODE_ARRAY_DEREF:          return p6_call(P, node, "p6_array_deref");
  case PVIP_NODE_CONTEXTUALIZER_SCALAR:return p6_call(P, node, "p6_ctx_scalar");
  case PVIP_NODE_CONTEXTUALIZER_ARRAY: return p6_call(P, node, "p6_ctx_array");
  case PVIP_NODE_CONTEXTUALIZER_HASH:  return p6_call(P, node, "p6_ctx_hash");

  case PVIP_NODE_META_METHOD_CALL: /* X.^name: p6_meta(X, "name") */
    return CALL(PN_STRN("p6_meta", 7), LIST(PN_PUSH(PN_TUP(CHILD(0)), SRC(VALUE, strip_sigil(P, node->children.nodes[1])))));
  case PVIP_NODE_SAFE_METHODCALL: { /* p6_safecall(obj, "name", (args)) */
    PVIPNode *mn = node->children.nodes[1], *an = node->children.nodes[2];
    PN args = PN_TUP0();
    int i;
    if (an->type != PVIP_NODE_NOP)
      for (i = 0; i < (int)an->children.size; i++) args = PN_PUSH(args, pvip_to_pn(P, an->children.nodes[i]));
    return CALL(PN_STRN("p6_safecall", 11), LIST(PN_PUSH(PN_PUSH(PN_TUP(CHILD(0)), SRC(VALUE, strip_sigil(P, mn))),
                                                          EXPR(SRC(LIST, args)))));
  }
  case PVIP_NODE_ATTRIBUTE_VARIABLE:
    return EXPR(SRC(PATH, ivar_name(P, node)));
  case PVIP_NODE_VARGS:                return p6_call(P, node, "p6_vargs");
  case PVIP_NODE_PARAM: {
    /* grammar: children4(PARAM, MAYBE(type), var, MAYBE(default), attr)
     * potion_sig_compile's #ifdef P2 branch (core/compile.c) iterates the
     * sig tuple and PN_IS_STR(v)-checks each entry directly to register it
     * as a local -- so each param must be the bare sigil-prefixed name
     * string, not wrapped in anything.
     * vt's type varies: a plain '$x' is a string-leaf (->pv valid); a
     * slurpy '*@x' is PVIP_NODE_VARGS, a *children* node wrapping the
     * real (string-leaf) array_var -- ->pv/->children overlap in the same
     * union, so blindly reading ->pv off a children-node is a garbage
     * pointer deref, not a safe NULL. Dispatch on type instead. */
    PVIPNode *vt = (node->children.size >= 2) ? node->children.nodes[1] : NULL;
    if (vt && vt->type == PVIP_NODE_VARGS && vt->children.size >= 1)
      vt = vt->children.nodes[0];
    /* a named parameter `:$y` is the pair ("$y" => ...): bound by its name */
    if (vt && vt->type == PVIP_NODE_PAIR && vt->children.size >= 1 && vt->children.nodes[0]->pv
        && vt->children.nodes[0]->type == PVIP_NODE_STRING)
      vt = p6_pair_var(vt);
    if (vt && vt->pv && (vt->type == PVIP_NODE_IDENT || vt->type == PVIP_NODE_VARIABLE
                       || vt->type == PVIP_NODE_ATTRIBUTE_VARIABLE
                       || (vt->type == PVIP_NODE_STRING && vt->pv->len > 1 && vt->pv->buf[0] == '$')))
      return vt->type == PVIP_NODE_VARIABLE ? p6_rawname(P, vt) : PN_STRN(vt->pv->buf, vt->pv->len); /* &g is the local g */
    return PN_STRN("$_", 2);
  }
  case PVIP_NODE_OUR:
    if (NC == 1 && node->children.nodes[0]->type == PVIP_NODE_FUNC && node->children.nodes[0]->children.size >= 4
        && PVIP_node_category(node->children.nodes[0]->children.nodes[0]->type) == PVIP_CATEGORY_STRING) {
      /* our sub f in `unit module Foo`: a lexical sub and the global Foo::f */
      PVIPNode *f = node->children.nodes[0];
      PN def = pvip_to_pn(P, f), stmts;
      char q[256];
      int ql;
      if (!p6_cur_pkg[0]) return def;
      ql = snprintf(q, sizeof q, "%s::%.*s", p6_cur_pkg, (int)f->children.nodes[0]->pv->len, f->children.nodes[0]->pv->buf);
      stmts = PN_TUP(def);
      PN_PUSH(stmts, CALL(PN_STRN("p6_defglobal", 12), LIST(TUP2(SRC(VALUE, PN_STRN(q, ql)),
                                                                 EXPR(MSG(PN_STRN(f->children.nodes[0]->pv->buf, f->children.nodes[0]->pv->len), PN_NIL))))));
      return SRC(CODE, stmts);
    }
    if (NC == 1 && node->children.nodes[0]->type == PVIP_NODE_VARIABLE && node->children.nodes[0]->pv && node->children.nodes[0]->pv->len > 3
        && strchr("@%", node->children.nodes[0]->pv->buf[0]) && memchr(node->children.nodes[0]->pv->buf, ':', node->children.nodes[0]->pv->len)) {
      /* our @a; in a package: an empty array unless the package was entered before */
      PN nm = strip_sigil(P, node->children.nodes[0]);
      return SRC2(ASSIGN, EXPR(MSG(nm, PN_NIL)), CALL(PN_STRN("p6_ouragg", 9), LIST(TUP2(EXPR(MSG(nm, PN_NIL)), SRC(VALUE, PN_BOOL(PN_STR_PTR(nm)[0] == '%'))))));
    }
    if (NC == 1 && PVIP_node_category(node->children.nodes[0]->type) == PVIP_CATEGORY_STRING) return CHILD(0); /* our $x: a variable of the file */
    return p6_call(P, node, "p6_our");
  case PVIP_NODE_SLANGS:               return p6_call_str(P, node, "p6_slang");
  case PVIP_NODE_PATH:                 return p6_call_str(P, node, "p6_path");

  case PVIP_NODE_BITWISE_OR:  return p6_call(P, node, "p6_stror");
  case PVIP_NODE_BITWISE_AND: return p6_call(P, node, "p6_strand");
  case PVIP_NODE_BITWISE_XOR: return p6_call(P, node, "p6_strxor");
  case PVIP_NODE_UNICODE_CHAR:return p6_call_str(P, node, "p6_chr");

  /* --- magic/special variables --- */
  case PVIP_NODE_STDOUT: return p6_dynb(P, node, "$*OUT", CALL(PN_STRN("p6_stdout", 9), PN_NIL));
  case PVIP_NODE_STDERR: return p6_dynb(P, node, "$*ERR", CALL(PN_STRN("p6_stderr", 9), PN_NIL));
  case PVIP_NODE_CLARGS: return p6_dynb(P, node, "@*ARGS", CALL(PN_STRN("p6_argv", 7), PN_NIL));
  case PVIP_NODE_TW_INC: return p6_dynb(P, node, "@*INC", CALL(PN_STRN("p6_inc", 6), PN_NIL));
  case PVIP_NODE_TW_ENV:   return CALL(PN_STRN("p6_env",     6), PN_NIL);
  case PVIP_NODE_TW_TMPDIR: return p6_dynb(P, node, "$*TMPDIR", CALL(PN_STRN("p6_tmpdir", 9), PN_NIL));
  case PVIP_NODE_TW_VM:    return CALL(PN_STRN("p6_vm",      5), PN_NIL);
  case PVIP_NODE_TW_OS:    return CALL(PN_STRN("p6_os",      5), PN_NIL);
  case PVIP_NODE_TW_EXECUTABLE: return p6_dynb(P, node, "$*EXECUTABLE", CALL(PN_STRN("p6_executable", 13), PN_NIL));
  case PVIP_NODE_TW_DISTRO: return p6_dynb(P, node, "$*DISTRO", CALL(PN_STRN("p6_distro", 9), PN_NIL));
  case PVIP_NODE_TW_PID:   return CALL(PN_STRN("p6_pid",     6), PN_NIL);
  case PVIP_NODE_TW_CWD: return p6_dynb(P, node, "$*CWD", CALL(PN_STRN("p6_cwd", 6), PN_NIL));
  case PVIP_NODE_TW_PERLVER: return CALL(PN_STRN("p6_perlver",10), PN_NIL);
  case PVIP_NODE_TW_OSVER:   return CALL(PN_STRN("p6_osver",  8), PN_NIL);
  case PVIP_NODE_TW_EXECUTABLE_NAME: return CALL(PN_STRN("p6_exename", 10), PN_NIL);
  case PVIP_NODE_TW_PROGRAM_NAME: return CALL(PN_STRN("p6_program_name", 15), PN_NIL);
  /* $*PROGRAM is an IO::Path of the same full path as $*PROGRAM-NAME: `use lib $*PROGRAM.parent(2)...`,
   * `$*PROGRAM.sibling('test-data')` */
  case PVIP_NODE_TW_PROGRAM: return p6_dynb(P, node, "$*PROGRAM", CALL(PN_STRN("p6_program", 10), PN_NIL));
  case PVIP_NODE_TW_ROUTINE: return CALL(PN_STRN("p6_routine",10), PN_NIL);
  case PVIP_NODE_TW_PACKAGE: /* $?CLASS / ::?CLASS in a method: the class object; elsewhere still a stub */
  case PVIP_NODE_TW_CLASS:
    if (p6_cur_class[0]) return EXPR(MSG(PN_STRN(p6_cur_class, strlen(p6_cur_class)), PN_NIL));
    return node->type == PVIP_NODE_TW_CLASS ? CALL(PN_STRN("p6_class", 8), PN_NIL) : CALL(PN_STRN("p6_package", 10), PN_NIL);
  case PVIP_NODE_TW_MODULE:  return CALL(PN_STRN("p6_module",  9), PN_NIL);
  case PVIP_NODE_TW_A: return EXPR(MSG(PN_STRN("a", 1), PN_NIL));
  case PVIP_NODE_TW_B: return EXPR(MSG(PN_STRN("b", 1), PN_NIL));
  case PVIP_NODE_TW_C: return EXPR(MSG(PN_STRN("c", 1), PN_NIL));

  case PVIP_NODE_SPECIAL_VARIABLE_REGEXP_MATCH:
    return CALL(PN_STRN("p6_match",     8), PN_NIL);
  case PVIP_NODE_SPECIAL_VARIABLE_EXCEPTIONS:
    return CALL(PN_STRN("p6_exception", 12), PN_NIL);

  default:
    fprintf(stderr, "pvip_to_pn: unhandled node type %d\n", (int)node->type);
    return SRC(VALUE, PN_NIL); /* a raw NIL would crash the compiler where a tree node is expected */
  }
}

/* raku heredocs: q:to|DELIM| / q:to<DELIM> (no interpolation) and
 * qq:to|DELIM| / qq:to<DELIM> (interpolation). The body runs from the line
 * after the introducer to the line that is exactly DELIM; the newline that
 * ends the last content line is part of the body. A PEG rule cannot consume
 * the body in-place (it comes after the introducer's line), so each introducer
 * is rewritten to the equivalent single/double-quoted string literal before
 * parsing, reusing the existing string rules -- the same approach as the p5
 * <<EOT heredoc (p5_expand_heredocs). */
typedef struct {
  long start;      /* introducer start (the first 'q') */
  long end;        /* introducer end (after the closing | or >) */
  long tag_start;  /* delimiter text start */
  int  tag_len;    /* delimiter text length */
  int  interpolate;/* qq:to = 1, q:to = 0 */
  long body_start; /* first byte of the body (start of the line after the introducer) */
  long body_len;   /* body length (up to the start of the delimiter line) */
  int  indent;     /* blanks in front of the delimiter: removed from every body line */
  char adv[64];
} P6Heredoc;

/* end of the line containing pos (the '\n', or len if none); *next = byte after it */
static long p6_line_end(const char *s, long len, long pos, long *next) {
  long e = pos;
  while (e < len && s[e] != '\n') e++;
  *next = (e < len) ? e + 1 : len;
  return e;
}

/* find a heredoc introducer on the line [from, end); skips matches inside a
 * ' or " string or a # comment (quote_state tracks an open string across lines) */
static int p6_find_heredoc(const char *s, long from, long end, int *quote_state, P6Heredoc *h) {
  long i = from;
  int quote = *quote_state;
  while (i < end) {
    unsigned char c = (unsigned char)s[i];
    if (quote) {
      if (c == '\\' && quote == '"' && i + 1 < end) { i += 2; continue; }
      if (c == quote) quote = 0;
      i++;
      continue;
    }
    if (c == '\'' || c == '"') { quote = c; i++; continue; }
    if (c == '#') { *quote_state = 0; return 0; }
    if (c == 0xef && i + 2 < end && !memcmp(s + i, "\xef\xbd\xa2", 3)) { /* a literal string that ends on this line */
      long k = i + 3;
      while (k + 2 < end && memcmp(s + k, "\xef\xbd\xa3", 3)) k++;
      if (k + 2 < end) { i = k + 3; continue; }
    }
    if ((c == 'q' || c == 'Q') && i + 4 <= end && !(i > from && (isalnum((unsigned char)s[i - 1]) || strchr("_-$@%&", s[i - 1])))) {
      /* q:to/END/, qq:to, Q:to (no interpolation), q :heredoc :c "END": the other adverbs go to the literal */
      int qq = s[i + 1] == 'q', to = 0;
      long p = i + 1 + qq, a = 0;
      h->adv[0] = 0;
      for (;;) {
        long w = p, v;
        while (w < end && (s[w] == ' ' || s[w] == '\t')) w++;
        if (w >= end || s[w] != ':') break;
        v = w + 1;
        while (v < end && (isalnum((unsigned char)s[v]) || s[v] == '!')) v++;
        if (v == w + 1) break;
        if ((v - w == 3 && !memcmp(s + w, ":to", 3)) || (v - w == 8 && !memcmp(s + w, ":heredoc", 8))) to = 1;
        else if (a + (v - w) < (long)sizeof h->adv) { memcpy(h->adv + a, s + w, (size_t)(v - w)); a += v - w; h->adv[a] = 0; }
        p = v;
      }
      if (to) {
        while (p < end && (s[p] == ' ' || s[p] == '\t')) p++;
        if (p < end && (s[p] == '|' || s[p] == '<' || s[p] == '"' || s[p] == '/' || s[p] == '\'' || s[p] == '[' || s[p] == '(' || s[p] == '{' || s[p] == '!')) {
          char close = s[p] == '<' ? '>' : s[p] == '[' ? ']' : s[p] == '(' ? ')' : s[p] == '{' ? '}' : s[p];
          p++;
          long tag_start = p;
          while (p < end && s[p] != close && s[p] != '\n') p++;
          if (p < end && s[p] == close && p > tag_start) {
            h->start = i;
            h->end = p + 1;
            h->tag_start = tag_start;
            h->tag_len = (int)(p - tag_start);
            h->interpolate = qq;
            *quote_state = quote;
            return 1;
          }
        }
      }
    }
    i++;
  }
  *quote_state = quote;
  return 0;
}

/* from cursor, the body is the lines up to (not including) the line that is
 * exactly the tag; *cursor is advanced past the delimiter line */
static int p6_find_heredoc_body(const char *s, long len, long *cursor, P6Heredoc *h) {
  long pos = *cursor;
  h->body_start = pos;
  while (pos <= len) {
    long next, e = p6_line_end(s, len, pos, &next);
    long b = pos, te = e;          /* the delimiter may be indented (the indent is taken off the body) */
    while (b < e && (s[b] == ' ' || s[b] == '\t')) b++;
    while (te > b && (s[te - 1] == ' ' || s[te - 1] == '\t')) te--;
    if (te - b == h->tag_len &&
        memcmp(s + b, s + h->tag_start, (size_t)h->tag_len) == 0) {
      h->indent = (int)(b - pos);
      h->body_len = pos - h->body_start;
      *cursor = next;
      return 1;
    }
    if (next == pos) break;
    pos = next;
  }
  return 0;
}

/* write the body as a single-quoted (q:to) or double-quoted (qq:to) literal */
static PNAsm *p6_write_heredoc(Potion *P, PNAsm * volatile out, const char *s, const P6Heredoc *h) {
  long i;
  char quote = h->adv[0] ? '\001' : h->interpolate ? '"' : '\'';
  if (h->adv[0]) { /* q:c ^A..^A */
    out = potion_asm_write(P, out, h->interpolate ? "qq" : "q", h->interpolate ? 2 : 1);
    out = potion_asm_write(P, out, (char *)h->adv, strlen(h->adv));
  }
  out = potion_asm_write(P, out, &quote, 1);
  for (i = 0; i < h->body_len; i++) {
    char c = s[h->body_start + i];
    if (h->indent && (i == 0 || s[h->body_start + i - 1] == '\n')) { /* a line start: drop the delimiter's indent */
      int k = 0;
      while (k < h->indent && i < h->body_len && (s[h->body_start + i] == ' ' || s[h->body_start + i] == '\t')) { i++; k++; }
      if (i >= h->body_len) break;
      c = s[h->body_start + i];
    }
    if (!h->interpolate && (c == '\'' || c == '\\'))
      out = potion_asm_write(P, out, (char *)"\\", 1);
    else if (h->interpolate && c == '"') {
      long j = i;
      while (j > 0 && s[h->body_start + j - 1] == '\\') j--;
      if ((i - j) % 2 == 0)
        out = potion_asm_write(P, out, (char *)"\\", 1);
    }
    out = potion_asm_write(P, out, &c, 1);
  }
  return potion_asm_write(P, out, &quote, 1);
}

/* Pod at the start of the line at pos: the offset where it ends, pos when the line is no pod. `=begin NAME` ends with
 * its `=end NAME` (or the file), `=finish` / `=END` with the file, `=for NAME` and the abbreviated `=NAME` (a pod
 * name, or all capitals) with the next blank line. */
static long p6_pod_extent(const char *s, long len, long pos) {
  static const char *names[] = { "for", "pod", "head", "item", "comment", "para", "code", "input", "output", "table",
    "defn", "nested", "config", "encoding", "alias", "data", "rakudoc", "numitem", "formula", "place", NULL };
  long i = pos, w, next, e;
  int n, k, known = 0;
  while (i < len && (s[i] == ' ' || s[i] == '\t')) i++;
  if (i + 1 >= len || s[i] != '=' || !isalpha((unsigned char)s[i + 1])) return pos;
  w = ++i;
  while (i < len && (isalnum((unsigned char)s[i]) || s[i] == '-' || s[i] == '_')) i++;
  n = (int)(i - w);
  if (i < len && s[i] != ' ' && s[i] != '\t' && s[i] != '\n' && s[i] != '\r') return pos; /* =foo(..), =x; */
  if ((n == 6 && !memcmp(s + w, "finish", 6)) || (n == 3 && !memcmp(s + w, "END", 3))) return len;
  if (n == 5 && !memcmp(s + w, "begin", 5)) {
    long nb, ne;
    while (i < len && (s[i] == ' ' || s[i] == '\t')) i++;
    nb = i;
    while (i < len && s[i] != ' ' && s[i] != '\t' && s[i] != '\n' && s[i] != '\r') i++;
    ne = i;
    if (ne == nb) return pos;
    e = p6_line_end(s, len, pos, &next);
    while (next < len) {
      long l = next, b;
      e = p6_line_end(s, len, l, &next);
      b = l;
      while (b < e && (s[b] == ' ' || s[b] == '\t')) b++;
      if (e - b >= 4 && !memcmp(s + b, "=end", 4)) {
        b += 4;
        while (b < e && (s[b] == ' ' || s[b] == '\t')) b++;
        if (e - b >= ne - nb && !memcmp(s + b, s + nb, (size_t)(ne - nb))
            && (b + (ne - nb) == e || s[b + (ne - nb)] == ' ' || s[b + (ne - nb)] == '\t' || s[b + (ne - nb)] == '\r'))
          return next;
      }
      if (next == l) break;
    }
    return len;
  }
  if (n == 3 && !memcmp(s + w, "end", 3)) return pos;
  for (k = 0; names[k]; k++) {
    int kl = (int)strlen(names[k]);
    if (n >= kl && !memcmp(s + w, names[k], kl)) {
      int j = kl;
      while (j < n && isdigit((unsigned char)s[w + j])) j++; /* head1, item2 */
      if (j == n) { known = 1; break; }
    }
  }
  if (!known) { /* =TITLE, =AUTHOR: all capitals */
    known = n > 1;
    for (k = 0; k < n; k++) if (!isupper((unsigned char)s[w + k])) { known = 0; break; }
  }
  if (!known) return pos;
  e = p6_line_end(s, len, pos, &next);
  while (next < len) { /* the paragraph: up to a blank line */
    long l = next, b;
    e = p6_line_end(s, len, l, &next);
    b = l;
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r')) b++;
    if (b == e) return l;
    if (next == l) break;
  }
  return len;
}

/* rewrite every heredoc introducer to a quoted string literal and drop the
 * body, and blank out the Pod blocks (the newlines stay: line numbers); returns the transformed source, or @code
 * unchanged if there is neither */
static PN p6_expand_heredocs(Potion *P, PN code) {
  long len = (long)PN_STR_LEN(code);
  /* a private copy: GC may move the source PN while the output buffer grows */
  char *input = malloc((size_t)len + 1);
  if (!input) return code;
  memcpy(input, PN_STR_PTR(code), (size_t)len);
  input[len] = 0;
  PNAsm * volatile out = NULL;
  long pos = 0;
  int quote_state = 0;

  while (pos < len) {
    long next, line_end = p6_line_end(input, len, pos, &next);
    long scan = pos, emit = pos, body_cursor = next;
    int on_line = 0;
    P6Heredoc h;

    if (!quote_state) { /* not inside a string that spans lines */
      long pe = p6_pod_extent(input, len, pos), k;
      if (pe > pos) {
        if (!out) out = potion_asm_write(P, potion_asm_new(P), input, (size_t)pos);
        for (k = pos; k < pe; k++)
          if (input[k] == '\n') out = potion_asm_write(P, out, (char *)"\n", 1);
        pos = pe;
        continue;
      }
    }
    h.indent = 0;
    while (p6_find_heredoc(input, scan, line_end, &quote_state, &h)) {
      if (!p6_find_heredoc_body(input, len, &body_cursor, &h)) {
        free(input);
        return code; /* unterminated heredoc: leave the source as-is (a parse error later) */
      }
      if (out)
        out = potion_asm_write(P, out, input + emit, (size_t)(h.start - emit));
      else
        out = potion_asm_write(P, potion_asm_new(P), input, (size_t)h.start);
      out = p6_write_heredoc(P, out, input, &h);
      emit = h.end;
      scan = h.end;
      on_line++;
    }
    if (out)
      out = potion_asm_write(P, out, input + emit, (size_t)(next - emit));
    while (on_line-- > 0) /* a blank line for each delimiter line (the body lines are in the literal): the line numbers stay */
      out = potion_asm_write(P, out, (char *)"\n", 1);
    pos = body_cursor;
  }
  free(input);
  if (!out) return code;
  out = potion_asm_write(P, out, (char *)"", 1);
  out->len--;
  return (PN)out;
}

/* parse p6 source into a PVIP tree: a file checked out with CRLF line ends (Windows) is made LF (the pod and
 * heredoc rules expect LF), then the heredocs are expanded (q:to|DELIM| / qq:to<DELIM> -> a quoted string).
 * The source string is a live local, so the raw pointer stays valid through the parse (a collection could move it). */
static PVIPNode *p6_parse_src(Potion *P, pvip_t *pvip, PN src, PVIPString **error) {
  const char *s = PN_STR_PTR(src);
  int len = PN_STR_LEN(src);
  PN norm = src, toparse;
  PVIPNode *tree;
  int i, o = 0, cr = 0;
  for (i = 0; i + 1 < len; i++) if (s[i] == '\r' && s[i + 1] == '\n') { cr = 1; break; }
  if (cr) {
    char *lf = (char *)malloc(len + 1);
    if (!lf) potion_allocation_error();
    for (i = 0; i < len; i++) if (!(s[i] == '\r' && i + 1 < len && s[i + 1] == '\n')) lf[o++] = s[i];
    lf[o] = '\0';
    norm = PN_STRN(lf, o); /* copies the bytes into a GC object; lf can go */
    free(lf);
  }
  toparse = p6_expand_heredocs(P, norm);
  s = PN_STR_PTR(toparse);
  len = (int)PN_STR_LEN(toparse);
  tree = PVIP_parse_string(pvip, s, len, 0, error);
  (void)norm; (void)toparse;
  return tree;
}

/** syntax_parse -- entry point exported from libsyntax-p6.so
 *  Same signature as potion_parse / p2_parse.
 *  Parses @src as Perl 6 source and returns a PNSource AST (PN).
 */
PN syntax_parse(Potion *P, PN src, const char *filename) {
  pvip_t *pvip = pvip_new();
  pvip_set_filename(pvip, filename); /* $?FILE / $*FILE read it */
  PVIPString *error = NULL;
  PVIPNode *tree;
  PN result;

  DBG_v("\n-- pvip input(%d): %.*s\n", (int)PN_STR_LEN(src), (int)PN_STR_LEN(src), PN_STR_PTR(src));
  tree = p6_parse_src(P, pvip, src, &error);
  if (error || !tree) {
    fprintf(stderr, "%s: p6 parse error: %.*s\n",
            filename, error ? (int)error->len : 0, error ? error->buf : "");
    pvip_free(pvip);
    return PN_NIL;
  }
  if (getenv("P2_PVIP_DUMP")) PVIP_node_dump_sexp(tree); /* the parse tree, for translator work */
  if (p6_tree_junction(tree)) p6_junc_used = 1;
  p6_our_walk(tree, "");
  p6_tree_numv(tree, 0);
  result = pvip_to_pn(P, tree);
  /* top-level must be AST_CODE/AST_BLOCK (potion_source_compile rejects
   * anything else, returning PN_NIL, which then crashes potion_jit_proto on
   * a NIL proto) -- a comment/whitespace-only file parses to a bare NOP
   * (or any other single-statement root), so wrap it. */
  if (result != PN_NIL) {
    u8 part = PN_SRC(result)->part;
    if (part != AST_CODE && part != AST_BLOCK)
      result = potion_source(P, AST_CODE, PN_TUP(result), PN_NIL, PN_NIL, 1, PN_NIL);
  }
  { int i, k; /* the default expression nodes die with the tree */
    for (i = 0; i < p6_nclasses; i++)
      for (k = 0; k < p6_classes[i].n; k++) p6_classes[i].a[k].dexpr = NULL; }
  pvip_free(pvip);
  while (p6_nmod_pvip > 0) { /* the trees of the modules used by this program */
    p6_nmod_pvip--;
    pvip_free(p6_mod_pvip[p6_nmod_pvip]);
    free(p6_mod_path[p6_nmod_pvip]);
  }
  while (p6_nsnips > 0) pvip_free(p6_snips[--p6_nsnips]); /* the trees of the regex snippets */
  DBG_Pvi(result);
  return result;
}
