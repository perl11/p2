/** \file compile.c
 * transform the ast to simple two-address lua-like bytecode.
 * A full three-address VM with possible SSA form is not needed.
 * This is for highly dynamic languages, and the typed parts can be optimized differently.
 *
 * implement the PNSource (AST) and PNProto (closure) methods,
 * special signature handling (parsed extra) and compile, bytecode load and dump methods.
 * Some special control methods are handled here and not in the parser. We do not need 
 * lexed keywords, and are free to extend everything dynamically.
 *
 * (c) 2008 why the lucky stiff, the freelance professor
 * (c) 2014 perl11.com */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include "p2.h"
#include "internal.h"
#include "ast.h"
#include "opcodes.h"
#include "asm.h"
#ifdef WITH_EXTERN
#include <dlfcn.h>

/* f may already be old (promoted by a GC during the compile) while its tuples are young:
 * a push into f->FIELD needs the write barrier or the next GC leaves f->FIELD stale */
/* a value stored into a proto that a GC may have promoted meanwhile */
#define PN_SETF(f, fld, v) do { PN __v = (PN)(v); (f)->fld = __v; PN_TOUCH(f); } while (0)
#define PN_PUTF(f, fld, x) ({ PN_SIZE __pn = PN_PUT((f)->fld, (x)); PN_TOUCH(f); __pn; })
/* a constant of the proto's value pool. The pool is deduplicated by a linear search, which made the compile of a
 * long script quadratic (an 80000 statement SQL script spent 85% of its time here); a big pool is only searched
 * in its first and its last entries, where the names used everywhere and the nearby constants are. A duplicate
 * constant costs one slot. */
static PN_SIZE potion_put_value(Potion *P, PN tuple, PN x) {
  struct PNTuple *t = PN_GET_TUPLE(tuple);
  PN_SIZE n = t->len, i;
  if (n <= 256) return potion_tuple_push_unless(P, tuple, x);
  for (i = 0; i < 128; i++) if (t->set[i] == x) return i;
  for (i = n - 128; i < n; i++) if (t->set[i] == x) return i;
  potion_tuple_push(P, tuple, x);
  return PN_TUPLE_LEN(tuple) - 1;
}
#define PN_PUTV(f, x) ({ PN_SIZE __pn = potion_put_value(P, (f)->values, (x)); PN_TOUCH(f); __pn; })
/* a register number or an opcode while compiling: a full machine word. A narrower local (it was u8)
 * shares its stack slot with the stale bytes of an earlier pointer; that word can be the start of an
 * object, and the moving collector then rewrites it with the object's new address, changing the
 * register (`my @z = (@ary = split(//))` compiled its call at register 240 under P2_GCSTRESS=13) */
typedef size_t creg;
#endif

/* the proto may already be in the old generation: record it in the write barrier,
 * else a minor GC leaves f->asmb pointing to the moved/freed bytecode */
#define PN_ASM1(ins, _a)     do { f->asmb = (PN)potion_asm_op(P, (PNAsm *)f->asmb, (u8)ins, (int)_a, 0); PN_TOUCH(f); } while (0)
#define PN_ASM2(ins, _a, _b) do { f->asmb = (PN)potion_asm_op(P, (PNAsm *)f->asmb, (u8)ins, (int)_a, (int)_b); PN_TOUCH(f); } while (0)

const struct {
  const char *name;
  const u8 args;
} potion_ops[] = {
  {"noop", 0}, {"move", 2}, {"loadk", 2}, {"loadpn", 2}, {"self", 1},
  {"newtuple", 2}, {"gettuple", 2}, {"settuple", 2}, {"getlocal", 2}, {"setlocal", 2}, {"newlocal", 2},
  {"getupval", 2}, {"setupval", 2}, {"global", 2}, {"gettable", 2},
  {"settable", 2}, {"newlick", 2}, {"getpath", 2}, {"setpath", 2},
  {"add", 2}, {"sub", 2}, {"mult", 2}, {"div", 2}, {"mod", 2}, {"pow", 2},
  {"not", 1}, {"cmp", 2}, {"eq", 2}, {"neq", 2}, {"lt", 2}, {"lte", 2},
  {"gt", 2}, {"gte", 2}, {"bitn", 2}, {"bitl", 2}, {"bitr", 2}, {"def", 2},
  {"bind", 2}, {"msg", 2}, {"jump", 1}, {"test", 2}, {"testjmp", 2},
  {"notjmp", 2}, {"named", 2}, {"call", 2}, {"callset", 2}, {"tailcall", 2},
  {"return", 1}, {"proto", 2}, {"class", 2}, {"debug", 2}
};

/* does the tree make a closure (AST_PROTO)? Such an assignment must keep writing into the variable's box: the
 * closure may capture the variable it is assigned to (recursion). */
static void potion_has_proto_cb(Potion *P, PN node, void *ud) {
  if (PN_IS_PTR(node) && PN_VTYPE(node) == PN_TSOURCE && PN_PART(node) == AST_PROTO) *(int *)ud = 1;
}
static int potion_has_proto(Potion *P, PN tree) {
  int seen = 0;
  potion_ast_walk(P, tree, 0, potion_has_proto_cb, &seen);
  return seen;
}
/* 0 outside a compile, 1 in the main program's proto, >1 in a nested proto (sub/closure/eval):
 * a last/next whose target loop is not statically visible is compiled differently there, see
 * the break/continue cases (perl resolves the label at run time against the dynamic loop stack) */
static int c_compile_depth = 0;
/* goto LABEL (p5): the parser marks a labeled statement with the message `__glabel_NAME` and a goto with
 * `__goto_NAME`; both are resolved inside one proto (the compile depth tells the protos apart): a goto
 * to a label seen before jumps back, a later one is patched when the label comes, an unknown one dies */
#define C_GOTO_MAX 256
static struct { int depth; int pc; char name[64]; } c_glabels[C_GOTO_MAX], c_gotos[C_GOTO_MAX];
static int c_glabeln, c_goton;
static void potion_goto_label(Potion *P, struct PNProto *f, const char *name) {
  int i, pc = PN_OP_LEN(f->asmb);
  for (i = 0; i < c_goton; i++)
    if (c_gotos[i].depth == c_compile_depth && !strcmp(c_gotos[i].name, name)) {
      PN_OP_AT(f->asmb, c_gotos[i].pc).a = (pc - c_gotos[i].pc) - 1;
      c_gotos[i--] = c_gotos[--c_goton];
    }
  if (c_glabeln < C_GOTO_MAX) {
    c_glabels[c_glabeln].depth = c_compile_depth; c_glabels[c_glabeln].pc = pc;
    snprintf(c_glabels[c_glabeln].name, sizeof c_glabels[0].name, "%s", name);
    c_glabeln++;
  }
}
/* emits the jump; returns 0 when the label is behind (the jump is complete) */
static int potion_goto_jump(Potion *P, struct PNProto *f, const char *name) {
  int i, pc = PN_OP_LEN(f->asmb);
  for (i = c_glabeln - 1; i >= 0; i--)
    if (c_glabels[i].depth == c_compile_depth && !strcmp(c_glabels[i].name, name)) {
      PN_ASM1(OP_JMP, (c_glabels[i].pc - pc) - 1);
      return 0;
    }
  if (c_goton < C_GOTO_MAX) {
    c_gotos[c_goton].depth = c_compile_depth; c_gotos[c_goton].pc = pc;
    snprintf(c_gotos[c_goton].name, sizeof c_gotos[0].name, "%s", name);
    c_goton++;
  }
  PN_ASM1(OP_JMP, 0);
  return 1;
}

///\memberof PNProto
/// tree method of PNProto
///\return the original PNSource AST for the closure
PN potion_proto_tree(Potion *P, PN cl, PN self) {
  return PN_PROTO(self)->tree;
}

///\memberof PNProto
/// call method of PNProto. i.e. apply - bind args to a closure.
///\param args
PN potion_proto_call(Potion *P, PN cl, PN self, PN args) {
  return potion_vm(P, self, P->lobby, args, 0, NULL);
}

///\return string of the sig tuple. "arg1=o,arg2=o"
PN potion_sig_string(Potion *P, PN cl, PN sig) {
  PN out = potion_byte_str(P, "");
  if (PN_IS_TUPLE(sig)) {
    int nextdef = 0;
    struct PNTuple * volatile t = ((struct PNTuple *)potion_fwd(sig));
    if (t->len != 0) {
      PN_SIZE i, comma=0;
      for (i = 0; i < t->len; i++) {
	PN v = (PN)t->set[i];
	if (PN_IS_INT(v)) {
          // currently types are still encoded as NUM, TODO: support VTABLE also
	  int c = PN_INT(v); comma=0;
	  if (c == '.')      // is end
	    pn_printf(P, out, ".");
	  else if (c == '|') // is optional
	    pn_printf(P, out, "|");
	  else if (c == ':') { nextdef = 1;
	    pn_printf(P, out, ":"); // is default
	  }
	  else {
	    if (comma++) pn_printf(P, out, ",");
	    if (nextdef) { nextdef = 0;
	      pn_printf(P, out, "=");
	      potion_bytes_obj_string(P, out, v);
	    } else
	      pn_printf(P, out, "=%c", c);
	  }
	} else {
	  if (comma++) pn_printf(P, out, ",");
	  if (nextdef)
	    { nextdef = 0; pn_printf(P, out, "="); }
	  potion_bytes_obj_string(P, out, v);
	}}}}
  return PN_STR_B(out);
}

///\memberof PNProto
/// string method of PNProto. ascii dump of a function definition
PN potion_proto_string(Potion *P, PN cl, PN self) {
  vPN(Proto) t = (struct PNProto *)self;
  int x = 0;
  PN_SIZE num = 1;
  PN_SIZE numcols;
  PN out = potion_byte_str(P, "; function definition");
  #ifdef JIT_DEBUG
  pn_printf(P, out, ": %p; %u bytes\n", t, PN_FLEX_SIZE(t->asmb));
  #else
  pn_printf(P, out, ": %u bytes\n", PN_FLEX_SIZE(t->asmb));
  #endif
  if (t->name)
    pn_printf(P, out, "; %s(", PN_STR_PTR(t->name));
  else
    pn_printf(P, out, "; (");
  potion_bytes_obj_string(P, out, potion_sig_string(P, cl, t->sig));
  pn_printf(P, out, ") %lld registers\n", (long long)PN_INT(t->stack));
  PN_TUPLE_EACH(t->paths, i, v, {
    pn_printf(P, out, ".path /");
    v = PN_TUPLE_AT(t->values, PN_INT(v));
    potion_bytes_obj_string(P, out, v);
    pn_printf(P, out, " ; %u\n", i);
  });
  PN_TUPLE_EACH(t->locals, i, v, {
    pn_printf(P, out, ".local ");
    potion_bytes_obj_string(P, out, v);
    pn_printf(P, out, " ; %u\n", i);
  });
  PN_TUPLE_EACH(t->upvals, i, v, {
    pn_printf(P, out, ".upval ");
    potion_bytes_obj_string(P, out, v);
    pn_printf(P, out, " ; %u\n", i);
  });
  PN_TUPLE_EACH(t->values, i, v, {
    pn_printf(P, out, ".value ");
    potion_bytes_obj_string(P, out, v);
    pn_printf(P, out, " ; %u\n", i);
  });
  PN_TUPLE_EACH(t->protos, i, v, {
    potion_bytes_obj_string(P, out, v);
  });
  numcols = (int)ceil(log10(PN_FLEX_SIZE(t->asmb) / sizeof(PN_OP)));
  for (x = 0; x < PN_FLEX_SIZE(t->asmb) / sizeof(PN_OP); x++) {
    const int commentoffset = 20;
    int width = pn_printf(P, out, "[%*u] %-8s %d",
      numcols, num, potion_ops[PN_OP_AT(t->asmb, x).code].name, PN_OP_AT(t->asmb, x).a);

    if (potion_ops[PN_OP_AT(t->asmb, x).code].args > 1)
      width += pn_printf(P, out, " %d", PN_OP_AT(t->asmb, x).b);

    if (width < commentoffset)
      pn_printf(P, out, "%*s", commentoffset - width, "");
    else
      pn_printf(P, out, " ");

    // TODO: Byte code listing: instead of using tabs, pad with spaces to make everything line up
    switch (PN_OP_AT(t->asmb, x).code) {
      case OP_JMP:
        pn_printf(P, out, "; to %d", num + PN_OP_AT(t->asmb, x).a + 1);
        break;
      case OP_NOTJMP:
      case OP_TESTJMP:
        pn_printf(P, out, "; to %d", num + PN_OP_AT(t->asmb, x).b + 1);
        break;
      case OP_LOADPN:
        pn_printf(P, out, "; ");
        potion_bytes_obj_string(P, out, PN_OP_AT(t->asmb, x).b);
        break;
      case OP_LOADK:
        pn_printf(P, out, "; ");
        potion_bytes_obj_string(P, out, PN_TUPLE_AT(t->values, PN_OP_AT(t->asmb, x).b));
        break;
      case OP_SETLOCAL:
      case OP_NEWLOCAL:
      case OP_GETLOCAL:
        pn_printf(P, out, "; ");
        potion_bytes_obj_string(P, out, PN_TUPLE_AT(t->locals, PN_OP_AT(t->asmb, x).b));
        break;
    }
    pn_printf(P, out, "\n");
    num++;
  }
  //pn_printf(P, out, "\n");
  pn_printf(P, out, "; function end\n");
  return PN_STR_B(out);
}

#define PN_REG(f, reg) \
  if (reg >= PN_INT(f->stack)) \
    f->stack = PN_NUM(reg + 1)
#ifdef P2XXX
// uses global PN_SRC(t)
#define PN_ARG(n, reg) \
  if (PN_PART(t->a[n]) == AST_LIST && PN_PART(PN_TUPLE_AT(PN_S(t->a[n],0), 0)) == AST_EXPR) { \
    PN test = PN_S(PN_TUPLE_AT(PN_S(t->a[n],0), 0), 0);			\
    if (!PN_IS_NIL(test)) {						\
      DBG_c("list (expr %s) => %s\n", AS_STR(test), AS_STR(test));	\
      PN_TUPLE_EACH(test, i, v, {					\
	  potion_source_asmb(P, f, loop, 0, PN_SRC(v), reg); });	\
    }									\
  } else {								\
    potion_source_asmb(P, f, loop, 0, t->a[n], reg);			\
  }
#else
#define PN_ARG(n, reg) \
  if (PN_PART(t->a[n]) == AST_EXPR && PN_TUPLE_LEN(PN_S(t->a[n],0)) == 1 && PN_PART(PN_TUPLE_AT(PN_S(t->a[n],0), 0)) == AST_LIST) { \
    PN test = PN_S(PN_TUPLE_AT(PN_S(t->a[n],0), 0), 0);			\
    if (!PN_IS_NIL(test)) {						\
      DBG_c("expr (list %s) => %s\n", AS_STR(test), AS_STR(test));	\
      PN_TUPLE_EACH(test, i, v, {					\
	  potion_source_asmb(P, f, loop, 0, PN_SRC(v), reg); });	\
    }									\
  } else {								\
    potion_source_asmb(P, f, loop, 0, t->a[n], reg);			\
  }
