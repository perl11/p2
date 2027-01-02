/**\file lib/p5/p5glob.c
  perl5 typeglobs: *name = sub {..} / \&f / \@a / \%h / *other, *{"Pkg::$n"} = .., *name{SLOT}.

  A glob is one object per qualified name. Its slots are the sub registry (p5oo.c) for CODE and the
  lobby globals `@name`, `%name`, `$name` and `*name` for ARRAY, HASH, SCALAR and IO. See AGENTS.md
  for the limits (top level variables are locals, arrays are snapshots).

  (c) 2026 perl11.com */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "p5.h"

/* ---- typeglobs: *name is one object with the slots CODE ($p5_subs), SCALAR ($name), ARRAY (@name), HASH (%name)
 * and IO (*name), all lobby globals / the sub registry under the qualified name (no "main::" prefix for main).
 * *a = *b aliases every slot, *a = \@x / \%x / sub {..} / \&f sets that slot, *a = \$x copies the value
 * (a scalar slot is no real alias), `local *a = ..` does not restore. ---- */
static PN p5_glob_vt;
/* a glob object (*name) */
int p5_is_glob(Potion *P, PN v) { return p5_glob_vt && PN_IS_PTR(v) && PN_TYPE(v) == potion_class_type(P, p5_glob_vt); }
static PN p5_globs; /* qualified name => the glob object */