#endif
#define PN_BLOCK(reg, blk, sig) ({ \
  PN block = potion_send(blk, PN_compile, (PN)f, sig); \
  PN_SIZE num = PN_PUTF(f, protos, block); \
  DBG_c("protos => %u\n", num); \
  PN_ASM2(OP_PROTO, reg, num); \
  PN_TUPLE_EACH(((struct PNProto *)block)->upvals, i, v, { \
    /* a local hides an upvalue of the same name (read before the local was made), as in PN_UPVAL */ \
    PN_SIZE numl_ = PN_GET(f->locals, v); \
    DBG_c("upvals %s <= local %d\n", AS_STR(v), (int)numl_); \
    if (numl_ != PN_NONE) PN_ASM2(OP_GETLOCAL, reg, numl_); \
    else                  PN_ASM2(OP_GETUPVAL, reg, PN_GET(f->upvals, v)); \
  }); \
})
#ifdef P2
/* NAME is a local of F or of a proto around it (no upvalue is made): p5's $_ is the lobby global unless a
 * map/grep block or a sub signature binds it */
static int potion_name_bound(Potion *P, struct PNProto *f, PN name) {
  vPN(Proto) up = f;
  if (PN_GET(f->locals, name) != PN_NONE || PN_GET(f->upvals, name) != PN_NONE) return 1;
  while (PN_IS_PROTO(up->source)) {
    up = (struct PNProto *)up->source;
    if (PN_GET(up->locals, name) != PN_NONE) return 1;
  }
  return 0;
}
#endif
#ifdef P2
/* `use sql { .. }` (p5): MSG __sql (a closure of the statements) or __sqlrun (run them here) with the
 * SQL text in a VALUE. The sql syntax library turns the text into a block of sqlquery calls (sql_embed)
 * whose parameters are __sqlvar(NAME) nodes, compiled in this scope; 0 for any other message */
static int potion_sql_kind(PN name) {
  if (!PN_IS_STR(name)) return 0;
  if (PN_STR_LEN(name) == 5 && !memcmp(PN_STR_PTR(name), "__sql", 5)) return 1;
  if (PN_STR_LEN(name) == 8 && !memcmp(PN_STR_PTR(name), "__sqlrun", 8)) return 2;
  return 0;
}
static PN potion_sql_block(Potion *P, struct PNSource *t) {
  static PN (*embed)(Potion *, PN, char *);
  PN b;
  if (!embed) {
    void *h = potion_dlopen_find(P, "libsyntax-sql");
    if (h) embed = (PN (*)(Potion *, PN, char *))dlsym(h, "sql_embed");
    if (!embed) potion_syntax_error(P, t, "%s", "use sql needs the sql syntax (libsyntax-sql, built with sqlite3)");
  }
  b = embed(P, PN_S(PN_S(t, 1), 0), "<use sql>");
  if (b == PN_NIL) potion_syntax_error(P, t, "%s", "syntax error in the use sql block");
  return b;
}
#endif
#define PN_UPVAL(name) ({ \
  PN_SIZE numl = PN_GET(f->locals, name); \
  DBG_c("locals %s <= %d\n", AS_STR(name), (int)numl); \
  PN_SIZE numup = PN_NONE; \
  if (numl == PN_NONE) { \
    numup = PN_GET(f->upvals, name); \
    if (numup == PN_NONE) { \
      DBG_c("upvals %s <= -1\n", AS_STR(name));	\
      vPN(Proto) up = f; \
      int depth = 1; \
      while (PN_IS_PROTO(up->source)) { \
        up = (struct PNProto *)up->source; \
        if (PN_NONE != (numup = PN_GET(up->locals, name))) break; \
        depth++; \
      } \
      DBG_c("locals %s <= %d\n", AS_STR(name), (int)numup); \
      if (numup != PN_NONE) { \
        up = f; \
        while (depth--) { \
          up->upvals = PN_PUSH(up->upvals, name); \
	  DBG_c("upvals %s =>\n", AS_STR(name)); \
          up = (struct PNProto *)up->source; \
        } \
      } \
      numup = PN_GET(f->upvals, name); \
      DBG_c("upvals %s <= %d\n", AS_STR(name), (int)numup);	\
    } \
  } \
  numup; \
})
#define PN_ARG_TABLE(args, reg, inc) potion_arg_asmb(P, f, loop, args, &reg, inc)
#define SRC_TUPLE_AT(src,i)  PN_SRC(PN_TUPLE_AT(PN_S(src,0), i))
#define PN_ASM_DEBUG(REG, T) REG = potion_source_debug(P, f, T, REG)

/// insert DEBUG ops for every new line
creg potion_source_debug(Potion *P, struct PNProto * volatile f, struct PNSource * volatile t, creg reg) {
  static PNType lineno = 0;
  if (PN_DEBUGGING(P) && t && t->loc.lineno != lineno && t->loc.lineno > 0) {
    PN_SIZE num = PN_PUTF(f, debugs, (PN)t);
    PN_ASM2(OP_DEBUG, reg, num);
    lineno = t->loc.lineno;
    DBG_c("debug %s :%d\n", PN_STR_PTR(potion_send(t, PN_name)), lineno);
  }
  return reg;
}

#define MAX_JUMPS 1024
/// jump table for loops, for the 2 args b and c
/// Note: only statically allocated (max 1024)
struct PNLoop {
  int bjmps[MAX_JUMPS];
  int cjmps[MAX_JUMPS];
  int rjmps[MAX_JUMPS];

  int bjmpc;  ///< count of b jumps (abc regs)
  int cjmpc;  ///< count of c jumps (abc regs)
  int rjmpc;  ///< count of redo jumps
  int redo_at; ///< op offset of the redo target (the body start, or a `__redo` marker in the body)
  struct PNLoop *parent; ///< the enclosing loop, for last/next LABEL
  PN label;   ///< the loop's label (a string) or PN_NIL
};

/// the loop a break/continue leaves: the innermost, or with a label argument (last LABEL) the
/// enclosing loop with that label; NULL if there is none
static struct PNLoop *potion_loop_target(struct PNLoop *loop, struct PNSource *t) {
  PN args = PN_S(t, 1), lbl;
  if (args == PN_NIL || !PN_IS_PTR(args) || PN_VTYPE(args) != PN_TSOURCE) return loop;
  lbl = PN_S(args, 0);
  if (PN_IS_TUPLE(lbl) && PN_TUPLE_LEN(lbl) > 0) lbl = PN_S(PN_TUPLE_AT(lbl, 0), 0);
  for (; loop != NULL; loop = loop->parent)
    if (loop->label != PN_NIL && PN_IS_STR(lbl) && PN_STR_LEN(loop->label) == PN_STR_LEN(lbl) &&
        !memcmp(PN_STR_PTR(loop->label), PN_STR_PTR(lbl), PN_STR_LEN(lbl)))
      return loop;
  return NULL;
}
/// the label of a loop statement: its body starts with a `__label_NAME` pseudo message
/// (see label in syn/syntax-p5.y), which compiles to nothing
static PN potion_pat_label_stmt, potion_pat_label;
static PN potion_loop_label(Potion *P, PN body) {
  PN caps[PN_AST_CAPS];
  if (!potion_pat_label) { /* EXPR[ ?0 ] and MSG "__label_*" */
    potion_pat_label_stmt = potion_source(P, AST_EXPR, PN_TUP(potion_ast_wild(P, 0)), PN_NIL, PN_NIL, 0, PN_NIL);
    potion_gc_root(P, &potion_pat_label_stmt);
    potion_pat_label = potion_source(P, AST_MSG, PN_STR("__label_*"), potion_ast_wild(P, -1), potion_ast_wild(P, -1), 0, PN_NIL);
    potion_gc_root(P, &potion_pat_label);
  }
  if (!PN_IS_PTR(body) || PN_VTYPE(body) != PN_TSOURCE || PN_S(body, 0) == PN_NIL || !PN_IS_TUPLE(PN_S(body, 0)) ||
      PN_TUPLE_LEN(PN_S(body, 0)) == 0)
    return PN_NIL;
  if (potion_ast_match(P, potion_pat_label_stmt, PN_TUPLE_AT(PN_S(body, 0), 0), caps, 0) &&
      potion_ast_match(P, potion_pat_label, caps[0], caps, 0)) {
    PN m = PN_TUPLE_AT(PN_S(PN_TUPLE_AT(PN_S(body, 0), 0), 0), 0);
    return potion_str2(P, PN_STR_PTR(PN_S(m, 0)) + 8, PN_STR_LEN(PN_S(m, 0)) - 8);
  }
  return PN_NIL;
}

void potion_source_asmb(Potion *, struct PNProto * volatile, struct PNLoop *, PN_SIZE, struct PNSource * volatile, creg);

void potion_arg_asmb(Potion *P, struct PNProto * volatile f, struct PNLoop *loop, PN args, creg *reg, int inc) {
  if (args != PN_NIL) {
    if (PN_PART(args) == AST_LIST) {
      args = PN_S(args,0);
      if (!PN_IS_NIL(args)) {
        creg freg = *reg, sreg = *reg + PN_TUPLE_LEN(args) + 1;
	DBG_c("ARGLIST %d %d\n", freg, sreg);
        PN_TUPLE_EACH(args, i, v, {
          /* a front end handed over a raw value instead of a tree node: an undef argument */
          if (!(PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE)) v = potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, 0, PN_NIL);
          if (inc) {
            (*reg)++;
            if (PN_PART(v) == AST_ASSIGN) {
              vPN(Source) lhs = PN_SRC(PN_S(v,0));
	      potion_source_asmb(P, f, loop, 0, PN_SRC(v)->a[1], sreg + 1);
              if (lhs->part == AST_EXPR && PN_TUPLE_LEN(PN_S(lhs,0)) == 1)
              {
                lhs = SRC_TUPLE_AT(lhs, 0);
		PN_ASM_DEBUG(sreg, lhs);
                if (lhs->part == AST_MSG || lhs->part == AST_VALUE) {
                  PN_OP op; op.a = PN_S(lhs,0); //12 bit!
                  if (!PN_IS_PTR(PN_S(lhs,0)) && PN_S(lhs,0) == op.a) {
                    PN_ASM2(OP_LOADPN, sreg, PN_S(lhs,0));
                  } else {
                    PN_SIZE num = PN_PUTV(f, PN_S(lhs,0));
                    DBG_c("values %d %s => %d\n", sreg, AS_STR(lhs->a[0]), (int)num);
                    PN_ASM2(OP_LOADK, sreg, num);
                  }
                  lhs = NULL;
                }
              }

              if (lhs != NULL)
                potion_source_asmb(P, f, loop, 0, lhs, sreg);

              PN_ASM2(OP_NAMED, freg - 1, sreg + 1);
              PN_REG(f, sreg + 1);
            } else
              potion_source_asmb(P, f, loop, 0, PN_SRC(v), *reg);
          } else
            potion_source_asmb(P, f, loop, 0, PN_SRC(v), *reg);
        });
      }
    } else {
      if (inc) (*reg)++;
      potion_source_asmb(P, f, loop, 0, PN_SRC(args), *reg);
    }
  } else {
    if (inc) (*reg)++;
    PN_ASM_DEBUG(*reg, PN_SRC(args));
    PN_ASM2(OP_LOADPN, *reg, args);
  }
}