/* NAME qualified in package PKG ("" or main: plain), "main::x" is "x" */
static PN p5_glob_qname(Potion *P, PN name, PN pkg) {
  const char *n = PN_STR_PTR(name);
  if (n[0] == '*' && n[1]) { name = potion_str(P, n + 1); n = PN_STR_PTR(name); } /* *{$glob} / *$glob: its name "*main::x" */
  if (!strncmp(n, "main::", 6)) return potion_str(P, n[6] ? n + 6 : n);
  if (!strncmp(n, "::", 2) && n[2] && n[2] != ':') return potion_str(P, n + 2);
  if (!strstr(n, "::") && PN_IS_STR(pkg) && PN_STR_LEN(pkg) && strcmp(PN_STR_PTR(pkg), "main")) {
    char buf[256];
    snprintf(buf, sizeof buf, "%s::%s", PN_STR_PTR(pkg), n);
    return potion_str(P, buf);
  }
  return name;
}
static PN p5_glob_obj(Potion *P, PN qn) {
  PN g = potion_table_at(P, PN_NIL, p5_globs, qn);
  if (g == PN_NIL) {
    g = potion_object_new(P, PN_NIL, p5_glob_vt);
    ((struct PNObject *)g)->ivars[0] = qn;
    potion_table_set(P, p5_globs, qn, g);
  }
  return g;
}
PN p5_glob_named(Potion *P, PN qn) { return p5_glob_obj(P, qn); }
/* "Pkg::" => "Pkg" (the package of a stash glob), else nil; "" and "main::" are main */
static PN p5_glob_stash(Potion *P, PN qn) {
  PN_SIZE n = PN_STR_LEN(qn);
  if (n < 2 || strcmp(PN_STR_PTR(qn) + n - 2, "::")) return n ? PN_NIL : PN_STR("main");
  return n == 2 ? PN_STR("main") : potion_str2(P, PN_STR_PTR(qn), n - 2);
}
static PN p5_glob_new(Potion *P, PN cl, PN self, PN name, PN pkg) {
  /* the parser hands the *name over as a VALUE source node: unwrap to the value */
  if (PN_IS_PTR(name) && PN_VTYPE(name) == PN_TSOURCE) name = (PN)((struct PNSource *)name)->a[0];
  if (PN_IS_PTR(pkg) && PN_VTYPE(pkg) == PN_TSOURCE) pkg = (PN)((struct PNSource *)pkg)->a[0];
  if (p5_is_glob(P, name)) return name; /* also a blessed one */
  if (PN_IS_PTR(name) && PN_TYPE(name) == PN_TFILE) { /* *$fh of a lexical handle: an anonymous glob that belongs to it */
    char b[40];
    snprintf(b, sizeof b, "$fh::GLOB(0x%lx)", (unsigned long)P5_UNIQ(name));
    return p5_glob_obj(P, potion_str(P, b));
  }
  return p5_glob_obj(P, p5_glob_qname(P, p5_tostr(P, name), pkg));
}
/* ${*$g}{k} / *$g->{k} / ${*$g}[i] / @{*$g} / ${*$g}: the hash, array and scalar slots of the glob */
#define P5_GSLOT(self, sg, c) p5_symglobal(P, ((struct PNObject *)potion_fwd(self))->ivars[0], sg, c)
#define P5_GKEY(self, k) (PN_IS_INT(k) ? P5_GSLOT(self, "@", 1) : P5_GSLOT(self, "%", 2))
static PN p5_glob_at(Potion *P, PN cl, PN self, PN k) { PN c = P5_GKEY(self, k); return potion_send(c, PN_STR("at"), k); }
static PN p5_glob_put(Potion *P, PN cl, PN self, PN k, PN v) { PN c = P5_GKEY(self, k); return potion_send(c, PN_STR("p5put"), k, v); }
static PN p5_glob_exists(Potion *P, PN cl, PN self, PN k) { PN c = P5_GKEY(self, k); return potion_send(c, PN_STR("p5exists"), k); }
static PN p5_glob_delete(Potion *P, PN cl, PN self, PN k) { PN c = P5_GKEY(self, k); return potion_send(c, PN_STR("p5delete"), k); }
static PN p5_glob_aref(Potion *P, PN cl, PN self) { return P5_GSLOT(self, "@", 1); }
static PN p5_glob_href(Potion *P, PN cl, PN self) { return P5_GSLOT(self, "%", 2); }
static PN p5_glob_keys(Potion *P, PN cl, PN self) { PN c = P5_GSLOT(self, "%", 2); return potion_send(c, PN_STR("keys")); }
static PN p5_glob_deref(Potion *P, PN cl, PN self) { return P5_GSLOT(self, "$", 0); }
static PN p5_glob_assign(Potion *P, PN cl, PN self, PN v) {
  PN n = potion_strcat(P, "$", PN_STR_PTR(((struct PNObject *)self)->ivars[0]));
  potion_define_global(P, n, v);
  return v;
}
static PN p5_glob_string(Potion *P, PN cl, PN self) {
  PN qn = ((struct PNObject *)self)->ivars[0];
  char buf[256];
  snprintf(buf, sizeof buf, "*%s%s", strstr(PN_STR_PTR(qn), "::") ? "" : "main::", PN_STR_PTR(qn));
  return potion_str(P, buf);
}
static PN p5_glob_name(Potion *P, PN cl, PN self) { return ((struct PNObject *)self)->ivars[0]; }
static PN p5_glob_code(Potion *P, PN qn) {
  PN m = p5_sub_get(P, qn);
  if (m == PN_NIL && !strstr(PN_STR_PTR(qn), "::")) m = p5_sub_get(P, PN_STRCAT("main::", PN_STR_PTR(qn)));
  return p5_is_undef_stub(m) ? PN_NIL : m; /* undef &f: not defined */
}
static PN p5_glob_global(Potion *P, const char *sigil, PN qn) {
  char buf[256];
  snprintf(buf, sizeof buf, "%s%s", sigil, PN_STR_PTR(qn));
  return potion_bind(P, P->lobby, potion_str(P, buf)) == PN_NIL ? PN_NIL : potion_send(P->lobby, potion_str(P, buf));
}
static void p5_glob_define(Potion *P, const char *sigil, PN qn, PN v) {
  char buf[256];
  snprintf(buf, sizeof buf, "%s%s", sigil, PN_STR_PTR(qn));
  potion_define_global(P, potion_str(P, buf), v);
}
static void p5_glob_setcode(Potion *P, PN qn, PN cl) {
  p5_sub_set(P, qn, cl);
  if (!strstr(PN_STR_PTR(qn), "::")) p5_sub_set(P, PN_STRCAT("main::", PN_STR_PTR(qn)), cl);
  /* p5_defsub defined the lobby global as a copy with an empty signature: a sub without parameters (nil signature)
     defined here as is would be called by the message send itself (a getter), so yy(1) applied its value to 1 */
  if (PN_CLOSURE(potion_fwd(cl))->sig != PN_NIL || potion_bind(P, P->lobby, qn) == PN_NIL) potion_define_global(P, qn, cl);
}
/* *NAME = VALUE */
PN p5_globset(Potion *P, PN cl, PN self, PN name, PN pkg, PN v) {
  PN qn = p5_glob_qname(P, p5_tostr(P, name), pkg), g = p5_glob_obj(P, qn);
  PN t = PN_IS_PTR(v) ? (PN)PN_TYPE(v) : 0, st = p5_glob_stash(P, qn);
  if (st != PN_NIL && PN_IS_PTR(v)) { /* *Left:: = *Right:: / "Right::" / \%Right:::  a package alias */
    PN src = p5_is_glob(P, v) ? ((struct PNObject *)v)->ivars[0] : PN_IS_STR(v) ? p5_glob_qname(P, v, PN_NIL) : PN_NIL;
    if (src != PN_NIL) src = p5_glob_stash(P, src);
    else if (PN_TYPE(v) == PN_TTABLE) src = p5_stash_of(P, v);
    if (src != PN_NIL) { p5_stash_alias(P, st, src); return g; }
  }
  if (p5_format_assign(P, qn, v)) return g; /* *NAME = *OTHER{FORMAT} */
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TCLOSURE) p5_glob_setcode(P, qn, v);
  else if (PN_IS_PTR(v) && PN_TYPE(v) == potion_class_type(P, p5_glob_vt)) { /* *a = *b: every slot */
    PN src = ((struct PNObject *)v)->ivars[0], c = p5_glob_code(P, src);
    static const char *sig[] = { "$", "@", "%", "*", 0 };
    int i;
    { PN_SIZE dl = PN_STR_LEN(qn), sl = PN_STR_LEN(src); /* *Phoo::ISA = *Foo::ISA */
      if (dl > 5 && sl > 5 && !strcmp(PN_STR_PTR(qn) + dl - 5, "::ISA") && !strcmp(PN_STR_PTR(src) + sl - 5, "::ISA")) {
        PN dp = potion_str2(P, PN_STR_PTR(qn), dl - 5), sp = potion_str2(P, PN_STR_PTR(src), sl - 5);
        p5_isa_alias(P, dp, sp);
        return g;
      } else if (dl > 5 && !strcmp(PN_STR_PTR(qn) + dl - 5, "::ISA") && p5_glob_global(P, "@", src) == PN_NIL) { /* a glob without an array: no parents */
        PN dp = potion_str2(P, PN_STR_PTR(qn), dl - 5);
        potion_send(P->lobby, PN_STR("p5setisa"), dp, PN_TUP0());
      } }
    for (i = 0; sig[i]; i++) {
      PN x = p5_glob_global(P, sig[i], src);
      if (x != PN_NIL) p5_glob_define(P, sig[i], qn, x);
    }
    if (!strcmp(PN_STR_PTR(src), "DATA") && p5_glob_global(P, "*", src) == PN_NIL) /* DATA opens when the parse ends */
      potion_define_global(P, PN_STR("$P5::DATA_ALIAS"), qn);
    if (c != PN_NIL) p5_glob_setcode(P, qn, c);
  }
  else if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TTUPLE) {
    p5_glob_define(P, "@", qn, v);
    /* *Pkg::ISA = [..]: also update the MRO registry (p5_isa table in p5oo.c) */
    const char *qn_s = PN_STR_PTR(qn);
    PN_SIZE qlen = PN_STR_LEN(qn);
    if (qlen >= 5 && !memcmp(qn_s + qlen - 5, "::ISA", 5)) {
      PN pk = PN_STRN((char *)qn_s, qlen - 5); /* package name without "::ISA" (copied before any allocation) */
      PN own = p5_isa_owner(P, v);
      if (own != PN_NIL) p5_isa_alias(P, pk, own); /* = \@Other::ISA */
      else potion_send(P->lobby, PN_STR("p5setisa"), pk, v);
    }
  }
  else if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TTABLE) p5_glob_define(P, "%", qn, v);
  else if (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TFILE) p5_glob_define(P, "*", qn, v); /* *FH = $fh */
  else if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TSTRING) return p5_globset(P, cl, self, v, PN_NIL, p5_glob_obj(P, p5_glob_qname(P, v, PN_NIL)));
  else if (PN_IS_PTR(v)) p5_glob_define(P, "$", qn, potion_send(v, PN_STR("p5deref"))); /* *a = \$x: the value of $x now */
  (void)t;
  return g;
}
PN p5_globundef(Potion *P, PN cl, PN self, PN name, PN pkg);
/* @Pkg::{NAMES} = VALUES: p5globsetall(NAMES, pkg, VALUES), each glob as *NAME = VALUE; VALUES undef
   (`local @Pkg::{NAMES};`): each glob is undefined */
static PN p5_globsetall(Potion *P, PN cl, PN self, PN names, PN pkg, PN vals) {
  PN_SIZE i;
  if (!PN_IS_TUPLE(names)) names = PN_TUP(names);
  for (i = 0; i < PN_TUPLE_LEN(names); i++)
    if (vals == PN_NIL) p5_globundef(P, cl, self, PN_TUPLE_AT(names, i), pkg);
    else p5_globset(P, cl, self, PN_TUPLE_AT(names, i), pkg, PN_IS_TUPLE(vals) ? (i < PN_TUPLE_LEN(vals) ? PN_TUPLE_AT(vals, i) : PN_NIL) : i ? PN_NIL : vals);
  return vals;
}
/* *NAME{SLOT} / *{$glob}{SLOT} */
static PN p5_globslot(Potion *P, PN cl, PN self, PN name, PN pkg, PN slot) {
  PN qn = (PN_IS_PTR(name) && PN_TYPE(name) == potion_class_type(P, p5_glob_vt)) ? ((struct PNObject *)name)->ivars[0]
          : p5_glob_qname(P, p5_tostr(P, name), pkg);
  const char *sl = PN_STR_PTR(p5_tostr(P, slot));
  if (!strcmp(sl, "CODE")) return p5_glob_code(P, qn);
  if (!strcmp(sl, "ARRAY")) return p5_glob_global(P, "@", qn);
  if (!strcmp(sl, "HASH")) return p5_glob_global(P, "%", qn);
  if (!strcmp(sl, "SCALAR")) return p5_glob_global(P, "$", qn);
  if (!strcmp(sl, "GLOB")) return p5_glob_obj(P, qn);
  if (!strcmp(sl, "IO") || !strcmp(sl, "FILEHANDLE")) return p5_glob_global(P, "*", qn);
  if (!strcmp(sl, "FORMAT")) return p5_format_slot(P, qn);
  if (!strcmp(sl, "NAME")) { const char *c = strrchr(PN_STR_PTR(qn), ':'); return potion_str(P, c ? c + 1 : PN_STR_PTR(qn)); }
  if (!strcmp(sl, "PACKAGE")) {
    const char *c = strrchr(PN_STR_PTR(qn), ':');
    return c && c > PN_STR_PTR(qn) ? potion_str2(P, PN_STR_PTR(qn), c - 1 - PN_STR_PTR(qn)) : potion_str(P, "main");
  }
  return PN_NIL;
}
/* GLOB.p5callv(LIST): sort *name LIST / sort $globvar LIST: call the CODE slot (the sub) of the
 * glob as the comparator, like the string-name form (p5_str_callv in p5oo.c). An empty CODE slot
 * yields nil so the sort falls back to the plain (string) comparison. */