void potion_source_asmb(Potion *P, struct PNProto * volatile f, struct PNLoop *loop, PN_SIZE count,
                        struct PNSource * volatile t, creg reg) {
  //PN fname = 0;
  PN_REG(f, reg);
  PN_ASM_DEBUG(reg, t);
  switch (t->part) {
    case AST_CODE:
    case AST_BLOCK:
      if (PN_S(t,0) != PN_NIL) {
        DBG_c("%s %u %s\n", t->part == AST_CODE?"code":"block", reg,
	      t->part == AST_CODE?"":AS_STR(PN_S(t,0)));
        PN_TUPLE_EACH(PN_S(t,0), i, v, {
          potion_source_asmb(P, f, loop, 0, PN_SRC(v), reg);
        });
      }
    break;

    case AST_EXPR:
      if (PN_S(t,0) != PN_NIL) {
	PN e = PN_S(t,0);
        DBG_c("expr %u %s\n", reg, AS_STR(e));
        PN_TUPLE_EACH(e, i, v, {
	  potion_source_asmb(P, f, loop, i, PN_SRC(v), reg);
        });
      }
    break;

    case AST_PROTO: {
      PN body = PN_S(t,1);
      if (!(PN_IS_PTR(body) && PN_VTYPE(body) == PN_TSOURCE)) /* a front end handed over no tree: an empty body */
        body = potion_source(P, AST_BLOCK, PN_TUP0(), PN_NIL, PN_NIL, 0, PN_NIL);
      PN_BLOCK(reg, body, PN_S(t,0));
    }
    break;

    case AST_VALUE: {
      vPN(Source) a = PN_S_(t,0);
      PN_OP op; op.a = PN_S(t,0); // but 12bit only
      if (!PN_IS_PTR(a) && (PN)a == (PN)op.a) {
        PN_ASM2(OP_LOADPN, reg, PN_S(t,0));
      } else if (a != PN_NIL && PN_IS_PTR(a)
                 && PN_VTYPE(a) == PN_TSOURCE
                 && PN_PART(a) == AST_LICK && PN_PART(a->a[0]) == AST_MSG) {
        vPN(Source) msg = a->a[0];
        PN tpl = PN_S(msg, 0);
        // locals or upvals. locals alone broke nbody
        PN_SIZE num = PN_UPVAL(tpl);
        creg opcode =  OP_GETUPVAL;
        PN key = PN_S(PN_TUPLE_AT(a->a[1]->a[0], 0), 0);
        if (num == PN_NONE) {
          num = PN_PUTF(f, locals, tpl);
          DBG_c("locals %s => %d\n", AS_STR(tpl), (int)num);
          opcode = OP_GETLOCAL;
        }
        PN_ASM2(opcode, reg, num);
        if (PN_VTYPE(key) == PN_TSTRING) { // a[k] a variable
          num = PN_PUTF(f, locals, key);
          DBG_c("locals %s => %d\n", PN_STR_PTR(key), (int)num);
          PN_ASM2(OP_GETLOCAL, reg+1, num);
          num = reg+1;
          DBG_c("gettuple %d %d %s[%s]\n", reg, num, PN_STR_PTR(tpl), PN_STR_PTR(key));
          PN_ASM2(OP_GETTUPLE, reg, num | ASM_TPL_IMM);
          PN_REG(f, reg + 1);
        } else { // a[0] constant, could to be optimized in jit
          assert(PN_VTYPE(key) == PN_TSOURCE && PN_PART(key) == AST_VALUE);
          PN k = PN_S(key, 0);
          if (PN_IS_INT(k)) {
            if (PN_INT(k) >= ASM_TPL_IMM || PN_INT(k) < 0) {
              num = PN_PUTV(f, k);
              PN_ASM2(OP_LOADK, reg+1, num);
              DBG_c("values %lld => %d\n", (long long)PN_INT(k), (int)num);
              num = reg + 1;
              PN_REG(f, reg + 1);
            } else {
              num = PN_INT(k);
            }
            DBG_c("gettuple %d %d %s[%lld]\n", reg, num, PN_STR_PTR(tpl), (long long)PN_INT(k));
            PN_ASM2(OP_GETTUPLE, reg, num);
          } else {
            num = PN_PUTV(f, k); // op.b has 12 bits
            PN_ASM2(OP_LOADK, reg+1, num);
            DBG_c("values \"%s\" => %d\n", PN_STR_PTR(k), (int)num);
            num = reg+1;
            DBG_c("gettable %d %d %s[\"%s\"]\n", reg, num, PN_STR_PTR(tpl), PN_STR_PTR(k));
            PN_ASM2(OP_GETTABLE, reg, num);
            PN_REG(f, reg + 1);
          }
        }
      } else {
        PN_SIZE num = PN_PUTV(f, (PN)a);
	DBG_c("values %d %s => %d\n", reg, AS_STR(a), (int)num);
        PN_ASM2(OP_LOADK, reg, num);
      }
      if (PN_S(t,1) != PN_NIL && a->part != AST_LICK) {
        creg breg = reg;
        PN_ASM1(OP_SELF, ++breg);
        PN_ARG_TABLE(PN_S(t,1), breg, 1);
        if (PN_S(t,2) != PN_NIL) {
          breg++;
          PN_BLOCK(breg, PN_S(t,2), PN_NIL);
        }
        DBG_c("; call %d %d VALUE\n", reg, breg);
        PN_ASM2(OP_CALL, reg, breg);
      }
    }
    break;

    case AST_ASSIGN: {
      vPN(Source) lhs = t->a[0];
      PN_SIZE num = PN_NONE, c = count;
      creg opcode = OP_GETUPVAL, breg = reg;
      int fresh_local = 0; /* this assignment creates the local: a new variable each time it runs */
      int sess_elem = 0;   /* an element of a p2 -d session or package array or hash: its container is a lobby global */
#ifdef P2
      if (t->a[2] == (vPN(Source))PN_NUM(2) || t->a[2] == (vPN(Source))PN_NUM(3)) /* my ($a, @b) = ..: a list target is EXPR[MSG] */
        while (lhs->part == AST_EXPR && PN_IS_TUPLE(PN_S(lhs,0)) && PN_TUPLE_LEN(PN_S(lhs,0)) == 1 &&
               PN_IS_PTR(PN_TUPLE_AT(PN_S(lhs,0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(lhs,0), 0)) == PN_TSOURCE)
          lhs = (vPN(Source))PN_TUPLE_AT(PN_S(lhs,0), 0);
      if ((t->a[2] == (vPN(Source))PN_NUM(2) || t->a[2] == (vPN(Source))PN_NUM(3)) && lhs->part == AST_MSG && lhs->a[1] == PN_NIL && PN_IS_STR(PN_S(lhs,0))) {
        /* `my $x = E` (p5_decl_mark): a local of this function, also when a function around it has a $x;
         * E is compiled first, it still sees the outer $x (perl's `my $x = $x`) */
        potion_source_asmb(P, f, loop, 0, t->a[1], reg);
        num = PN_GET(f->locals, PN_S(lhs,0));
        if (num == PN_NONE) num = PN_PUTF(f, locals, PN_S(lhs,0));
        { /* a fresh variable each time (a closure of a loop body gets its own), unless a sub made before
           * captured it (a predeclared sub of the file reads this variable) */
          int captured = potion_has_proto(P, (PN)t->a[1]);
          PN_SIZE pi;
          for (pi = 0; !captured && PN_IS_TUPLE(f->protos) && pi < PN_TUPLE_LEN(f->protos); pi++) {
            PN pr = PN_TUPLE_AT(f->protos, pi);
            if (PN_IS_PROTO(pr) && PN_GET(PN_PROTO(pr)->upvals, PN_S(lhs,0)) != PN_NONE) captured = 1;
          }
          if (t->a[2] == (vPN(Source))PN_NUM(3)) captured = 0; /* p6: the loop variable after its loop, never the box a closure of the loop took */
          PN_ASM2(captured ? OP_SETLOCAL : OP_NEWLOCAL, reg, num);
        }
        PN_REG(f, reg);
        break;
      }
#endif

      if (lhs->part == AST_EXPR) {
        unsigned long i = 0;
        c = PN_TUPLE_LEN(PN_S(lhs,0)) - 1;
        DBG_c("assign expr [%llu]\n", (unsigned long long)c);
        for (i = 0; i < c; i++) {
          potion_source_asmb(P, f, loop, i, SRC_TUPLE_AT(lhs, i), reg);
        };
        lhs = SRC_TUPLE_AT(lhs, c);
	PN_ASM_DEBUG(reg, lhs);
      }

      if (lhs->part == AST_MSG || lhs->part == AST_QUERY) {
#ifndef P2
        char first_letter = PN_STR_PTR(PN_S(lhs,0))[0];
#endif
	DBG_c("assign %s '%s'\n", lhs->part == AST_MSG?"msg":"query",
	      AS_STR(PN_S(lhs,0)));
	/* globals are different in potion and p2 */
#ifndef P2
        if ((first_letter & 0x80) == 0 && isupper((unsigned char)first_letter)) {
          num = PN_PUTV(f, PN_S(lhs,0));
	  DBG_c("values %d %s => %d\n", breg, AS_STR(lhs->a[0]), (int)num);
          PN_ASM2(OP_LOADK, breg, num);
          opcode = OP_GLOBAL;
          num = ++breg;
        } else
#endif
#ifdef P2
	/* the punctuation variables ($\ $, $/ $; $@ $! ...) are lobby globals: the natives read them, and
	 * a read compiled before the first assignment is a global read anyway */
	if (c == 0 && lhs->part == AST_MSG && PN_IS_STR(PN_S(lhs,0)) && PN_STR_LEN(PN_S(lhs,0)) > 7 &&
	    !strncmp(PN_STR_PTR(PN_S(lhs,0)) + 1, "REPL::", 6)) {
	  /* the variables of the p2 -d loop: the parser names them $REPL::x, @REPL::a, %REPL::h (p5_vn) */
          num = PN_PUTV(f, PN_S(lhs,0));
          if (lhs->a[1] == PN_NIL) {
            PN_ASM2(OP_LOADK, breg, num);
            opcode = OP_GLOBAL;
            num = ++breg;
          } else
            sess_elem = 1;
        } else
	if (c == 0 && lhs->part == AST_MSG && PN_SYNTAX(P) == MODE_P2 && PN_IS_STR(PN_S(lhs,0)) && PN_STR_LEN(PN_S(lhs,0)) > 3 &&
	    (PN_STR_PTR(PN_S(lhs,0))[0] == '@' || PN_STR_PTR(PN_S(lhs,0))[0] == '%') && strstr(PN_STR_PTR(PN_S(lhs,0)), "::") &&
	    !potion_name_bound(P, f, PN_S(lhs,0))) {
	  /* @Pkg::a, %Pkg::h: the package variables of p5 are lobby globals, as $Pkg::x (the parser creates a missing one: p5gcont) */
          num = PN_PUTV(f, PN_S(lhs,0));
          if (lhs->a[1] == PN_NIL) {
            PN_ASM2(OP_LOADK, breg, num);
            opcode = OP_GLOBAL;
            num = ++breg;
          } else
            sess_elem = 1;
        } else
	if (c == 0 && lhs->part == AST_MSG && PN_IS_STR(PN_S(lhs,0)) && 
	    ((PN_STR_LEN(PN_S(lhs,0)) == 2 && PN_STR_PTR(PN_S(lhs,0))[0] == '$' && ispunct((unsigned char)PN_STR_PTR(PN_S(lhs,0))[1]) &&
	      (PN_STR_PTR(PN_S(lhs,0))[1] != '_' || !potion_name_bound(P, f, PN_S(lhs,0)))) ||
	     /* $^I, $^W ...: caret variables (not $^H, the compile time hints) */
	     (PN_STR_LEN(PN_S(lhs,0)) == 3 && PN_STR_PTR(PN_S(lhs,0))[0] == '$' && PN_STR_PTR(PN_S(lhs,0))[1] == '^' &&
	      PN_STR_PTR(PN_S(lhs,0))[2] != 'H') ||
	     /* $Pkg::VERSION: read by Pkg->VERSION (lib/p5/p5oo.c) */
	     (PN_STR_LEN(PN_S(lhs,0)) > 10 && PN_STR_PTR(PN_S(lhs,0))[0] == '$' &&
	      !strcmp(PN_STR_PTR(PN_S(lhs,0)) + PN_STR_LEN(PN_S(lhs,0)) - 9, "::VERSION")) ||
	     /* $Pkg::x: a package variable is a global (an eval STRING or a sub assigns the same variable), unless a
	        local of that name exists already */
	     (PN_STR_LEN(PN_S(lhs,0)) > 3 && PN_STR_PTR(PN_S(lhs,0))[0] == '$' && strstr(PN_STR_PTR(PN_S(lhs,0)), "::") &&
	      lhs->a[1] == PN_NIL && !potion_name_bound(P, f, PN_S(lhs,0)) &&
	      PN_SYNTAX(P) != MODE_P6) ||
	     /* p6: our $x / @x / %x of a package is the global $Pkg::x */
	     (PN_STR_LEN(PN_S(lhs,0)) > 3 && strchr("$@%", PN_STR_PTR(PN_S(lhs,0))[0]) && strstr(PN_STR_PTR(PN_S(lhs,0)), "::") &&
	      lhs->a[1] == PN_NIL && PN_SYNTAX(P) == MODE_P6) ||
	     /* *FH: the bareword file handle of open(FH, ..) inside a sub is the global handle, not a local of the sub */
	     (PN_STR_LEN(PN_S(lhs,0)) > 1 && PN_STR_PTR(PN_S(lhs,0))[0] == '*' && lhs->a[1] == PN_NIL) ||
	     /* $*X: the dynamic variables of p6 are lobby globals, saved and restored by the block that declares them (syn/pvip_to_pn.c) */
	     (PN_STR_LEN(PN_S(lhs,0)) > 2 && PN_STR_PTR(PN_S(lhs,0))[1] == '*' && strchr("$@%", PN_STR_PTR(PN_S(lhs,0))[0]) &&
	      lhs->a[1] == PN_NIL && PN_SYNTAX(P) == MODE_P6) ||
	     /* @INC = (..): the module search path (and its code hooks) is the global */
	     (PN_STR_LEN(PN_S(lhs,0)) == 4 && !strcmp(PN_STR_PTR(PN_S(lhs,0)), "@INC") && lhs->a[1] == PN_NIL) ||
	     /* $a / $b without a `my`: the sort variables are lobby globals, also when a sub or closure assigns them */
	     (PN_STR_LEN(PN_S(lhs,0)) == 2 && PN_STR_PTR(PN_S(lhs,0))[0] == '$' && (PN_STR_PTR(PN_S(lhs,0))[1] == 'a' || PN_STR_PTR(PN_S(lhs,0))[1] == 'b') &&
	      lhs->a[1] == PN_NIL && t->a[2] != (vPN(Source))PN_NUM(2) && !potion_name_bound(P, f, PN_S(lhs,0)) &&
	      PN_SYNTAX(P) != MODE_P6))) {
          num = PN_PUTV(f, PN_S(lhs,0));
          PN_ASM2(OP_LOADK, breg, num);
          opcode = OP_GLOBAL;
          num = ++breg;
        } else
#endif
	if (c == 0) {
          num = PN_UPVAL(PN_S(lhs,0));
          if (num == PN_NONE) {
            { PN_SIZE nloc = PN_TUPLE_LEN(f->locals);
              num = PN_PUTF(f, locals, PN_S(lhs,0));
              fresh_local = PN_TUPLE_LEN(f->locals) > nloc; }
	    DBG_c("locals %s => %d\n", AS_STR(lhs->a[0]), (int)num);
            opcode = OP_GETLOCAL;
#if 0 // store func names
	    if (lhs->part == AST_MSG) {
	      PN rhs = PN_TUPLE_AT(f->locals, num);
	      PN fname = PN_S(lhs,0);
	      DBG_c("getlocal %s %ld = %s\n",
	            PN_STR_PTR(fname), PN_INT(num), AS_STR(rhs));
            }
#endif
          }
        } else {
          num = PN_PUTV(f, PN_S(lhs,0));
	  DBG_c("values %d %s => %d\n", breg+1, AS_STR(lhs->a[0]), (int)num);
          PN_ASM2(OP_LOADK, ++breg, num);
          opcode = OP_DEF;
          num = ++breg;
        }
      } else if (lhs->part == AST_PATH || lhs->part == AST_PATHQ) {
        DBG_c("assign %s\n", lhs->part == AST_PATH?"path":"pathq");
        num = PN_PUTV(f, PN_S(lhs,0));
	DBG_c("values %d %s => %d\n", breg+1, AS_STR(lhs->a[0]), (int)num);
        if (c == 0) {
          PN_PUTF(f, paths, PN_NUM(num));
	  DBG_c("paths %d\n", (int)num);
          PN_ASM1(OP_SELF, reg);
        }
        PN_ASM2(OP_LOADK, ++breg, num);
        opcode = OP_GETPATH;
        num = ++breg;
      }

      if (num == PN_NONE)
        potion_syntax_error(P, t, "Assignment to illegal variable");
      else if (lhs->a[1] != PN_NIL) {
        breg = reg;
        if (sess_elem) { /* $REPL::a[i] = v: the container is the lobby global, read it as a message to self */
          PN_ASM1(OP_SELF, reg + 2);
          PN_ASM2(OP_LOADK, reg + 1, num);
          PN_ASM2(OP_BIND, reg + 1, reg + 2);
          PN_ASM2(OP_CALL, reg + 1, reg + 2); /* the accessor of the global: R(reg+1) is the container */
          breg = reg + 1;
        } else
          PN_ASM2(opcode, ++breg, num);
        DBG_c("; callset %d %d ASSIGN\n", reg, breg);
        PN_ASM2(OP_CALLSET, reg, breg);
        PN_ARG_TABLE(PN_S(lhs,1), breg, 1);
        // TODO: no block allowed here?
        potion_source_asmb(P, f, loop, 0, t->a[1], ++breg);
        DBG_c("; call %d %d ASSIGN\n", reg, breg);
        PN_ASM2(OP_CALL, reg, breg);
      } else {
        potion_source_asmb(P, f, loop, 0, t->a[1], breg);
        if (opcode == OP_GETUPVAL) {
          if (lhs->part == AST_QUERY) {
            PN_ASM2(OP_GETUPVAL, breg, num);
            PN_ASM2(OP_TESTJMP, breg, 1);
          }
          PN_ASM2(OP_SETUPVAL, reg, num);
        } else if (opcode == OP_GETLOCAL) {
          if (lhs->part == AST_QUERY) {
            PN_ASM2(OP_GETLOCAL, breg, num);
            PN_ASM2(OP_TESTJMP, breg, 1);
          } else {
            DBG_c("setlocal %d %d\n", reg, (int)num);
            PN_ASM2((fresh_local || t->a[2] == (vPN(Source))PN_NUM(1)) && !potion_has_proto(P, (PN)t->a[1]) ? OP_NEWLOCAL : OP_SETLOCAL, reg, num);
          }
        } else if (opcode == OP_GETPATH) {
          if (lhs->part == AST_PATHQ) {
            PN_ASM2(OP_GETPATH, reg, num);
            PN_ASM2(OP_TESTJMP, reg, 1);
          }
          PN_ASM2(OP_SETPATH, reg, num);
        } else {
          PN_ASM2(opcode, reg, num);
        }
      }
      PN_REG(f, breg);
    }
    break;

    case AST_INC: {
      creg breg = reg;
      vPN(Source) lhs = t->a[0];
#ifdef P2
      /* $_++ of the lobby global $_ (no map/grep block binds it): read, compute, store the global */
      if (PN_IS_STR(PN_S(lhs,0)) && ((PN_STR_LEN(PN_S(lhs,0)) == 2 && (!strcmp(PN_STR_PTR(PN_S(lhs,0)), "$_") ||
          /* $a++ / $b--: the sort globals of p5 (see AST_ASSIGN) */
          ((!strcmp(PN_STR_PTR(PN_S(lhs,0)), "$a") || !strcmp(PN_STR_PTR(PN_S(lhs,0)), "$b")) &&
           PN_SYNTAX(P) != MODE_P6))) ||
          /* $Pkg::x++: the package variable (see AST_ASSIGN) */
          (PN_STR_LEN(PN_S(lhs,0)) > 3 && PN_STR_PTR(PN_S(lhs,0))[0] == '$' && strstr(PN_STR_PTR(PN_S(lhs,0)), "::") &&
           PN_SYNTAX(P) != MODE_P6)) &&
          !potion_name_bound(P, f, PN_S(lhs,0))) {
        PN_SIZE nk = PN_PUTV(f, PN_S(lhs,0));
        int post = PN_IS_INT(PN_S(t,1));
        PN_ASM1(OP_SELF, reg + 1);
        PN_ASM2(OP_LOADK, reg, nk);
        PN_ASM2(OP_BIND, reg, reg + 1); /* the global's getter */
        PN_ASM2(OP_LOADPN, reg + 2, PN_NIL);
        PN_ASM2(OP_CALL, reg, reg + 2);  /* the old value */
        if (PN_SYNTAX(P) != MODE_P6
            && (PN_S(t,1) | PN_FINTEGER) == PN_NUM(1)) { /* perl's magic string increment */
          PN_ASM2(OP_MOVE, reg + 2, reg);
          PN_ASM2(OP_LOADK, reg + 1, PN_PUTV(f, PN_STR("p5inc")));
          PN_ASM2(OP_BIND, reg + 1, reg + 2);
          PN_ASM2(OP_LOADPN, reg + 3, PN_NIL);
          PN_ASM2(OP_CALL, reg + 1, reg + 3);
        } else {
          PN_ASM2(OP_MOVE, reg + 1, reg);
          PN_ASM2(OP_LOADPN, reg + 2, (PN_S(t,1) | PN_FINTEGER));
          PN_ASM2(OP_ADD, reg + 1, reg + 2);
        }
        PN_ASM2(OP_LOADK, reg + 2, nk);
        PN_ASM2(OP_GLOBAL, reg + 2, reg + 1);
        if (post) { /* the old value, undef as 0 */
          PN_ASM2(OP_TESTJMP, reg, 6);
          PN_ASM2(OP_MOVE, reg + 2, reg);
          PN_ASM2(OP_LOADK, reg + 1, PN_PUTV(f, PN_STR("p5undef0")));
          PN_ASM2(OP_BIND, reg + 1, reg + 2);
          PN_ASM2(OP_LOADPN, reg + 3, PN_NIL);
          PN_ASM2(OP_CALL, reg + 1, reg + 3);
          PN_ASM2(OP_MOVE, reg, reg + 1);
        } else
          PN_ASM2(OP_MOVE, reg, reg + 1);
        PN_REG(f, reg + 3);
        break;
      }
#endif
      PN_SIZE num = PN_UPVAL(PN_S(lhs,0));
      creg opcode = OP_SETUPVAL;
      if (num == PN_NONE) {
        num = PN_PUTF(f, locals, PN_S(lhs,0));
	DBG_c("locals %s => %d\n", AS_STR(lhs->a[0]), (int)num);
        opcode = OP_SETLOCAL;
      }

      if (opcode == OP_SETUPVAL)
        PN_ASM2(OP_GETUPVAL, reg, num);
       else if (opcode == OP_SETLOCAL)
        PN_ASM2(OP_GETLOCAL, reg, num);
#ifdef P2
      /* p5 $s++ (not p6: p6 keeps the plain +1): perl's string magic (sv_inc) — call
       * the p5inc method on the old value; the expression keeps the old value in
       * r[reg] (r[reg+1] is the new value stored back below). */
      if (PN_SYNTAX(P) != MODE_P6
            && PN_IS_INT(PN_S(t,1)) && PN_INT(PN_S(t,1)) == 1) {
        PN name = PN_STR("p5inc");
        PN_ASM2(OP_MOVE, reg + 2, reg); /* the receiver */
        PN_ASM2(OP_LOADK, reg + 1, PN_PUTV(f, name));
        PN_ASM2(OP_BIND, reg + 1, reg + 2);
        PN_ASM2(OP_LOADPN, reg + 3, PN_NIL); /* a padded argument */
        PN_ASM2(OP_CALL, reg + 1, reg + 3);
        PN_ASM2(opcode, reg + 1, num);
        /* the value of $x++ is the old one, undef as 0 (perl's pp_postinc); only a false old value
           pays the p5undef0 call, a loop counter jumps over it */
        PN_ASM2(OP_TESTJMP, reg, 6);
        PN_ASM2(OP_MOVE, reg + 2, reg); /* the receiver */
        PN_ASM2(OP_LOADK, reg + 1, PN_PUTV(f, PN_STR("p5undef0")));
        PN_ASM2(OP_BIND, reg + 1, reg + 2);
        PN_ASM2(OP_LOADPN, reg + 3, PN_NIL); /* a padded argument */
        PN_ASM2(OP_CALL, reg + 1, reg + 3);
        PN_ASM2(OP_MOVE, reg, reg + 1);
        PN_REG(f, reg + 3);
        break;
      }
#endif
      if (PN_IS_INT(PN_S(t,1))) {
        breg++;
        PN_ASM2(OP_MOVE, breg, reg);
      }
      PN_ASM2(OP_LOADPN, breg + 1, (PN_S(t,1) | PN_FINTEGER));
      PN_ASM2(OP_ADD, breg, breg + 1);
      PN_ASM2(opcode, breg, num);
      PN_REG(f, breg + 1);
    }
    break;

    case AST_CMP: case AST_EQ: case AST_NEQ:
    case AST_GT: case AST_GTE: case AST_LT: case AST_LTE:
    case AST_PLUS: case AST_MINUS: case AST_TIMES: case AST_DIV:
    case AST_REM:  case AST_POW:   case AST_BITL:  case AST_BITR: {
      PN_ARG(0, reg);
      PN_ARG(1, reg + 1);
      switch (t->part) {
        case AST_CMP:   PN_ASM2(OP_CMP, reg, reg + 1);  break;
        case AST_EQ:    PN_ASM2(OP_EQ,  reg, reg + 1);  break;
        case AST_NEQ:   PN_ASM2(OP_NEQ, reg, reg + 1);  break;
        case AST_GTE:   PN_ASM2(OP_GTE, reg, reg + 1);  break;
        case AST_GT:    PN_ASM2(OP_GT, reg, reg + 1);   break;
        case AST_LT:    PN_ASM2(OP_LT, reg, reg + 1);   break;
        case AST_LTE:   PN_ASM2(OP_LTE, reg, reg + 1);  break;
        case AST_PLUS:  PN_ASM2(OP_ADD, reg, reg + 1);  break;
        case AST_MINUS: PN_ASM2(OP_SUB, reg, reg + 1);  break;
        case AST_TIMES: PN_ASM2(OP_MULT, reg, reg + 1); break;
        case AST_DIV:   PN_ASM2(OP_DIV, reg, reg + 1);  break;
        case AST_REM:   PN_ASM2(OP_REM, reg, reg + 1);  break;
        case AST_POW:   PN_ASM2(OP_POW, reg, reg + 1);  break;
        case AST_BITL:  PN_ASM2(OP_BITL, reg, reg + 1); break;
        case AST_BITR:  PN_ASM2(OP_BITR, reg, reg + 1); break;
      }
    }
    break;

    case AST_NOT: case AST_WAVY:
      PN_ARG(0, reg);
      PN_ASM2(t->part == AST_WAVY ? OP_BITN : OP_NOT, reg, reg);
    break;

    case AST_AND: case AST_OR: {
      int jmp;
      PN_ARG(0, reg);
      jmp = PN_OP_LEN(f->asmb);
      PN_ASM2(t->part == AST_AND ? OP_NOTJMP : OP_TESTJMP, reg, 0);
      PN_ARG(1, reg);
      PN_OP_AT(f->asmb, jmp).b = (PN_OP_LEN(f->asmb) - jmp) - 1;
    }
    break;

    // TODO: this stuff is ugly and repetitive. replace by compiler macros for control structures
    case AST_MSG:
    case AST_QUERY: {
      creg breg = reg;
      int arg = (PN_S(t,1) != PN_NIL);
      int call = (PN_S(t,2) != PN_NIL || arg);
#ifdef P2
      if (t->part == AST_MSG && PN_S(t,0) == PN_p6 && PN_IS_STR(PN_S(t,1))) { /* a bare p6 word (p6 code: `no p6;`) is no block */
        PN raw = PN_S(t,1); /* raw p6 source text (PN_STR) */
        PN subtree;
        /* load p6 runtime library (once) */
        { static int libp6_loaded = 0;
          if (!libp6_loaded) {
            void *h = potion_dlopen_find(P, "libp6");
            if (h) {
              void (*init)(Potion *) = (void (*)(Potion *))dlsym(h, "Potion_Init_libp6");
              if (init) { init(P); libp6_loaded = 1; }
            }
          }
        }
        subtree = potion_syntax_parse(P, "p6", raw, "<p6>");
        if (subtree != PN_NIL)
          potion_source_asmb(P, f, loop, 0, (vPN(Source))subtree, reg);
      }
      else if (t->part == AST_MSG && potion_sql_kind(PN_S(t,0))) {
        PN b = potion_sql_block(P, t);
        if (potion_sql_kind(PN_S(t,0)) == 2) potion_source_asmb(P, f, loop, 0, PN_SRC(b), reg);
        else PN_BLOCK(reg, b, PN_NIL);
      }
      else if (t->part == AST_MSG && PN_S(t,0) == PN_use) {
#  if 0
        PN use = PN_TUPLE_AT(PN_S(t,1), 0);
        PN name = PN_TUPLE_AT(PN_S(t,1), 1);
        PN list = potion_tuple_at(P,0,PN_S(t,1),2);
        PN class = potion_require(P, name); //TODO name to file
        if (use == PN_use) potion_send(class, PN_STR("import"), list);
        else if (use == PN_no) potion_send(class, PN_STR("unimport"), list);
        else potion_fatal("Internal error: use or no");
#  endif
      }
      else
#endif
      if (t->part == AST_MSG && PN_S(t,0) == PN_if) {
        int jmp; breg++;
#ifdef P2
	if (!t->a[2]) /* `if $c {..}` / `if 1;`: a condition without parentheses and block (was silently dropped) */
          potion_syntax_error(P, t, "syntax error near \"if\": the condition needs parentheses and a block");
#endif
        /* a constant condition is not folded away: an elsif/else is a separate node that re-tests the
         * condition in breg, so it must hold this one (if (0) {..} else {..} as a value gave garbage) */
        {
          PN_ARG_TABLE(PN_S(t,1), breg, 0);
          jmp = PN_OP_LEN(f->asmb);
          PN_ASM2(OP_NOTJMP, breg, 0);
          /* the condition stays in breg (reg+1) for a following elsif/else test:
           * compile the block above it, so nested ifs cannot clobber it */
          potion_source_asmb(P, f, loop, 0, t->a[2], reg + 2);
          PN_ASM2(OP_MOVE, reg, reg + 2);
          PN_OP_AT(f->asmb, jmp).b = (PN_OP_LEN(f->asmb) - jmp) - 1;
	}
      } else if (t->part == AST_MSG && PN_S(t,0) == PN_elsif) {
        int jmp1 = PN_OP_LEN(f->asmb), jmp2; breg++;
        // true ifconst: ignore. use only 1st if
#ifdef P2
	if (!t->a[2]) /* `if $c {..}` / `if 1;`: a condition without parentheses and block (was silently dropped) */
          potion_syntax_error(P, t, "syntax error near \"elsif\": the condition needs parentheses and a block");
#endif
        {
          PN_ASM2(OP_TESTJMP, breg, 0);
          PN_ARG_TABLE(PN_S(t,1), breg, 0);
          jmp2 = PN_OP_LEN(f->asmb);
          PN_ASM2(OP_NOTJMP, breg, 0);
          potion_source_asmb(P, f, loop, 0, t->a[2], reg + 2);
          PN_ASM2(OP_MOVE, reg, reg + 2);
          PN_OP_AT(f->asmb, jmp1).b = (PN_OP_LEN(f->asmb) - jmp1) - 1;
          PN_OP_AT(f->asmb, jmp2).b = (PN_OP_LEN(f->asmb) - jmp2) - 1;
        }
      } else if (t->part == AST_MSG && PN_S(t,0) == PN_else) {
        int jmp = PN_OP_LEN(f->asmb); breg++;
#ifdef P2
	if (!t->a[2]) /* `if $c {..}` / `if 1;`: a condition without parentheses and block (was silently dropped) */
          potion_syntax_error(P, t, "syntax error near \"else\": the condition needs parentheses and a block");
#endif
        {
          PN_ASM2(OP_TESTJMP, breg, 0);
          potion_source_asmb(P, f, loop, 0, t->a[2], reg);
          PN_OP_AT(f->asmb, jmp).b = (PN_OP_LEN(f->asmb) - jmp) - 1;
        }
      } else if (t->part == AST_MSG && PN_S(t,0) == PN_class) {
        creg breg = reg;
        if (count == 0)
          PN_ASM1(OP_SELF, reg);
        if (PN_S(t,2) != PN_NIL) {
	  vPN(Source) blk = PN_S_(t,2);
          // TODO: a hack to make sure constructors always return self
          if (PN_S(blk, 0) == PN_NIL)
            blk->a[0] = PN_SRC(PN_AST(CODE, PN_NIL, blk->loc.lineno, blk->line));
          PN ctor = PN_S(blk, 0);
          PN_PUSH(ctor, PN_AST(EXPR, PN_TUP(PN_AST(MSG,
	    PN_STRN("self", 4), blk->loc.lineno, 0)),
			        blk->loc.lineno, blk->line));
          breg++;
          PN_BLOCK(breg, (PN)blk, PN_S(t,1));
        }
        PN_ASM2(OP_CLASS, reg, breg);
#ifdef WITH_EXTERN
      } else if (t->part == AST_MSG && PN_S(t,0) == PN_extern) {
        /* extern name(N, S, D, ..): a C function of the program or of a loaded library, argument types N int
         * long (int64), S str char* (string), D double, F float, P ptr (pointer); it returns an int64. Compiled
         * as the call ffi(nil, "name", "signature") (core/ffi.c), so bytecode files keep only strings. */
        PN msg = PN_S(t,1);
        PN fname = PN_S(PN_TUPLE_AT(msg,0),0), args, call;
        char types[14] = "l";
        size_t nt = 1;
        PN sig = PN_TUPLE_LEN(msg) > 1 ? PN_TUPLE_AT(msg, 1) : PN_NIL;
        if (PN_IS_TUPLE(sig))
          PN_TUPLE_EACH(sig, i, arg, {
            if (PN_IS_STR(arg) && nt < sizeof types - 1) {
              const char *a = PN_STR_PTR(arg);
              char c = !strcmp(a, "S") || !strcmp(a, "str") || !strcmp(a, "char*") ? 'z'
                     : !strcmp(a, "D") || !strcmp(a, "double") ? 'd'
                     : !strcmp(a, "F") || !strcmp(a, "float") ? 'f'
                     : !strcmp(a, "P") || !strcmp(a, "ptr") ? 'p'
                     : !strcmp(a, "N") || !strcmp(a, "int") || !strcmp(a, "long") ? 'l' : 0;
              if (!c) fprintf(stderr, "* unknown extern %s argument type %s, taken as int\n", PN_STR_PTR(fname), a);
              types[nt++] = c ? c : 'l';
            }
          });
        types[nt] = 0;
        args = PN_TUP(PN_AST(VALUE, PN_NIL, t->loc.lineno, t->line));
        args = PN_PUSH(args, PN_AST(VALUE, fname, t->loc.lineno, t->line));
        args = PN_PUSH(args, PN_AST(VALUE, potion_str(P, types), t->loc.lineno, t->line));
        call = potion_source(P, AST_MSG, PN_STR("ffi"), PN_AST(LIST, args, t->loc.lineno, t->line), PN_NIL,
                             t->loc.lineno, t->line);
        potion_source_asmb(P, f, loop, 0, (struct PNSource *)call, reg);
#endif
      } else if (t->part == AST_MSG && (PN_S(t,0) == PN_while || PN_S(t,0) == PN_loop)) {
        int jmp1 = 0, jmp2 = PN_OP_LEN(f->asmb); breg++;
        struct PNLoop l; l.bjmpc = 0; l.cjmpc = 0; l.rjmpc = 0; l.redo_at = 0; l.parent = loop; l.label = potion_loop_label(P, (PN)t->a[2]);
        int i;
        if (PN_S(t,0) == PN_while) {
          /* the condition is part of the loop: p5 compiles the `continue` block into it, and its last/next/redo
           * (and a labelled last) must find this loop */
          struct PNLoop *outer = loop;
          loop = &l;
          PN_ARG_TABLE(PN_S(t,1), breg, 0);
          loop = outer;
          jmp1 = PN_OP_LEN(f->asmb);
          PN_ASM2(OP_NOTJMP, breg, 0);
        } else if (PN_S(t,1) || !t->a[2]) {
	  //warn or skip to allow a method named loop? for aio we want loop methods
	  //fprintf(stderr, "* loop takes no args, just a block");
	  goto loopfunc;
	}
        if (!t->a[2]) {
          if (PN_S(t,0) == PN_while)
            return potion_syntax_error(P, t, "Missing while body");
          else
            return potion_syntax_error(P, t, "Missing loop body");
        }
        l.redo_at = PN_OP_LEN(f->asmb); /* redo jumps to the body start; a `__redo` marker in the body moves it */
        potion_source_asmb(P, f, &l, 0, t->a[2], reg);
        PN_ASM1(OP_JMP, (jmp2 - PN_OP_LEN(f->asmb)) - 1);
        if (PN_S(t,0) == PN_while) {
          PN_OP_AT(f->asmb, jmp1).b = (PN_OP_LEN(f->asmb) - jmp1) - 1;
#ifdef P2
          /* p5: the value of `while (CONSTANT) {..}` (the last statement of a sub) is the false constant; the body never
             ran, so the register held a stale value */
          if (PN_SYNTAX(P) != MODE_P6) {
            PN c = PN_S(t,1);
            if (PN_IS_PTR(c) && PN_VTYPE(c) == PN_TSOURCE && PN_PART(c) == AST_LIST && PN_IS_TUPLE(PN_S(c,0)) && PN_TUPLE_LEN(PN_S(c,0)) == 1)
              c = PN_TUPLE_AT(PN_S(c,0), 0);
            while (PN_IS_PTR(c) && PN_VTYPE(c) == PN_TSOURCE && PN_PART(c) == AST_EXPR && PN_IS_TUPLE(PN_S(c,0)) && PN_TUPLE_LEN(PN_S(c,0)) == 1)
              c = PN_TUPLE_AT(PN_S(c,0), 0);
            if (PN_IS_PTR(c) && PN_VTYPE(c) == PN_TSOURCE && PN_PART(c) == AST_VALUE) PN_ASM2(OP_MOVE, reg, breg);
          }
#endif
        }
        for (i = 0; i < l.bjmpc; i++) {
          PN_OP_AT(f->asmb, l.bjmps[i]).a = (PN_OP_LEN(f->asmb) - l.bjmps[i]) - 1;
        }
        for (i = 0; i < l.cjmpc; i++) {
          PN_OP_AT(f->asmb, l.cjmps[i]).a = (jmp2 - l.cjmps[i]) - 1;
        }
        for (i = 0; i < l.rjmpc; i++) {
          PN_OP_AT(f->asmb, l.rjmps[i]).a = (l.redo_at - l.rjmps[i]) - 1;
        }
      } else if (t->part == AST_MSG && PN_S(t,0) == PN_return) {
        //if (!t->a[1])
        //    return potion_syntax_error(P, t, "Missing return value");
        PN_ARG_TABLE(PN_S(t,1), reg, 0);
        PN_ASM1(OP_RETURN, reg);
      } else if (t->part == AST_MSG && count == 0 && PN_S(t,0) == PN_break) { /* $obj.break(..) is a method */
        struct PNLoop *target = potion_loop_target(loop, t);
        if (target != NULL) {
          target->bjmps[target->bjmpc++] = PN_OP_LEN(f->asmb);
          PN_ASM1(OP_JMP, 0);
        }
#ifdef P2
        else if (PN_SYNTAX(P) == MODE_P2) {
          /* perl resolves the label at run time against the dynamic loop stack: a
             `sub f { last TEST }` called from inside the TEST loop leaves it, and a
             bare `last` called from outside any loop dies. We cannot follow the call
             graph, so: at the top level (no caller, no dynamic loop possible) a bare
             last dies like perl; anywhere else (sub/closure/eval, or a named one) it
             compiles to a no-op -- the flow continues where the loop would have been
             left (loopctl.t: dynamically scoped labels, sub test_last_label) */
          if (c_compile_depth == 1 && PN_IS_NIL(PN_S(t, 1))) {
            PN die = PN_AST2(MSG, PN_STR("die"),
                             PN_AST(LIST, PN_TUP(PN_AST_(VALUE, PN_STR("Can't \"last\" outside a loop block"))),
                                    t->loc.lineno, t->line),
                             t->loc.lineno, t->line);
            return potion_source_asmb(P, f, loop, 0, PN_SRC(die), reg);
          }
          PN_ASM2(OP_LOADPN, reg, PN_NIL); /* no-op: the dynamic target is not statically visible */
          return;
        }
#endif
        else {
          potion_syntax_error(P, t, "'break' outside of loop, or unknown label");
        }
      } else if (t->part == AST_MSG && count == 0 && PN_S(t,0) == PN_continue) {
        struct PNLoop *target = potion_loop_target(loop, t);
        if (target != NULL) {
          target->cjmps[target->cjmpc++] = PN_OP_LEN(f->asmb);
          PN_ASM1(OP_JMP, 0);
        }
#ifdef P2
        else if (PN_SYNTAX(P) == MODE_P2) {
          if (c_compile_depth == 1 && PN_IS_NIL(PN_S(t, 1))) {
            PN die = PN_AST2(MSG, PN_STR("die"),
                             PN_AST(LIST, PN_TUP(PN_AST_(VALUE, PN_STR("Can't \"next\" outside a loop block"))),
                                    t->loc.lineno, t->line),
                             t->loc.lineno, t->line);
            return potion_source_asmb(P, f, loop, 0, PN_SRC(die), reg);
          }
          PN_ASM2(OP_LOADPN, reg, PN_NIL); /* no-op, see the break case */
          return;
        }
#endif
        else {
          potion_syntax_error(P, t, "'continue' outside of loop, or unknown label");
        }
      } else if (t->part == AST_MSG && count == 0 && PN_S(t,0) == PN_redo) {
        struct PNLoop *target = potion_loop_target(loop, t);
        if (target != NULL) {
          target->rjmps[target->rjmpc++] = PN_OP_LEN(f->asmb);
          PN_ASM1(OP_JMP, 0);
        }
#ifdef P2
        else if (PN_SYNTAX(P) == MODE_P2) {
          /* a bare `redo` outside a loop: perl resolves it against the dynamic loop stack at run
             time, see the break case; at the top level it dies, anywhere else it is a no-op */
          if (c_compile_depth == 1 && PN_IS_NIL(PN_S(t, 1))) {
            PN die = PN_AST2(MSG, PN_STR("die"),
                             PN_AST(LIST, PN_TUP(PN_AST_(VALUE, PN_STR("Can't \"redo\" outside a loop block"))),
                                    t->loc.lineno, t->line),
                             t->loc.lineno, t->line);
            return potion_source_asmb(P, f, loop, 0, PN_SRC(die), reg);
          }
          PN_ASM2(OP_LOADPN, reg, PN_NIL); /* no-op: the dynamic target is not statically visible */
          return;
        }
#endif
        else {
          potion_syntax_error(P, t, "'redo' outside of loop, or unknown label");
        }
      } else if (t->part == AST_MSG && PN_IS_STR(PN_S(t,0)) && PN_STR_LEN(PN_S(t,0)) == 6 &&
                 !memcmp(PN_STR_PTR(PN_S(t,0)), "__redo", 6)) {
        if (loop != NULL) loop->redo_at = PN_OP_LEN(f->asmb) + 1; /* the p5 foreach redo target: after the marker */
        PN_ASM2(OP_LOADPN, reg, PN_NIL); /* the redo target marker of a loop body: no code */
#ifdef P2
      } else if (t->part == AST_MSG && PN_IS_STR(PN_S(t,0)) && PN_STR_LEN(PN_S(t,0)) == 8 &&
                 !memcmp(PN_STR_PTR(PN_S(t,0)), "__sqlvar", 8)) {
        /* a parameter of a use sql statement: the local or upvalue NAME (for :x also the p5 scalar $x),
           else the global (sqlglobal) */
        PN v = PN_S(PN_S(t,1), 0);
        PN_SIZE num = PN_UPVAL(v);
        if (num == PN_NONE && PN_GET(f->locals, v) == PN_NONE && PN_STR_PTR(v)[0] != '$') {
          PN sv = potion_strcat(P, "$", PN_STR_PTR(v));
          if (PN_UPVAL(sv) != PN_NONE || PN_GET(f->locals, sv) != PN_NONE) v = sv, num = PN_UPVAL(v);
        }
        if (num != PN_NONE) PN_ASM2(OP_GETUPVAL, reg, num);
        else if ((num = PN_GET(f->locals, v)) != PN_NONE) PN_ASM2(OP_GETLOCAL, reg, num);
        else potion_source_asmb(P, f, loop, 0,
               (struct PNSource *)potion_source(P, AST_MSG, PN_STR("sqlglobal"),
                 potion_source(P, AST_LIST, PN_TUP(PN_S(t,1)), PN_NIL, PN_NIL, t->loc.lineno, t->line),
                 PN_NIL, t->loc.lineno, t->line), reg);
#endif
      } else if (t->part == AST_MSG && PN_IS_STR(PN_S(t,0)) && PN_STR_LEN(PN_S(t,0)) > 8 &&
                 !memcmp(PN_STR_PTR(PN_S(t,0)), "__label_", 8)) {
        PN_ASM2(OP_LOADPN, reg, PN_NIL); /* the label marker of a loop body: no code */
      } else if (t->part == AST_MSG && PN_IS_STR(PN_S(t,0)) && PN_STR_LEN(PN_S(t,0)) > 9 &&
                 !memcmp(PN_STR_PTR(PN_S(t,0)), "__glabel_", 9)) {
        potion_goto_label(P, f, PN_STR_PTR(PN_S(t,0)) + 9); /* goto LABEL target: the next statement */
        PN_ASM2(OP_LOADPN, reg, PN_NIL);
      } else if (t->part == AST_MSG && PN_IS_STR(PN_S(t,0)) && PN_STR_LEN(PN_S(t,0)) > 7 &&
                 !memcmp(PN_STR_PTR(PN_S(t,0)), "__goto_", 7)) {
        potion_goto_jump(P, f, PN_STR_PTR(PN_S(t,0)) + 7);
        PN_ASM2(OP_LOADPN, reg, PN_NIL);
      } else if (t->part == AST_MSG && PN_S(t,0) == PN_self) {
        PN_ASM1(OP_SELF, reg);
      } else {
        // TODO lookup if macro
      loopfunc: ;
	creg opcode = OP_GETUPVAL;
        PN_SIZE num = PN_NONE;
        PN v = PN_S(t,0);
        if (count == 0 && t->part == AST_MSG) {
          num = PN_UPVAL(v);
          if (num == PN_NONE) {
            num = PN_GET(f->locals, v);
	    DBG_c("locals %s <= %d\n", AS_STR(v), (int)num);
            opcode = OP_GETLOCAL;
          }
        }

        if (num == PN_NONE && PN_S(t,0) != PN_NIL) {
          creg oreg = ++breg;
          int jmp = 0;
          num = PN_PUTV(f, PN_S(t,0));
	  DBG_c("values %d %s => %d\n", reg, AS_STR(t->a[0]), (int)num);
          if (count == 0) {
            PN_ASM1(OP_SELF, oreg);
          } else {
            PN_ASM2(OP_MOVE, oreg, reg);
          }
          PN_ASM2(OP_LOADK, reg, num);
          if (PN_S(t,2) != PN_NIL && (PN_PART(PN_S(t,2)) == AST_MSG)) {
            vPN(Source) t2 = PN_S_(t,2); //typed message (MSG LIST|NIL TYPE)
            DBG_c("typed %s %s\n", AS_STR(t->a[0]), AS_STR(t2));
            //TODO type should already exist at compile-time. check native or user type
            num = PN_PUTV(f, PN_S(t2,0));
            PN_ASM2(OP_LOADK, reg, num);
            PN_ASM2(OP_BIND, reg, breg);
          } else {
            PN_ASM2(((PN_S(t,1) != PN_NIL || PN_S(t,2) != PN_NIL) ? OP_MSG : OP_BIND), reg, breg);
          }
          if (t->part == AST_QUERY && PN_S(t,1) != PN_NIL) {
            jmp = PN_OP_LEN(f->asmb);
            PN_ASM2(OP_NOTJMP, reg, 0);
          }
#define LOAD_ARG() PN_ARG_TABLE(PN_S(t,1), breg, 1)
          if (arg) {
            creg part1 = PN_PART(PN_S(t,1));
            if (part1 == AST_VALUE || (part1 == AST_LIST && PN_S(t,2) == PN_NIL)) {
              LOAD_ARG();
            }
          }
          if (PN_S(t,2) != PN_NIL && (PN_PART(PN_S(t,2)) == AST_PROTO)) {
            vPN(Source) t2 = PN_S_(t,2);
            breg++;
            PN_BLOCK(breg, PN_S(t2,1), PN_S(t2,0));
          } else {
            if (PN_S(t,1) == PN_NIL && PN_S(t,2) == PN_NIL)
              LOAD_ARG();
            if (PN_S(t,2) != PN_NIL && PN_PART(PN_S(t,2)) == AST_BLOCK) {
              breg++;
              PN_BLOCK(breg, PN_S(t,2), PN_S(t,1));
            }
          }
#undef LOAD_ARG
          if (t->part == AST_MSG) {
	    DBG_c("; call %d %d MSG\n", reg, breg);
            PN_ASM2(OP_CALL, reg, breg);
          } else {
            if (PN_S(t,1) != PN_NIL) {
	      DBG_c("; call %d %d !MSG\n", reg, breg);
              PN_ASM2(OP_CALL, reg, breg);
              PN_OP_AT(f->asmb, jmp).b = (PN_OP_LEN(f->asmb) - jmp) - 1;
            } else {
              PN_ASM2(OP_TEST, reg, breg);
            }
          }
        } else {
          if (num != PN_NONE)
            PN_ASM2(opcode, reg, num);
          if (call) {
            PN_ASM1(OP_SELF, ++breg);
            PN_ARG_TABLE(PN_S(t,1), breg, 1);
            if (PN_S(t,2) != PN_NIL) {
              breg++;
              PN_BLOCK(breg, PN_S(t,2), PN_NIL);
            }
            DBG_c("; call %d %d\n", reg, breg);
            PN_ASM2(OP_CALL, reg, breg);
          }
        }
      }
      PN_REG(f, breg);
    }
    break;

    case AST_PATH:
    case AST_PATHQ: {
      PN_SIZE num = PN_PUTV(f, PN_S(t,0));
      DBG_c("values %d %s => %d\n", reg, AS_STR(t->a[0]), (int)num);
      if (count == 0) {
        PN_PUTF(f, paths, PN_NUM(num));
	DBG_c("paths %d\n", (int)num);
        PN_ASM1(OP_SELF, reg);
      }
      PN_ASM2(OP_LOADK, reg + 1, num);
      PN_ASM2(OP_GETPATH, reg, reg + 1);
      if (t->part == AST_PATHQ)
        PN_ASM2(OP_TEST, reg, reg);
      PN_REG(f, reg + 1);
    }
    break;

    case AST_LICK: {
      creg breg = reg;
      PN_SIZE num = PN_PUTV(f, PN_S(t,0));
      DBG_c("values %d %s => %d\n", reg, AS_STR(t->a[0]), (int)num);
      PN_ASM2(OP_LOADK, reg, num);
      if (PN_S(t,1) != PN_NIL)
        potion_source_asmb(P, f, loop, 0, t->a[1], ++breg);
      else if (PN_S(t,2) != PN_NIL)
        PN_ASM2(OP_LOADPN, ++breg, PN_NIL);
      if (PN_S(t,2) != PN_NIL)
        potion_source_asmb(P, f, loop, 0, t->a[2], ++breg);
      PN_ASM2(OP_NEWLICK, reg, breg);
      PN_REG(f, breg);
    }
    break;

    case AST_LIST:
      PN_ASM1(OP_NEWTUPLE, reg);
      if (PN_S(t,0) != PN_NIL) {
        PN_TUPLE_EACH(PN_S(t,0), i, v, {
	  PN_ASM_DEBUG(reg, PN_SRC(v));
          if (PN_PART(v) == AST_ASSIGN) { //potion only: (k=v, ...)
	    vPN(Source) lhs = PN_SRC(PN_S(v,0));
            if (lhs->part == AST_EXPR && PN_TUPLE_LEN(PN_S(lhs,0)) == 1)
            {
              lhs = SRC_TUPLE_AT(lhs, 0);
              if (lhs->part == AST_MSG) {
		PN_ASM_DEBUG(reg, lhs);
                PN_SIZE num = PN_PUTV(f, PN_S(lhs,0));
		DBG_c("values %d %s => %d\n", reg+1, AS_STR(lhs->a[0]), (int)num);
                PN_ASM2(OP_LOADK, reg + 1, num);
                lhs = NULL;
              }
            }

            if (lhs != NULL)
              potion_source_asmb(P, f, loop, 0, lhs, reg + 1);

            potion_source_asmb(P, f, loop, 0, PN_SRC(v)->a[1], reg + 2);
            PN_ASM2(OP_SETTABLE, reg, reg + 2);
            PN_REG(f, reg + 2);
          } else {
            potion_source_asmb(P, f, loop, 0, PN_SRC(v), reg + 1);
            PN_ASM2(OP_SETTUPLE, reg, reg + 1);
            PN_REG(f, reg + 1);
          }
        });
      }
    break;
  }
}

#define SIG_EXPR_MSG(name,expr)			\
  if (expr->part == AST_EXPR) {			\
    vPN(Source) t = SRC_TUPLE_AT(expr, 0);	\
    if (t->part == AST_MSG) {			\
      name = PN_S(t,0);				\
      PN_PUTF(f, locals, name);			\
      DBG_c("locals %s\n", PN_STR_PTR(name));	\
      sig = PN_PUSH(sig, name);			\
    }						\
  } else { name = PN_NIL; }

/** Converts a pre-compiled potion expr to a signature tuple.
   Extract locals, apply type defaults and do type and param checks.
   Sigs are also ambigious, the parser usually compiles it down to
   expression trees, not to a sig tuple. Converts assign,pipe,value.

   Not used by P2, as args2 generates the correct sig tuple in the parser already.

   \todo this is overly complicated. create tuples as in P2 in the parser,
    do not reuse expr and assign.

   Name=Type, '|' optional '.' end ':='default
   type: 'o' (= PN object)
   Encode to 3-tuple AST_CODE: name type|modifier default
\param f    the PNProto closure to store locals
\param src  PNSource signature tree, parsed via yy_sig()
\return PNTuple of sigs

 (x=n,y:=1) =>
\code  (list (assign (expr (msg (x)) expr (msg (n ))),
        assign (expr (msg (y)) value (1 ))) \endcode */
PN potion_sig_compile(Potion *P, vPN(Proto) f, PN src) {
  vPN(Source) t = PN_SRC(src);
#ifdef P2
  // already parsed to tuple
  PN sig = PN_S(t,0);
  if (!sig)
    sig = PN_TUP0();
  else
    PN_TUPLE_EACH(sig, i, v, {
      if (PN_IS_STR(v)) { // assign string default to a local
        PN_PUTF(f, locals, v);
        DBG_c("locals %s\n", PN_STR_PTR(v));
      }});
#else
  PN sig = PN_TUP0();
  if (t->part == AST_LIST && PN_S(t,0) != PN_NIL) {
    //PN_TUPLE_EACH(PN_S(t,0), i, v, {
    ({ struct PNTuple * volatile __tv = ((struct PNTuple *)potion_fwd(PN_S(t,0)));
      if (__tv->len != 0) {
        DBG_c("--- sig compile ---\n");
	PN_SIZE i;
	for (i = 0; i < __tv->len; i++) {
	  struct PNSource *v = PN_SRC(__tv->set[i]);
	  {
      vPN(Source) expr = PN_SRC(v);
      PN name = 0;
      SIG_EXPR_MSG(name, expr)
      if (expr->part == AST_VALUE) {
        vPN(Source) lhs = expr->a[0];
	PN v = PN_S(lhs,0);
	if (PN_IS_STR(v)) {
	  DBG_c("sig: lhs value, computed name %s\n", AS_STR(v));
          PN_PUTF(f, locals, v);
	  DBG_c("locals %s\n", PN_STR_PTR(v));
	  sig = PN_PUSH(sig, v);
	} else {
	  potion_syntax_error(P, t,
              "in signature: value %s as argument name", AS_STR(v));
	}
      } else if (expr->part == AST_PIPE) { //x|y => (pipe (expm x) (expm y))
	vPN(Source) lhs = expr->a[0];
	vPN(Source) rhs = expr->a[1];
	PN name2 = 0;
	SIG_EXPR_MSG(name, lhs);
	sig = PN_PUSH(sig, PN_NUM('|'));
	SIG_EXPR_MSG(name2, rhs);
	DBG_c("; (%s | %s)\n", AS_STR(name), AS_STR(name2));
      } else if (expr->part == AST_ASSIGN) { //x=o => (assign (expm x) (expm o))
        vPN(Source) lhs = expr->a[0];
	vPN(Source) rhs = expr->a[1];
        if (lhs->part == AST_EXPR && PN_TUPLE_LEN(PN_S(lhs,0)) == 1) {
	  SIG_EXPR_MSG(name, lhs);
          lhs = SRC_TUPLE_AT(lhs, 0);
	  DBG_c("; (%s ", AS_STR(name));
	}
        else if (lhs->part == AST_PIPE) {
	  //x|y=o => (assign (pipe (expm x) (expm y)) (expm o))
	  SIG_EXPR_MSG(name, lhs->a[0]);
	  sig = PN_PUSH(sig, PN_NUM('|'));
	  rhs = lhs->a[1];
	  DBG_c("; (%s | ", AS_STR(name));
	} else {
	  potion_syntax_error(P, t, "in signature: unexpected AST %s", AS_STR(lhs));
	}
	if (rhs->part == AST_EXPR && PN_TUPLE_LEN(rhs->a[0]) == 1) {
	  rhs = SRC_TUPLE_AT(rhs, 0);
	  if (rhs->part == AST_MSG) {
	    PN v = PN_NUM(PN_STR_PTR(PN_S(rhs,0))[0]); // = type. TODO: one-char => VTABLE
	    DBG_c("%s)\n", AS_STR(v));
	    sig = PN_PUSH(sig, v);
	  }
        } else if (rhs->part == AST_ASSIGN && rhs->a[0]->part == AST_PIPE) {
          //x=N|y=o => (assign (pipe (expm x) (expm y)) (expm o))
          lhs = PN_S_(PN_S_(rhs, 0), 0);
	  if (lhs->part == AST_EXPR && SRC_TUPLE_AT(lhs,0)->part == AST_MSG) {
	    PN v = PN_NUM(PN_STR_PTR((PN)SRC_TUPLE_AT(lhs,0)->a[0])[0]); // = type. TODO: one-char => VTABLE
	    DBG_c("%s)\n", AS_STR(v));
	    sig = PN_PUSH(sig, v);
	  }
	  sig = PN_PUSH(sig, PN_NUM('|'));
	  SIG_EXPR_MSG(name, rhs->a[0]->a[1]);
          rhs = rhs->a[1];
	  if (rhs->part == AST_EXPR && SRC_TUPLE_AT(rhs,0)->part == AST_MSG) {
            PN v = PN_S(SRC_TUPLE_AT(rhs,0),0);
	    v = PN_NUM(PN_STR_PTR(v)[0]); // = type. TODO: one-char => VTABLE
	    DBG_c("%s)\n", AS_STR(v));
	    sig = PN_PUSH(sig, v);
          }
	} else if (rhs->part == AST_VALUE) {    // :=default
	  PN v = PN_S(rhs,0);
	  DBG_c(": %s)\n", AS_STR(v));
	  sig = PN_PUSH(PN_PUSH(sig, PN_NUM(':')), v);
	} else {
	  potion_syntax_error(P, t, "in signature: unexpected AST %s", AS_STR(expr));
	}
      }
    }}}
    });
  }
#endif
  return sig;
}
#undef SRC_TUPLE_AT
#undef SIG_EXPR_MSG

///\memberof PNSource
/// "compile" method for PNSource, an AST fragment. Typically to add a function definition,
/// but also objects, blocks, ... (Almost everything is a PNClosure)
///\param source  PNProto or PN_NIL of the current closure definition stored in f->source of each block
///\param sig     PNSource signature tree or PN_NIL or PNTuple in P2, parsed via yy_sig()
///\return PNProto a closure
PN potion_source_compile(Potion *P, PN cl, PN self, PN source, PN sig) {
  vPN(Proto) f;
  vPN(Source) t = (struct PNSource *)self;
  c_compile_depth++;

  switch (t->part) {
    case AST_CODE:
    case AST_BLOCK: break;
    default: c_compile_depth--; return PN_NIL; // TODO: error
  }
  f = PN_ALLOC(PN_TPROTO, struct PNProto);
  f->cfunc = NULL;
  PN_SETF(f, source, source);
  PN_SETF(f, stack, PN_NUM(1));
  PN_SETF(f, protos, PN_TUP0());
  PN_SETF(f, paths, PN_TUP0());
  PN_SETF(f, locals, PN_TUP0());
  PN_SETF(f, upvals, PN_TUP0());
  PN_SETF(f, values, PN_TUP0());
  PN_SETF(f, debugs, PN_TUP0());
  PN_SETF(f, tree, self);
  DBG_c("-- compile --\n");
  PN_SETF(f, sig, (sig == PN_NIL ? PN_TUP0() : potion_sig_compile(P, f, sig)));
  PN_SETF(f, asmb, (PN)potion_asm_new(P));
  f->name = PN_NIL;

  potion_source_asmb(P, f, NULL, 0, t, 0);
  PN_ASM1(OP_RETURN, 0);
  { /* goto to a label this proto does not have: perl dies at run time */
    int i;
    for (i = 0; i < c_goton; i++)
      if (c_gotos[i].depth == c_compile_depth) {
        PN msg = potion_str_format(P, "Can't find label %s", c_gotos[i].name);
        PN die = potion_source(P, AST_MSG, PN_STR("die"),
                   potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, msg, PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL),
                   PN_NIL, 0, PN_NIL);
        PN_OP_AT(f->asmb, c_gotos[i].pc).a = ((int)PN_OP_LEN(f->asmb) - c_gotos[i].pc) - 1;
        potion_source_asmb(P, f, NULL, 0, (struct PNSource *)die, 0);
        PN_ASM1(OP_RETURN, 0);
        c_gotos[i--] = c_gotos[--c_goton];
      }
    for (i = 0; i < c_glabeln; i++)
      if (c_glabels[i].depth >= c_compile_depth) c_glabels[i--] = c_glabels[--c_glabeln];
  }

  f->localsize = PN_TUPLE_LEN(f->locals);
  f->upvalsize = PN_TUPLE_LEN(f->upvals);
  f->pathsize = PN_TUPLE_LEN(f->paths);
  c_compile_depth--;
  return (PN)f;
}