static PN p5_glob_callv(Potion *P, PN cl, PN self, PN args) {
  PN qn = ((struct PNObject *)self)->ivars[0];
  PN m = p5_glob_code(P, qn);
  if (m == PN_NIL || !PN_IS_PTR(m) || PN_TYPE(m) != PN_TCLOSURE) return PN_NIL;
  return potion_send(m, PN_STR("p5callv"), args);
}
/* GLOB.p5print/p5say LIST: print { $glob } / say { $glob } -- write to the IO slot of the glob */
static PN p5_glob_io(Potion *P, PN self) {
  PN qn = ((struct PNObject *)self)->ivars[0];
  return p5_glob_global(P, "*", qn);
}
static PN p5_glob_print(Potion *P, PN cl, PN self, PN str) {
  PN fh = p5_glob_io(P, self);
  if (fh == PN_NIL || !PN_IS_PTR(fh) || PN_VTYPE(fh) != PN_TFILE) return PN_NIL;
  return potion_send(fh, PN_STR("p5print"), str);
}
static PN p5_glob_say(Potion *P, PN cl, PN self, PN str) {
  PN fh = p5_glob_io(P, self);
  if (fh == PN_NIL || !PN_IS_PTR(fh) || PN_VTYPE(fh) != PN_TFILE) return PN_NIL;
  return potion_send(fh, PN_STR("p5say"), str);
}

static PN p5_glob_readline(Potion *P, PN cl, PN self) {
  PN fh = p5_glob_io(P, self);
  if (fh == PN_NIL || !PN_IS_PTR(fh) || PN_VTYPE(fh) != PN_TFILE) return PN_NIL;
  return potion_send(fh, PN_STR("p5readline"));
}

/* undef *NAME: the sub (and the scalar/array/hash slots) of the glob are gone */
PN p5_globundef(Potion *P, PN cl, PN self, PN name, PN pkg) {
  PN qn = (PN_IS_PTR(name) && PN_TYPE(name) == potion_class_type(P, p5_glob_vt)) ? ((struct PNObject *)name)->ivars[0]
          : p5_glob_qname(P, p5_tostr(P, name), pkg);
  { PN st = p5_glob_stash(P, qn);
    if (st != PN_NIL) { /* delete $::{"Pkg::"}: a glob that still shows its symbols */
      char buf[300];
      snprintf(buf, sizeof buf, "%s::", PN_STR_PTR(p5_stash_detach(P, st)));
      return p5_glob_obj(P, potion_str(P, buf));
    } }
  { PN_SIZE ql = PN_STR_LEN(qn);
    if (ql > 5 && !strcmp(PN_STR_PTR(qn) + ql - 5, "::ISA")) { /* undef *Pkg::ISA, delete $Pkg::{ISA} */
      PN pk = potion_str2(P, PN_STR_PTR(qn), ql - 5);
      potion_send(P->lobby, PN_STR("p5setisa"), pk, PN_TUP0());
      return PN_NIL;
    } }
  p5_sub_del(P, qn);
  if (!strstr(PN_STR_PTR(qn), "::")) p5_sub_del(P, PN_STRCAT("main::", PN_STR_PTR(qn)));
  potion_define_global(P, qn, PN_NIL);
  return PN_NIL;
}
/* exists $Pkg::{name}: the glob has a sub or one of $ @ % Pkg::name exists (NAME is "Pkg::name") */
static PN p5_globexists(Potion *P, PN cl, PN self, PN name) {
  PN qn = p5_tostr(P, name);
  char buf[512];
  const char *sig = "$@%*";
  if (!PN_IS_STR(qn)) return PN_FALSE;
  qn = p5_glob_qname(P, qn, PN_NIL);
  if (p5_glob_stash(P, qn) != PN_NIL) return p5_is_pkg(P, p5_glob_stash(P, qn)) ? PN_TRUE : PN_FALSE;
  if (p5_sub_get(P, qn) != PN_NIL || p5_sub_get(P, PN_STRCAT("main::", PN_STR_PTR(qn))) != PN_NIL) return PN_TRUE;
  for (; *sig; sig++) {
    snprintf(buf, sizeof buf, "%c%s", *sig, PN_STR_PTR(qn));
    if (potion_bind(P, P->lobby, potion_str(P, buf)) != PN_NIL) return PN_TRUE;
  }
  return PN_FALSE;
}
/* the end of `local *NAME = ..`'s block: the saved sub is back, or none when there was none */
static PN p5_globrestore(Potion *P, PN cl, PN self, PN name, PN pkg, PN code) {
  if (PN_IS_PTR(code) && PN_TYPE(code) == PN_TCLOSURE) return p5_globset(P, cl, self, name, pkg, code);
  return p5_globundef(P, cl, self, name, pkg);
}
void p5_glob_init(Potion *P) {
  p5_globs = potion_table_empty(P);   potion_gc_root(P, &p5_globs);
  p5_glob_vt = potion_class(P, 0, 0, PN_TUP(PN_STR("name")));
  potion_gc_root(P, &p5_glob_vt);
  potion_method(p5_glob_vt, "string", p5_glob_string, 0);
  potion_method(p5_glob_vt, "p5globname", p5_glob_name, 0);
  potion_method(p5_glob_vt, "p5callv", p5_glob_callv, "args=o");
  potion_method(p5_glob_vt, "p5print", p5_glob_print, "str=o");
  potion_method(p5_glob_vt, "p5say", p5_glob_say, "str=o");
  potion_method(p5_glob_vt, "p5readline", p5_glob_readline, 0);
  potion_method(p5_glob_vt, "at", p5_glob_at, "k=o");
  potion_method(p5_glob_vt, "put", p5_glob_put, "k=o,v=o");
  potion_method(p5_glob_vt, "p5put", p5_glob_put, "k=o,v=o");
  potion_method(p5_glob_vt, "p5exists", p5_glob_exists, "k=o");
  potion_method(p5_glob_vt, "p5delete", p5_glob_delete, "k=o");
  potion_method(p5_glob_vt, "p5aref", p5_glob_aref, 0);
  potion_method(p5_glob_vt, "p5href", p5_glob_href, 0);
  potion_method(p5_glob_vt, "keys", p5_glob_keys, 0);
  potion_method(p5_glob_vt, "p5deref", p5_glob_deref, 0);
  potion_method(p5_glob_vt, "p5assign", p5_glob_assign, "v=o");
  potion_method(P->lobby, "p5glob", p5_glob_new, "name=o,pkg=o");
  potion_method(P->lobby, "p5globset", p5_globset, "name=o,pkg=o,v=o");
  potion_method(P->lobby, "p5globsetall", p5_globsetall, "names=o,pkg=o,vals=o");
  potion_method(P->lobby, "p5globslot", p5_globslot, "name=o,pkg=o,slot=o");
  potion_method(P->lobby, "p5globundef", p5_globundef, "name=o,pkg=o");
  potion_method(P->lobby, "p5globexists", p5_globexists, "name=o");
  potion_method(P->lobby, "p5globrestore", p5_globrestore, "name=o,pkg=o,code=o");
}