///\memberof PNProto
/// clone method of PNProto
/// shares name, tree. copies the rest
PN potion_proto_clone(Potion *P, PN cl, PN self) {
  vPN(Proto) f = (struct PNProto *)self;
  vPN(Proto) n = PN_ALLOC(PN_TPROTO, struct PNProto);
  n->cfunc = f->cfunc;
  PN PN_clone = PN_STR("clone");
  PNAsm * volatile asmb;
  PN len;

  //TODO extern protos
  n->name = f->name;
  n->source = f->source;
  n->stack = f->stack;
  n->protos = potion_send(PN_clone, f->protos);
  n->paths  = potion_send(PN_clone, f->paths);
  n->locals = potion_send(PN_clone, f->locals);
  n->upvals = potion_send(PN_clone, f->upvals);
  n->values = potion_send(PN_clone, f->values);
  n->debugs = potion_send(PN_clone, f->debugs);
  n->tree   = f->tree;
  n->localsize = f->localsize;
  n->upvalsize = f->upvalsize;
  n->pathsize = f->pathsize;
  n->sig = PN_IS_TUPLE(f->sig) ? potion_send(PN_clone, f->sig) : f->sig;

  len = ((PNAsm *)f->asmb)->len;
  PN_FLEX_NEW(asmb, PN_TBYTES, PNAsm, len);
  PN_MEMCPY_N(asmb->ptr, ((PNAsm *)f->asmb)->ptr, u8, len);
  asmb->len = len;
  n->asmb = (PN)asmb;

  return (PN)n;
}

/* the word size of the bytecode file: a constant, not the pn parameter (a callee-saved register of the caller
 * came back changed from a child load on win64 mingw, the following reads then used a wrong size) */
#define PN_BC_WORD ((u8)sizeof(PN))
#define READ_U8(ptr) ({u8 rpu = *ptr; ptr += sizeof(u8); rpu;})
#define READ_PN(pn, ptr) ({PN rpn = *(PN *)ptr; ptr += pn; rpn;})
#define READ_CONST(pn, ptr) ({ \
    PN val = READ_PN(pn, ptr); \
    if (PN_IS_PTR(val)) { \
      if (val & 4) { \
        size_t len = ((val ^ 4) >> 4) - 1; \
        char *bd = (char *)malloc(len + 1); \
        if (!bd) potion_allocation_error(); \
        memcpy(bd, ptr, len); bd[len] = '\0'; \
        val = potion_big_from_str(P, bd, 10); \
        free(bd); \
        ptr += len; \
      } else if (val & 2) { \
        size_t len = ((val ^ 2) >> 4) - 1; \
        val = potion_strtod(P, (char *)ptr, len); \
        ptr += len; \
      } else { \
        size_t len = (val >> 4) - 1; \
        val = PN_STRN((char *)ptr, len); \
        ptr += len; \
      } \
    } \
    val; \
  })

#define READ_TUPLE(ptr) \
  long i = 0, count = READ_U8(ptr); \
  if (count == 255) count = (long)READ_PN(PN_BC_WORD, ptr); /* 255: the count follows as a word */ \
  PN tup = potion_tuple_with_size(P, (PN_SIZE)count); \
  for (; i < count; i++)
#define READ_VALUES(pn, ptr) ({ \
    READ_TUPLE(ptr) { \
      /* the value is read (allocated) first: a collection may move or promote tup meanwhile */ \
      PN cv = READ_CONST(pn, ptr); \
      PN_TUPLE_AT(tup, i) = cv; \
      PN_TOUCH(tup); \
    } \
    tup; \
  })
#define READ_PROTOS(pn, ptr) ({ \
    READ_TUPLE(ptr) { \
      PN cp = potion_proto_load(P, (PN)f, PN_BC_WORD, &(ptr)); \
      PN_TUPLE_AT(tup, i) = cp; \
      PN_TOUCH(tup); \
    } \
    tup; \
  })

// TODO: this byte string is volatile, need to avoid using ptr
PN potion_proto_load(Potion *P, PN up, u8 pn, u8 **ptr) {
  PN len = 0;
  PNAsm * volatile asmb = NULL;
  vPN(Proto) f = PN_ALLOC(PN_TPROTO, struct PNProto);
  /* GC memory is not zeroed: the collector follows tree and asmb, the JIT tests jit */
  f->tree = f->asmb = PN_NIL;
  f->jit = NULL;
  f->cfunc = NULL;
  f->arity = 0;
  f->pathsize = f->localsize = f->upvalsize = 0;
  // TODO extern protos
  f->name = READ_CONST(PN_BC_WORD, *ptr); PN_TOUCH(f); /* f may be old: write barrier */
  f->source = READ_CONST(PN_BC_WORD, *ptr); PN_TOUCH(f); /* f may be old: write barrier */
  if (f->source == PN_NIL) f->source = up;
  f->sig = READ_VALUES(PN_BC_WORD, *ptr); PN_TOUCH(f); /* f may be old: write barrier */
  /* P->p5args is set by the p5 parser: a loaded program must tell the JIT that its call sites
   * pad the arguments of subs with the hidden $__aN parameters (else it passes garbage as P) */
  if (PN_IS_TUPLE(f->sig) && PN_TUPLE_LEN(f->sig) > 0 && PN_IS_STR(PN_TUPLE_AT(f->sig, 0))
      && !strcmp(PN_STR_PTR(PN_TUPLE_AT(f->sig, 0)), "$__a0"))
    P->p5args = 1;
  f->stack = READ_CONST(PN_BC_WORD, *ptr); PN_TOUCH(f); /* f may be old: write barrier */
  f->values = READ_VALUES(PN_BC_WORD, *ptr); PN_TOUCH(f); /* f may be old: write barrier */
  f->paths = READ_VALUES(PN_BC_WORD, *ptr); PN_TOUCH(f); /* f may be old: write barrier */
  f->locals = READ_VALUES(PN_BC_WORD, *ptr); PN_TOUCH(f); /* f may be old: write barrier */
  f->upvals = READ_VALUES(PN_BC_WORD, *ptr); PN_TOUCH(f); /* f may be old: write barrier */
  f->protos = READ_PROTOS(PN_BC_WORD, *ptr); PN_TOUCH(f); /* f may be old: write barrier */
  f->debugs = PN_TUP0(); PN_TOUCH(f); /* f may be old: write barrier */

  len = READ_PN(PN_BC_WORD, *ptr);
  PN_FLEX_NEW(asmb, PN_TBYTES, PNAsm, len);
  PN_MEMCPY_N(asmb->ptr, *ptr, u8, len);
  asmb->len = len;

  f->asmb = (PN)asmb; PN_TOUCH(f); /* f may be old: write barrier */
  f->localsize = PN_TUPLE_LEN(f->locals);
  f->upvalsize = PN_TUPLE_LEN(f->upvals);
  f->pathsize  = PN_TUPLE_LEN(f->paths);
  *ptr += len;
  return (PN)f;
}

///\memberof PNSource
// TODO: "load" from a stream
PN potion_source_load(Potion *P, PN cl, PN buf) {
  u8 *ptr;
  vPN(BHeader) h = (struct PNBHeader *)PN_STR_PTR(buf);
  // check for compiled binary first
  if ((size_t)PN_STR_LEN(buf) <= sizeof(struct PNBHeader) ||
      strncmp((char *)h->sig, POTION_SIG, 4) != 0)
    return PN_NIL;

  { /* the loader allocates while it walks the bytes: a GC string would move under it */
    size_t len = (size_t)PN_STR_LEN(buf);
    u8 *copy = (u8 *)malloc(len);
    PN proto;
    if (!copy) potion_allocation_error();
    memcpy(copy, h, len);
    h = (struct PNBHeader *)copy;
    if (h->pn != PN_BC_WORD) { free(copy); return PN_NIL; } /* a dump of another word size */
    ptr = h->proto;
    proto = potion_proto_load(P, PN_NIL, h->pn, &ptr);
    free(copy);
    return proto;
  }
}

// TODO: switch to dump methods
#define WRITE_U8(un, ptr) ({*ptr = (u8)un; ptr += sizeof(u8);})
#define WRITE_PN(pn, ptr) ({*(PN *)ptr = pn; ptr += sizeof(PN);})
#define WRITE_CONST(val, ptr) ({ \
    if (PN_IS_STR(val)) { \
      PN count = (PN_STR_LEN(val)+1) << 4; \
      WRITE_PN(count, ptr); \
      PN_MEMCPY_N(ptr, PN_STR_PTR(val), char, PN_STR_LEN(val)); \
      ptr += PN_STR_LEN(val); \
    } else if (PN_IS_BIG(val)) { \
      PN bs = potion_big_string(P, val, 10); \
      PN count = (PN_STR_LEN(bs)+1) << 4 | 4; \
      WRITE_PN(count, ptr); \
      PN_MEMCPY_N(ptr, PN_STR_PTR(bs), char, PN_STR_LEN(bs)); \
      ptr += PN_STR_LEN(bs); \
    } else if (PN_IS_DBL(val)) { \
      /* no allocation here: a collection would move the output buffer under start/ptr */ \
      char dbuf[400]; \
      int dlen = snprintf(dbuf, sizeof dbuf, "%.17g", ((struct PNDouble *)val)->value); /* round trips, also 1e-102 (%.16f was 0) */ \
      PN count; \
      count = (((PN)dlen+1) << 4) | 2; \
      WRITE_PN(count, ptr); \
      PN_MEMCPY_N(ptr, dbuf, char, dlen); \
      ptr += dlen; \
    } else { \
      PN cval = (PN_IS_PTR(val) ? PN_NIL : val); \
      WRITE_PN(cval, ptr); \
    } \
  })
#define WRITE_TUPLE(tup, ptr) \
  long i = 0, count = PN_TUPLE_LEN(tup); \
  if (count < 255) WRITE_U8(count, ptr); /* a larger count (a program with many constants): 255 and the word */ \
  else { WRITE_U8(255, ptr); WRITE_PN((PN)count, ptr); } \
  for (; i < count; i++)
#define WRITE_VALUES(tup, ptr) ({ \
    WRITE_TUPLE(tup, ptr) WRITE_CONST(PN_TUPLE_AT(tup, i), ptr); \
  })
#define WRITE_PROTOS(tup, ptr) ({ \
    WRITE_TUPLE(tup, ptr) ptr += potion_proto_dumpbc_raw(P, PN_TUPLE_AT(tup, i), (char *)ptr); \
  })

///\memberof PNProto
/// compile to bytecode
///\param proto  PNProto
///\param out    PNBytes output buffer
///\param pos    long where to add at out
///\return char* ptr - start
static long potion_proto_dumpbc_raw(Potion *P, PN proto, char *start) {
  vPN(Proto) f = (struct PNProto *)proto;
  u8 *ptr = (u8 *)start;
  //TODO extern (by name)
  WRITE_CONST(f->name, ptr);
  WRITE_CONST(f->source, ptr);
  WRITE_VALUES(f->sig, ptr);
  WRITE_CONST(f->stack, ptr);
  WRITE_VALUES(f->values, ptr);
  WRITE_VALUES(f->paths, ptr);
  WRITE_VALUES(f->locals, ptr);
  WRITE_VALUES(f->upvals, ptr);
  WRITE_PROTOS(f->protos, ptr);
  WRITE_PN(PN_FLEX_SIZE(f->asmb), ptr);
  PN_MEMCPY_N(ptr, ((PNFlex *)f->asmb)->ptr, u8, PN_FLEX_SIZE(f->asmb));
  ptr += PN_FLEX_SIZE(f->asmb);
  return (char *)ptr - start;
}
/* the dump never allocates (a collection would move OUT under the pointers): it writes to a plain buffer */
long potion_proto_dumpbc(Potion *P, PN proto, PN out, long pos) {
  return potion_proto_dumpbc_raw(P, proto, PN_STR_PTR(out) + pos);
}

///\memberof PNSource
/// dump to bytecode
// Low TODO: dump to a stream (if we have not enough memory)
/* an upper bound of the bytes potion_proto_dumpbc writes: the buffer does not grow */
static long potion_proto_bcsize(Potion *P, PN proto) {
  vPN(Proto) f = (struct PNProto *)proto;
  long n = 128 + (long)PN_FLEX_SIZE(f->asmb);
  PN tups[5];
  int t;
  PN_SIZE i, j;
  tups[0] = f->sig; tups[1] = f->values; tups[2] = f->paths; tups[3] = f->locals; tups[4] = f->upvals;
  for (t = 0; t < 5; t++)
    for (i = 0; PN_IS_TUPLE(tups[t]) && i < PN_TUPLE_LEN(tups[t]); i++) {
      PN v = PN_TUPLE_AT(tups[t], i);
      n += 48 + (PN_IS_STR(v) ? (long)PN_STR_LEN(v) : PN_IS_BIG(v) ? 3L * ((struct PNBigInt *)potion_fwd(v))->dbytes + 8 : 0);
    }
  if (PN_IS_STR(f->name)) n += (long)PN_STR_LEN(f->name);
  if (PN_IS_STR(f->source)) n += (long)PN_STR_LEN(f->source);
  for (j = 0; PN_IS_TUPLE(f->protos) && j < PN_TUPLE_LEN(f->protos); j++)
    n += potion_proto_bcsize(P, PN_TUPLE_AT(f->protos, j));
  return n;
}

PN potion_source_dumpbc(Potion *P, PN cl, PN proto, PN options) {
  if (PN_PROTO(proto)->cfunc)
    return potion_error(P, potion_str(P, "C-compiled prototypes cannot be serialized as bytecode"), 0, 0, 0);
  long size = (long)sizeof(struct PNBHeader) + potion_proto_bcsize(P, proto), used;
  char *raw = (char *)malloc(size);
  PN pnb;
  struct PNBHeader h;
  if (!raw) potion_allocation_error();
  DBG_c("compile bc\n");
  PN_MEMCPY_N(h.sig, POTION_SIG, u8, 4);
  h.major = POTION_MAJOR;
  h.minor = POTION_MINOR;
  h.vmid = POTION_VMID;
  h.pn = (u8)sizeof(PN);

  memcpy(raw, &h, sizeof(struct PNBHeader));
  used = (long)sizeof(struct PNBHeader) + potion_proto_dumpbc_raw(P, proto, raw + sizeof(struct PNBHeader));
  pnb = potion_bytes(P, used);
  memcpy(PN_STR_PTR(pnb), raw, used);
  PN_STR_LEN(pnb) = used;
  free(raw);
  return pnb;
}

///\memberof PNSource
/// dump (compiler) methods, default "bc". loads compile-"backend" extension.
///\param backend PNString - load a compile-"backend" module and call its dump"backend" method
///\param options optional PNString
/// TODO: serializable ascii, exe, jvm, .net
PN potion_source_dump(Potion *P, PN cl, PN self, PN backend, PN options) {
  if (PN_IS_NIL(backend) || backend == PN_STRN("bc", 2)) {
    if (PN_TYPE(self) == PN_TSOURCE)
      self = potion_source_compile(P, cl, self, PN_NIL, PN_NIL);
    return potion_source_dumpbc(P, cl, self, options);
  }
  PN_CHECK_STR(backend);
#ifndef SANDBOX
  PN module = potion_strcat(P, "compile/", PN_STR_PTR(backend));
  PN loaded = potion_load(P, P->lobby, self, module);
  if (!loaded || PN_TYPE(loaded) == PN_TERROR) {
    fprintf(stderr, "** failed loading the compile/%s module\n", PN_STR_PTR(backend));
    return PN_NIL;
  }
  PN method = potion_strcat(P, "dump", PN_STR_PTR(backend));
  return potion_send(self, method, options);
#else
  potion_fatal("external compilers disabled with SANDBOX");
#endif
}

PN potion_run(Potion *P, PN code, int jit) {
  if (PN_PROTO(code)->cfunc)
    return potion_c_run(P, code, P->lobby, PN_NIL, 0, NULL);
#ifndef POTION_JIT_TARGET
  /* no warning: an explicit JIT request is reported by front/p2.c, every p5 eval/BEGIN would print it */
  jit = 0;
#endif
 if (jit) {
    PN cl = potion_closure_new(P, (PN_F)potion_jit_proto(P, code), PN_NIL, 1);
    PN_CLOSURE(cl)->data[0] = code;
    return PN_PROTO(code)->jit(P, cl, P->lobby);
  } else {
    return potion_vm(P, code, P->lobby, PN_NIL, 0, NULL);
  }
}

PN potion_eval(Potion *P, PN bytes) {
  PN code = (PN_TYPE(bytes) == PN_TSOURCE)
    ? bytes
#ifdef P2
    : potion_syntax_parse(P, "p5", bytes, "<eval>");
#else
    : potion_syntax_parse(P, "potion", bytes, "<eval>");
#endif
  if (PN_TYPE(code) != PN_TSOURCE) return code;
  code = potion_send(code, PN_compile, PN_NIL, PN_NIL);
  return potion_run(P, code, PN_EXEC_MODE(P) == EXEC_JIT);
}

/* ---- AST tree matching, for pattern based optimizations of the parsed tree ----
 *
 * A pattern is an ordinary PNSource tree built with potion_source(), plus wildcards:
 *   potion_ast_wild(P, n)  matches anything (a node, a tuple, a string, NIL) and stores it in
 *                          caps[n] (0..PN_AST_CAPS-1); n < 0 matches without capturing
 *   potion_ast_rest(P, n)  as the last element of a tuple: matches all remaining elements and
 *                          stores them as a new tuple in caps[n]
 * Everything else must be equal: the AST part, the kids (only the potion_ast_sizes[part] slots
 * the parser fills and the gc follows), tuples element by element, strings by content. A string
 * ending in '*' in the pattern only needs the prefix (an unnamed temporary like "@__ac_*").
 * PN_AST_PEEL also looks through the EXPR[x] wrapper the grammars put around nearly everything,
 * in the tree and in the pattern (also a CODE or BLOCK with a single statement): a node that is not
 * such a wrapper matches the wrapper if its single element matches. The tree is not modified; the caller rewrites what it matched.
 * Matching does not allocate, only a rest capture does (build patterns before the tree you
 * keep around, the C stack is scanned conservatively like everywhere else in the parser). */
extern const int potion_ast_sizes[];

static PN ast_wild_node(Potion *P, const char *kind, int n) {
  char nm[4] = { '?', kind[0], (char)(n < 0 ? '_' : '0' + n), 0 };
  return potion_source(P, AST_MSG, PN_STRN(nm, 3), PN_NIL, PN_NIL, 0, PN_NIL);
}
PN potion_ast_wild(Potion *P, int n) { return ast_wild_node(P, "=", n); }
PN potion_ast_some(Potion *P, int n) { return ast_wild_node(P, "+", n); }
PN potion_ast_rest(Potion *P, int n) { return ast_wild_node(P, "*", n); }
PN potion_ast_lead(Potion *P, int n) { return ast_wild_node(P, "^", n); }
/* alternatives: the tuple of patterns, the first one that matches wins (also for strings:
 * MSG(alt("p5aref", "p5slice"), ...) matches several names) */
PN potion_ast_alt(Potion *P, PN alts) {
  return potion_source(P, AST_MSG, PN_STR("?|"), alts, PN_NIL, 0, PN_NIL);
}

static int ast_is_src(PN x) {
  return PN_IS_PTR(x) && potion_ptr_type(x) == PN_TSOURCE;
}
enum { AST_W_NONE, AST_W_ANY, AST_W_SOME, AST_W_REST, AST_W_LEAD, AST_W_ALT };
/* wildcard MSG: the kind, *n is the capture slot (-1 none) */
static int ast_wild(PN p, int *n) {
  const char *s;
  if (!ast_is_src(p) || PN_PART(p) != AST_MSG || !PN_IS_STR(PN_S(p, 0))) return AST_W_NONE;
  s = PN_STR_PTR(PN_S(p, 0));
  if (s[0] != '?' || !s[1]) return AST_W_NONE;
  if (s[1] == '|') return AST_W_ALT;
  if (!s[2]) return AST_W_NONE;
  *n = s[2] == '_' ? -1 : s[2] - '0';
  return s[1] == '=' ? AST_W_ANY : s[1] == '+' ? AST_W_SOME : s[1] == '*' ? AST_W_REST
       : s[1] == '^' ? AST_W_LEAD : AST_W_NONE;
}
static int ast_streq(PN p, PN t) {
  size_t lp = PN_STR_LEN(p), lt = PN_STR_LEN(t);
  const char *sp = PN_STR_PTR(p), *st = PN_STR_PTR(t);
  if (lp > 0 && sp[lp - 1] == '*') return lt >= lp - 1 && !memcmp(sp, st, lp - 1);
  return lp == lt && !memcmp(sp, st, lp);
}

/* the single node inside an EXPR[x], or a CODE / BLOCK with one statement, else NIL */
static PN ast_wrapped(PN n) {
  PN k;
  if (PN_PART(n) != AST_EXPR && PN_PART(n) != AST_CODE && PN_PART(n) != AST_BLOCK) return PN_NIL;
  k = PN_S(n, 0);
  if (PN_IS_TUPLE(k)) return PN_TUPLE_LEN(k) == 1 ? PN_TUPLE_AT(k, 0) : PN_NIL;
  return PN_PART(n) != AST_EXPR && ast_is_src(k) ? k : PN_NIL;
}

int potion_ast_match(Potion *P, PN pat, PN tree, PN *caps, int flags) {
  int n = -1, w;
  PN_SIZE i;
  w = ast_wild(pat, &n);
  if (w == AST_W_ANY || w == AST_W_SOME) {
    if (w == AST_W_SOME && tree == PN_NIL) return 0;
    if (n >= 0) caps[n] = tree;
    return 1;
  }
  if (w == AST_W_ALT) {
    PN alts = PN_S(pat, 1);
    for (i = 0; i < PN_TUPLE_LEN(alts); i++)
      if (potion_ast_match(P, PN_TUPLE_AT(alts, i), tree, caps, flags)) return 1;
    return 0;
  }
  if (w != AST_W_NONE) return 0; /* rest and lead only inside a tuple */
  if (pat == tree) return 1;
  if (PN_IS_STR(pat)) return PN_IS_STR(tree) && ast_streq(pat, tree);
  if (PN_IS_TUPLE(pat)) {
    PN_SIZE plen = PN_TUPLE_LEN(pat), tlen, fixed = plen, skip = 0;
    int rn = -1, has_rest = 0, has_lead = 0;
    if (!PN_IS_TUPLE(tree)) return 0;
    tlen = PN_TUPLE_LEN(tree);
    if (plen > 0 && ast_wild(PN_TUPLE_AT(pat, plen - 1), &rn) == AST_W_REST) {
      has_rest = 1; fixed = plen - 1;
      if (tlen < fixed) return 0;
    } else if (plen > 0 && ast_wild(PN_TUPLE_AT(pat, 0), &rn) == AST_W_LEAD) {
      /* leading elements are skipped: the rest of the pattern matches the last elements */
      has_lead = 1; fixed = plen - 1;
      if (tlen < fixed) return 0;
      skip = tlen - fixed;
    } else if (tlen != plen) return 0;
    for (i = 0; i < fixed; i++)
      if (!potion_ast_match(P, PN_TUPLE_AT(pat, has_lead ? i + 1 : i),
                            PN_TUPLE_AT(tree, has_lead ? skip + i : i), caps, flags)) return 0;
    if ((has_rest || has_lead) && rn >= 0) {
      PN r = PN_TUP0();
      if (has_rest) for (i = fixed; i < tlen; i++) r = PN_PUSH(r, PN_TUPLE_AT(tree, i));
      else for (i = 0; i < skip; i++) r = PN_PUSH(r, PN_TUPLE_AT(tree, i));
      caps[rn] = r;
    }
    return 1;
  }
  if (ast_is_src(pat)) {
    if (!ast_is_src(tree)) return 0;
    if (PN_PART(pat) != PN_PART(tree)) {
      PN e;
      if (!(flags & PN_AST_PEEL)) return 0;
      if ((e = ast_wrapped(tree)) != PN_NIL) return potion_ast_match(P, pat, e, caps, flags);
      if ((e = ast_wrapped(pat)) != PN_NIL) /* a pattern parsed from text has the same wrappers */
        return potion_ast_match(P, e, tree, caps, flags);
      return 0;
    }
    for (i = 0; i < (PN_SIZE)potion_ast_sizes[PN_PART(pat)]; i++)
      if (!potion_ast_match(P, PN_S(pat, i), PN_S(tree, i), caps, flags)) return 0;
    return 1;
  }
  return 0;
}

/* the first node or element anywhere in tree that matches (pre-order), 1 or 0 */
int potion_ast_find(Potion *P, PN pat, PN tree, PN *caps, int flags) {
  PN_SIZE i;
  if (ast_is_src(tree) && PN_PART(tree) == AST_PROTO && (flags & PN_AST_NOPROTO)) return 0;
  if (potion_ast_match(P, pat, tree, caps, flags)) return 1;
  if (PN_IS_TUPLE(tree)) {
    for (i = 0; i < PN_TUPLE_LEN(tree); i++)
      if (potion_ast_find(P, pat, PN_TUPLE_AT(tree, i), caps, flags)) return 1;
  } else if (ast_is_src(tree)) {
    for (i = 0; i < (PN_SIZE)potion_ast_sizes[PN_PART(tree)]; i++)
      if (potion_ast_find(P, pat, PN_S(tree, i), caps, flags)) return 1;
  }
  return 0;
}

/* call fn(P, node, ud) for every PNSource node of tree, pre-order (the kids are read after
 * the call, so fn may change the node's kids; PN_AST_NOPROTO: not inside a nested AST_PROTO) */
void potion_ast_walk(Potion *P, PN tree, int flags, void (*fn)(Potion *, PN, void *), void *ud) {
  PN_SIZE i;
  if (PN_IS_TUPLE(tree)) {
    for (i = 0; i < PN_TUPLE_LEN(tree); i++) potion_ast_walk(P, PN_TUPLE_AT(tree, i), flags, fn, ud);
  } else if (ast_is_src(tree)) {
    if (PN_PART(tree) == AST_PROTO && (flags & PN_AST_NOPROTO)) return;
    fn(P, tree, ud);
    for (i = 0; i < (PN_SIZE)potion_ast_sizes[PN_PART(tree)]; i++)
      potion_ast_walk(P, PN_S(tree, i), flags, fn, ud);
  }
}

/* ---- the tree matcher as methods of PNSource, for user macros (p5: `$ast->match($pat)`) ----
 * match(pattern)   the captures (a tuple, NIL for a wildcard that was not reached) if the
 *                  pattern matches the whole tree, else false. EXPR wrappers are seen through.
 * find(pattern)    the same for the first node anywhere in the tree, but not inside nested subs
 * pattern(code)    the pattern for the source text CODE: the tree of its first statement, where a
 *                  variable $__0 .. $__9 (potion: __0 .. __9) matches anything and captures it as element N, and $__
 *                  (alone) matches anything: $ast->match($ast->pattern('$__0 = shift')). A bare
 *                  shift or pop means @_, as in a sub body
 * wild(n) some(n) rest(n) lead(n) alt(list)  the wildcard nodes (see potion_ast_wild), for
 *                  patterns that are built from nodes instead of text; the receiver is not used */
static PN ast_caps_tuple(Potion *P, PN *caps) {
  PN t = PN_TUP0();
  int i;
  for (i = 0; i < PN_AST_CAPS; i++) t = PN_PUSH(t, caps[i]);
  return t;
}
static PN potion_source_match(Potion *P, PN cl, PN self, PN pattern) {
  PN caps[PN_AST_CAPS];
  int i;
  for (i = 0; i < PN_AST_CAPS; i++) caps[i] = PN_NIL;
  if (!potion_ast_match(P, pattern, self, caps, PN_AST_PEEL)) return PN_FALSE;
  return ast_caps_tuple(P, caps);
}
static PN potion_source_find(Potion *P, PN cl, PN self, PN pattern) {
  PN caps[PN_AST_CAPS];
  int i;
  for (i = 0; i < PN_AST_CAPS; i++) caps[i] = PN_NIL;
  if (!potion_ast_find(P, pattern, self, caps, PN_AST_PEEL | PN_AST_NOPROTO)) return PN_FALSE;
  return ast_caps_tuple(P, caps);
}
/* the new names are made before the walk: it must not allocate, a gc moves the nodes it holds */
static void ast_pattern_var(Potion *P, PN node, void *ud) {
  PN *names = (PN *)ud; /* [0] "@_", [1..10] "?=0" .. "?=9", [11] "?=_" */
  if (PN_PART(node) == AST_MSG && PN_IS_STR(PN_S(node, 0))) {
    const char *nm = PN_STR_PTR(PN_S(node, 0));
    size_t len = PN_STR_LEN(PN_S(node, 0));
    if (len == 5 && !memcmp(nm, "@ARGV", 5)) { /* a bare shift / pop outside a sub is rewritten to @ARGV by the parser: patterns are about sub bodies */
      PN_SRC(node)->a[0] = PN_SRC(names[0]);
      PN_TOUCH(node);
      return;
    }
    if (nm[0] == '$') { nm++; len--; } /* p5 sigil */
    if (len >= 2 && !memcmp(nm, "__", 2) && (len == 2 || (len == 3 && (nm[2] == '_' || (nm[2] >= '0' && nm[2] <= '9'))))) {
      PN_SRC(node)->a[0] = PN_SRC(names[len == 2 || nm[2] == '_' ? 11 : 1 + nm[2] - '0']);
      PN_TOUCH(node);
    }
  }
}
static PN potion_source_pattern(Potion *P, PN cl, PN self, PN code) {
  PN names[12], node;
  char w[4] = { '?', '=', 0, 0 };
  int n;
  /* the names are made BEFORE the parse: a gc between the parse and the walk finds kids that the
   * parser stored in an already promoted node without a write barrier, and they are stale */
  names[0] = PN_STRN("@_", 2);
  for (n = 0; n < 10; n++) { w[2] = (char)('0' + n); names[1 + n] = PN_STRN(w, 3); }
  w[2] = '_'; names[11] = PN_STRN(w, 3);
  node =
#ifdef P2
    potion_syntax_parse(P, "p5", code, "<pattern>");
#else
    potion_syntax_parse(P, "potion", code, "<pattern>");
#endif
  if (PN_TYPE(node) != PN_TSOURCE) return node; /* the syntax error */
  for (;;) { /* the first statement, without the CODE / BLOCK around it */
    PN kid;
    if (PN_PART(node) != AST_CODE && PN_PART(node) != AST_BLOCK) break;
    kid = PN_S(node, 0);
    if (PN_IS_TUPLE(kid) && PN_TUPLE_LEN(kid) == 1) node = PN_TUPLE_AT(kid, 0);
    else if (PN_IS_PTR(kid) && PN_TYPE(kid) == PN_TSOURCE) node = kid;
    else break;
  }
  potion_ast_walk(P, node, 0, ast_pattern_var, (void *)names);
  return node;
}
static PN potion_source_wild(Potion *P, PN cl, PN self, PN n) { return potion_ast_wild(P, (int)PN_INT(n)); }
static PN potion_source_some(Potion *P, PN cl, PN self, PN n) { return potion_ast_some(P, (int)PN_INT(n)); }
static PN potion_source_rest(Potion *P, PN cl, PN self, PN n) { return potion_ast_rest(P, (int)PN_INT(n)); }
static PN potion_source_lead(Potion *P, PN cl, PN self, PN n) { return potion_ast_lead(P, (int)PN_INT(n)); }
static PN potion_source_alt(Potion *P, PN cl, PN self, PN alts) { return potion_ast_alt(P, alts); }

/* The extension script is valid in both Potion and p5. Installing the native
 * methods here avoids recompiling a second compiler in either guest language. */
static PN potion_compile_c_install(Potion *P, PN cl, PN self) {
  potion_method(PN_VTABLE(PN_TSOURCE), "dumpc", potion_source_emitc, "|options=S");
  potion_method(PN_VTABLE(PN_TPROTO), "dumpc", potion_source_emitc, "|options=S");
  return PN_TRUE;
}
static PN potion_compile_exe_install(Potion *P, PN cl, PN self) {
  potion_method(PN_VTABLE(PN_TSOURCE), "dumpexe", potion_source_emitexe, "|options=S");
  potion_method(PN_VTABLE(PN_TPROTO), "dumpexe", potion_source_emitexe, "|options=S");
  return PN_TRUE;
}


void potion_compiler_init(Potion *P) {
  PN pro_vt = PN_VTABLE(PN_TPROTO);
  PN src_vt = PN_VTABLE(PN_TSOURCE);
  potion_method(pro_vt, "call", potion_proto_call, "args=u");
  potion_method(pro_vt, "tree", potion_proto_tree, 0);
  potion_method(pro_vt, "string", potion_proto_string, 0);
  potion_method(pro_vt, "clone", potion_proto_clone, 0);
  potion_method(pro_vt, "dump", potion_source_dump, "backend=S|options=S");
  potion_method(pro_vt, "dumpbc", potion_source_dumpbc, "|options=S");
  potion_method(P->lobby, "compile_c", potion_compile_c_install, 0);
  potion_method(P->lobby, "compile_exe", potion_compile_exe_install, 0);
  potion_method(src_vt, "compile", potion_source_compile, "source=a,sig=u");
  potion_method(src_vt, "dump", potion_source_dump, "backend=S|options=S");
  potion_method(src_vt, "dumpbc", potion_source_dumpbc, "|options=S");
  potion_method(src_vt, "match", potion_source_match, "pattern=a");
  potion_method(src_vt, "find", potion_source_find, "pattern=a");
  potion_method(src_vt, "pattern", potion_source_pattern, "code=S");
  potion_method(src_vt, "wild", potion_source_wild, "n=N");
  potion_method(src_vt, "some", potion_source_some, "n=N");
  potion_method(src_vt, "rest", potion_source_rest, "n=N");
  potion_method(src_vt, "lead", potion_source_lead, "n=N");
  potion_method(src_vt, "alt", potion_source_alt, "alts=u");
}
