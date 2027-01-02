/**\file lib/p5/p5oo.c
  perl5 packages as classes: bless, method resolution along @ISA (depth first), can, isa,
  SUPER::, UNIVERSAL::isa.

  A blessed reference is the container itself (the tuple, table or closure): the class name is
  kept in a registry keyed by the object's `uniq`, which the collector copies when it moves the
  object. bless gives the object a fresh unique id, so a class lookup is exact. Named subs of a
  package are registered by name ("Foo::new") by `sub Foo::new {..}` (p5defsub); @ISA by
  p5setisa. `$o->m(args)` is `$o.p5meth("m", (args))`: an object or a package name dispatches
  here, everything else is the plain potion message send (the builtin methods).

  (c) 2026 perl11.com */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "p5.h"
#ifndef _WIN32
#include <sys/resource.h>
#endif
#include <ctype.h>
#include "khash.h"
#include "table.h"

static PN p5_blessed; /* uniq => class name */
static PN p5_subs;    /* "Pkg::name" => closure */
static PN p5_globsubs; /* "name" => true: the subs of main that p5_defsub made lobby globals */
static PN p5_isa;     /* "Pkg" => list of parent names */
static PN p5_pkgs;    /* "Pkg" => true */
static PN p5_runtime_pkg = PN_NIL; /* the class of the method currently executing */
PN p5_current_pkg(void) { return p5_runtime_pkg; } /* XSLoader::load without a name (lib/p5/p5xs.c) */
static PN p5_ovl;     /* "Pkg" => table: operator => code (use overload) */
static PN p5_c3tab;   /* "Pkg" => true: use mro 'c3' */
static unsigned long p5_bless_n = 0x80000000UL;

static PN p5_key2(Potion *P, const char *a, long alen, const char *b, long blen) {
  char buf[256];
  if (alen + blen + 2 >= (long)sizeof buf) return PN_NIL;
  memcpy(buf, a, alen);
  if (b) { memcpy(buf + alen, "::", 2); memcpy(buf + alen + 2, b, blen); alen += blen + 2; }
  return potion_str2(P, buf, alen);
}

/* ---- package (stash) aliases: *Left:: = *Right:: ----
 * p5_alias maps a package name to the package whose symbols it shows, "Left" => "Right". Every package name the
 * runtime gets is canonicalized (the longest aliased prefix, so Left::Side is Right::Side). A package that is
 * replaced or deleted keeps its symbols only when another alias still shows them: they move to that name
 * (p5_stash_detach), else to a hidden name that the glob returned by `delete $::{"Left::"}` refers to. */
static PN p5_keys(Potion *P, PN tbl);
static PN p5_alias;
static long p5_alias_n;
static long p5_anon_n;
static PN p5_canon(Potion *P, PN name) {
  char buf[256], *c;
  int i, hit = 0;
  if (!p5_alias_n || !PN_IS_STR(name) || PN_STR_LEN(name) >= sizeof buf) return name;
  strcpy(buf, PN_STR_PTR(name));
  for (i = 0; i < 16; i++) {
    PN t = PN_NIL;
    char rest[256];
    size_t n = strlen(buf);
    while (n > 0) { /* the longest prefix first */
      t = potion_table_at(P, PN_NIL, p5_alias, potion_str2(P, buf, n));
      if (t != PN_NIL) break;
      for (c = buf + n - 1; c > buf && !(c[0] == ':' && c[-1] == ':'); c--) ;
      n = c > buf ? (size_t)(c - 1 - buf) : 0;
    }
    if (t == PN_NIL) break;
    strcpy(rest, buf + n);
    if (!strcmp(PN_STR_PTR(t), "main")) snprintf(buf, sizeof buf, "%s", rest[0] ? rest + 2 : "main");
    else if (PN_STR_LEN(t) + strlen(rest) >= sizeof buf) break;
    else { strcpy(buf, PN_STR_PTR(t)); strcat(buf, rest); }
    hit = 1;
  }
  return hit ? potion_str(P, buf) : name;
}
/* "Pkg::name" with Pkg canonicalized */
static PN p5_canon_sub(Potion *P, PN name) {
  const char *c, *n;
  char last[128], pkg[256];
  PN p;
  if (!p5_alias_n || !PN_IS_STR(name) || PN_STR_LEN(name) >= sizeof pkg) return name;
  n = PN_STR_PTR(name);
  c = strrchr(n, ':');
  if (!c || c <= n + 1 || c[-1] != ':' || strlen(c + 1) >= sizeof last) return name;
  strcpy(last, c + 1);
  snprintf(pkg, sizeof pkg, "%.*s", (int)(c - 1 - n), n);
  p = p5_canon(P, potion_str(P, pkg));
  if (!strcmp(PN_STR_PTR(p), pkg)) return name;
  if (!strcmp(PN_STR_PTR(p), "main")) return potion_str(P, last);
  snprintf(pkg, sizeof pkg, "%s::%s", PN_STR_PTR(p), last);
  return potion_str(P, pkg);
}
/* the keys FROM and FROM::* of a registry renamed to TO (nil: removed); returns how many */
static long p5_rekey(Potion *P, PN tbl, const char *from, const char *to) {
  PN ks = PN_TUP0();
  size_t fl = strlen(from);
  PN_SIZE i;
  unsigned k;
  for (k = 0; ; k++) {
    struct PNTable *t = (struct PNTable *)potion_fwd(tbl);
    PN key;
    if (k >= kh_end(t)) break;
    if (!kh_exist(PN, t, k)) continue;
    key = kh_key(PN, t, k);
    if (PN_IS_STR(key) && !strncmp(PN_STR_PTR(key), from, fl) && (PN_STR_PTR(key)[fl] == 0 || !strncmp(PN_STR_PTR(key) + fl, "::", 2)))
      ks = PN_PUSH(ks, key);
  }
  for (i = 0; i < PN_TUPLE_LEN(ks); i++) {
    PN key = PN_TUPLE_AT(ks, i), v = potion_table_at(P, PN_NIL, tbl, key);
    if (to) {
      char buf[300];
      snprintf(buf, sizeof buf, "%s%s", to, PN_STR_PTR(key) + fl);
      potion_table_set(P, tbl, potion_str(P, buf), v);
    }
    potion_send(tbl, PN_STR("remove"), key);
    if (tbl == p5_isa) { /* the global @Pkg::ISA too (p5_isa_live) */
      char buf[310];
      snprintf(buf, sizeof buf, "@%s::ISA", PN_STR_PTR(key));
      potion_define_global(P, potion_str(P, buf), PN_TUP0());
      if (to) {
        snprintf(buf, sizeof buf, "@%s%s::ISA", to, PN_STR_PTR(PN_TUPLE_AT(ks, i)) + fl);
        potion_define_global(P, potion_str(P, buf), v);
      }
    }
  }
  return (long)PN_TUPLE_LEN(ks);
}
/* the package NAME leaves the symbol table: the name its symbols have now */
PN p5_stash_detach(Potion *P, PN name) {
  char from[256], to[256];
  unsigned k;
  PN t = potion_table_at(P, PN_NIL, p5_alias, name);
  snprintf(from, sizeof from, "%s", PN_STR_PTR(name));
  if (t != PN_NIL) { /* only an alias: the symbols stay */
    potion_send(p5_alias, PN_STR("remove"), name);
    p5_alias_n--;
    return t;
  }
  snprintf(to, sizeof to, "__ANON__%ld", ++p5_anon_n);
  for (k = 0; ; k++) { /* another name of it: that one owns the symbols from now on */
    struct PNTable *a = (struct PNTable *)potion_fwd(p5_alias);
    if (k >= kh_end(a)) break;
    if (!kh_exist(PN, a, k) || strcmp(PN_STR_PTR(kh_val(PN, a, k)), from)) continue;
    snprintf(to, sizeof to, "%s", PN_STR_PTR(kh_key(PN, a, k)));
    potion_send(p5_alias, PN_STR("remove"), kh_key(PN, a, k));
    p5_alias_n--;
    for (k = 0; ; k++) {
      a = (struct PNTable *)potion_fwd(p5_alias);
      if (k >= kh_end(a)) break;
      if (kh_exist(PN, a, k) && !strcmp(PN_STR_PTR(kh_val(PN, a, k)), from)) potion_table_set(P, p5_alias, kh_key(PN, a, k), potion_str(P, to));
    }
    break;
  }
  p5_rekey(P, p5_subs, from, to);
  p5_rekey(P, p5_isa, from, to);
  p5_rekey(P, p5_pkgs, from, to);
  return potion_str(P, to);
}
/* *FROM:: = *TO:: */
void p5_stash_alias(Potion *P, PN from, PN to) {
  char fb[256], *c;
  PN t;
  if (!PN_STR_LEN(from) || PN_STR_LEN(from) >= sizeof fb || from == to || !strcmp(PN_STR_PTR(from), "main")) return;
  t = p5_canon(P, to);
  strcpy(fb, PN_STR_PTR(from)); /* the package the glob is in: its own aliases count, the name itself is replaced */
  for (c = fb + strlen(fb) - 1; c > fb && !(c[0] == ':' && c[-1] == ':'); c--) ;
  if (c > fb) {
    char last[256];
    PN p;
    strcpy(last, c + 1);
    c[-1] = 0;
    p = p5_canon(P, potion_str(P, fb));
    if (!strcmp(PN_STR_PTR(p), "main")) snprintf(fb, sizeof fb, "%s", last);
    else if (snprintf(fb, sizeof fb, "%s::%s", PN_STR_PTR(p), last) >= (int)sizeof fb) return;
  }
  from = potion_str(P, fb);
  if (from == t) return;
  p5_stash_detach(P, from);
  t = p5_canon(P, t); /* (the target may have been renamed) */
  if (from == t) return;
  potion_table_set(P, p5_alias, from, t);
  p5_alias_n++;
}
/* undef %Pkg::: */
static PN p5_stash_clear(Potion *P, PN cl, PN self, PN name) {
  char nb[256];
  snprintf(nb, sizeof nb, "%s", PN_STR_PTR(p5_canon(P, name)));
  p5_rekey(P, p5_subs, nb, NULL);
  p5_rekey(P, p5_isa, nb, NULL);
  return PN_NIL;
}
/* %Pkg::, %{"Pkg::"}: the names of the package => their globs. One table per package, filled at each read: the
 * subs, the package variables and the packages below it; a store into the table defines nothing */
static PN p5_stashes; /* "Pkg" => its table */
PN p5_glob_named(Potion *P, PN qn);
static PN p5_stash_note(Potion *P, PN names, const char *key, const char *pkg) {
  char nb[256];
  const char *c;
  size_t n = strlen(pkg);
  PN s;
  if (strcmp(pkg, "main")) {
    if (strncmp(key, pkg, n) || strncmp(key + n, "::", 2)) return names;
    key += n + 2;
  } else if (!strncmp(key, "main::", 6)) key += 6;
  c = strstr(key, "::");
  n = c ? (size_t)(c + 2 - key) : strlen(key);
  if (!n || n >= sizeof nb || !(isalnum((unsigned char)*key) || *key == '_' || (*key & 0x80)) || !strncmp(key, "__", 2) || !strncmp(key, "P5::", 4) || !strncmp(key, "P2::", 4) || !strncmp(key, "REPL::", 6)) return names;
  memcpy(nb, key, n); nb[n] = 0;
  s = potion_str(P, nb);
  if (PN_GET(names, s) == PN_NONE) names = PN_PUSH(names, s);
  return names;
}
static PN p5_stash_tab(Potion *P, PN pkg) {
  PN t = potion_table_at(P, PN_NIL, p5_stashes, pkg), names = PN_TUP0(), ks;
  char pb[256], qb[520];
  PN_SIZE i;
  int r;
  if (t == PN_NIL) { t = potion_table_empty(P); potion_table_set(P, p5_stashes, pkg, t); }
  else { ks = p5_keys(P, t); for (i = 0; i < PN_TUPLE_LEN(ks); i++) potion_send(t, PN_STR("remove"), PN_TUPLE_AT(ks, i)); }
  snprintf(pb, sizeof pb, "%s", PN_STR_PTR(p5_canon(P, pkg)));
  for (r = 0; r < 4; r++) {
    ks = r == 0 ? p5_keys(P, p5_subs) : r == 1 ? p5_keys(P, p5_pkgs) : r == 2 ? p5_keys(P, p5_alias) : p5_keys(P, (PN)((struct PNVtable *)PN_VTABLE(PN_TLOBBY))->methods);
    for (i = 0; i < PN_TUPLE_LEN(ks); i++) {
      char kb[300];
      const char *k = PN_STR_PTR(PN_TUPLE_AT(ks, i));
      if (strlen(k) + 3 > sizeof kb) continue;
      if (r == 3 && !strchr("$@%*", *k)) continue; /* a global: $x @x %x *FH */
      if (r == 0 && !strcmp(pb, "main") && strstr(k, "::") && strncmp(k, "main::", 6)) continue;
      snprintf(kb, sizeof kb, "%s%s", r == 3 ? k + 1 : k, r == 1 || r == 2 ? "::" : "");
      names = p5_stash_note(P, names, kb, pb);
    }
  }
  for (i = 0; i < PN_TUPLE_LEN(names); i++) {
    PN g;
    if (strcmp(pb, "main")) snprintf(qb, sizeof qb, "%s::%s", pb, PN_STR_PTR(PN_TUPLE_AT(names, i)));
    else snprintf(qb, sizeof qb, "%s", PN_STR_PTR(PN_TUPLE_AT(names, i)));
    g = p5_glob_named(P, potion_str(P, qb));
    potion_table_set(P, t, PN_TUPLE_AT(names, i), g);
  }
  return t;
}
int p5_is_pkg(Potion *P, PN name) {
  PN reg[3] = { p5_pkgs, p5_subs, p5_isa };
  size_t n;
  int r;
  name = p5_canon(P, name);
  n = PN_STR_LEN(name);
  for (r = 0; r < 3; r++) {
    struct PNTable *t = (struct PNTable *)potion_fwd(reg[r]);
    unsigned k;
    for (k = 0; k < kh_end(t); k++) {
      const char *s;
      if (!kh_exist(PN, t, k) || !PN_IS_STR(kh_key(PN, t, k))) continue;
      s = PN_STR_PTR(kh_key(PN, t, k));
      if (!strncmp(s, PN_STR_PTR(name), n) && ((r != 1 && !s[n]) || !strncmp(s + n, "::", 2))) return 1;
    }
  }
  return 0;
}
/* the package whose %Pkg:: the table T is, nil: an ordinary hash */
PN p5_stash_of(Potion *P, PN t) {
  unsigned k;
  struct PNTable *s = (struct PNTable *)potion_fwd(p5_stashes);
  for (k = 0; k < kh_end(s); k++) if (kh_exist(PN, s, k) && potion_fwd(kh_val(PN, s, k)) == potion_fwd(t)) return kh_key(PN, s, k);
  return PN_NIL;
}
/* $Pkg::{name} = \$value: the constant sub NAME; = "proto": a declaration with that prototype; else *Pkg::name = V */
PN p5_globset(Potion *P, PN cl, PN self, PN name, PN pkg, PN v);
static PN p5_const_sub(Potion *P, PN cl, PN self) { return PN_CLOSURE(cl)->data[0]; }
static PN p5_defsub(Potion *P, PN cl, PN self, PN name, PN closure, PN proto);
static PN p5_stash_put(Potion *P, PN cl, PN self, PN name, PN pkg, PN v) {
  PN c, sig;
  if (!PN_IS_PTR(v) || PN_IS_STR(v) || PN_IS_TUPLE(v) || PN_TYPE(v) == PN_TTABLE || PN_TYPE(v) == PN_TCLOSURE || p5_is_glob(P, v) || !PN_IS_STR(name) || p5_class_of(P, v) != PN_NIL)
    return p5_globset(P, cl, self, name, pkg, v);
  v = potion_send(v, PN_STR("p5deref"));
  sig = PN_TUP0();
  c = potion_closure_new(P, (PN_F)p5_const_sub, sig, 1);
  PN_CLOSURE(potion_fwd(c))->data[0] = v; PN_TOUCH(c);
  p5_defsub(P, PN_NIL, PN_NIL, name, c, PN_STR(""));
  return v;
}
/* p5stash("Pkg::") */
static PN p5_stash(Potion *P, PN cl, PN self, PN name) {
  char nb[256];
  const char *n = nb;
  size_t l;
  snprintf(nb, sizeof nb, "%s", PN_STR_PTR(name));
  while (!strncmp(n, "main::", 6) || !strncmp(n, "::", 2)) n += *n == ':' ? 2 : 6;
  l = strlen(n);
  if (l > 2 && !strcmp(n + l - 2, "::")) nb[n - nb + l - 2] = 0;
  return p5_stash_tab(P, *n ? potion_str(P, n) : PN_STR("main"));
}

/* the class a value is blessed into, or nil */
PN p5_class_of(Potion *P, PN v) {
  if (!PN_IS_PTR(v) || PN_IS_STR(v) || !p5_blessed) return PN_NIL;
  return potion_table_at(P, PN_NIL, p5_blessed,
                         PN_NUM((intptr_t)((struct PNObject *)potion_fwd(v))->uniq));
}

static PN p5_attrtab; /* (see p5_attrs_apply) */
static long p5_csubs_n;
static PN p5_combs;
static PN p5_comb_run(Potion *P, PN cls, const char *name, PN inv, PN args, int *done);
static PN p5_comb_code(Potion *P, PN cls, PN name, PN prim);
static PN p5_multi_sig;
static PN p5_csubs;   /* the plain subs of cperl classes ("Pkg::name" => true): no method calls */
/* bless REF, CLASS */
PN p5_overload_str(Potion *P, PN obj);
static PN p5_bless(Potion *P, PN cl, PN self, PN ref, PN cls) {
  PN name;
  struct PNObject *o;
  if (PN_IS_PTR(cls) && !PN_IS_STR(cls) && PN_TYPE(cls) != PN_TNUMBER && PN_TYPE(cls) != PN_TBIGINT &&
      (p5_class_of(P, cls) == PN_NIL || p5_overload_str(P, cls) == PN_NIL))
    return potion_send(P->lobby, PN_STR("die"), PN_STR("Attempt to bless into a reference"));
  name = (cls == PN_NIL || cls == PN_P5NOARG) ? (p5_runtime_pkg != PN_NIL ? p5_runtime_pkg : PN_STR("main")) : p5_tostr(P, cls);
  if (PN_IS_STR(name) && PN_STR_LEN(name) == 0) name = PN_STR("main"); /* bless REF, "": main */
  name = p5_canon(P, name);
  if (!PN_IS_PTR(ref) || PN_IS_STR(ref)) return ref;
  o = (struct PNObject *)potion_fwd(ref);
  if (p5_class_of(P, ref) == PN_NIL) {
    PN at = p5_attrtab ? potion_table_at(P, PN_NIL, p5_attrtab, ref) : PN_NIL; /* the attributes are keyed by the identity */
    o = (struct PNObject *)potion_fwd(ref);
    o->uniq = (PNUniq)(++p5_bless_n);
    if (at != PN_NIL) potion_table_put(P, PN_NIL, p5_attrtab, ref, at);
  }
  potion_table_set(P, p5_blessed, PN_NUM((intptr_t)o->uniq), name);
  return ref;
}

/* package NAME: the name is a class, and the current package for a bare `bless REF` */
static PN p5_pkg(Potion *P, PN cl, PN self, PN name) {
  potion_table_set(P, p5_pkgs, name, PN_TRUE);
  p5_runtime_pkg = name;
  return PN_NIL;
}

/* the keys of a registry table, for the debugger commands :subs :classes :methods */
static PN p5_keys(Potion *P, PN tbl) {
  PN out = PN_TUP0();
  unsigned k;
  for (k = 0; ; k++) {
    struct PNTable *t = (struct PNTable *)potion_fwd(tbl); /* the push may move the table */
    PN key;
    if (k >= kh_end(t)) break;
    if (!kh_exist(PN, t, k)) continue;
    key = kh_key(PN, t, k);
    out = PN_PUSH(out, key);
  }
  return out;
}
static PN p5_subnames(Potion *P, PN cl, PN self) { return p5_keys(P, p5_subs); }
static PN p5_pkgnames(Potion *P, PN cl, PN self) { return p5_keys(P, p5_pkgs); }

/* sub Pkg::name {..}: the registered closure is the value of the definition */
static int p5_mdisp(PN m);
static PN p5_die_msg(Potion *P, PN msg);
static PN p5_multis;
static PN p5_defsub(Potion *P, PN cl, PN self, PN name, PN closure, PN proto) {
  const char *n, *c;
  name = p5_canon_sub(P, name);
  if (p5_multis && PN_IS_STR(name) && !p5_mdisp(closure)) { /* sub NAME of a multi dispatcher */
    PN cur = potion_table_at(P, PN_NIL, p5_subs, name);
    if (p5_mdisp(cur)) {
      char eb[256];
      snprintf(eb, sizeof eb, "Cannot redefine the multi subroutine %s%s as non-multi\n", strstr(PN_STR_PTR(name), "::") ? "" : "main::", PN_STR_PTR(name));
      return p5_die_msg(P, potion_str(P, eb));
    }
  }
  PN rk = potion_str(P, "$P2::repl");
  if (PN_IS_STR(proto)) { /* sub NAME (PROTO): prototype(\&f) */
    PN tab = potion_send(P->lobby, PN_STR("%P5::PROTO"));
    if (!PN_IS_TABLE(tab)) { tab = potion_table_empty(P); potion_define_global(P, PN_STR("%P5::PROTO"), tab); }
    potion_table_put(P, PN_NIL, tab, PN_STR_LEN(name) > 6 && !strncmp(PN_STR_PTR(name), "main::", 6) ? potion_str(P, PN_STR_PTR(name) + 6) : name, proto);
  }
  if (PN_STR_LEN(name) > 2 && strstr(PN_STR_PTR(name), "::")) {
    /* a sub is a lobby global too: an eval STRING (compiled as its own program, where the sub is no
     * local), the later inputs of the p2 -d loop and other subs call it by name (`*X::y = sub {..}`
     * inside a sub assigns a local of that sub). A sub of main is called without the `main::`.
     * Not when the name is an interpreter method (a builtin), unless the p2 -d loop defines it */
    int ismain = PN_STR_LEN(name) > 6 && !strncmp(PN_STR_PTR(name), "main::", 6);
    PN shortn = ismain ? potion_str2(P, PN_STR_PTR(name) + 6, PN_STR_LEN(name) - 6) : name;
    if (PN_IS_CLOSURE(closure)
        && (potion_bind(P, P->lobby, shortn) == PN_NIL
            || potion_table_at(P, PN_NIL, p5_globsubs, shortn) != PN_NIL
            || potion_bind(P, P->lobby, rk) != PN_NIL)) {
      /* a copy with an empty, not a nil signature: the message send of a lobby method with a
       * nil signature already calls it (a getter), `f()` then called the result ("one"() is
       * the index 0, "o"). The copy shares the code and the upvalue boxes; def_method renames
       * it after the key, the sub itself keeps its name */
      PN_SIZE ex = PN_CLOSURE(closure)->extra, i;
      PN sig0 = PN_TUP0();
      PN g = potion_closure_new(P, PN_CLOSURE(potion_fwd(closure))->method, PN_NIL, ex);
      vPN(Closure) src = PN_CLOSURE(potion_fwd(closure)); /* the allocations may move them */
      vPN(Closure) dst = PN_CLOSURE(potion_fwd(g));
      for (i = 0; i < ex; i++) dst->data[i] = src->data[i];
      dst->name = src->name;
      if (src->sig == PN_NIL) dst->sig = potion_fwd(sig0);
      else { dst->sig = src->sig; dst->arity = src->arity; dst->minargs = src->minargs; }
      PN_TOUCH(g);
      potion_table_set(P, p5_globsubs, shortn, PN_TRUE);
      potion_define_global(P, shortn, g);
    }
  }
  n = PN_STR_PTR(name); c = strrchr(n, ':');
  if (c && c > n && c[-1] == ':') /* Pkg::name: Pkg is a class */
    potion_table_set(P, p5_pkgs, potion_str2(P, (char *)n, c - 1 - n), PN_TRUE);
  potion_table_set(P, p5_subs, name, closure);
  { /* a new definition replaces the stub of an earlier undef &NAME under the other spelling (main::f / f) */
    PN other = strncmp(PN_STR_PTR(name), "main::", 6) ? (strstr(PN_STR_PTR(name), "::") ? PN_NIL : PN_STRCAT("main::", PN_STR_PTR(name)))
                                                      : potion_str(P, PN_STR_PTR(name) + 6);
    if (other != PN_NIL && p5_is_undef_stub(potion_table_at(P, PN_NIL, p5_subs, other))) potion_table_set(P, p5_subs, other, closure);
  }
  return closure;
}

/* @Pkg::ISA as a global array too: reads, `push @Pkg::ISA` and @{"Pkg::ISA"} see the registry's list */
static void p5_isa_global(Potion *P, PN pkg, PN t) {
  char buf[200];
  snprintf(buf, sizeof buf, "@%s::ISA", PN_STR_PTR(pkg));
  potion_define_global(P, potion_str(P, buf), t);
}

/* *Phoo::ISA = *Foo::ISA / = \@Foo::ISA: one list under two names, "Phoo" => "Foo" */
static PN p5_isa_share;
static long p5_isa_share_n;
static PN p5_isa_name(Potion *P, PN pkg) {
  int i;
  pkg = p5_canon(P, pkg);
  for (i = 0; i < 8 && p5_isa_share_n; i++) {
    PN o = potion_table_at(P, PN_NIL, p5_isa_share, pkg);
    if (o == PN_NIL) break;
    pkg = o;
  }
  return pkg;
}
void p5_isa_alias(Potion *P, PN pkg, PN other) {
  pkg = p5_canon(P, pkg);
  other = p5_isa_name(P, other);
  if (pkg == other || p5_isa_name(P, pkg) == other) return;
  potion_table_set(P, p5_isa_share, pkg, other);
  p5_isa_share_n++;
}
/* the package whose @ISA is the array V, nil if none */
PN p5_isa_owner(Potion *P, PN v) {
  struct PNTable *t = (struct PNTable *)potion_fwd(p5_isa);
  unsigned k;
  for (k = 0; k < kh_end(t); k++) if (kh_exist(PN, t, k) && PN_IS_PTR(kh_val(PN, t, k)) && potion_fwd(kh_val(PN, t, k)) == potion_fwd(v)) return kh_key(PN, t, k);
  return PN_NIL;
}
/* does PKG inherit from itself? perl dies when @ISA is set */
static PN p5_isa_of(Potion *P, PN cls);
static int p5_isa_rec(Potion *P, PN pkg, PN cls, int depth) {
  PN ps = p5_isa_of(P, cls);
  PN_SIZE i;
  if (depth > 64) return 0;
  for (i = 0; PN_IS_TUPLE(ps) && i < PN_TUPLE_LEN(ps); i++) {
    PN p = PN_TUPLE_AT(ps, i);
    if (!PN_IS_STR(p)) continue;
    p = p5_canon(P, p);
    if (p == pkg || p5_isa_rec(P, pkg, p, depth + 1)) return 1;
  }
  return 0;
}
static void p5_isa_check(Potion *P, PN pkg) {
  if (p5_isa_rec(P, pkg, pkg, 0)) {
    char nb[256];
    snprintf(nb, sizeof nb, "%s", PN_STR_PTR(pkg));
    potion_table_set(P, p5_isa, pkg, PN_TUP0());
    p5_die_msg(P, potion_str_format(P, "Recursive inheritance detected in package '%s'", nb));
  }
}
/* @ISA = LIST */
static PN p5_setisa(Potion *P, PN cl, PN self, PN pkg, PN list) {
  PN t = PN_TUP0();
  PN_SIZE i;
  if (PN_IS_TUPLE(list)) for (i = 0; i < PN_TUPLE_LEN(list); i++) t = PN_PUSH(t, p5_tostr(P, PN_TUPLE_AT(list, i)));
  else if (list != PN_NIL) t = PN_PUSH(t, p5_tostr(P, list));
  pkg = p5_isa_name(P, pkg);
  potion_table_set(P, p5_pkgs, pkg, PN_TRUE);
  potion_table_set(P, p5_isa, pkg, t);
  p5_isa_global(P, pkg, t);
  p5_isa_check(P, pkg);
  return t;
}

/* the class names in ITEM (a name or a nested list of them) appended to the list T */
static PN p5_isa_add(Potion *P, PN t, PN item) {
  PN_SIZE i;
  if (PN_IS_TUPLE(item)) {
    for (i = 0; i < PN_TUPLE_LEN(item); i++) t = p5_isa_add(P, t, PN_TUPLE_AT(item, i));
  } else if (PN_IS_STR(item) && PN_STR_LEN(item) > 0 && PN_STR_PTR(item)[0] != '-') {
    for (i = 0; i < PN_TUPLE_LEN(t); i++) if (PN_TUPLE_AT(t, i) == item) return t; /* use parent ran at parse time already */
    t = PN_PUSH(t, item);
  }
  return t;
}
/* push @ISA, ITEM... (also use parent/base LIST: -norequire and other non strings are skipped) */
static PN p5_isapush(Potion *P, PN cl, PN self, PN pkg, PN item) {
  PN t;
  pkg = p5_isa_name(P, pkg);
  t = potion_table_at(P, PN_NIL, p5_isa, pkg);
  if (!PN_IS_TUPLE(t)) t = PN_TUP0();
  t = p5_isa_add(P, t, item);
  potion_table_set(P, p5_pkgs, pkg, PN_TRUE);
  potion_table_set(P, p5_isa, pkg, t);
  p5_isa_global(P, pkg, t);
  p5_isa_check(P, pkg);
  return t;
}

/* the parents of CLS: the global array @CLS::ISA (local @ISA, $#ISA = -1 and stores change it), else the registry */
static PN p5_isanames;
static int p5_isa_live; /* the program localizes or truncates an @ISA (p5isalive, emitted by the parser): read the global */
static PN p5_isalive(Potion *P, PN cl, PN self) { p5_isa_live = 1; return PN_NIL; }
static PN p5_isa_of(Potion *P, PN cls) {
  PN nm, g;
  if (p5_isa_share_n) cls = p5_isa_name(P, cls);
  if (!p5_isa_live || !PN_IS_STR(cls)) return potion_table_at(P, PN_NIL, p5_isa, cls);
  if (!p5_isanames) { p5_isanames = potion_table_empty(P); potion_gc_root(P, &p5_isanames); }
  nm = potion_table_at(P, PN_NIL, p5_isanames, cls);
  if (nm == PN_NIL) {
    char buf[200];
    snprintf(buf, sizeof buf, "@%s::ISA", PN_STR_PTR(cls));
    nm = potion_str(P, buf);
    potion_table_set(P, p5_isanames, cls, nm);
  }
  g = potion_bind(P, P->lobby, nm) == PN_NIL ? PN_NIL : potion_send(P->lobby, nm);
  return PN_IS_TUPLE(g) ? g : potion_table_at(P, PN_NIL, p5_isa, cls);
}
#define P5_MAXLIN 64
/* depth first linearization of a class, each class once: out[0] is the class itself */
static int p5_linear(Potion *P, PN cls, PN *out, int n, int depth) {
  PN parents;
  PN_SIZE i;
  int k;
  if (depth > 32 || n >= P5_MAXLIN) return n;
  cls = p5_canon(P, cls);
  for (k = 0; k < n; k++) if (out[k] == cls) return n;
  out[n++] = cls;
  parents = p5_isa_of(P, cls);
  if (PN_IS_TUPLE(parents))
    for (i = 0; i < PN_TUPLE_LEN(parents); i++) { /* (an undef element is main) */
      PN p = PN_TUPLE_AT(parents, i);
      n = p5_linear(P, p == PN_NIL ? PN_STR("main") : p, out, n, depth + 1);
    }
  return n;
}

static PN p5_parents(Potion *P, PN cls, void *ud) {
  return p5_isa_of(P, cls);
}
/* the method resolution order of CLASS: dfs, or c3 for a class that said use mro 'c3' */
static int p5_mro(Potion *P, PN cls, PN *out) {
  cls = p5_canon(P, cls);
  if (potion_table_at(P, PN_NIL, p5_c3tab, cls) != PN_NIL) {
    int n = potion_c3_linearize(P, cls, p5_parents, NULL, out);
    if (n >= 0) return n;
  }
  return p5_linear(P, cls, out, 0, 0);
}
/* the method NAME of CLASS or its parents, searching from the SKIP-th class; nil if none */
static PN p5_find(Potion *P, PN cls, PN name, int skip) {
  PN lin[P5_MAXLIN];
  int n = p5_mro(P, cls, lin), k;
  for (k = skip; k < n; k++) {
    PN key = p5_key2(P, PN_STR_PTR(lin[k]), PN_STR_LEN(lin[k]), PN_STR_PTR(name), PN_STR_LEN(name));
    PN m = key == PN_NIL ? PN_NIL : potion_table_at(P, PN_NIL, p5_subs, key);
    if (m != PN_NIL) return m;
  }
  return PN_NIL;
}
/* the method NAME of the class of V (blessed), nil if there is none */
PN p5_method_of(Potion *P, PN v, const char *name) {
  PN cls = p5_class_of(P, v);
  return cls == PN_NIL ? PN_NIL : p5_find(P, cls, potion_str(P, name), 0);
}

static int p5_is_isa(Potion *P, PN cls, PN parent) {
  PN lin[P5_MAXLIN];
  int n, k;
  if (PN_IS_STR(parent)) { /* main::Alice / ::Alice is Alice */
    char pb[256];
    const char *s = pb;
    snprintf(pb, sizeof pb, "%s", PN_STR_PTR(parent));
    while (!strncmp(s, "main::", 6) || !strncmp(s, "::", 2)) s += s[0] == ':' ? 2 : 6;
    if (s != pb) parent = PN_STR(s);
    parent = p5_canon(P, parent);
  }
  n = p5_mro(P, cls, lin);
  if (PN_IS_STR(parent) && PN_STR_LEN(parent) == 9 && !memcmp(PN_STR_PTR(parent), "UNIVERSAL", 9)) return 1; /* everything isa UNIVERSAL */
  for (k = 0; k < n; k++) if (lin[k] == parent) return 1;
  return 0;
}

static PN p5_die_msg(Potion *P, PN msg) {
  PN die = potion_bind(P, P->lobby, PN_STR("die"));
  if (die != PN_NIL) { PN argv[2] = { P->lobby, msg }; return potion_call(P, die, 2, argv); }
  return PN_NIL;
}

/* call the sub M as a method of INV: INV is the first argument */
static PN p5_invoke(Potion *P, PN m, PN inv, PN args) {
  PN all = PN_TUP(inv);
  PN_SIZE i;
  if (PN_IS_TUPLE(args)) for (i = 0; i < PN_TUPLE_LEN(args); i++) all = PN_PUSH(all, PN_TUPLE_AT(args, i));
  else if (args != PN_NIL) all = PN_PUSH(all, args);
  return potion_send(m, PN_STR("p5callv"), all);
}


/* ---- symbolic references: @{"Pkg::name"}, %{"name"}, &{"Pkg::f"}(..), "f"->(..) (no strict refs) ---- */
PN p5_symglobal(Potion *P, PN name, const char *sigil, int container) {
  char buf[256];
  PN v;
  const char *n = PN_STR_PTR(name);
  if (container == 2 && PN_STR_LEN(name) >= 2 && !strcmp(n + PN_STR_LEN(name) - 2, "::")) return p5_stash(P, PN_NIL, PN_NIL, name); /* %{"Pkg::"} */
  if (!strncmp(n, "main::", 6)) n += 6;
  snprintf(buf, sizeof buf, "%s%s", sigil, n);
  v = potion_bind(P, P->lobby, potion_str(P, buf)) == PN_NIL ? PN_NIL : potion_send(P->lobby, potion_str(P, buf));
  if (v == PN_NIL && container) {
    v = container == 1 ? PN_TUP0() : potion_table_empty(P);
    potion_define_global(P, potion_str(P, buf), v);
  }
  return v;
}
static PN p5_str_aref(Potion *P, PN cl, PN self) { return p5_symglobal(P, self, "@", 1); }
static PN p5_str_href(Potion *P, PN cl, PN self) { return p5_symglobal(P, self, "%", 2); }
static PN p5_str_sref(Potion *P, PN cl, PN self) { return p5_symglobal(P, self, "$", 0); } /* ${"name"}: the global $name */
/* ${"name"} = v */
static PN p5_str_sassign(Potion *P, PN cl, PN self, PN v) {
  char buf[256];
  const char *n = PN_STR_PTR(self);
  snprintf(buf, sizeof buf, "$%s", !strncmp(n, "main::", 6) ? n + 6 : n);
  potion_define_global(P, potion_str(P, buf), v);
  return v;
}
/* p5gcont("%Pkg::h"): the package array or hash, created if it does not exist yet */
static PN p5_gcont(Potion *P, PN cl, PN self, PN name) {
  char sg[2] = { PN_STR_PTR(name)[0], 0 };
  PN n = potion_str(P, PN_STR_PTR(name) + 1);
  return p5_symglobal(P, n, sg, sg[0] == '@' ? 1 : 2);
}
/* p5symcont(V, "%"): the array or hash named V; a reference is itself */
static PN p5_symcont(Potion *P, PN cl, PN self, PN v, PN sg) {
  return PN_IS_STR(v) && PN_STR_LEN(v) ? p5_symglobal(P, v, PN_STR_PTR(sg)[0] == '@' ? "@" : "%", PN_STR_PTR(sg)[0] == '@' ? 1 : 2) : v;
}
/* the global NAME ("@aa", "%Pkg::h"; "main::" dropped) */
static PN p5_symname(Potion *P, const char *sg, PN v) {
  char buf[256];
  const char *n = PN_STR_PTR(v);
  snprintf(buf, sizeof buf, "%s%s", sg, !strncmp(n, "main::", 6) ? n + 6 : n);
  return potion_str(P, buf);
}
/* local @{EXPR} / local %{EXPR} with a computed operand (p5localref(sigil, value)): a reference dies like perl;
   a name gets a fresh empty global @name / %name. The block saved the old one with P5::syms.p5lsave("@name")
   and puts it back with p5lrestore (p5_local_agg in the parser) */
static PN p5_localref(Potion *P, PN cl, PN self, PN sigil, PN v) {
  const char *sg = PN_IS_STR(sigil) && PN_STR_PTR(sigil)[0] == '%' ? "%" : "@";
  PN g;
  if (!PN_IS_STR(v)) return p5_die_msg(P, PN_STR("Can't localize through a reference"));
  g = sg[0] == '@' ? PN_TUP0() : potion_table_empty(P);
  potion_define_global(P, p5_symname(P, sg, v), g);
  return g;
}
/* P5::syms.p5lsave("@name") / p5lrestore(KEY, saved): the global container of a computed name, (existed, value, name).
   The restore uses the saved name: the block may change the variable the name was computed from */
static PN p5_syms_vt;
static PN p5_syms_key(Potion *P, PN key) {
  char kb[256];
  if (!PN_IS_STR(key) || PN_STR_LEN(key) < 2) return PN_NIL;
  snprintf(kb, sizeof kb, "%s", PN_STR_PTR(key));
  if (!strncmp(kb + 1, "main::", 6)) memmove(kb + 1, kb + 7, strlen(kb + 7) + 1);
  return potion_str(P, kb);
}
static PN p5_syms_save(Potion *P, PN cl, PN self, PN key) {
  PN k = p5_syms_key(P, key), out;
  volatile PN ex;
  if (k == PN_NIL) return PN_NIL;
  ex = potion_bind(P, P->lobby, k) != PN_NIL ? PN_TRUE : PN_FALSE;
  out = PN_PUSH(PN_TUP0(), ex);
  out = PN_PUSH(out, ex == PN_TRUE ? potion_send(P->lobby, k) : PN_NIL);
  return PN_PUSH(out, k);
}
static PN p5_syms_restore(Potion *P, PN cl, PN self, PN key, PN saved) {
  if (PN_IS_TUPLE(saved) && PN_TUPLE_LEN(saved) == 3)
    potion_define_global(P, PN_TUPLE_AT(saved, 2), PN_TUPLE_AT(saved, 0) == PN_TRUE ? PN_TUPLE_AT(saved, 1) : PN_NIL);
  return PN_NIL;
}
static PN p5_str_callv(Potion *P, PN cl, PN self, PN args) {
  PN m = potion_table_at(P, PN_NIL, p5_subs, self);
  if (m == PN_NIL && !strstr(PN_STR_PTR(self), "::")) /* a sub of main */
    m = potion_table_at(P, PN_NIL, p5_subs, PN_STRCAT("main::", PN_STR_PTR(self)));
  if (m == PN_NIL || !PN_IS_PTR(m) || PN_TYPE(m) != PN_TCLOSURE)
    { char cb[256]; snprintf(cb, sizeof cb, "%s", PN_STR_PTR(self));
      return p5_die_msg(P, potion_str_format(P, "Undefined subroutine &%s called\n", cb)); }
  return potion_send(m, PN_STR("p5callv"), args);
}

/* prototype("CORE::name"): the prototypes of perl's builtins (the table of test/roast5/op/cproto.t, the perl the roast is from;
 * 5.42 differs in a few, e.g. push is \@@ there), "\001": no prototype (prototype dies "Can't find an opnumber"), NULL: undef;
 * any other name or code: undef (p2 keeps no sub prototypes) */
static const struct { const char *name, *proto; } p5_core_protos[] = {
    { "__FILE__", "" },
    { "__LINE__", "" },
    { "__PACKAGE__", "" },
    { "__DATA__", NULL },
    { "__END__", NULL },
    { "__SUB__", "" },
    { "AUTOLOAD", NULL },
    { "BEGIN", NULL },
    { "CORE", "\001" },
    { "DESTROY", NULL },
    { "END", NULL },
    { "INIT", NULL },
    { "CHECK", NULL },
    { "abs", "_" },
    { "accept", "**" },
    { "alarm", "_" },
    { "and", NULL },
    { "atan2", "$$" },
    { "bind", "*$" },
    { "binmode", "*;$" },
    { "bless", "$;$" },
    { "break", "" },
    { "caller", ";$" },
    { "chdir", ";$" },
    { "chmod", "@" },
    { "chomp", NULL },
    { "chop", NULL },
    { "chown", "@" },
    { "chr", "_" },
    { "chroot", "_" },
    { "close", ";*" },
    { "closedir", "*" },
    { "cmp", NULL },
    { "connect", "*$" },
    { "continue", "" },
    { "cos", "_" },
    { "crypt", "$$" },
    { "dbmclose", "\\%" },
    { "dbmopen", "\\%$$" },
    { "default", NULL },
    { "defined", NULL },
    { "delete", NULL },
    { "die", "@" },
    { "do", NULL },
    { "dump", "" },
    { "each", "+" },
    { "else", NULL },
    { "elsif", NULL },
    { "endgrent", "" },
    { "endhostent", "" },
    { "endnetent", "" },
    { "endprotoent", "" },
    { "endpwent", "" },
    { "endservent", "" },
    { "eof", ";*" },
    { "eq", NULL },
    { "eval", NULL },
    { "evalbytes", "_" },
    { "exec", NULL },
    { "exists", NULL },
    { "exit", ";$" },
    { "exp", "_" },
    { "fc", "_" },
    { "fcntl", "*$$" },
    { "fileno", "*" },
    { "flock", "*$" },
    { "for", NULL },
    { "foreach", NULL },
    { "fork", "" },
    { "format", NULL },
    { "formline", "$@" },
    { "ge", NULL },
    { "getc", ";*" },
    { "getgrent", "" },
    { "getgrgid", "$" },
    { "getgrnam", "$" },
    { "gethostbyaddr", "$$" },
    { "gethostbyname", "$" },
    { "gethostent", "" },
    { "getlogin", "" },
    { "getnetbyaddr", "$$" },
    { "getnetbyname", "$" },
    { "getnetent", "" },
    { "getpeername", "*" },
    { "getpgrp", ";$" },
    { "getppid", "" },
    { "getpriority", "$$" },
    { "getprotobyname", "$" },
    { "getprotobynumber", "$;" },
    { "getprotoent", "" },
    { "getpwent", "" },
    { "getpwnam", "$" },
    { "getpwuid", "$" },
    { "getservbyname", "$$" },
    { "getservbyport", "$$" },
    { "getservent", "" },
    { "getsockname", "*" },
    { "getsockopt", "*$$" },
    { "given", NULL },
    { "glob", "_;" },
    { "gmtime", ";$" },
    { "goto", NULL },
    { "grep", NULL },
    { "gt", NULL },
    { "hex", "_" },
    { "if", NULL },
    { "index", "$$;$" },
    { "int", "_" },
    { "ioctl", "*$$" },
    { "join", "$@" },
    { "keys", "+" },
    { "kill", "@" },
    { "last", NULL },
    { "lc", "_" },
    { "lcfirst", "_" },
    { "le", NULL },
    { "length", "_" },
    { "link", "$$" },
    { "listen", "*$" },
    { "local", NULL },
    { "localtime", ";$" },
    { "lock", "\\[$@%&*]" },
    { "log", "_" },
    { "lstat", ";*" },
    { "lt", NULL },
    { "m", NULL },
    { "map", NULL },
    { "mkdir", "_;$" },
    { "msgctl", "$$$" },
    { "msgget", "$$" },
    { "msgrcv", "$$$$$" },
    { "msgsnd", "$$$" },
    { "my", NULL },
    { "ne", NULL },
    { "next", NULL },
    { "no", NULL },
    { "not", "$;" },
    { "oct", "_" },
    { "open", "*;$@" },
    { "opendir", "*$" },
    { "or", NULL },
    { "ord", "_" },
    { "our", NULL },
    { "pack", "$@" },
    { "package", NULL },
    { "pipe", "**" },
    { "pop", ";+" },
    { "pos", ";\\[$*]" },
    { "print", NULL },
    { "printf", NULL },
    { "prototype", "$" },
    { "push", "+@" },
    { "q", NULL },
    { "qq", NULL },
    { "qr", NULL },
    { "quotemeta", "_" },
    { "qw", NULL },
    { "qx", NULL },
    { "rand", ";$" },
    { "read", "*\\$$;$" },
    { "readdir", "*" },
    { "readline", ";*" },
    { "readlink", "_" },
    { "readpipe", "_" },
    { "recv", "*\\$$$" },
    { "redo", NULL },
    { "ref", "_" },
    { "rename", "$$" },
    { "require", NULL },
    { "reset", ";$" },
    { "return", NULL },
    { "reverse", "@" },
    { "rewinddir", "*" },
    { "rindex", "$$;$" },
    { "rmdir", "_" },
    { "s", NULL },
    { "say", NULL },
    { "scalar", "$" },
    { "seek", "*$$" },
    { "seekdir", "*$" },
    { "select", NULL },
    { "semctl", "$$$$" },
    { "semget", "$$$" },
    { "semop", "$$" },
    { "send", "*$$;$" },
    { "setgrent", "" },
    { "sethostent", "$" },
    { "setnetent", "$" },
    { "setpgrp", ";$$" },
    { "setpriority", "$$$" },
    { "setprotoent", "$" },
    { "setpwent", "" },
    { "setservent", "$" },
    { "setsockopt", "*$$$" },
    { "shift", ";+" },
    { "shmctl", "$$$" },
    { "shmget", "$$$" },
    { "shmread", "$$$$" },
    { "shmwrite", "$$$$" },
    { "shutdown", "*$" },
    { "sin", "_" },
    { "sleep", ";$" },
    { "socket", "*$$$" },
    { "socketpair", "**$$$" },
    { "sort", NULL },
    { "splice", "+;$$@" },
    { "split", NULL },
    { "sprintf", "$@" },
    { "sqrt", "_" },
    { "srand", ";$" },
    { "stat", ";*" },
    { "state", NULL },
    { "study", "_" },
    { "sub", NULL },
    { "substr", "$$;$$" },
    { "symlink", "$$" },
    { "syscall", "$@" },
    { "sysopen", "*$$;$" },
    { "sysread", "*\\$$;$" },
    { "sysseek", "*$$" },
    { "system", NULL },
    { "syswrite", "*$;$$" },
    { "tell", ";*" },
    { "telldir", "*" },
    { "tie", "\\[$@%*]$@" },
    { "tied", "\\[$@%*]" },
    { "time", "" },
    { "times", "" },
    { "tr", NULL },
    { "truncate", "$$" },
    { "uc", "_" },
    { "ucfirst", "_" },
    { "umask", ";$" },
    { "undef", ";\\[$@%&*]" },
    { "unless", NULL },
    { "unlink", "@" },
    { "unpack", "$_" },
    { "unshift", "+@" },
    { "untie", "\\[$@%*]" },
    { "until", NULL },
    { "use", NULL },
    { "utime", "@" },
    { "values", "+" },
    { "vec", "$$$" },
    { "wait", "" },
    { "waitpid", "$$" },
    { "wantarray", "" },
    { "warn", "@" },
    { "when", NULL },
    { "while", NULL },
    { "write", ";*" },
    { "x", NULL },
    { "xor", NULL },
    { "y", NULL },
    { NULL, NULL }
};
static PN p5_prototype(Potion *P, PN cl, PN self, PN x) {
  char nm[128];
  int i;
  PN tab = potion_send(P->lobby, PN_STR("%P5::PROTO"));
  if (PN_IS_PTR(x) && PN_TYPE(x) == PN_TCLOSURE) { /* prototype(\&f): the name of the sub, then its recorded prototype */
    struct PNTable *t = (struct PNTable *)potion_fwd(p5_subs);
    unsigned k;
    if (!PN_IS_TABLE(tab)) return PN_NIL;
    for (k = kh_begin(t); k != kh_end(t); k++)
      if (kh_exist(PN, t, k) && kh_val(PN, t, k) == x) {
        PN nmk = kh_key(PN, t, k), r = potion_table_at(P, PN_NIL, tab, nmk);
        if (r == PN_NIL && PN_IS_STR(nmk) && !strncmp(PN_STR_PTR(nmk), "main::", 6)) r = potion_table_at(P, PN_NIL, tab, potion_str(P, PN_STR_PTR(nmk) + 6));
        if (r != PN_NIL) return r;
      }
    return PN_NIL;
  }
  if (!PN_IS_STR(x)) return PN_NIL;
  snprintf(nm, sizeof nm, "%s", PN_STR_PTR(x));
  if (strncmp(nm, "CORE::", 6)) { /* prototype("name") / prototype("&name") */
    const char *n2 = nm[0] == '&' ? nm + 1 : nm;
    if (!strncmp(n2, "main::", 6)) n2 += 6;
    return PN_IS_TABLE(tab) ? potion_table_at(P, PN_NIL, tab, potion_str(P, n2)) : PN_NIL;
  }
  for (i = 0; p5_core_protos[i].name; i++)
    if (!strcmp(p5_core_protos[i].name, nm + 6)) {
      if (p5_core_protos[i].proto && p5_core_protos[i].proto[0] == '\001') break;
      return p5_core_protos[i].proto ? potion_str(P, p5_core_protos[i].proto) : PN_NIL;
    }
  return potion_send(P->lobby, PN_STR("die"), potion_str_format(P, "Can't find an opnumber for \"%s\"", nm + 6));
}
/* p5subref(PKG, NAME): \&{"name"}: the sub the (computed) name refers to */
static PN p5_sub_ref(Potion *P, PN cl, PN self, PN pkg, PN name) {
  if (PN_IS_PTR(name) && PN_TYPE(name) == PN_TCLOSURE) return name; /* \&$coderef, defined &$coderef */
  if (name == PN_NIL) return PN_NIL;
  if (!PN_IS_STR(name)) name = p5_tostr(P, name);
  if (PN_STR_PTR(name)[0] == '*') name = potion_str(P, PN_STR_PTR(name) + 1); /* a glob "*main::f": its CODE slot */
  PN m = potion_table_at(P, PN_NIL, p5_subs, name);
  if (m == PN_NIL && !strstr(PN_STR_PTR(name), "::")) {
    /* build "pkg::name": the stack prefix is GC-safe; PN_STRCAT copies its raw
     * PN_STR_PTR args into a temp before any allocation (as p5_str_callv does) */
    char pkb[64];
    snprintf(pkb, sizeof pkb, "%s::", PN_IS_STR(pkg) ? PN_STR_PTR(pkg) : "main");
    if (!pkb[0] || !strcmp(pkb, "::")) snprintf(pkb, sizeof pkb, "main::");
    m = potion_table_at(P, PN_NIL, p5_subs, PN_STRCAT(pkb, PN_STR_PTR(name)));
  }
  if (m == PN_NIL && !strncmp(PN_STR_PTR(name), "main::", 6)) /* the subs of main are registered by their plain name */
    m = potion_table_at(P, PN_NIL, p5_subs, potion_str(P, PN_STR_PTR(name) + 6));
  if (m == PN_NIL && strstr(PN_STR_PTR(name), "::")) m = potion_bind(P, P->lobby, name); /* \&mro::get_linear_isa: a native */
  return (m == PN_NIL || !PN_IS_PTR(m) || PN_TYPE(m) != PN_TCLOSURE) ? PN_NIL : m;
}
/* p5subcode(PKG, X): goto &$x: a code reference is itself, a name is the sub of PKG (or main), else the name (the
 * call reports the undefined sub) */
static PN p5_sub_code(Potion *P, PN cl, PN self, PN pkg, PN x) {
  PN m;
  if (PN_IS_PTR(x) && PN_TYPE(x) == PN_TCLOSURE) return x;
  m = p5_sub_ref(P, cl, self, pkg, x);
  return m != PN_NIL ? m : x;
}
/* p5bareword(NAME, PKG): a bareword the parser does not know: the sub of that name when the program defined one, else the string */
static PN p5_bareword(Potion *P, PN cl, PN self, PN name, PN pkg) {
  char b[300];
  PN m;
  if (strstr(PN_STR_PTR(name), "::")) m = p5_sub_get(P, name);
  else {
    snprintf(b, sizeof b, "%s::%s", PN_STR_PTR(pkg), PN_STR_PTR(name));
    m = p5_sub_get(P, potion_str(P, b));
    if (m == PN_NIL && !strcmp(PN_STR_PTR(pkg), "main")) m = p5_sub_get(P, name);
  }
  if (PN_IS_PTR(m) && PN_TYPE(m) == PN_TCLOSURE) return potion_send(m, PN_STR("p5callv"), PN_TUP0());
  return name;
}
/* p5pkgsub(PKG, NAME): the code of a call NAME(..) in package PKG of a function the parser did not know */
static PN p5_pkgsub(Potion *P, PN cl, PN self, PN pkg, PN name, PN obj) {
  char b[300];
  PN m;
  if (strstr(PN_STR_PTR(name), "::")) { /* Foo::bar(..): package and name */
    const char *s = PN_STR_PTR(name), *c = s, *q;
    char pb[200];
    for (q = s; (q = strstr(q, "::")); q += 2) c = q;
    snprintf(b, sizeof b, "%s", c + 2);
    snprintf(pb, sizeof pb, "%.*s", (int)(c - s), s);
    pkg = potion_str(P, pb[0] ? pb : "main"); name = potion_str(P, b);
  }
  snprintf(b, sizeof b, "%s::%s", PN_STR_PTR(pkg), PN_STR_PTR(name));
  m = p5_sub_get(P, potion_str(P, b));
  if (PN_IS_PTR(m) && PN_TYPE(m) == PN_TCLOSURE) return m;
  m = potion_bind(P, P->lobby, potion_str(P, b));
  if (PN_IS_PTR(m) && PN_TYPE(m) == PN_TCLOSURE) return m;
  snprintf(b, sizeof b, "%s::AUTOLOAD", PN_STR_PTR(pkg));
  m = p5_sub_get(P, potion_str(P, b));
  if (PN_IS_PTR(m) && PN_TYPE(m) == PN_TCLOSURE) {
    char full[300];
    snprintf(full, sizeof full, "%s::%s", PN_STR_PTR(pkg), PN_STR_PTR(name));
    snprintf(b, sizeof b, "$%s::AUTOLOAD", PN_STR_PTR(pkg));
    potion_define_global(P, potion_str(P, b), potion_str(P, full));
    return m;
  }
  m = potion_table_at(P, PN_NIL, p5_subs, name); /* a sub of main that the program defined meanwhile */
  if (PN_IS_PTR(m) && PN_TYPE(m) == PN_TCLOSURE) return m;
  m = potion_bind(P, P->lobby, name);
  if (PN_IS_PTR(m) && PN_TYPE(m) == PN_TCLOSURE) return m;
  snprintf(b, sizeof b, "UNIVERSAL::%s", PN_STR_PTR(name));
  m = p5_sub_get(P, potion_str(P, b)); /* use UNIVERSAL 'isa' */
  if (PN_IS_PTR(m) && PN_TYPE(m) == PN_TCLOSURE) return m;
  if (obj != PN_NIL && obj != PN_P5NOARG && (m = p5_class_of(P, obj)) != PN_NIL && (m = p5_find(P, m, name, 0)) != PN_NIL) return m;
  if (!strcmp(PN_STR_PTR(name), "VERSION")) return PN_NIL;
  return p5_die_msg(P, potion_str_format(P, "Undefined subroutine &%s::%s called", PN_STR_PTR(pkg), PN_STR_PTR(name)));
}
/* p5hassub(PKG, NAME): is the function of p5pkgsub there (the parser asks for a BEGIN block) */
static PN p5_hassub(Potion *P, PN cl, PN self, PN pkg, PN name) {
  char b[300];
  PN m;
  if (strstr(PN_STR_PTR(name), "::")) snprintf(b, sizeof b, "%s", PN_STR_PTR(name));
  else snprintf(b, sizeof b, "%s::%s", PN_STR_PTR(pkg), PN_STR_PTR(name));
  m = p5_sub_get(P, potion_str(P, b));
  if (m == PN_NIL) m = potion_bind(P, P->lobby, name);
  return m != PN_NIL ? PN_TRUE : PN_FALSE;
}
/* __SUB__ outside of a sub (the parser replaces it inside named and anonymous subs) */
static PN p5_cursub_top(Potion *P, PN cl, PN self) { return PN_NIL; }

/* the registry of named subs for the typeglobs (p5glob.c) */
PN p5_sub_get(Potion *P, PN name) { name = p5_canon_sub(P, name); return potion_table_at(P, PN_NIL, p5_subs, name); }
/* undef &NAME: the sub is a stub that dies "Undefined subroutine &NAME called"; a method lookup still finds it
   (perl does not go on along @ISA), defined(&NAME) is false (p5_is_undef_stub) */
static PN p5_undef_stub(Potion *P, PN cl, PN self) {
  PN nm = PN_CLOSURE(cl)->extra ? PN_CLOSURE(cl)->data[0] : PN_NIL;
  char buf[300];
  snprintf(buf, sizeof buf, "Undefined subroutine &%s called", PN_IS_STR(nm) ? PN_STR_PTR(nm) : "main::__ANON__");
  return potion_send(P->lobby, PN_STR("die"), potion_str(P, buf));
}
static PN p5_autoload_stub(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7,
                           PN a8, PN a9, PN a10, PN a11);
int p5_is_undef_stub(PN c) { /* also the AUTOLOAD stub of a called name: defined(&NAME) is false */
  return PN_IS_PTR(c) && PN_TYPE(c) == PN_TCLOSURE &&
         (PN_CLOSURE(potion_fwd(c))->method == (PN_F)p5_undef_stub || PN_CLOSURE(potion_fwd(c))->method == (PN_F)p5_autoload_stub);
}
static PN p5_subundef(Potion *P, PN cl, PN self, PN name) {
  PN qn = p5_tostr(P, name), c;
  if (!PN_IS_STR(qn)) return PN_NIL;
  if (!strstr(PN_STR_PTR(qn), "::")) qn = PN_STRCAT("main::", PN_STR_PTR(qn));
  c = potion_closure_new(P, (PN_F)p5_undef_stub, PN_NIL, 1);
  PN_CLOSURE(potion_fwd(c))->data[0] = qn; PN_TOUCH(c);
  if (!strncmp(PN_STR_PTR(qn), "main::", 6)) { /* main subs are registered by their plain name (p5_defsub) */
    PN plain = potion_str(P, PN_STR_PTR(qn) + 6);
    if (potion_table_at(P, PN_NIL, p5_subs, qn) != PN_NIL) potion_table_set(P, p5_subs, qn, c);
    potion_table_set(P, p5_subs, plain, c);
  } else potion_table_set(P, p5_subs, qn, c);
  return PN_NIL;
}
/* function AUTOLOAD: the parser defines a called name that no sub has, in a package with a `sub AUTOLOAD`,
   as this stub (p5autodef). A call runs the sub if one got defined meanwhile (glob, eval STRING), else
   AUTOLOAD with $Pkg::AUTOLOAD (main: $AUTOLOAD) set to "Pkg::name"; arguments a0..a11 as for an XSUB */
static PN p5_autoload_sig;
static PN p5_autoload_stub(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7,
                           PN a8, PN a9, PN a10, PN a11) {
  PN a[12] = { a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11 };
  PN qn = PN_CLOSURE(potion_fwd(cl))->data[0], pkg = PN_CLOSURE(potion_fwd(cl))->data[1], args, m;
  long n = 0, i;
  char buf[300];
  P5_STACK_CHECK();
  while (n < 12 && a[n] != PN_P5NOARG) n++;
  if (n == 12 && PN_IS_TUPLE(a[11]) && PN_TUPLE_LEN(a[11]) >= 1 && PN_TUPLE_AT(a[11], 0) == PN_P5REST) {
    args = PN_TUP0();
    for (i = 0; i < 11; i++) args = PN_PUSH(args, a[i]);
    for (i = 1; i < (long)PN_TUPLE_LEN(a[11]); i++) args = PN_PUSH(args, PN_TUPLE_AT(a[11], i));
  } else {
    if (n == 12 && !P->p5args) { n = 8; while (n > 0 && a[n - 1] == PN_NIL) n--; } /* a call site padded with nil */
    args = PN_TUP0();
    for (i = 0; i < n; i++) args = PN_PUSH(args, a[i]);
  }
  m = potion_table_at(P, PN_NIL, p5_subs, PN_STR_LEN(pkg) ? qn : potion_str(P, PN_STR_PTR(qn) + 6));
  if (PN_IS_PTR(m) && PN_TYPE(m) == PN_TCLOSURE && PN_CLOSURE(potion_fwd(m))->method != (PN_F)p5_autoload_stub)
    return potion_send(m, PN_STR("p5callv"), args); /* the sub exists now */
  snprintf(buf, sizeof buf, "%s%sAUTOLOAD", PN_STR_LEN(pkg) ? PN_STR_PTR(pkg) : "main", "::");
  m = potion_table_at(P, PN_NIL, p5_subs, potion_str(P, buf));
  if (m == PN_NIL && !PN_STR_LEN(pkg)) m = potion_table_at(P, PN_NIL, p5_subs, potion_str(P, "AUTOLOAD"));
  if (m == PN_NIL) { /* a sub is also the lobby global of its name */
    PN g = potion_bind(P, P->lobby, potion_str(P, PN_STR_LEN(pkg) ? buf : "AUTOLOAD"));
    if (PN_IS_PTR(g) && PN_TYPE(g) == PN_TCLOSURE) m = g;
  }
  if (m == PN_NIL) {
    snprintf(buf, sizeof buf, "Undefined subroutine &%s called", PN_STR_PTR(qn));
    return potion_send(P->lobby, PN_STR("die"), potion_str(P, buf));
  }
  snprintf(buf, sizeof buf, "$%s::AUTOLOAD", PN_STR_LEN(pkg) ? PN_STR_PTR(pkg) : "main");
  potion_define_global(P, potion_str(P, buf), qn);
  return potion_send(m, PN_STR("p5callv"), args);
}
/* p5autodef("pkg", "name"): define the lobby global NAME (Pkg::NAME) as the AUTOLOAD stub, unless something has the name */
static PN p5_autodef(Potion *P, PN cl, PN self, PN pkg, PN name) {
  PN gname, c, qn;
  char buf[300];
  if (!PN_IS_STR(pkg) || !PN_IS_STR(name)) return PN_NIL;
  snprintf(buf, sizeof buf, "%s%s", PN_STR_LEN(pkg) ? PN_STR_PTR(pkg) : "", PN_STR_LEN(pkg) ? "::" : "");
  gname = PN_STRCAT(buf, PN_STR_PTR(name)); /* the name the call site looks up */
  if (potion_bind(P, P->lobby, gname) != PN_NIL) return PN_NIL;
  qn = PN_STR_LEN(pkg) ? gname : PN_STRCAT("main::", PN_STR_PTR(name));
  if (p5_autoload_sig == PN_NIL) { /* the tuple potion_sig makes for |a0:=SENTINEL,..: this runs during a parse */
    long k;
    potion_gc_root(P, &p5_autoload_sig);
    p5_autoload_sig = PN_PUSH(PN_TUP0(), PN_NUM('|'));
    for (k = 0; k < 12; k++) {
      char nm[8];
      snprintf(nm, sizeof nm, "a%ld", k);
      p5_autoload_sig = PN_PUSH(PN_PUSH(PN_PUSH(p5_autoload_sig, potion_str(P, nm)), PN_NUM(':')), PN_P5NOARG);
    }
  }
  c = potion_closure_new(P, (PN_F)p5_autoload_stub, p5_autoload_sig, 2);
  PN_CLOSURE(potion_fwd(c))->data[0] = qn;
  PN_CLOSURE(potion_fwd(c))->data[1] = pkg; PN_TOUCH(c);
  potion_define_global(P, gname, c);
  potion_table_set(P, p5_subs, PN_STR_LEN(pkg) ? qn : name, c); /* \&NAME and the spread call f(@a) find it (p5subref) */
  return PN_NIL;
}
void p5_sub_set(Potion *P, PN name, PN closure) { p5_defsub(P, PN_NIL, PN_NIL, name, closure, PN_NIL); }
void p5_sub_del(Potion *P, PN name) { name = p5_canon_sub(P, name); potion_send(p5_subs, PN_STR("remove"), name); }

/* UNIVERSAL::NAME (isa, can): every class inherits them, so `can` finds them */
static PN p5_universal(Potion *P, PN name) {
  char buf[128];
  snprintf(buf, sizeof buf, "UNIVERSAL::%s", PN_STR_PTR(name));
  return potion_table_at(P, PN_NIL, p5_subs, potion_str(P, buf));
}
/* INV.p5meth(NAME, ARGS): a method call on anything */
static PN p5_u_isa(Potion *P, PN cl, PN self, PN obj, PN parent);
static PN p5_u_can(Potion *P, PN cl, PN self, PN obj, PN name);
/* a version as numbers: "v1.2" / "1.2.3" are dotted, "1.002003" decimal (groups of three digits), a string that starts
 * with neither is a v-string's characters. TEXT: how perl prints it. Returns 1 for a dotted one */
static int p5_ver_parse(const char *s, size_t n, long v[3], char *text, size_t tn) {
  const unsigned char *u = (const unsigned char *)s;
  size_t i, dots = 0, k = 0;
  v[0] = v[1] = v[2] = 0;
  while (n && isspace(*u)) { u++; n--; }
  if (n && *u != 'v' && !isdigit(*u) && *u != '.') { /* v35.36: chr(35) . chr(36) */
    size_t o = (size_t)snprintf(text, tn, "v");
    for (i = 0; i < n && k < 20; k++) {
      unsigned long c = u[i];
      int l = c < 0xC0 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4, j;
      if (l > 1 && i + l <= n) { c &= 0x7F >> l; for (j = 1; j < l; j++) c = c << 6 | (u[i + j] & 0x3F); } else l = 1;
      if (k < 3) v[k] = (long)c;
      if (o < tn) o += (size_t)snprintf(text + o, tn - o, k ? ".%lu" : "%lu", c);
      i += l;
    }
    return 1;
  }
  snprintf(text, tn, "%.*s", (int)n, (const char *)u);
  for (i = 0; i < n; i++) dots += u[i] == '.';
  if (*u == 'v' || dots > 1) {
    i = *u == 'v';
    for (k = 0; k < 3 && i < n; k++) { while (i < n && (isdigit(u[i]) || u[i] == '_')) { if (u[i] != '_') v[k] = v[k] * 10 + (u[i] - '0'); i++; } if (i < n && u[i] == '.') i++; else break; }
    return 1;
  }
  for (i = 0; i < n && isdigit(u[i]); i++) v[0] = v[0] * 10 + (u[i] - '0');
  if (i < n && u[i] == '.')
    for (i++, k = 0; k < 6; k++) { while (i < n && u[i] == '_') i++; v[1 + k / 3] = v[1 + k / 3] * 10 + (i < n && isdigit(u[i]) ? u[i++] - '0' : 0); }
  return 0;
}
/* CLASS->VERSION(WANT) */
static PN p5_version_check(Potion *P, const char *cls, PN have, PN want, int exists) {
  char cb[256], wt[80], ht[80];
  long w[3], h[3];
  int wv, k;
  PN s;
  snprintf(cb, sizeof cb, "%s", cls);
  if (have == PN_NIL) {
    return exists ? p5_die_msg(P, potion_str_format(P, "%s does not define $%s::VERSION--version check failed", cb, cb))
                  : p5_die_msg(P, potion_str_format(P, "%s defines neither package nor VERSION--version check failed", cb));
  }
  s = p5_tostr(P, want); wv = p5_ver_parse(PN_STR_PTR(s), PN_STR_LEN(s), w, wt, sizeof wt);
  s = p5_tostr(P, have); p5_ver_parse(PN_STR_PTR(s), PN_STR_LEN(s), h, ht, sizeof ht);
  for (k = 0; k < 2 && w[k] == h[k]; k++) ;
  if (w[k] <= h[k]) return have;
  if (wv) { snprintf(wt, sizeof wt, "v%ld.%ld.%ld", w[0], w[1], w[2]); snprintf(ht, sizeof ht, "v%ld.%ld.%ld", h[0], h[1], h[2]); }
  return p5_die_msg(P, potion_str_format(P, "%s version %s required--this is only version %s", cb, wt, ht));
}
static const char *p5_stack_end; /* the lowest address the C stack may reach, less a reserve for the die */
int p5_stack_low(const char *here) {
  if (!p5_stack_end) {
    long lim = 8L * 1024 * 1024;
#ifndef _WIN32
    struct rlimit rl;
    if (!getrlimit(RLIMIT_STACK, &rl) && rl.rlim_cur != RLIM_INFINITY && rl.rlim_cur < (rlim_t)1 << 32) lim = (long)rl.rlim_cur;
#else
    lim = 1024 * 1024;
#endif
    p5_stack_end = here - (lim - lim / 8); /* the first call is near the top of the stack */
  }
  return here < p5_stack_end;
}
static PN p5_meth(Potion *P, PN cl, PN self, PN name, PN args) {
  P5_STACK_CHECK();
  PN cls, m;
  if (PN_IS_PTR(name) && PN_TYPE(name) == PN_TCLOSURE) return p5_invoke(P, name, self, args); /* $o->$coderef(args) */
  name = p5_tostr(P, name);
  cls = p5_class_of(P, self);
  if (cls == PN_NIL && PN_IS_STR(self) && (!strncmp(PN_STR_PTR(self), "main::", 6) || !strncmp(PN_STR_PTR(self), "::", 2))) {
    const char *w = PN_STR_PTR(self); /* "main::Alice"->new is Alice->new */
    while (!strncmp(w, "main::", 6) || !strncmp(w, "::", 2)) w += w[0] == ':' ? 2 : 6;
    if (*w) self = potion_str(P, w);
  }
  if (p5_alias_n && cls == PN_NIL && PN_IS_STR(self)) self = p5_canon(P, self);
  if (cls == PN_NIL && PN_IS_STR(self) && potion_table_at(P, PN_NIL, p5_pkgs, self) != PN_NIL) cls = self;
  if (cls != PN_NIL) {
    char nm_buf[256];
    snprintf(nm_buf, sizeof nm_buf, "%s", PN_STR_PTR(name)); /* copy: nm is read after p5_find/p5_mro (allocs) that may move name */
    const char *nm = nm_buf;
    if (strstr(nm, "::")) { /* $o->Pkg::meth(args): that very sub, no MRO lookup */
      PN q = potion_table_at(P, PN_NIL, p5_subs, name);
      if (q != PN_NIL) {
        PN save = p5_runtime_pkg;
        p5_runtime_pkg = cls;
        PN r = p5_invoke(P, q, self, args);
        p5_runtime_pkg = save;
        return r;
      }
    }
    if (p5_combs && potion_table_at(P, PN_NIL, p5_combs, name) != PN_NIL) { /* a method with combinations */
      int done;
      PN r = p5_comb_run(P, cls, nm, self, args, &done);
      if (done) return r;
    }
    m = p5_find(P, cls, name, 0);
    if (m == PN_NIL && strcmp(nm, "can") && strcmp(nm, "isa") && strcmp(nm, "DOES") && strcmp(nm, "VERSION")) m = p5_universal(P, name); /* sub UNIVERSAL::name */
    if (m != PN_NIL && p5_csubs && p5_csubs_n) { /* a plain sub of a cperl class: no method */
      PN lin[P5_MAXLIN];
      int n = p5_mro(P, cls, lin), k;
      for (k = 0; k < n; k++) {
        PN key = p5_key2(P, PN_STR_PTR(lin[k]), PN_STR_LEN(lin[k]), nm, (long)strlen(nm));
        if (key != PN_NIL && potion_table_at(P, PN_NIL, p5_subs, key) != PN_NIL) {
          if (potion_table_at(P, PN_NIL, p5_csubs, key) != PN_NIL) {
            char eb[256];
            snprintf(eb, sizeof eb, "Invalid method call of sub %s\n", PN_STR_PTR(key));
            return p5_die_msg(P, potion_str(P, eb));
          }
          break;
        }
      }
    }
    if (m != PN_NIL) {
      PN save = p5_runtime_pkg;
      p5_runtime_pkg = cls;
      PN r = p5_invoke(P, m, self, args);
      p5_runtime_pkg = save;
      return r;
    }
    if (!strcmp(nm, "can")) {
      PN want = PN_IS_TUPLE(args) ? PN_TUPLE_AT(args, 0) : args, f = want == PN_NIL ? PN_NIL : p5_find(P, cls, p5_tostr(P, want), 0);
      if (f == PN_NIL && want != PN_NIL) f = p5_universal(P, p5_tostr(P, want));
      if (f != PN_NIL && p5_combs && potion_table_at(P, PN_NIL, p5_combs, p5_tostr(P, want)) != PN_NIL)
        return p5_comb_code(P, cls, p5_tostr(P, want), f); /* the effective method: calling it applies the combinations */
      return f != PN_NIL ? f : PN_STR0;
    }
    if (!strcmp(nm, "isa") || !strcmp(nm, "DOES")) {
      PN want = PN_IS_TUPLE(args) ? PN_TUPLE_AT(args, 0) : args;
      if (want == PN_NIL) return PN_STR0;
      want = p5_tostr(P, want);
      { const char *w = PN_STR_PTR(want); /* main::Bob / ::Bob is Bob */
        const char *w0 = w;
        while (!strncmp(w, "main::", 6) || !strncmp(w, "::", 2)) w += w[0] == ':' ? 2 : 6;
        if (w != w0) want = potion_str(P, w); }
      if (p5_is_isa(P, cls, want)) return PN_TRUE;
      if (PN_IS_PTR(self) && !PN_IS_STR(self)) { /* a blessed hash isa HASH: the type of the referent */
        const char *w = PN_STR_PTR(want);
        int t = PN_TYPE(self);
        if ((t == PN_TTABLE && !strcmp(w, "HASH")) || (t == PN_TTUPLE && !strcmp(w, "ARRAY")) || (t == PN_TCLOSURE && !strcmp(w, "CODE")))
          return PN_TRUE;
      }
      return PN_STR0;
    }
    if (!strcmp(nm, "VERSION")) { /* Class->VERSION: $Class::VERSION; Class->VERSION(REQ) dies when it is lower */
      char vb[256], cb[256];
      PN want = PN_IS_TUPLE(args) && PN_TUPLE_LEN(args) > 0 ? PN_TUPLE_AT(args, 0) : PN_IS_TUPLE(args) ? PN_NIL : args, key, have;
      snprintf(cb, sizeof cb, "%s", PN_STR_PTR(cls));
      snprintf(vb, sizeof vb, "$%s::VERSION", cb);
      key = potion_str(P, vb);
      have = potion_send(P->lobby, key); /* an unset global reads undef */
      if (want == PN_NIL || want == PN_P5NOARG) return have;
      return p5_version_check(P, cb, have, want, 1);
    }
    if (!strcmp(nm, "import") || !strcmp(nm, "unimport") || !strcmp(nm, "DESTROY")) return PN_NIL;
    { PN um = p5_find(P, PN_STR("UNIVERSAL"), potion_str(P, nm), 0); /* UNIVERSAL's subs and its @ISA */
      if (um != PN_NIL) return p5_invoke(P, um, self, args); }
    { /* AUTOLOAD: the first package of the MRO that has one; $Pkg::AUTOLOAD is "Class::method" */
      PN lin[P5_MAXLIN];
      int n = p5_mro(P, cls, lin), k;
      for (k = 0; k < n; k++) {
        PN key = p5_key2(P, PN_STR_PTR(lin[k]), PN_STR_LEN(lin[k]), "AUTOLOAD", 8);
        PN al = key == PN_NIL ? PN_NIL : potion_table_at(P, PN_NIL, p5_subs, key);
        if (al != PN_NIL) {
          char buf[256];
          snprintf(buf, sizeof buf, "$%s::AUTOLOAD", PN_STR_PTR(lin[k]));
          { char cb[256]; snprintf(cb, sizeof cb, "%s", PN_STR_PTR(cls));
            potion_define_global(P, potion_str(P, buf), potion_str_format(P, "%s::%s", cb, nm)); }
          return p5_invoke(P, al, self, args);
        }
      }
    }
    if (PN_IS_PTR(self)) { PN r = p5_fh_method(P, self, name, args); if (r != PN_NONE) return r; } /* a blessed handle: IO::File's methods */
    { char cb[256]; snprintf(cb, sizeof cb, "%s", PN_STR_PTR(cls));
      return p5_die_msg(P, potion_str_format(P, "Can't locate object method \"%s\" via package \"%s\"", nm, cb)); } /* a package that exists: no "perhaps you forgot to load" */
  }
  if (self == PN_NIL || self == PN_P5NOARG) { /* a nil receiver's vtable would find a lobby sub of the name (Test::More's ok) */
    char nb[256];
    snprintf(nb, sizeof nb, "%s", PN_STR_PTR(name));
    return p5_die_msg(P, potion_str_format(P, "Can't call method \"%s\" on an undefined value", nb));
  }
  { /* not a class: the builtin methods of the value (potion message send) */
    PN clo = p5_fh_method(P, self, name, args); /* $fh->print(..), STDOUT->autoflush(1) */
    if (clo != PN_NONE) return clo;
    if (PN_IS_STR(self) && PN_STR_LEN(self) > 0 && PN_STR_PTR(self)[0] >= 'A' && PN_STR_PTR(self)[0] <= 'Z' &&
        potion_bind(P, P->lobby, self) != PN_NIL) { /* Class->method for a potion class: Syntax->get("potion"), Regex->compile(..) */
      PN g = potion_send(P->lobby, self);
      if (PN_IS_PTR(g)) self = g;
    }
    clo = potion_bind(P, self, name);
    if (clo == PN_NIL && PN_IS_PTR(self) && PN_TYPE(self) == PN_TCLOSURE && !strcmp(PN_STR_PTR(name), "call"))
      return potion_send(self, PN_STR("p5callv"), args); /* $code->call(1, 2) is $code->(1, 2) */
    if (clo == PN_NIL) { /* perl's errors, not a silent undef */
      char nb[256], sb[256];
      snprintf(nb, sizeof nb, "%s", PN_STR_PTR(name));
      /* perl: a missing import/unimport is no error (Config->import, base->import), the UNIVERSAL methods work on any name */
      if (!strcmp(nb, "import") || !strcmp(nb, "unimport")) return PN_NIL;
      if (!strcmp(nb, "isa") || !strcmp(nb, "DOES") || !strcmp(nb, "can")) {
        PN a0 = PN_IS_TUPLE(args) && PN_TUPLE_LEN(args) > 0 ? PN_TUPLE_AT(args, 0) : PN_IS_TUPLE(args) ? PN_NIL : args;
        return nb[0] == 'c' ? p5_u_can(P, cl, self, self, a0) : p5_u_isa(P, cl, self, self, a0);
      }
      if (!strcmp(nb, "VERSION") && PN_IS_STR(self)) {
        char vb[300];
        PN key;
        snprintf(vb, sizeof vb, "$%s::VERSION", PN_STR_PTR(self));
        PN want = PN_IS_TUPLE(args) && PN_TUPLE_LEN(args) > 0 ? PN_TUPLE_AT(args, 0) : PN_IS_TUPLE(args) ? PN_NIL : args, have;
        key = potion_str(P, vb);
        have = potion_bind(P, P->lobby, key) == PN_NIL ? PN_NIL : potion_send(P->lobby, key);
        if (want == PN_NIL || want == PN_P5NOARG) return have;
        vb[strlen(vb) - 9] = 0; /* $NAME */
        return p5_version_check(P, vb + 1, have, want, 0);
      }
      if (PN_IS_STR(self) || PN_IS_NUM(self)) {
        PN s = p5_tostr(P, self);
        snprintf(sb, sizeof sb, "%s", PN_STR_PTR(s));
        if (!sb[0]) return p5_die_msg(P, potion_str_format(P, "Can't call method \"%s\" without a package or object reference", nb));
        return p5_die_msg(P, potion_str_format(P, "Can't locate object method \"%s\" via package \"%s\" (perhaps you forgot to load \"%s\"?)", nb, sb, sb));
      }
      return p5_die_msg(P, potion_str_format(P, "Can't call method \"%s\" on unblessed reference", nb));
    }
    return p5_call_method(P, clo, self, args);
  }
}

/* p5super(PKG, INV, NAME, ARGS): $self->SUPER::name(ARGS) written in package PKG */
static PN p5_u_isa(Potion *P, PN cl, PN self, PN obj, PN parent);
static PN p5_u_can(Potion *P, PN cl, PN self, PN obj, PN name);
static PN p5_super(Potion *P, PN cl, PN self, PN pkg, PN inv, PN name, PN args) {
  PN m = p5_find(P, pkg, name, 1);
  if (m == PN_NIL) {
    char cb1[256], cb2[256];
    PN a0 = PN_IS_TUPLE(args) && PN_TUPLE_LEN(args) > 0 ? PN_TUPLE_AT(args, 0) : PN_NIL;
    if (PN_IS_TUPLE(a0)) a0 = PN_TUPLE_LEN(a0) > 0 ? PN_TUPLE_AT(a0, 0) : PN_NIL;   /* SUPER::isa(@_): the array is one argument */
    snprintf(cb1, sizeof cb1, "%s", PN_STR_PTR(name));
    /* no parent defines it: the UNIVERSAL methods (isa, can, DOES, VERSION) */
    if (!strcmp(cb1, "isa") || !strcmp(cb1, "DOES")) return p5_u_isa(P, cl, self, inv, a0);
    if (!strcmp(cb1, "can")) return p5_u_can(P, cl, self, inv, a0);
    if (!strcmp(cb1, "VERSION")) return p5_meth(P, cl, inv, name, args);
    snprintf(cb2, sizeof cb2, "%s", PN_STR_PTR(pkg));
    return p5_die_msg(P, potion_str_format(P, "Can't locate object method \"%s\" via package \"%s\"", cb1, cb2));
  }
  return p5_invoke(P, m, inv, args);
}

/* PerlIO::Layer->find(NAME): the layers of perl's default build; true (1) or the empty string */
static PN p5_perlio_find(Potion *P, PN cl, PN self, PN cls, PN layer) {
  static const char *const l[] = { "perlio", "stdio", "unix", "crlf", "utf8", "bytes", "raw", "pop", "encoding", "scalar", NULL };
  PN s = p5_tostr(P, layer);
  int i;
  for (i = 0; l[i]; i++) if (PN_IS_STR(s) && !strcmp(PN_STR_PTR(s), l[i])) return PN_NUM(1);
  return PN_STR0;
}
/* UNIVERSAL::isa(OBJ, CLASS) / UNIVERSAL::can(OBJ, NAME) / Scalar::Util::blessed(OBJ) */
static const char *p5_reftype(PN v) {
  if (PN_IS_TUPLE(v)) return "ARRAY";
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TTABLE) return "HASH";
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TCLOSURE) return "CODE";
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TFILE) return "GLOB";
  return "";
}
static PN p5_u_isa(Potion *P, PN cl, PN self, PN obj, PN parent) {
  PN cls = p5_class_of(P, obj);
  if (cls != PN_NIL && parent != PN_NIL && PN_IS_STR(parent) && !strcmp(PN_STR_PTR(parent), p5_reftype(obj))) return PN_TRUE;
  if (cls == PN_NIL && PN_IS_STR(obj)) cls = obj;
  else if (cls == PN_NIL && PN_IS_PTR(obj) && PN_IS_STR(parent)) { /* UNIVERSAL::isa([], "ARRAY"): an unblessed reference is its reftype */
    PN r = potion_send(obj, PN_STR("ref"));
    return PN_IS_STR(r) && PN_STR_LEN(r) > 0 && PN_STR_LEN(r) == PN_STR_LEN(parent) && !memcmp(PN_STR_PTR(r), PN_STR_PTR(parent), PN_STR_LEN(r)) ? PN_TRUE : PN_STR0;
  }
  return cls != PN_NIL && parent != PN_NIL && p5_is_isa(P, cls, p5_tostr(P, parent)) ? PN_TRUE : PN_STR0;
}
static PN p5_u_can(Potion *P, PN cl, PN self, PN obj, PN name) {
  PN cls = p5_class_of(P, obj), m;
  if (cls == PN_NIL && PN_IS_STR(obj)) cls = obj;
  m = cls == PN_NIL || name == PN_NIL ? PN_NIL : p5_find(P, cls, p5_tostr(P, name), 0);
  if (m == PN_NIL && cls != PN_NIL && name != PN_NIL) m = p5_universal(P, p5_tostr(P, name));
  return m != PN_NIL ? m : PN_STR0;
}
static PN p5_u_blessed(Potion *P, PN cl, PN self, PN obj) { return p5_class_of(P, obj); }

/* the linearized @ISA of a class (mro::get_linear_isa) */
static PN p5_linear_isa(Potion *P, PN cl, PN self, PN cls, PN kind) {
  PN lin[P5_MAXLIN], out = PN_TUP0();
  int n, k;
  cls = p5_tostr(P, cls);
  if (PN_IS_STR(kind) && strcmp(PN_STR_PTR(kind), "c3") && strcmp(PN_STR_PTR(kind), "dfs")) {
    char kb[128]; snprintf(kb, sizeof kb, "%s", PN_STR_PTR(kind));
    return p5_die_msg(P, potion_str_format(P, "Invalid mro name: '%s'", kb));
  }
  if (PN_IS_STR(kind) && !strcmp(PN_STR_PTR(kind), "c3")) {
    n = potion_c3_linearize(P, cls, p5_parents, NULL, lin);
    if (n < 0)
      { char cb[256]; snprintf(cb, sizeof cb, "%s", PN_STR_PTR(cls));
        return p5_die_msg(P, potion_str_format(P, "Inconsistent hierarchy during C3 merge of class '%s'\n", cb)); }
  } else n = PN_IS_STR(kind) ? p5_linear(P, cls, lin, 0, 0) : p5_mro(P, cls, lin);
  for (k = 0; k < n; k++) out = PN_PUSH(out, lin[k]);
  return out;
}

/* use mro 'c3' / 'dfs' in a package; mro::set_mro(PKG, KIND), mro::get_mro(PKG) */
static PN p5_set_mro(Potion *P, PN cl, PN self, PN pkg, PN kind) {
  kind = p5_tostr(P, kind);
  if (PN_IS_STR(kind) && strcmp(PN_STR_PTR(kind), "c3") && strcmp(PN_STR_PTR(kind), "dfs")) {
    char kb[128]; snprintf(kb, sizeof kb, "%s", PN_STR_PTR(kind));
    return p5_die_msg(P, potion_str_format(P, "Invalid mro name: '%s'", kb));
  }
  if (!strcmp(PN_STR_PTR(kind), "c3")) potion_table_set(P, p5_c3tab, p5_tostr(P, pkg), PN_TRUE);
  else potion_table_set(P, p5_c3tab, p5_tostr(P, pkg), PN_NIL);
  potion_table_set(P, p5_pkgs, p5_tostr(P, pkg), PN_TRUE);
  return PN_NIL;
}
static PN p5_get_mro(Potion *P, PN cl, PN self, PN pkg) {
  return potion_table_at(P, PN_NIL, p5_c3tab, p5_tostr(P, pkg)) != PN_NIL ? PN_STR("c3") : PN_STR("dfs");
}
static int p5_streq(PN a, PN b) { return PN_IS_STR(a) && PN_IS_STR(b) && PN_STR_LEN(a) == PN_STR_LEN(b) && !memcmp(PN_STR_PTR(a), PN_STR_PTR(b), PN_STR_LEN(a)); }
/* mro::get_isarev(PKG): the known packages that inherit from PKG */
static PN p5_get_isarev(Potion *P, PN cl, PN self, PN pkg) {
  PN names, out = PN_TUP0(), lin[P5_MAXLIN];
  PN_SIZE i;
  pkg = p5_tostr(P, pkg);
  names = p5_keys(P, p5_pkgs);
  for (i = 0; i < PN_TUPLE_LEN(names); i++) {
    PN nm = PN_TUPLE_AT(names, i);
    int n, k;
    if (!PN_IS_STR(nm) || p5_streq(nm, pkg)) continue;
    n = p5_mro(P, nm, lin);
    for (k = 1; k < n; k++) if (PN_IS_STR(lin[k]) && p5_streq(lin[k], pkg)) { out = PN_PUSH(out, nm); break; }
  }
  return out;
}
/* mro::is_universal(PKG): PKG is UNIVERSAL or one of its ancestors (@UNIVERSAL::ISA) */
static PN p5_is_universal(Potion *P, PN cl, PN self, PN pkg) {
  PN lin[P5_MAXLIN];
  int n, k;
  pkg = p5_tostr(P, pkg);
  if (!PN_IS_STR(pkg)) return PN_FALSE;
  n = p5_mro(P, PN_STR("UNIVERSAL"), lin);
  for (k = 0; k < n; k++) if (PN_IS_STR(lin[k]) && p5_streq(lin[k], pkg)) return PN_TRUE;
  return PN_FALSE;
}

/* $self->next::method(ARGS) written in sub NAME of package PKG: the next sub NAME after PKG in the
 * method resolution order of the invocant's class; KIND is "method", "can" or "maybe" */
/* ---- method combinations of cperl classes: method m :before / :after / :around (the subs __before_m ..) ----
 * The effective method of a class: its arounds (C3 order, the first outermost), then the befores (C3 order), the first
 * primary m, the afters (reverse C3 order). next::method in an around continues with the next around, then the core. */
/* p5_combs: method name => true: some class has a combination for it */
static PN p5_combstk;   /* the running effective methods: (arounds, befores, primary, afters, index) */
static PN p5_comb_call(Potion *P, PN fr, PN inv, PN args) {
  PN ar = PN_TUPLE_AT(fr, 0), r;
  long i = PN_INT(PN_TUPLE_AT(fr, 4));
  volatile long w = p5_want_ctx(); /* the context of the call (the method call or the around's next::method) */
  PN_SIZE k;
  if (i < (long)PN_TUPLE_LEN(ar)) {
    PN_TUPLE_AT(fr, 4) = PN_NUM(i + 1);
    PN_TUPLE_AT(fr, 5) = PN_NUM(1); /* an around runs: its next::method is the next around or the core */
    p5_want_put((int)w);
    r = p5_invoke(P, PN_TUPLE_AT(ar, i), inv, args);
    PN_TUPLE_AT(fr, 4) = PN_NUM(i);
    PN_TUPLE_AT(fr, 5) = PN_NUM(1);
    return r;
  }
  PN_TUPLE_AT(fr, 5) = PN_NUM(0); /* the core: next::method of a primary is the next primary */
  { volatile PN cf = p5_frame_get(); /* each method is called from the caller's frame */
    for (k = 0; k < PN_TUPLE_LEN(PN_TUPLE_AT(fr, 1)); k++) { p5_want_put(2); p5_invoke(P, PN_TUPLE_AT(PN_TUPLE_AT(fr, 1), k), inv, args); p5_frame_set(cf); }
    p5_want_put((int)w);
    r = PN_TUPLE_AT(fr, 2) != PN_NIL ? p5_invoke(P, PN_TUPLE_AT(fr, 2), inv, args) : PN_NIL;
    p5_frame_set(cf);
    for (k = 0; k < PN_TUPLE_LEN(PN_TUPLE_AT(fr, 3)); k++) { p5_want_put(2); p5_invoke(P, PN_TUPLE_AT(PN_TUPLE_AT(fr, 3), k), inv, args); p5_frame_set(cf); }
    p5_want_put(1); }
  return r;
}
/* the effective method NAME of class CLS, run; nil (in *done 0) when no class of the MRO has a combination */
static PN p5_comb_run(Potion *P, PN cls, const char *name, PN inv, PN args, int *done) {
  PN lin[P5_MAXLIN], ar = PN_TUP0(), be = PN_TUP0(), af = PN_TUP0(), pr = PN_NIL, fr, r;
  int n = potion_c3_linearize(P, cls, p5_parents, NULL, lin), k;
  char kb[192];
  *done = 0;
  if (n < 0) n = p5_mro(P, cls, lin);
  for (k = 0; k < n; k++) {
    PN m;
    snprintf(kb, sizeof kb, "%s::%s:around", PN_STR_PTR(lin[k]), name);
    if ((m = potion_table_at(P, PN_NIL, p5_subs, potion_str(P, kb))) != PN_NIL) ar = PN_PUSH(ar, m);
    snprintf(kb, sizeof kb, "%s::%s:before", PN_STR_PTR(lin[k]), name);
    if ((m = potion_table_at(P, PN_NIL, p5_subs, potion_str(P, kb))) != PN_NIL) be = PN_PUSH(be, m);
    snprintf(kb, sizeof kb, "%s::%s", PN_STR_PTR(lin[k]), name);
    if (pr == PN_NIL) pr = potion_table_at(P, PN_NIL, p5_subs, potion_str(P, kb));
  }
  for (k = n - 1; k >= 0; k--) {
    PN m;
    snprintf(kb, sizeof kb, "%s::%s:after", PN_STR_PTR(lin[k]), name);
    if ((m = potion_table_at(P, PN_NIL, p5_subs, potion_str(P, kb))) != PN_NIL) af = PN_PUSH(af, m);
  }
  if (!PN_TUPLE_LEN(ar) && !PN_TUPLE_LEN(be) && !PN_TUPLE_LEN(af)) return PN_NIL;
  *done = 1;
  if (pr == PN_NIL) {
    char eb[256];
    snprintf(eb, sizeof eb, "Can't locate object method \"%s\" via package \"%s\"\n", name, PN_STR_PTR(cls));
    return p5_die_msg(P, potion_str(P, eb));
  }
  fr = PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(), ar), be), pr), af), PN_NUM(0)), PN_NUM(0)), potion_str(P, name));
  p5_combstk = PN_PUSH(p5_combstk, fr);
  r = p5_comb_call(P, fr, inv, args);
  { PN ns = PN_TUP0(); PN_SIZE q; for (q = 0; q + 1 < PN_TUPLE_LEN(p5_combstk); q++) ns = PN_PUSH(ns, PN_TUPLE_AT(p5_combstk, q)); p5_combstk = ns; }
  return r;
}
/* CLASS->can(NAME) of a method with combinations: a code ref that runs the effective method */
static PN p5_comb_tramp(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7, PN a8, PN a9, PN a10, PN a11) {
  PN a[12] = { a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11 }, args = PN_TUP0(), c = potion_fwd(cl), r;
  PN cls = PN_CLOSURE(c)->data[0], name = PN_CLOSURE(c)->data[1], prim = PN_CLOSURE(c)->data[2];
  char nb[128];
  int n = 0, i, done = 0;
  while (n < 12 && a[n] != PN_P5NOARG) n++;
  if (n == 12 && !P->p5args) { n = 8; while (n > 0 && a[n - 1] == PN_NIL) n--; }
  if (n == 0) return p5_invoke(P, prim, PN_NIL, args);
  for (i = 1; i < n; i++) args = PN_PUSH(args, a[i]);
  snprintf(nb, sizeof nb, "%s", PN_STR_PTR(name));
  r = p5_comb_run(P, cls, nb, a[0], args, &done);
  return done ? r : p5_invoke(P, prim, a[0], args);
}
static PN p5_comb_code(Potion *P, PN cls, PN name, PN prim) {
  PN d;
  if (p5_multi_sig == PN_NIL) { long k; potion_gc_root(P, &p5_multi_sig); p5_multi_sig = PN_PUSH(PN_TUP0(), PN_NUM('|'));
    for (k = 0; k < 12; k++) { char nm[8]; snprintf(nm, sizeof nm, "a%ld", k);
      p5_multi_sig = PN_PUSH(PN_PUSH(PN_PUSH(p5_multi_sig, potion_str(P, nm)), PN_NUM(':')), PN_P5NOARG); } }
  d = potion_closure_new(P, (PN_F)p5_comb_tramp, p5_multi_sig, 3);
  PN_CLOSURE(potion_fwd(d))->data[0] = cls; PN_CLOSURE(potion_fwd(d))->data[1] = name; PN_CLOSURE(potion_fwd(d))->data[2] = prim;
  PN_TOUCH(d);
  return d;
}
static PN p5_comb(Potion *P, PN cl, PN self, PN name) {
  potion_table_put(P, PN_NIL, p5_combs, name, PN_TRUE);
  return PN_NIL;
}
static PN p5_next(Potion *P, PN cl, PN self, PN pkg, PN subname, PN kind, PN inv, PN args) {
  if (PN_IS_STR(subname) && strchr(PN_STR_PTR(subname), ':') && strcmp(strchr(PN_STR_PTR(subname), ':'), ":around")) {
    char eb[256]; /* m:before / m:after */
    snprintf(eb, sizeof eb, "next::method cannot be called from the :%s method %s::%s\n", strchr(PN_STR_PTR(subname), ':') + 1,
             PN_STR_PTR(pkg), PN_STR_PTR(subname));
    return p5_die_msg(P, potion_str(P, eb));
  }
  if (PN_IS_STR(subname) && PN_TUPLE_LEN(p5_combstk)) { /* in an around: the next one, or the core */
    PN fr = PN_TUPLE_AT(p5_combstk, PN_TUPLE_LEN(p5_combstk) - 1);
    size_t fl = PN_STR_LEN(PN_TUPLE_AT(fr, 6));
    if (PN_TUPLE_AT(fr, 5) == PN_NUM(1) && !strncmp(PN_STR_PTR(PN_TUPLE_AT(fr, 6)), PN_STR_PTR(subname), fl) &&
        !strcmp(PN_STR_PTR(subname) + fl, ":around")) {
      PN r;
      if (!strcmp(PN_STR_PTR(kind), "can")) { /* next::can: the next around, else the primary method */
        long i = PN_INT(PN_TUPLE_AT(fr, 4));
        return i < (long)PN_TUPLE_LEN(PN_TUPLE_AT(fr, 0)) ? PN_TUPLE_AT(PN_TUPLE_AT(fr, 0), i) : PN_TUPLE_AT(fr, 2);
      }
      r = p5_comb_call(P, fr, inv, args);
      PN_TUPLE_AT(fr, 5) = PN_NUM(1);
      return r;
    }
  }
  PN cls = p5_class_of(P, inv), lin[P5_MAXLIN], m = PN_NIL;
  int n, k;
  if (cls == PN_NIL && PN_IS_STR(inv)) cls = inv;
  if (cls == PN_NIL) return PN_NIL;
  /* next::method always walks the C3 order of the invocant's class, whatever its own mro is */
  n = potion_c3_linearize(P, cls, p5_parents, NULL, lin);
  if (n < 0) n = p5_mro(P, cls, lin);
  for (k = 0; k < n && lin[k] != pkg; k++) ;
  for (k++; k < n && m == PN_NIL; k++) {
    PN key = p5_key2(P, PN_STR_PTR(lin[k]), PN_STR_LEN(lin[k]), PN_STR_PTR(subname), PN_STR_LEN(subname));
    m = key == PN_NIL ? PN_NIL : potion_table_at(P, PN_NIL, p5_subs, key);
  }
  if (!strcmp(PN_STR_PTR(kind), "can")) return m != PN_NIL ? m : PN_STR0;
  if (m == PN_NIL) {
    if (!strcmp(PN_STR_PTR(kind), "maybe")) return PN_NIL;
    { char cb1[256], cb2[256];
      snprintf(cb1, sizeof cb1, "%s", PN_STR_PTR(subname));
      snprintf(cb2, sizeof cb2, "%s", PN_STR_PTR(cls));
      return p5_die_msg(P, potion_str_format(P, "No next::method '%s' found for %s\n", cb1, cb2)); }
  }
  return p5_invoke(P, m, inv, args);
}

/* use overload LIST: operator => code pairs of a package */
static PN p5_overload(Potion *P, PN cl, PN self, PN pkg, PN list) {
  PN t = potion_table_at(P, PN_NIL, p5_ovl, pkg);
  PN_SIZE i;
  if (t == PN_NIL) { t = potion_table_empty(P); potion_table_set(P, p5_ovl, pkg, t); }
  if (PN_IS_TUPLE(list) && PN_TUPLE_LEN(list) == 1 && PN_IS_TUPLE(PN_TUPLE_AT(list, 0))) list = PN_TUPLE_AT(list, 0); /* use overload (qw(..)) */
  for (i = 0; PN_IS_TUPLE(list) && i + 1 < PN_TUPLE_LEN(list); i += 2) {
    PN k = PN_TUPLE_AT(list, i), v = PN_TUPLE_AT(list, i + 1);
    if (PN_IS_STR(k) && strcmp(PN_STR_PTR(k), "fallback") &&
        ((PN_IS_PTR(v) && PN_TYPE(v) == PN_TCLOSURE) || (PN_IS_STR(v) && PN_STR_LEN(v) > 0))) { /* code, or a method name */
      t = potion_table_at(P, PN_NIL, p5_ovl, pkg);
      potion_table_set(P, t, k, v);
    }
  }
  potion_table_set(P, p5_pkgs, pkg, PN_TRUE);
  return PN_NIL;
}

/* the overloading code of OBJ's class for the operator KEY (inherited along the MRO), or nil */
PN p5_overload_find(Potion *P, PN obj, const char *key) {
  PN cls = p5_class_of(P, obj), lin[P5_MAXLIN], k;
  int n, i;
  if (cls == PN_NIL || !p5_ovl) return PN_NIL;
  k = potion_str(P, key);
  n = p5_mro(P, cls, lin);
  for (i = 0; i < n; i++) {
    PN t = potion_table_at(P, PN_NIL, p5_ovl, lin[i]), m;
    if (t == PN_NIL) continue;
    m = potion_table_at(P, PN_NIL, t, k);
    if (m != PN_NIL && PN_IS_STR(m) && PN_STR_LEN(m) > 0) { /* use overload '""' => 'method': the method by name */
      PN c = p5_find(P, cls, m, 0);
      if (c != PN_NIL) return c;
    }
    if (m != PN_NIL) return m;
  }
  return PN_NIL;
}
/* "$obj" through an overloaded "", or nil */
PN p5_overload_str(Potion *P, PN obj) {
  PN m = p5_overload_find(P, obj, "\"\"");
  if (m == PN_NIL) return PN_NIL;
  return p5_tostr(P, p5_invoke(P, m, obj, PN_PUSH(PN_PUSH(PN_TUP0(), PN_NIL), PN_STR0)));
}

/* overloaded arithmetic: `$a + $b` sends "+" to $a; a class with `use overload '+' => sub {..}` gets
 * the code called as (a, b, swapped) */
static PN p5_ovl_binop(Potion *P, PN self, PN other, const char *op) {
  PN m = p5_overload_find(P, self, op);
  if (m == PN_NIL) { /* no such operator: the object's number (0+, or "" as a number) */
    PN n;
    m = p5_overload_find(P, self, "0+");
    if (m != PN_NIL) n = p5_invoke(P, m, self, PN_PUSH(PN_PUSH(PN_TUP0(), PN_NIL), PN_STR0));
    else if ((n = p5_overload_str(P, self)) == PN_NIL) /* a plain reference: its address, a sub's list result its scalar */
      n = p5_is_listret(self) ? p5_listret_scalar(self) : PN_NUM((intptr_t)P5_UNIQ(self));
    if (n == self || (PN_IS_PTR(n) && !PN_IS_STR(n) && !PN_IS_NUM(n))) return PN_NIL;
    if (PN_IS_STR(n)) n = potion_send(n, PN_STR("+"), PN_ZERO); /* the string's number */
    return potion_send(n, PN_STR(op), other);
  }
  return p5_invoke(P, m, self, PN_PUSH(PN_PUSH(PN_TUP0(), other), PN_STR0));
}
#define P5_OVL_OP(NAME, OP) static PN NAME(Potion *P, PN cl, PN self, PN other) { return p5_ovl_binop(P, self, other, OP); }
P5_OVL_OP(p5_ovl_add, "+")
P5_OVL_OP(p5_ovl_sub, "-")
P5_OVL_OP(p5_ovl_mul, "*")
P5_OVL_OP(p5_ovl_div, "/")
P5_OVL_OP(p5_ovl_rem, "%")
P5_OVL_OP(p5_ovl_pow, "**")
/* == on objects: the overloaded "==", else "<=>" == 0 */
PN p5_ovl_numeq(Potion *P, PN a, PN b, int *handled) {
  PN m = p5_overload_find(P, a, "==");
  *handled = 0;
  if (m != PN_NIL) { *handled = 1; return PN_BOOL(PN_TEST(p5_invoke(P, m, a, PN_PUSH(PN_PUSH(PN_TUP0(), b), PN_STR0)))); }
  m = p5_overload_find(P, a, "<=>");
  if (m != PN_NIL) { PN r = p5_invoke(P, m, a, PN_PUSH(PN_PUSH(PN_TUP0(), b), PN_STR0)); *handled = 1; return PN_BOOL(PN_IS_INT(r) ? PN_INT(r) == 0 : (PN_IS_NUM(r) && PN_DBL(r) == 0)); }
  return PN_NIL;
}
static PN p5_str_m(Potion *P, PN cl, PN self) { return p5_tostr(P, self); }
static int p5_is_obj(PN x) { return PN_IS_PTR(x) && !PN_IS_STR(x) && !PN_IS_NUM(x); }
/* A < B, <=, >, >= with an object operand (core/vm.c numcmp_hook): the overloaded operator of the left object, else
   of the right one called swapped, else their <=> compared with 0; no overloading: the VM's numeric compare */
static PN p5_numcmp_hook(Potion *P, PN a, PN b, const char *op, int *handled) {
  PN m = PN_NIL, obj = a, other = b, sw = PN_STR0, r;
  long c;
  int k;
  for (k = 0; k < 2 && m == PN_NIL; k++) {
    obj = k ? b : a; other = k ? a : b; sw = k ? PN_NUM(1) : PN_STR0;
    if (p5_is_obj(obj)) m = p5_overload_find(P, obj, op);
  }
  if (m != PN_NIL) { *handled = 1; return PN_BOOL(PN_TEST(p5_invoke(P, m, obj, PN_PUSH(PN_PUSH(PN_TUP0(), other), sw)))); }
  for (k = 0; k < 2 && m == PN_NIL; k++) {
    obj = k ? b : a; other = k ? a : b; sw = k ? PN_NUM(1) : PN_STR0;
    if (p5_is_obj(obj)) m = p5_overload_find(P, obj, "<=>");
  }
  if (m == PN_NIL) return PN_NIL;
  r = p5_invoke(P, m, obj, PN_PUSH(PN_PUSH(PN_TUP0(), other), sw)); /* the code orders (a, b): it gets the swap flag */
  c = PN_IS_INT(r) ? PN_INT(r) : PN_IS_NUM(r) ? (PN_DBL(r) < 0 ? -1 : PN_DBL(r) > 0) : 0;
  *handled = 1;
  return PN_BOOL(op[0] == '<' ? (op[1] == '=' ? c <= 0 : c < 0) : (op[1] == '=' ? c >= 0 : c > 0));
}

/* ---- the Exporter: `use MODULE LIST` imports into the package of the use statement ----
 * p5import(MODULE, TARGET, \@MODULE::EXPORT, \@MODULE::EXPORT_OK, \%MODULE::EXPORT_TAGS, [LIST]) is
 * generated by the parser after the module's code (the arrays are lexicals of the program, not
 * globals, so they are passed). A module with an import of its own gets MODULE->import(LIST).
 * Only subs are exported ($x, @a, %h items are skipped). */
static PN p5_exports; /* "Module" => (EXPORT, EXPORT_OK, EXPORT_TAGS), for later Module->import(..) calls */
static int p5_name_in(Potion *P, PN list, const char *name) {
  PN_SIZE i;
  if (!PN_IS_TUPLE(list)) return 0;
  for (i = 0; i < PN_TUPLE_LEN(list); i++) {
    PN s = p5_tostr(P, PN_TUPLE_AT(list, i));
    const char *n = PN_STR_PTR(s);
    if (*n == '&') n++;
    if (!strcmp(n, name)) return 1;
  }
  return 0;
}
static PN p5_exporter(Potion *P, PN module, PN target, PN exp, PN ok, PN tags, PN list) {
  PN names = PN_TUP0();
  PN_SIZE i, n = PN_IS_TUPLE(list) ? PN_TUPLE_LEN(list) : 0, start = 0;
  char mod[200], tgt[200];
  snprintf(mod, sizeof mod, "%s", PN_STR_PTR(p5_tostr(P, module)));
  snprintf(tgt, sizeof tgt, "%s", target == PN_NIL ? "main" : PN_STR_PTR(p5_tostr(P, target)));
  if (n && PN_IS_NUM(PN_TUPLE_AT(list, 0))) start = 1; /* use Module VERSION LIST */
  if (n <= start) {
    if (PN_IS_TUPLE(exp)) for (i = 0; i < PN_TUPLE_LEN(exp); i++) names = PN_PUSH(names, PN_TUPLE_AT(exp, i));
  } else for (i = start; i < n; i++) {
    PN item = p5_tostr(P, PN_TUPLE_AT(list, i));
    if (PN_STR_PTR(item)[0] == ':') { /* :tag */
      PN t = PN_STR_LEN(item) == 8 && !strcmp(PN_STR_PTR(item), ":DEFAULT") ? exp
        : PN_IS_TABLE(tags) ? potion_table_at(P, PN_NIL, tags, potion_str(P, PN_STR_PTR(item) + 1)) : PN_NIL;
      PN_SIZE k;
      if (!PN_IS_TUPLE(t)) {
        char nb[200]; snprintf(nb, sizeof nb, "%s", PN_STR_PTR(item));
        return p5_die_msg(P, potion_str_format(P, "\"%s\" is not defined in %%%s::EXPORT_TAGS\n", nb + 1, mod));
      }
      for (k = 0; k < PN_TUPLE_LEN(t); k++) names = PN_PUSH(names, PN_TUPLE_AT(t, k));
    } else names = PN_PUSH(names, item);
  }
  for (i = 0; i < PN_TUPLE_LEN(names); i++) {
    char nb[200], from[420], to[420];
    PN m;
    const char *nm;
    snprintf(nb, sizeof nb, "%s", PN_STR_PTR(p5_tostr(P, PN_TUPLE_AT(names, i))));
    nm = nb[0] == '&' ? nb + 1 : nb;
    if (nm[0] == '!' || nm[0] == '/') continue; /* negations and patterns: not done */
    if (!p5_name_in(P, exp, nm) && !p5_name_in(P, ok, nm))
      return p5_die_msg(P, potion_str_format(P, "\"%s\" is not exported by the %s module\nCan't continue after import errors", nm, mod));
    if (nm[0] == '$' || nm[0] == '@' || nm[0] == '%' || nm[0] == '*') continue;
    snprintf(from, sizeof from, "%s::%s", mod, nm);
    m = potion_table_at(P, PN_NIL, p5_subs, potion_str(P, from));
    if (m == PN_NIL) continue;
    snprintf(to, sizeof to, "%s::%s", tgt, nm);
    p5_defsub(P, PN_NIL, PN_NIL, potion_str(P, to), m, PN_NIL);
  }
  return PN_TRUE;
}
static PN p5_import(Potion *P, PN cl, PN self, PN module, PN target, PN exp, PN ok, PN tags, PN list) {
  PN imp, exporter = potion_table_at(P, PN_NIL, p5_subs, PN_STR("Exporter::import"));
  module = p5_tostr(P, module);
  if (!PN_IS_TUPLE(list)) list = list == PN_NIL ? PN_TUP0() : PN_TUP(list);
  potion_table_set(P, p5_exports, module, PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(), exp), ok), tags));
  imp = p5_find(P, module, PN_STR("import"), 0);
  if (imp != PN_NIL && imp != exporter) {
    PN save = p5_runtime_pkg, r, lp;
    p5_runtime_pkg = target;
    lp = p5_swap_locpkg(P, target); /* caller in import: the package of the use statement */
    r = p5_invoke(P, imp, module, list);
    p5_swap_locpkg(P, lp);
    p5_runtime_pkg = save;
    return r;
  }
  return p5_exporter(P, module, target, exp, ok, tags, list);
}
/* Exporter::import: MODULE->import(LIST) called directly, into the current package */
static PN p5_exporter_import(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7,
                             PN a8, PN a9, PN a10, PN a11) {
  PN a[12] = { a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11 }, list = PN_TUP0(), e;
  long i;
  if (a0 == PN_P5NOARG || a0 == PN_NIL) return PN_NIL;
  for (i = 1; i < 12 && a[i] != PN_P5NOARG; i++) list = PN_PUSH(list, a[i]);
  e = potion_table_at(P, PN_NIL, p5_exports, p5_tostr(P, a0));
  if (!PN_IS_TUPLE(e)) { /* no use statement saw it: the package globals, if any */
    char g[220]; const char *m = PN_STR_PTR(p5_tostr(P, a0));
    PN ex, okl;
    snprintf(g, sizeof g, "@%s::EXPORT", m); ex = potion_send(P->lobby, potion_str(P, g));
    snprintf(g, sizeof g, "@%s::EXPORT_OK", m); okl = potion_send(P->lobby, potion_str(P, g));
    e = PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(), ex), okl), PN_NIL);
  }
  return p5_exporter(P, a0, p5_runtime_pkg == PN_NIL ? PN_STR("main") : p5_runtime_pkg,
                     PN_TUPLE_AT(e, 0), PN_TUPLE_AT(e, 1), PN_TUPLE_AT(e, 2), list);
}
/* MODULE->export_to_level(LEVEL, IGNORED, LIST): the import goes to the package LEVEL callers up */
static PN p5_export_level(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7,
                          PN a8, PN a9, PN a10, PN a11) {
  PN f, save = p5_runtime_pkg, r;
  long lv = a1 == PN_P5NOARG ? 0 : p5_ival(P, a1);
  f = potion_send(P->lobby, PN_STR("caller"), PN_NUM(lv > 0 ? lv - 1 : 0));
  if (PN_IS_TUPLE(f) && PN_TUPLE_LEN(f)) p5_runtime_pkg = PN_TUPLE_AT(f, 0);
  r = p5_exporter_import(P, cl, self, a0, a3, a4, a5, a6, a7, a8, a9, a10, a11, PN_P5NOARG, PN_P5NOARG);
  p5_runtime_pkg = save;
  return r;
}
/* Exporter::export_tags(TAGS) / export_ok_tags(TAGS): the names of the tags (all without TAGS) are added to @EXPORT / @EXPORT_OK */
static PN p5_export_tags_to(Potion *P, const char *to, PN *a) {
  char g[220], pk[160];
  PN tags, dst, names = PN_TUP0();
  PN_SIZE k;
  long i;
  snprintf(pk, sizeof pk, "%s", p5_runtime_pkg == PN_NIL ? "main" : PN_STR_PTR(p5_tostr(P, p5_runtime_pkg)));
  snprintf(g, sizeof g, "%%%s::EXPORT_TAGS", pk); tags = potion_send(P->lobby, potion_str(P, g));
  snprintf(g, sizeof g, "@%s::%s", pk, to); dst = potion_send(P->lobby, potion_str(P, g));
  if (!PN_IS_TABLE(tags)) return PN_NIL;
  for (i = 0; i < 12 && a[i] != PN_P5NOARG; i++) names = PN_PUSH(names, p5_tostr(P, a[i]));
  if (!PN_TUPLE_LEN(names)) names = potion_send(tags, PN_STR("keys"));
  if (!PN_IS_TUPLE(dst)) dst = PN_TUP0();
  for (k = 0; k < PN_TUPLE_LEN(names); k++) {
    PN l = potion_table_at(P, PN_NIL, tags, PN_TUPLE_AT(names, k));
    PN_SIZE j;
    if (PN_IS_TUPLE(l)) for (j = 0; j < PN_TUPLE_LEN(l); j++) dst = PN_PUSH(dst, PN_TUPLE_AT(l, j));
  }
  potion_define_global(P, potion_str(P, g), dst);
  return PN_TRUE;
}
static PN p5_export_tags(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7,
                         PN a8, PN a9, PN a10, PN a11) {
  PN a[12] = { a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11 };
  return p5_export_tags_to(P, "EXPORT", a);
}
static PN p5_export_ok_tags(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7,
                            PN a8, PN a9, PN a10, PN a11) {
  PN a[12] = { a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11 };
  return p5_export_tags_to(P, "EXPORT_OK", a);
}
/* p5haspkg(NAME): a package with subs or a package statement; p5classof(V): the class V is blessed into */
static PN p5_haspkg(Potion *P, PN cl, PN self, PN name) {
  return potion_table_at(P, PN_NIL, p5_pkgs, p5_tostr(P, name)) != PN_NIL ? PN_TRUE : PN_FALSE;
}
static PN p5_classof(Potion *P, PN cl, PN self, PN v) { return p5_class_of(P, v); }

/* length / uc / lc / ucfirst / lcfirst of an object: the text of its overloaded "" (a plain list or table is "ARRAY(0x..)") */
PN potion_tuple_length(Potion *P, PN cl, PN self);
PN potion_table_length(Potion *P, PN cl, PN self);
static PN p5_obj_text(Potion *P, PN self) {
  PN n = p5_overload_str(P, self);
  return n != PN_NIL ? n : p5_tostr(P, self);
}
static PN p5_obj_length(Potion *P, PN cl, PN self) {
  PN n = p5_overload_str(P, self);
  if (n != PN_NIL) return potion_send(n, PN_STR("length"));
  return PN_TYPE(self) == PN_TTUPLE ? potion_tuple_length(P, cl, self) : potion_table_length(P, cl, self);
}
static PN p5_obj_uc(Potion *P, PN cl, PN self) { return potion_send(p5_obj_text(P, self), PN_STR("uc")); }
static PN p5_obj_lc(Potion *P, PN cl, PN self) { return potion_send(p5_obj_text(P, self), PN_STR("lc")); }
static PN p5_obj_ucfirst(Potion *P, PN cl, PN self) { return potion_send(p5_obj_text(P, self), PN_STR("ucfirst")); }
static PN p5_obj_lcfirst(Potion *P, PN cl, PN self) { return potion_send(p5_obj_text(P, self), PN_STR("lcfirst")); }

/* ---- attributes: sub f :lvalue / my $x :shared / sub :method {..}, MODIFY_<TYPE>_ATTRIBUTES, attributes::get ----
 * The parser checks the syntax of an attribute list (perl's errors) and emits a call for every declaration that has
 * one: the built-in attributes are recorded (attributes::get), the others go to PKG->MODIFY_<TYPE>_ATTRIBUTES(REF,
 * ATTRS); what it returns, or all of them when the package has no such method, dies "Invalid TYPE attribute(s)". */
/* p5_attrtab: a code/container object (or a sub name without a sub) => tuple of its built-in attributes */
static PN p5_pkg_meth(Potion *P, PN pkg, const char *name) {
  PN m, nm = potion_str(P, name);
  if (!PN_IS_STR(pkg) || !PN_STR_LEN(pkg)) pkg = PN_STR("main");
  m = p5_find(P, pkg, nm, 0);
  if (m == PN_NIL && !strcmp(PN_STR_PTR(pkg), "main")) m = potion_table_at(P, PN_NIL, p5_subs, nm); /* main's subs: plain names */
  if (m == PN_NIL) m = p5_find(P, PN_STR("UNIVERSAL"), nm, 0); /* UNIVERSAL and its @ISA (Attribute::Handlers) */
  return m;
}
/* the registry name ("Pkg::f", or "f" for main) of the named sub REF, nil if it has none */
static PN p5_sub_regname(Potion *P, PN ref) {
  struct PNTable *t = (struct PNTable *)potion_fwd(p5_subs);
  unsigned k;
  if (!PN_IS_CLOSURE(ref)) return PN_NIL;
  for (k = kh_begin(t); k != kh_end(t); k++)
    if (kh_exist(PN, t, k) && kh_val(PN, t, k) == ref) return kh_key(PN, t, k);
  return PN_NIL;
}
static int p5_attr_builtin(const char *type, const char *a) {
  if (*a == '-') a++;
  if (!strcmp(type, "CODE"))
    return !strcmp(a, "lvalue") || !strcmp(a, "method") || !strcmp(a, "const") || !strncmp(a, "prototype(", 10);
  return !strcmp(a, "shared") || !strcmp(a, "const"); /* (cperl: my @a :const; read-only is not enforced) */
}
/* the attribute list of the parser: the names separated by \001 */
static PN p5_attr_split(Potion *P, PN attrs) {
  PN out = PN_TUP0();
  long i = 0, b = 0, n;
  if (PN_IS_TUPLE(attrs)) return attrs;
  if (!PN_IS_STR(attrs)) return out;
  n = PN_STR_LEN(attrs);
  for (i = 0; i <= n; i++)
    if (i == n || PN_STR_PTR(attrs)[i] == '\001') {
      if (i > b) out = PN_PUSH(out, potion_str2(P, PN_STR_PTR(attrs) + b, i - b)); /* (the pointer is re-read: the string moves) */
      b = i + 1;
    }
  return out;
}
/* WARN: use attributes (warns about lvalue on a defined sub); BEGIN: the error of a compile time application adds
   perl's "BEGIN failed--compilation aborted" */
static PN p5_attrs_apply(Potion *P, PN key, PN pkg, const char *type, PN ref, PN at, PN attrs, int warn, int begin) {
  PN cur, rest = PN_TUP0(), bad, m;
  PN_SIZE i, j;
  char ab[256], atb[256];
  p5_at_text(atb, sizeof atb, at);
  attrs = p5_attr_split(P, attrs);
  cur = key == PN_NIL ? PN_NIL : potion_table_at(P, PN_NIL, p5_attrtab, key);
  if (!PN_IS_TUPLE(cur)) cur = PN_TUP0();
  for (i = 0; i < PN_TUPLE_LEN(attrs); i++) {
    PN a = PN_TUPLE_AT(attrs, i);
    int have = -1;
    snprintf(ab, sizeof ab, "%s", PN_IS_STR(a) ? PN_STR_PTR(a) : "");
    if (strcmp(type, "CODE") && !strcmp(ab, "-shared")) {
      snprintf(ab, sizeof ab, "A variable may not be unshared at %s.\n%s%s%s", atb, begin ? "BEGIN failed--compilation aborted at " : "",
               begin ? atb : "", begin ? ".\n" : "");
      return p5_die_msg(P, potion_str(P, ab));
    }
    if (!p5_attr_builtin(type, ab)) {
      rest = PN_PUSH(rest, a);
      continue;
    }
    if (!strncmp(ab, "prototype(", 10)) { /* sub f :prototype($$): prototype(\&f) */
      PN tab = potion_send(P->lobby, PN_STR("%P5::PROTO")), nm;
      size_t l = strlen(ab);
      if (!PN_IS_TABLE(tab)) { tab = potion_table_empty(P); potion_define_global(P, PN_STR("%P5::PROTO"), tab); }
      nm = PN_IS_STR(key) ? key : p5_sub_regname(P, ref); /* prototype(\&f) looks the sub up by its registry name */
      if (PN_IS_STR(nm)) potion_table_put(P, PN_NIL, tab, nm, potion_str2(P, ab + 10, l > 11 ? (long)l - 11 : 0));
      continue;
    }
    for (j = 0; j < PN_TUPLE_LEN(cur); j++)
      if (PN_IS_STR(PN_TUPLE_AT(cur, j)) && !strcmp(PN_STR_PTR(PN_TUPLE_AT(cur, j)), ab + (ab[0] == '-'))) have = (int)j;
    if (warn && !strcmp(ab + (ab[0] == '-'), "lvalue") && PN_IS_CLOSURE(ref) && (ab[0] == '-' ? have >= 0 : have < 0)) {
      char wb[320]; /* use attributes PKG, \&defined_sub, "lvalue" */
      snprintf(wb, sizeof wb, "lvalue attribute %s already-defined subroutine at %s.\n", ab[0] == '-' ? "removed from" : "applied to", atb);
      potion_send(P->lobby, PN_STR("warn"), potion_str(P, wb));
    }
    if (ab[0] == '-') {
      if (have >= 0) {
        PN nc = PN_TUP0();
        for (j = 0; j < PN_TUPLE_LEN(cur); j++) if ((int)j != have) nc = PN_PUSH(nc, PN_TUPLE_AT(cur, j));
        cur = nc;
      }
    } else if (have < 0) cur = PN_PUSH(cur, potion_str(P, ab));
  }
  if (key != PN_NIL) potion_table_put(P, PN_NIL, p5_attrtab, key, cur);
  if (!PN_TUPLE_LEN(rest)) return ref;
  snprintf(ab, sizeof ab, "MODIFY_%s_ATTRIBUTES", type);
  m = p5_pkg_meth(P, pkg, ab);
  if (m != PN_NIL) {
    PN args = PN_TUP(ref);
    for (i = 0; i < PN_TUPLE_LEN(rest); i++) args = PN_PUSH(args, PN_TUPLE_AT(rest, i));
    bad = p5_invoke(P, m, PN_IS_STR(pkg) && PN_STR_LEN(pkg) ? pkg : PN_STR("main"), args);
    if (bad == PN_NIL || bad == PN_P5NOARG) bad = PN_TUP0();
    else if (!PN_IS_TUPLE(bad)) bad = PN_TUP(bad);
  } else bad = rest;
  if (PN_TUPLE_LEN(bad)) {
    PN strs = PN_TUP0();
    char msg[1024];
    size_t l;
    for (i = 0; i < PN_TUPLE_LEN(bad); i++) strs = PN_PUSH(strs, p5_tostr(P, PN_TUPLE_AT(bad, i)));
    for (i = 0; !strcmp(type, "CODE") && i < PN_TUPLE_LEN(strs); i++) { /* a method combination nobody took: cperl's message */
      const char *b = PN_STR_PTR(PN_TUPLE_AT(strs, i));
      if (!strcmp(b, "before") || !strcmp(b, "after") || !strcmp(b, "around")) {
        snprintf(msg, sizeof msg, "The :%s attribute is only allowed for named methods in a class or role at %s.\n", b, atb);
        return p5_die_msg(P, potion_str(P, msg));
      }
    }
    l = (size_t)snprintf(msg, sizeof msg, "Invalid %s attribute%s: ", type, PN_TUPLE_LEN(strs) == 1 ? "" : "s");
    for (i = 0; i < PN_TUPLE_LEN(strs) && l < sizeof msg; i++)
      l += (size_t)snprintf(msg + l, sizeof msg - l, "%s%s", i ? " : " : "", PN_STR_PTR(PN_TUPLE_AT(strs, i)));
    if (l < sizeof msg) l += (size_t)snprintf(msg + l, sizeof msg - l, " at %s.\n", atb);
    if (begin && l < sizeof msg) snprintf(msg + l, sizeof msg - l, "BEGIN failed--compilation aborted at %s.\n", atb);
    return p5_die_msg(P, potion_str(P, msg));
  }
  return ref;
}
/* p5attrcode(NAME, PKG, AT, ATTRS): the attributes of the named sub NAME (after its definition, or a declaration) */
static PN p5_attr_code(Potion *P, PN cl, PN self, PN name, PN pkg, PN at, PN attrs) {
  PN ref = p5_sub_ref(P, cl, self, pkg, name), hpkg = pkg;
  if (PN_IS_STR(name) && strstr(PN_STR_PTR(name), "::")) { /* sub Other::f :attr: Other's handler */
    const char *s = PN_STR_PTR(name), *e = s + PN_STR_LEN(name);
    while (e > s + 1 && !(e[-1] == ':' && e[-2] == ':')) e--;
    hpkg = potion_str2(P, PN_STR_PTR(name), (e - 2) - PN_STR_PTR(name));
  }
  return p5_attrs_apply(P, ref != PN_NIL ? ref : name, hpkg, "CODE", ref, at, attrs, 0, 1);
}
/* p5attranon(CODE, PKG, AT, ATTRS): sub :attr {..}, every time the closure is made; the value is the closure */
static PN p5_attr_anon(Potion *P, PN cl, PN self, PN code, PN pkg, PN at, PN attrs) {
  p5_attrs_apply(P, code, pkg, "CODE", code, at, attrs, 0, 0);
  return code;
}
/* p5attrvar(TYPE, PKG, AT, ATTRS): my $x :attr (the variable itself is not passed: the handler gets undef) */
static PN p5_attr_var(Potion *P, PN cl, PN self, PN type, PN pkg, PN at, PN attrs) {
  char tb[16];
  snprintf(tb, sizeof tb, "%s", PN_IS_STR(type) ? PN_STR_PTR(type) : "SCALAR");
  return p5_attrs_apply(P, PN_NIL, pkg, tb, PN_NIL, at, attrs, 0, 0);
}
static const char *p5_attr_type(Potion *P, PN ref) {
  const char *t = p5_reftype(ref);
  if (!*t && PN_IS_PTR(ref) && !PN_IS_STR(ref)) {
    PN r = potion_send(ref, PN_STR("ref"));
    if (PN_IS_STR(r) && (!strcmp(PN_STR_PTR(r), "SCALAR") || !strcmp(PN_STR_PTR(r), "REF"))) t = "SCALAR";
  }
  return *t ? t : "SCALAR";
}
/* use attributes PKG, REF, ATTRS: p5attrimport(AT, [PKG, REF, ATTRS]) */
static PN p5_attr_import(Potion *P, PN cl, PN self, PN at, PN args) {
  PN pkg, ref, attrs = PN_TUP0();
  PN_SIZE i;
  if (!PN_IS_TUPLE(args) || PN_TUPLE_LEN(args) < 2) return PN_NIL;
  pkg = p5_tostr(P, PN_TUPLE_AT(args, 0));
  ref = PN_TUPLE_AT(args, 1);
  for (i = 2; i < PN_TUPLE_LEN(args); i++) attrs = PN_PUSH(attrs, p5_tostr(P, PN_TUPLE_AT(args, i)));
  return p5_attrs_apply(P, PN_IS_PTR(ref) && !PN_IS_STR(ref) ? ref : PN_NIL, pkg, p5_attr_type(P, ref), ref, at, attrs, 1, 1);
}
/* attributes::get(REF): the built-in attributes, then those of PKG->FETCH_<TYPE>_ATTRIBUTES(REF) */
static PN p5_attr_get(Potion *P, PN cl, PN self, PN ref) {
  PN out = PN_TUP0(), cur, stash, m;
  PN_SIZE i;
  char mb[64];
  if (!PN_IS_PTR(ref) || PN_IS_STR(ref)) return out;
  cur = potion_table_at(P, PN_NIL, p5_attrtab, ref);
  if (PN_IS_TUPLE(cur)) for (i = 0; i < PN_TUPLE_LEN(cur); i++) out = PN_PUSH(out, PN_TUPLE_AT(cur, i));
  stash = p5_class_of(P, ref);
  if (stash == PN_NIL && PN_IS_STR(p5_sub_regname(P, ref)) && strstr(PN_STR_PTR(p5_sub_regname(P, ref)), "::")) {
    PN nm = p5_sub_regname(P, ref);
    const char *s = PN_STR_PTR(nm), *e = s + PN_STR_LEN(nm);
    while (e > s + 1 && !(e[-1] == ':' && e[-2] == ':')) e--;
    stash = potion_str2(P, PN_STR_PTR(nm), (e - 2) - PN_STR_PTR(nm));
  }
  snprintf(mb, sizeof mb, "FETCH_%s_ATTRIBUTES", p5_attr_type(P, ref));
  m = p5_pkg_meth(P, stash, mb);
  if (m != PN_NIL) {
    PN r = p5_invoke(P, m, ref, PN_NIL);
    if (PN_IS_TUPLE(r)) { for (i = 0; i < PN_TUPLE_LEN(r); i++) out = PN_PUSH(out, PN_TUPLE_AT(r, i)); }
    else if (r != PN_NIL) out = PN_PUSH(out, r);
  }
  /* a list result (P5_LISTUNIQ): join/print/args splice it; an empty one is undef in scalar context (P5_LISTUNIQ_C) */
  ((struct PNObject *)potion_fwd(out))->uniq = PN_TUPLE_LEN(out) ? 0xFFFFFFFEu : 0xFFFFFFFFu;
  return out;
}

/* p5ctypecheck(TYPE, ARGS, I, FIELD, CLASS): the constructor argument I of a typed field (has int $i) */
static const char *p5_cvaltype(PN v) {
  if (v == PN_NIL) return "Undef";
  if (PN_IS_INT(v) || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TBIGINT)) return "Int";
  if (PN_IS_DBL(v)) return "Num";
  if (PN_IS_STR(v)) return "Str";
  if (PN_IS_BOOL(v)) return "Bool";
  return "Ref";
}
/* p5csub(NAME): the sub NAME of a cperl class is no method */
static PN p5_csub(Potion *P, PN cl, PN self, PN name) {
  p5_csubs_n++;
  potion_table_put(P, PN_NIL, p5_csubs, name, PN_TRUE); /* by name: the sub may be defined later (it uses a file lexical) */
  return PN_NIL;
}
static int p5_types_strict; /* use types 'strict' was run: Mu::new type errors die */
static PN p5_ctypecheck(Potion *P, PN cl, PN self, PN type, PN args, PN idx, PN field, PN cls) {
  char tb[32], msg[256];
  const char *vt, *t;
  PN v;
  int ok;
  if (!PN_IS_TUPLE(args) || !PN_IS_INT(idx) || PN_INT(idx) >= (long)PN_TUPLE_LEN(args)) return PN_NIL;
  v = PN_TUPLE_AT(args, PN_INT(idx));
  snprintf(tb, sizeof tb, "%s", PN_IS_STR(type) ? PN_STR_PTR(type) : "");
  t = tb;
  vt = p5_cvaltype(v);
  if (!strcasecmp(t, "int") || !strcasecmp(t, "uint") || !strncmp(t, "int", 3) || !strncmp(t, "uint", 4) || !strcmp(t, "long") || !strcmp(t, "short") || !strcmp(t, "char") || !strcmp(t, "size_t"))
    ok = !strcmp(vt, "Int") && (!(t[0] == 'u' || t[0] == 'U') || PN_INT(v) >= 0);
  else if (!strcasecmp(t, "num") || !strcmp(t, "double") || !strcmp(t, "float") || !strcmp(t, "Numeric"))
    ok = !strcmp(vt, "Int") || !strcmp(vt, "Num");
  else if (!strcasecmp(t, "str")) ok = !strcmp(vt, "Str") || !strcmp(vt, "Int") || !strcmp(vt, "Num");
  else ok = 1; /* a class type: not checked */
  if (ok || v == PN_NIL) return PN_NIL;
  snprintf(msg, sizeof msg, "Type of arg %s to %s should be %s (not %s)\n", PN_IS_STR(field) ? PN_STR_PTR(field) : "?",
           PN_IS_STR(cls) ? PN_STR_PTR(cls) : "?", t, vt);
  if (!p5_types_strict) return potion_send(P->lobby, PN_STR("warn"), potion_str(P, msg)), PN_NIL; /* cperl: a warning */
  return p5_die_msg(P, potion_str(P, msg));
}
static PN p5_typesstrict(Potion *P, PN cl, PN self, PN on) { p5_types_strict = PN_TEST(on); return PN_NIL; }

/* ---- multi dispatch: p5multi(DISPATCHER, CANDIDATE, TYPES, MIN, MAX, ISMETHOD) (the parser's p5_multi_reg) ----
 * p5_multis: "Pkg::name" => tuple of candidates (name, types tuple, min, max (-1: slurpy), ismethod); the dispatcher is a
 * native closure under the short name, which picks the candidate by the run-time types of the arguments, left to right
 * without backtracking: the smallest type distance of the first argument, then of the second, .. ; ties: the closer class
 * of a method, the fewer optional parameters, the first declared. */
static PN p5_multi_stub(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7, PN a8, PN a9, PN a10, PN a11);
static int p5_mdisp(PN m) { return PN_IS_PTR(m) && PN_TYPE(m) == PN_TCLOSURE && PN_CLOSURE(potion_fwd(m))->method == (PN_F)p5_multi_stub; }
static const char *p5_mt_argtype(Potion *P, PN v, char *b, size_t n) {
  PN cls = p5_class_of(P, v);
  if (cls != PN_NIL) { snprintf(b, n, "%s", PN_STR_PTR(cls)); return b; }
  if (v == PN_NIL || v == PN_P5NOARG) return "Undef";
  if (PN_IS_INT(v) || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TBIGINT)) return "Int";
  if (PN_IS_DBL(v)) return "Num";
  if (PN_IS_STR(v)) return "Str";
  if (*p5_reftype(v)) return p5_reftype(v);
  return "SCALAR";
}
static int p5_mt_dist(Potion *P, const char *t, PN v) {
  PN cls = p5_class_of(P, v);
  int isint = PN_IS_INT(v) || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TBIGINT);
  if (!*t || !strcmp(t, "Any")) return 1000;
  if (!strcmp(t, "Mu")) return 999;
  if (!strcmp(t, "Int")) return isint && cls == PN_NIL ? 0 : -1;
  if (!strcmp(t, "UInt")) return isint && cls == PN_NIL && (!PN_IS_INT(v) || PN_INT(v) >= 0) ? 1 : -1; /* (cperl: Int is closer) */
  if (!strcmp(t, "Num") || !strcmp(t, "Numeric")) return cls != PN_NIL ? -1 : isint ? 2 : PN_IS_DBL(v) ? 0 : -1;
  if (!strcmp(t, "Str")) return cls != PN_NIL ? (p5_overload_find(P, v, "\"\"") != PN_NIL ? 1 : -1) : PN_IS_STR(v) ? 0 : -1;
  if (!strcmp(t, "Scalar")) return cls == PN_NIL && !PN_IS_TUPLE(v) && !PN_IS_TABLE(v) ? 50 : -1;
  if (cls != PN_NIL) {
    PN lin[P5_MAXLIN];
    int n = p5_mro(P, cls, lin), k;
    for (k = 0; k < n; k++) if (!strcmp(PN_STR_PTR(lin[k]), t)) return k;
  }
  if (!strcmp(t, p5_reftype(v))) return 0; /* ARRAY, HASH, CODE */
  return -1;
}
static PN p5_multi_stub(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7, PN a8, PN a9, PN a10, PN a11) {
  PN a[12] = { a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11 };
  PN disp = PN_CLOSURE(potion_fwd(cl))->data[0], args = PN_TUP0(), cands = PN_TUP0(), corder = PN_TUP0(), best = PN_NIL;
  long n = 0, i, nc, k, j;
  int ismeth = 0;
  char dn[192], sn[128], pk[128];
  snprintf(dn, sizeof dn, "%s", PN_STR_PTR(disp));
  { const char *e = strrchr(dn, ':'); snprintf(sn, sizeof sn, "%s", e ? e + 1 : dn); snprintf(pk, sizeof pk, "%.*s", e ? (int)(e - 1 - dn) : 4, e ? dn : "main"); }
  { PN cur = potion_table_at(P, PN_NIL, p5_subs, disp); /* undef &name: the dispatcher went too */
    if (p5_is_undef_stub(cur)) return p5_undef_stub(P, cur, PN_NIL); }
  while (n < 12 && a[n] != PN_P5NOARG) n++;
  if (n == 12 && PN_IS_TUPLE(a[11]) && PN_TUPLE_LEN(a[11]) >= 1 && PN_TUPLE_AT(a[11], 0) == PN_P5REST) {
    for (i = 0; i < 11; i++) args = PN_PUSH(args, a[i]);
    for (i = 1; i < (long)PN_TUPLE_LEN(a[11]); i++) args = PN_PUSH(args, PN_TUPLE_AT(a[11], i));
  } else {
    if (n == 12 && !P->p5args) { n = 8; while (n > 0 && a[n - 1] == PN_NIL) n--; }
    for (i = 0; i < n; i++) args = PN_PUSH(args, a[i]);
  }
  { PN own = potion_table_at(P, PN_NIL, p5_multis, disp);
    ismeth = PN_IS_TUPLE(own) && PN_TUPLE_LEN(own) && PN_TUPLE_AT(PN_TUPLE_AT(own, 0), 4) == PN_NUM(1); }
  if (ismeth) { /* the candidates along the C3 order of the dispatcher's class */
    PN lin[P5_MAXLIN];
    int nl = potion_c3_linearize(P, potion_str(P, pk), p5_parents, NULL, lin);
    if (nl < 0) nl = p5_mro(P, potion_str(P, pk), lin);
    for (k = 0; k < nl; k++) {
      char kb[256];
      PN cs;
      snprintf(kb, sizeof kb, "%s::%s", PN_STR_PTR(lin[k]), sn);
      cs = potion_table_at(P, PN_NIL, p5_multis, potion_str(P, kb));
      if (PN_IS_TUPLE(cs)) for (j = 0; j < (long)PN_TUPLE_LEN(cs); j++) { cands = PN_PUSH(cands, PN_TUPLE_AT(cs, j)); corder = PN_PUSH(corder, PN_NUM(k)); }
    }
  } else {
    PN cs = potion_table_at(P, PN_NIL, p5_multis, disp);
    if (PN_IS_TUPLE(cs)) for (j = 0; j < (long)PN_TUPLE_LEN(cs); j++) { cands = PN_PUSH(cands, PN_TUPLE_AT(cs, j)); corder = PN_PUSH(corder, PN_NUM(0)); }
  }
  nc = (long)PN_TUPLE_LEN(cands);
  { long off = ismeth ? 1 : 0, na = (long)PN_TUPLE_LEN(args) - off, bi = -1;
    int dist[64][16], ok[64];
    for (k = 0; k < nc && k < 64; k++) { /* applicable: the arity, every typed argument */
      PN c = PN_TUPLE_AT(cands, k), ty = PN_TUPLE_AT(c, 1);
      long mn = PN_INT(PN_TUPLE_AT(c, 2)), mx = PN_INT(PN_TUPLE_AT(c, 3));
      ok[k] = na >= mn && (mx < 0 || na <= mx);
      for (i = 0; ok[k] && i < na && i < 16; i++) {
        char tb[64];
        snprintf(tb, sizeof tb, "%s", i < (long)PN_TUPLE_LEN(ty) ? PN_STR_PTR(PN_TUPLE_AT(ty, i)) : "Any");
        dist[k][i] = p5_mt_dist(P, tb, PN_TUPLE_AT(args, off + i));
        if (dist[k][i] < 0) ok[k] = 0;
      }
    }
    for (k = 0; k < nc && k < 64; k++) { /* left to right: a smaller distance of an earlier argument decides */
      int better = 0;
      if (!ok[k]) continue;
      if (bi < 0) better = 1;
      else {
        for (i = 0; i < na && i < 16 && !better; i++) {
          if (dist[k][i] < dist[bi][i]) better = 1;
          else if (dist[k][i] > dist[bi][i]) break;
        }
        if (!better && i >= na) { /* equal: the closer class, the fewer optional parameters */
          long ok_ = PN_INT(PN_TUPLE_AT(corder, k)), ob = PN_INT(PN_TUPLE_AT(corder, bi));
          long mk = PN_INT(PN_TUPLE_AT(PN_TUPLE_AT(cands, k), 3)), mb = PN_INT(PN_TUPLE_AT(PN_TUPLE_AT(cands, bi), 3));
          if (ok_ < ob || (ok_ == ob && mk >= 0 && (mb < 0 || mk < mb))) better = 1;
        }
      }
      if (better) bi = k;
    }
    if (bi >= 0) best = PN_TUPLE_AT(cands, bi);
    if (getenv("P2_MULTI_DEBUG")) {
      fprintf(stderr, "multi %s: %ld args, %ld candidates\n", dn, na, nc);
      for (k = 0; k < nc && k < 64; k++) { PN c = PN_TUPLE_AT(cands, k); fprintf(stderr, "  %s min %ld max %ld ok %d ntypes %ld\n", PN_STR_PTR(PN_TUPLE_AT(c, 0)),
        PN_INT(PN_TUPLE_AT(c, 2)), PN_INT(PN_TUPLE_AT(c, 3)), ok[k], (long)PN_TUPLE_LEN(PN_TUPLE_AT(c, 1))); }
    }
  }
  if (best == PN_NIL) {
    char msg[512], tb[64];
    long l;
    l = snprintf(msg, sizeof msg, "No matching multi %s for %s(", ismeth ? "method" : "subroutine", dn);
    for (i = 0; i < (long)PN_TUPLE_LEN(args) && l < (long)sizeof msg - 80; i++)
      l += snprintf(msg + l, sizeof msg - l, "%s%s", i ? ", " : "", p5_mt_argtype(P, PN_TUPLE_AT(args, i), tb, sizeof tb));
    snprintf(msg + l, sizeof msg - l, ")\n");
    return p5_die_msg(P, potion_str(P, msg));
  }
  { PN m = p5_sub_ref(P, cl, self, PN_NIL, PN_TUPLE_AT(best, 0));
    if (m == PN_NIL) return p5_die_msg(P, PN_STRCAT("Undefined multi candidate ", PN_STR_PTR(PN_TUPLE_AT(best, 0))));
    return potion_send(m, PN_STR("p5callv"), args); }
}
static PN p5_multi(Potion *P, PN cl, PN self, PN disp, PN cand, PN types, PN mn, PN mx, PN ismeth, PN unused) {
  PN cs, ty = PN_TUP0(), cur, c;
  const char *t = PN_STR_PTR(types);
  long i, b = 0, len = PN_STR_LEN(types);
  char key[192], tb[512];
  snprintf(key, sizeof key, "%s%s", strstr(PN_STR_PTR(disp), "::") ? "" : "main::", PN_STR_PTR(disp)); /* main's subs: main::name */
  snprintf(tb, sizeof tb, "%s", t);
  for (i = 0; i <= len; i++)
    if (i == len || tb[i] == '\001') { if (i > b) ty = PN_PUSH(ty, potion_str2(P, tb + b, i - b)); b = i + 1; }
  cs = potion_table_at(P, PN_NIL, p5_multis, potion_str(P, key));
  cur = potion_table_at(P, PN_NIL, p5_subs, potion_str(P, key));
  if (cur != PN_NIL && !p5_mdisp(cur) && !PN_IS_TUPLE(cs)) {
    char eb[300], cn[160];
    const char *e = strrchr(PN_STR_PTR(cand), ':');
    snprintf(cn, sizeof cn, "%s", e ? e + 1 : PN_STR_PTR(cand));
    snprintf(eb, sizeof eb, "Cannot add multi candidate %s to the non-multi subroutine %s\n", cn, key);
    return p5_die_msg(P, potion_str(P, eb));
  }
  if (!PN_IS_TUPLE(cs)) cs = PN_TUP0();
  for (i = 0; i < (long)PN_TUPLE_LEN(cs); i++)
    if (!strcmp(PN_STR_PTR(PN_TUPLE_AT(PN_TUPLE_AT(cs, i), 0)), PN_STR_PTR(cand))) {
      char eb[300], cn[160];
      const char *e = strrchr(PN_STR_PTR(cand), ':');
      snprintf(cn, sizeof cn, "%s", e ? e + 1 : PN_STR_PTR(cand));
      snprintf(eb, sizeof eb, "Duplicate multi candidate %s\n", cn);
      return p5_die_msg(P, potion_str(P, eb));
    }
  c = PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(), cand), ty), mn), mx), ismeth);
  cs = PN_PUSH(cs, c);
  potion_table_put(P, PN_NIL, p5_multis, potion_str(P, key), cs);
  if (cur == PN_NIL || !p5_mdisp(cur)) {
    PN d;
    if (p5_multi_sig == PN_NIL) { long k; potion_gc_root(P, &p5_multi_sig); p5_multi_sig = PN_PUSH(PN_TUP0(), PN_NUM('|'));
      for (k = 0; k < 12; k++) { char nm[8]; snprintf(nm, sizeof nm, "a%ld", k);
        p5_multi_sig = PN_PUSH(PN_PUSH(PN_PUSH(p5_multi_sig, potion_str(P, nm)), PN_NUM(':')), PN_P5NOARG); } }
    d = potion_closure_new(P, (PN_F)p5_multi_stub, p5_multi_sig, 1);
    PN_CLOSURE(potion_fwd(d))->data[0] = potion_str(P, key); PN_TOUCH(d);
    p5_defsub(P, PN_NIL, PN_NIL, potion_str(P, key), d, PN_NIL);
  }
  return PN_NIL;
}
/* p5multicompose(CLASS, ROLE): the multi candidates of ROLE are CLASS's too */
static PN p5_multi_compose(Potion *P, PN cl, PN self, PN cls, PN role) {
  struct PNTable *t = (struct PNTable *)potion_fwd(p5_multis);
  PN keys = PN_TUP0();
  unsigned k;
  PN_SIZE i, j;
  char pfx[160];
  snprintf(pfx, sizeof pfx, "%s::", PN_STR_PTR(role));
  for (k = kh_begin(t); k != kh_end(t); k++)
    if (kh_exist(PN, t, k) && PN_IS_STR(kh_key(PN, t, k)) && !strncmp(PN_STR_PTR(kh_key(PN, t, k)), pfx, strlen(pfx)))
      keys = PN_PUSH(keys, kh_key(PN, t, k));
  for (i = 0; i < PN_TUPLE_LEN(keys); i++) {
    PN cs = potion_table_at(P, PN_NIL, p5_multis, PN_TUPLE_AT(keys, i));
    char dk[192];
    snprintf(dk, sizeof dk, "%s::%s", PN_STR_PTR(cls), PN_STR_PTR(PN_TUPLE_AT(keys, i)) + strlen(pfx));
    for (j = 0; PN_IS_TUPLE(cs) && j < PN_TUPLE_LEN(cs); j++) {
      PN c = PN_TUPLE_AT(cs, j), ty = PN_TUPLE_AT(c, 1), tj;
      PN_SIZE q;
      char tb[512];
      long l = 0;
      tb[0] = 0;
      for (q = 0; q < PN_TUPLE_LEN(ty) && l < (long)sizeof tb - 64; q++) l += snprintf(tb + l, sizeof tb - l, "%s%s", q ? "\001" : "", PN_STR_PTR(PN_TUPLE_AT(ty, q)));
      tj = potion_str(P, tb);
      p5_multi(P, cl, self, potion_str(P, dk), PN_TUPLE_AT(c, 0), tj, PN_TUPLE_AT(c, 2), PN_TUPLE_AT(c, 3), PN_TUPLE_AT(c, 4), PN_NIL);
    }
  }
  return PN_NIL;
}

/* ---- cperl ffi: the C layout of native classes (class :native, is repr(CStruct|CUnion|CPointer)) ----
 * p5ffilayout(CLASS, KIND, "$x int,$y int") is emitted by the parser (p5_cclass_end); ffi::sizeof(CLASS|OBJ) and
 * ffi::offsetof(CLASS, FIELD) read it. x86-64/AArch64 sizes, the alignment of a field is its size. */
static PN p5_ffi_layouts; /* class name -> (size, (field, offset)..) */
static char p5_ffi_tchar(const char *t) { /* the core/ffi.c type character of a native type name; 0 a class */
  static const char *const m[] = { "char", "c", "int8", "c", "uint8", "C", "bool", "b", "short", "s", "int16", "s", "uint16", "S",
    "int", "i", "int32", "i", "uint", "I", "uint32", "I", "long", "l", "int64", "l", "uint64", "L", "size_t", "L", "float", "f",
    "double", "d", "num", "d", "longlong", "l", "ulonglong", "L", "ptr", "p", "str", "z", "void", "v", NULL };
  int i;
  for (i = 0; m[i]; i += 2) if (!strcmp(m[i], t)) return m[i + 1][0];
  return 0;
}
static long p5_ffi_tsize(const char *t) {
  if (!strcmp(t, "char") || !strcmp(t, "int8") || !strcmp(t, "uint8") || !strcmp(t, "bool")) return 1;
  if (!strcmp(t, "short") || !strcmp(t, "int16") || !strcmp(t, "uint16")) return 2;
  if (!strcmp(t, "int") || !strcmp(t, "uint") || !strcmp(t, "int32") || !strcmp(t, "uint32") || !strcmp(t, "float")) return 4;
  return 8; /* long int64 uint64 size_t double num ptr str, CPointer classes */
}
static PN p5_ffi_layout(Potion *P, PN cl, PN self, PN name, PN kind, PN spec) {
  char sb[2048], *f, *save = NULL;
  long off = 0, size = 0, align = 1;
  int k = PN_IS_STR(kind) ? PN_STR_PTR(kind)[0] : 's';
  PN fields = PN_TUP0();
  snprintf(sb, sizeof sb, "%s", PN_IS_STR(spec) ? PN_STR_PTR(spec) : "");
  for (f = strtok_r(sb, ",", &save); f; f = strtok_r(NULL, ",", &save)) {
    char *sp = strchr(f, ' ');
    long sz;
    if (!sp) continue;
    *sp = 0;
    sz = p5_ffi_tsize(sp + 1);
    if (sz > align) align = sz;
    if (k == 'u') {
      fields = PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(fields, potion_str(P, f)), PN_NUM(0)), PN_NUM(p5_ffi_tchar(sp + 1))), potion_str(P, sp + 1));
      if (sz > size) size = sz;
      continue;
    }
    off = (off + sz - 1) / sz * sz;
    fields = PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(fields, potion_str(P, f)), PN_NUM(off)), PN_NUM(p5_ffi_tchar(sp + 1))), potion_str(P, sp + 1));
    off += sz;
  }
  if (k == 's') size = off;
  if (k == 'p') size = 8;
  size = (size + align - 1) / align * align;
  if (!p5_ffi_layouts) { p5_ffi_layouts = potion_table_empty(P); potion_gc_root(P, &p5_ffi_layouts); }
  potion_table_put(P, PN_NIL, p5_ffi_layouts, name, PN_PUSH(PN_PUSH(PN_TUP0(), PN_NUM(size)), fields));
  return PN_NIL;
}
static PN p5_ffi_find(Potion *P, PN x) {
  PN n = x;
  if (!p5_ffi_layouts) return PN_NIL;
  if (!PN_IS_STR(n)) { n = p5_class_of(P, x); if (!PN_IS_STR(n)) return PN_NIL; }
  return potion_table_at(P, PN_NIL, p5_ffi_layouts, n);
}
static PN p5_ffi_sizeof(Potion *P, PN cl, PN self, PN x) {
  PN l = p5_ffi_find(P, x);
  return PN_IS_TUPLE(l) ? PN_TUPLE_AT(l, 0) : PN_NIL;
}
static PN p5_ffi_offsetof(Potion *P, PN cl, PN self, PN x, PN field) {
  PN l = p5_ffi_find(P, x), fs;
  char fb[64];
  PN_SIZE i;
  if (!PN_IS_TUPLE(l) || !PN_IS_STR(field)) return PN_NIL;
  snprintf(fb, sizeof fb, "%s%s", PN_STR_PTR(field)[0] == '$' ? "" : "$", PN_STR_PTR(field));
  fs = PN_TUPLE_AT(l, 1);
  for (i = 0; i + 3 < PN_TUPLE_LEN(fs); i += 4)
    if (!strcmp(PN_STR_PTR(PN_TUPLE_AT(fs, i)), fb)) return PN_TUPLE_AT(fs, i + 1);
  return PN_NIL;
}
/* ---- extern sub NAME (Type $a, ..) :RET [:symbol("sym")]; (the parser makes it a sub calling p5extern) ----
 * Native type arguments convert as core/ffi.c does; an object of a CStruct/CUnion class is passed as a pointer to a C copy
 * of its fields, which is copied back after the call; a repr(CPointer) object is its address (slot 0); undef is NULL. A
 * returned pointer of a class type is a new object (NULL is undef). */
static PN p5_ffi_num(Potion *P, PN v) {
  if (PN_IS_NUM(v)) return v;
  if (v == PN_NIL || v == PN_FALSE) return PN_ZERO;
  if (PN_IS_STR(v)) { const char *q = PN_STR_PTR(v); char *e; double d = strtod(q, &e);
    return strchr(q, '.') || strchr(q, 'e') ? potion_double(P, d) : PN_NUM((int64_t)strtoll(q, NULL, 10)); }
  return PN_ZERO;
}
static PN p5_ffi_die(Potion *P, const char *m) { return potion_send(P->lobby, PN_STR("die"), potion_str(P, m)); }
static int p5_ffi_isnum(PN v) {
  const char *s;
  if (!PN_IS_STR(v)) return 1;
  s = PN_STR_PTR(v);
  while (*s == ' ') s++;
  if (*s == '-' || *s == '+') s++;
  return *s >= '0' && *s <= '9';
}
/* the fields of obj into buf (NULL: only the checks); strs collects the strdup'ed strings */
static const char *p5_ffi_put(Potion *P, PN obj, PN cls, PN lay, char *buf, char **strs, int *ns, char *eb, size_t en) {
  PN fs = PN_TUPLE_AT(lay, 1);
  PN_SIZE i;
  for (i = 0; i + 3 < PN_TUPLE_LEN(fs); i += 4) {
    long j = i / 4, off = PN_INT(PN_TUPLE_AT(fs, i + 1));
    char tc = (char)PN_INT(PN_TUPLE_AT(fs, i + 2));
    PN v = PN_IS_TUPLE(obj) && j < (long)PN_TUPLE_LEN(obj) ? PN_TUPLE_AT(obj, j) : PN_NIL;
    char *at = buf + off;
    if (tc && tc != 'z' && tc != 'p' && !p5_ffi_isnum(v)) {
      snprintf(eb, en, "Type of field %s in %s must be a number (not str)", PN_STR_PTR(PN_TUPLE_AT(fs, i)), PN_STR_PTR(cls));
      return eb;
    }
    if (!buf) continue;
    if (tc == 0 || tc == 'p') { /* a CPointer object field: its address */
      PN a = tc == 0 && PN_IS_TUPLE(v) && PN_TUPLE_LEN(v) ? PN_TUPLE_AT(v, 0) : v;
      uint64_t u = 0;
      if (a != PN_NIL) potion_big_to_u64(PN_IS_INT(a) || PN_IS_BIG(a) ? a : p5_ffi_num(P, a), &u);
      memcpy(at, &u, 8);
    } else if (tc == 'z') {
      char *sv = NULL;
      if (v != PN_NIL) { sv = strdup(PN_STR_PTR(p5_tostr(P, v))); if (*ns < 32) strs[(*ns)++] = sv; }
      memcpy(at, &sv, sizeof sv);
    } else if (tc == 'f' || tc == 'd') {
      PN nv = p5_ffi_num(P, v == PN_NIL ? PN_ZERO : v);
      double d = PN_IS_DBL(nv) ? PN_DBL(nv) : (double)PN_INT(nv);
      if (tc == 'f') { float fl = (float)d; memcpy(at, &fl, 4); } else memcpy(at, &d, 8);
    } else {
      PN nv = p5_ffi_num(P, v == PN_NIL ? PN_ZERO : v);
      int64_t x = PN_IS_INT(nv) ? PN_INT(nv) : PN_IS_DBL(nv) ? (int64_t)PN_DBL(nv) : 0;
      uint64_t u;
      if (PN_IS_BIG(nv) && potion_big_to_u64(nv, &u)) x = (int64_t)u;
      memcpy(at, &x, potion_ffi_size(tc)); /* little endian: the low bytes */
    }
  }
  return NULL;
}
static PN p5_ffi_newptr(Potion *P, PN cls, uint64_t addr) {
  if (!addr) return PN_NIL;
  return p5_bless(P, PN_NIL, PN_NIL, PN_PUSH(PN_TUP0(), potion_big_from_u64(P, addr)), cls);
}
/* the fields read from buf into a tuple (a new object's or obj's own) */
static PN p5_ffi_get(Potion *P, PN obj, PN lay, const char *buf) {
  PN fs = PN_TUPLE_AT(lay, 1);
  PN_SIZE i;
  for (i = 0; i + 3 < PN_TUPLE_LEN(fs); i += 4) {
    long j = i / 4, off = PN_INT(PN_TUPLE_AT(fs, i + 1));
    char tc = (char)PN_INT(PN_TUPLE_AT(fs, i + 2));
    const char *at = buf + off;
    PN v;
    if (tc == 0) { uint64_t u; memcpy(&u, at, 8); v = p5_ffi_newptr(P, PN_TUPLE_AT(fs, i + 3), u); }
    else if (tc == 'z') { const char *sv; memcpy(&sv, at, sizeof sv); v = sv ? potion_str(P, sv) : PN_NIL; }
    else if (tc == 'd') { double d; memcpy(&d, at, 8); v = potion_double(P, d); }
    else if (tc == 'f') { float fl; memcpy(&fl, at, 4); v = potion_double(P, fl); }
    else {
      int64_t x = 0;
      switch (tc) {
        case 'c': x = *(const int8_t *)at; break;
        case 'C': case 'b': x = *(const uint8_t *)at; break;
        case 's': { int16_t h; memcpy(&h, at, 2); x = h; break; }
        case 'S': { uint16_t h; memcpy(&h, at, 2); x = h; break; }
        case 'i': { int32_t w; memcpy(&w, at, 4); x = w; break; }
        case 'I': { uint32_t w; memcpy(&w, at, 4); x = w; break; }
        default: memcpy(&x, at, 8);
      }
      v = (x >= -((int64_t)1 << 61) && x < ((int64_t)1 << 61)) ? PN_NUM(x) : potion_big_from_i64(P, x);
    }
    while (PN_TUPLE_LEN(obj) <= (PN_SIZE)j) obj = PN_PUSH(obj, PN_NIL);
    PN_TUPLE_AT(obj, j) = v;
    PN_TOUCH(obj);
  }
  return obj;
}
static PN p5_extern(Potion *P, PN cl, PN self, PN name, PN lib, PN sym, PN ret, PN sig, PN args) {
  char sb[1024], types[32], eb[256], *f, *save = NULL, *strs[32], *bufs[16], fname[128], rname[64], lname[128];
  char pnames[16][48], ptypes[16][48];
  PN argv[16], bobj[16], blay[16], r, rlay = PN_NIL;
  int n = 0, ns = 0, nb = 0, k;
  void *fn;
  char rt;
  snprintf(fname, sizeof fname, "%s", PN_STR_PTR(name));
  snprintf(rname, sizeof rname, "%s", PN_IS_STR(ret) ? PN_STR_PTR(ret) : "void");
  snprintf(sb, sizeof sb, "%s", PN_IS_STR(sig) ? PN_STR_PTR(sig) : "");
  for (f = strtok_r(sb, ",", &save); f && n < 15; f = strtok_r(NULL, ",", &save)) {
    char *sp;
    while (*f == ' ') f++;
    sp = strrchr(f, ' ');
    if (!sp) { snprintf(ptypes[n], 48, "%s", f); pnames[n][0] = 0; }
    else { *sp = 0; snprintf(ptypes[n], 48, "%s", f); snprintf(pnames[n], 48, "%s", sp + 1); }
    n++;
  }
  snprintf(lname, sizeof lname, "%s", PN_IS_STR(lib) ? PN_STR_PTR(lib) : "");
  {
    void *h = NULL;
    if (*lname) {
      char cand[160];
      h = potion_ffi_open(lname);
      if (!h && !strchr(lname, '/') && !strstr(lname, ".so")) {
        snprintf(cand, sizeof cand, "lib%s.so", lname); h = potion_ffi_open(cand);
        if (!h) { snprintf(cand, sizeof cand, "lib%s.so.6", lname); h = potion_ffi_open(cand); }
      }
    } else h = potion_ffi_open(NULL);
    fn = potion_ffi_sym(h, PN_STR_PTR(sym));
  }
  if (!fn) { snprintf(eb, sizeof eb, "Undefined extern symbol %s for %s\n", PN_STR_PTR(sym), fname); return p5_ffi_die(P, eb); }
  rt = p5_ffi_tchar(rname);
  if (!rt) { rlay = p5_ffi_find(P, potion_str(P, rname)); rt = 'p'; }
  types[0] = rt;
  for (k = 0; k < n; k++) {
    PN v = PN_IS_TUPLE(args) && k < (long)PN_TUPLE_LEN(args) ? PN_TUPLE_AT(args, k) : PN_NIL;
    char tc = p5_ffi_tchar(ptypes[k]);
    if (!tc) { /* a class */
      PN lay = p5_ffi_find(P, potion_str(P, ptypes[k])), vc;
      tc = 'p';
      if (v == PN_NIL) { argv[k] = PN_ZERO; types[k + 1] = tc; continue; }
      vc = p5_class_of(P, v);
      if (!PN_IS_STR(vc) || strcmp(PN_STR_PTR(vc), ptypes[k])) {
        snprintf(eb, sizeof eb, "Type of arg %s to %s must be %s (not %s)", pnames[k], fname, ptypes[k],
                 PN_IS_STR(vc) ? PN_STR_PTR(vc) : "unblessed");
        goto fail;
      }
      if (!PN_IS_TUPLE(lay)) { snprintf(eb, sizeof eb, "%s is no native class\n", ptypes[k]); goto fail; }
      if (PN_INT(PN_TUPLE_AT(lay, 0)) == 8 && PN_TUPLE_LEN(PN_TUPLE_AT(lay, 1)) == 0) { /* CPointer: the address */
        argv[k] = PN_IS_TUPLE(v) && PN_TUPLE_LEN(v) ? PN_TUPLE_AT(v, 0) : PN_ZERO;
      } else {
        const char *e = p5_ffi_put(P, v, potion_str(P, ptypes[k]), lay, NULL, strs, &ns, eb, sizeof eb);
        char *b;
        if (e) goto fail;
        b = calloc(1, (size_t)PN_INT(PN_TUPLE_AT(lay, 0)) + 8);
        p5_ffi_put(P, v, potion_str(P, ptypes[k]), lay, b, strs, &ns, eb, sizeof eb);
        bufs[nb] = b; bobj[nb] = v; blay[nb] = lay; nb++;
        argv[k] = potion_big_from_u64(P, (uint64_t)(uintptr_t)b);
      }
    } else if (tc == 'z') { /* str: undef is no C string (use NULL only where allowed), a plain object is not a string */
      if (v == PN_NIL || (PN_IS_PTR(v) && !PN_IS_STR(v) && !PN_IS_NUM(v) && p5_class_of(P, v) != PN_NIL)) {
        if (v == PN_NIL || (p5_class_of(P, v) != PN_NIL && p5_overload_str(P, v) == PN_NIL)) {
          PN vc = v == PN_NIL ? PN_STR("undef") : p5_class_of(P, v);
          snprintf(eb, sizeof eb, "Type of arg %s to %s must be str (not %s)", pnames[k], fname, PN_STR_PTR(vc));
          goto fail;
        }
      }
      argv[k] = v == PN_NIL ? PN_NIL : p5_tostr(P, v); /* p5_tostr honours "" overloading; ffi.c's 'z' would call ->string */
    } else if (tc == 'f' || tc == 'd' || tc == 'b' || (tc >= 'a' && tc <= 'z' && strchr("cCbsSiIlL", tc))) {
      if (PN_IS_STR(v) && !p5_ffi_isnum(v)) {
        snprintf(eb, sizeof eb, "Type of arg %s to %s must be %s (not str)", pnames[k], fname, ptypes[k]);
        goto fail;
      }
      argv[k] = v;
    } else argv[k] = v;
    types[k + 1] = tc;
  }
  types[n + 1] = 0;
  r = potion_ffi_call(P, fn, types, n, argv, eb, sizeof eb);
  if (eb[0]) { strncat(eb, "\n", sizeof eb - strlen(eb) - 1); goto fail; }
  if (PN_IS_TUPLE(rlay)) { /* a pointer to a struct (or a CPointer handle) */
    uint64_t u = 0;
    if (r != PN_NIL) potion_big_to_u64(r, &u);
    if (!u) r = PN_NIL;
    else if (PN_INT(PN_TUPLE_AT(rlay, 0)) == 8 && PN_TUPLE_LEN(PN_TUPLE_AT(rlay, 1)) == 0) r = p5_ffi_newptr(P, potion_str(P, rname), u);
    else r = p5_bless(P, PN_NIL, PN_NIL, p5_ffi_get(P, PN_TUP0(), rlay, (const char *)(uintptr_t)u), potion_str(P, rname));
  } else if (rt == 'p' && r == PN_NIL) r = PN_ZERO;
  for (k = 0; k < nb; k++) p5_ffi_get(P, bobj[k], blay[k], bufs[k]); /* copied back into the objects */
  for (k = 0; k < nb; k++) free(bufs[k]);
  for (k = 0; k < ns; k++) free(strs[k]);
  return r;
fail:
  for (k = 0; k < nb; k++) free(bufs[k]);
  for (k = 0; k < ns; k++) free(strs[k]);
  return p5_ffi_die(P, eb);
}

/* p5strop(OP, A, B): eq ne lt gt le ge cmp of a program that overloads one of them or cmp (the parser emits it then,
 * p5_strcmp_ovl): the operator's own overload, else cmp's (swapped for the right operand), else the strings */
static PN p5_strop(Potion *P, PN cl, PN self, PN op, PN a, PN b) {
  char o[8];
  PN m, r;
  long c;
  int swap = 0;
  snprintf(o, sizeof o, "%s", PN_IS_STR(op) ? PN_STR_PTR(op) : "eq");
  if ((m = p5_overload_find(P, a, o)) == PN_NIL && (m = p5_overload_find(P, b, o)) != PN_NIL) swap = 1;
  if (m != PN_NIL) return potion_send(m, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(swap ? b : a), swap ? a : b), swap ? PN_NUM(1) : PN_STR0));
  swap = 0;
  if ((m = p5_overload_find(P, a, "cmp")) == PN_NIL && (m = p5_overload_find(P, b, "cmp")) != PN_NIL) swap = 1;
  if (m != PN_NIL) {
    r = potion_send(m, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(swap ? b : a), swap ? a : b), swap ? PN_NUM(1) : PN_STR0));
    c = PN_IS_INT(r) ? PN_INT(r) : PN_IS_DBL(r) ? (PN_DBL(r) > 0) - (PN_DBL(r) < 0) : PN_TEST(r) ? 1 : 0;
  } else {
    PN sa = p5_tostr(P, a), sb = p5_tostr(P, b);
    size_t la = PN_STR_LEN(sa), lb = PN_STR_LEN(sb);
    int k = memcmp(PN_STR_PTR(sa), PN_STR_PTR(sb), la < lb ? la : lb);
    c = k ? (k > 0) - (k < 0) : (la > lb) - (la < lb);
  }
  if (!strcmp(o, "cmp")) return PN_NUM(c);
  return PN_BOOL(!strcmp(o, "eq") ? c == 0 : !strcmp(o, "ne") ? c != 0 : !strcmp(o, "lt") ? c < 0 : !strcmp(o, "gt") ? c > 0
                 : !strcmp(o, "le") ? c <= 0 : c >= 0);
}

void p5_oo_init(Potion *P) {
  potion_method(P->lobby, "p5strop", p5_strop, "op=o,a=o,b=o");
  potion_method(P->lobby, "p5ffilayout", p5_ffi_layout, "n=o,k=o,s=o");
  potion_method(P->lobby, "ffi::sizeof", p5_ffi_sizeof, "x=o");
  potion_method(P->lobby, "ffi::offsetof", p5_ffi_offsetof, "x=o,f=o");
  potion_method(P->lobby, "p5extern", p5_extern, "n=o,l=o,s=o,r=o,g=o,a=o");
  potion_method(P->lobby, "p5typesstrict", p5_typesstrict, "on=o");
  p5_ovl = potion_table_empty(P); potion_gc_root(P, &p5_ovl);
  potion_method(P->lobby, "p5overload", p5_overload, "pkg=o,list=o");
  potion_method(P->lobby, "p5str", p5_str_m, 0);
  P->numcmp_hook = p5_numcmp_hook;
  { PN vts[2] = { PN_VTABLE(PN_TTABLE), PN_VTABLE(PN_TTUPLE) }; int i;
    for (i = 0; i < 2; i++) {
      potion_method(vts[i], "+", p5_ovl_add, "other=o");
      potion_method(vts[i], "-", p5_ovl_sub, "other=o");
      potion_method(vts[i], "*", p5_ovl_mul, "other=o");
      potion_method(vts[i], "/", p5_ovl_div, "other=o");
      potion_method(vts[i], "%", p5_ovl_rem, "other=o");
      potion_method(vts[i], "**", p5_ovl_pow, "other=o");
    } }
  p5_c3tab = potion_table_empty(P); potion_gc_root(P, &p5_c3tab);
  potion_method(P->lobby, "p5mro", p5_set_mro, "pkg=o,kind=o");
  potion_method(P->lobby, "mro::set_mro", p5_set_mro, "pkg=o,kind=o");
  potion_method(P->lobby, "mro::get_mro", p5_get_mro, "pkg=o");
  potion_method(P->lobby, "mro::get_isarev", p5_get_isarev, "pkg=o");
  potion_method(P->lobby, "mro::is_universal", p5_is_universal, "pkg=o");
  potion_method(P->lobby, "p5next", p5_next, "pkg=o,sub=o,kind=o,inv=o,args=o");
  p5_blessed = potion_table_empty(P); potion_gc_root(P, &p5_blessed);
  p5_subs = potion_table_empty(P);    potion_gc_root(P, &p5_subs);
  p5_attrtab = potion_table_empty(P); potion_gc_root(P, &p5_attrtab);
  potion_method(P->lobby, "p5attrcode", p5_attr_code, "name=o,pkg=o,at=o,attrs=o");
  potion_method(P->lobby, "p5attranon", p5_attr_anon, "code=o,pkg=o,at=o,attrs=o");
  potion_method(P->lobby, "p5attrvar", p5_attr_var, "type=o,pkg=o,at=o,attrs=o");
  potion_method(P->lobby, "p5attrimport", p5_attr_import, "at=o,args=o");
  potion_method(P->lobby, "attributes::get", p5_attr_get, "ref=o");
  potion_method(P->lobby, "p5ctypecheck", p5_ctypecheck, "type=o,args=o,idx=o,field=o,cls=o");
  p5_csubs = potion_table_empty(P); potion_gc_root(P, &p5_csubs);
  potion_method(P->lobby, "p5csub", p5_csub, "name=o");
  p5_combs = potion_table_empty(P); potion_gc_root(P, &p5_combs);
  p5_combstk = PN_TUP0(); potion_gc_root(P, &p5_combstk);
  potion_method(P->lobby, "p5comb", p5_comb, "name=o");
  p5_multis = potion_table_empty(P); potion_gc_root(P, &p5_multis);
  potion_method(P->lobby, "p5multi", p5_multi, "disp=o,cand=o,types=o,mn=o,mx=o,ismeth=o,x=o");
  potion_method(P->lobby, "p5multicompose", p5_multi_compose, "cls=o,role=o");
  p5_globsubs = potion_table_empty(P); potion_gc_root(P, &p5_globsubs);
  p5_isa = potion_table_empty(P);     potion_gc_root(P, &p5_isa);
  p5_isa_share = potion_table_empty(P); potion_gc_root(P, &p5_isa_share);
  p5_alias = potion_table_empty(P);   potion_gc_root(P, &p5_alias);
  p5_stashes = potion_table_empty(P); potion_gc_root(P, &p5_stashes);
  potion_method(P->lobby, "p5stash", p5_stash, "name=o");
  potion_method(P->lobby, "p5stashput", p5_stash_put, "name=o,pkg=o,v=o");
  potion_method(P->lobby, "p5stashclear", p5_stash_clear, "name=o");
  p5_pkgs = potion_table_empty(P);    potion_gc_root(P, &p5_pkgs);
  /* the class name of the running method: a collection moves the string, an unrooted copy made the next
     1-arg bless record a dangling class (test/p5/tie-scope.t on OpenBSD) */
  potion_gc_root(P, &p5_runtime_pkg);
  potion_method(P->lobby, "bless", p5_bless, "ref=o|cls=o");
  potion_method(P->lobby, "p5pkg", p5_pkg, "name=o");
  potion_method(P->lobby, "p5subnames", p5_subnames, 0);
  potion_method(P->lobby, "p5pkgnames", p5_pkgnames, 0);
  potion_method(P->lobby, "p5defsub", p5_defsub, "name=o,cl=o|proto=o");
  potion_method(P->lobby, "p5setisa", p5_setisa, "pkg=o,list=o");
  potion_method(P->lobby, "p5isapush", p5_isapush, "pkg=o,item=o");
  potion_method(P->lobby, "p5isalive", p5_isalive, 0);
  { static const PN_SIZE vts[2] = { PN_TTUPLE, PN_TTABLE }; int i;
    for (i = 0; i < 2; i++) {
      potion_method(PN_VTABLE(vts[i]), "length", p5_obj_length, 0);
      potion_method(PN_VTABLE(vts[i]), "uc", p5_obj_uc, 0);
      potion_method(PN_VTABLE(vts[i]), "lc", p5_obj_lc, 0);
      potion_method(PN_VTABLE(vts[i]), "ucfirst", p5_obj_ucfirst, 0);
      potion_method(PN_VTABLE(vts[i]), "lcfirst", p5_obj_lcfirst, 0);
    } }
  potion_method(PN_VTABLE(PN_TSTRING), "p5aref", p5_str_aref, 0);
  potion_method(PN_VTABLE(PN_TSTRING), "p5deref", p5_str_sref, 0);
  potion_method(PN_VTABLE(PN_TSTRING), "p5href", p5_str_href, 0);
  potion_method(PN_VTABLE(PN_TSTRING), "p5assign", p5_str_sassign, "v=o");
  potion_method(P->lobby, "p5gcont", p5_gcont, "name=o");
  potion_method(P->lobby, "p5symcont", p5_symcont, "v=o,sigil=o");
  potion_method(PN_VTABLE(PN_TSTRING), "p5callv", p5_str_callv, "args=o");
  potion_method(P->lobby, "p5subref", p5_sub_ref, "pkg=o,name=o");
  potion_method(P->lobby, "prototype", p5_prototype, "x=o");
  potion_method(P->lobby, "p5hassub", p5_hassub, "pkg=o,name=o");
  potion_method(P->lobby, "p5pkgsub", p5_pkgsub, "pkg=o,name=o|obj=o");
  potion_method(P->lobby, "p5subcode", p5_sub_code, "pkg=o,x=o");
  potion_method(P->lobby, "p5cursub", p5_cursub_top, 0);
  potion_method(P->lobby, "p5localref", p5_localref, "sigil=o,v=o");
  p5_syms_vt = potion_class(P, 0, 0, PN_TUP0());
  potion_gc_root(P, &p5_syms_vt);
  potion_method(p5_syms_vt, "p5lsave", p5_syms_save, "key=o");
  potion_method(p5_syms_vt, "p5lrestore", p5_syms_restore, "key=o,saved=o");
  potion_define_global(P, PN_STR("P5::syms"), potion_object_new(P, PN_NIL, p5_syms_vt));
  potion_method(P->lobby, "p5super", p5_super, "pkg=o,inv=o,name=o,args=o");
  potion_method(P->lobby, "UNIVERSAL::isa", p5_u_isa, "obj=o,cls=o");
  potion_method(P->lobby, "UNIVERSAL::can", p5_u_can, "obj=o,name=o");
  /* \&UNIVERSAL::isa / ->can("isa"): the natives as named subs */
  potion_table_set(P, p5_subs, PN_STR("UNIVERSAL::isa"), potion_bind(P, P->lobby, PN_STR("UNIVERSAL::isa")));
  potion_table_set(P, p5_subs, PN_STR("UNIVERSAL::can"), potion_bind(P, P->lobby, PN_STR("UNIVERSAL::can")));
  potion_method(P->lobby, "PerlIO::Layer::find", p5_perlio_find, "cls=o,layer=o"); /* PerlIO::Layer->find('crlf') */
  potion_table_set(P, p5_subs, PN_STR("PerlIO::Layer::find"), potion_bind(P, P->lobby, PN_STR("PerlIO::Layer::find")));
  potion_table_set(P, p5_pkgs, PN_STR("PerlIO::Layer"), PN_TRUE);
  potion_method(P->lobby, "Scalar::Util::blessed", p5_u_blessed, "obj=o");
  potion_method(P->lobby, "mro::get_linear_isa", p5_linear_isa, "cls=o|kind=o");
  potion_method(P->lobby, "p5meth", p5_meth, "name=o,args=o"); /* every value inherits the lobby methods */
  p5_exports = potion_table_empty(P); potion_gc_root(P, &p5_exports);
  potion_method(P->lobby, "p5import", p5_import, "module=o,target=o,exp=o,ok=o,tags=o,list=o");
  potion_method(P->lobby, "p5subundef", p5_subundef, "name=o");
  potion_method(P->lobby, "p5autodef", p5_autodef, "pkg=o,name=o");
  potion_method(P->lobby, "p5bareword", p5_bareword, "name=o,pkg=o");
  potion_method(P->lobby, "p5haspkg", p5_haspkg, "name=o");
  potion_method(P->lobby, "p5classof", p5_classof, "v=o");
  /* the missing arguments of a 12 parameter native are the p5 sentinel PN_P5NOARG (as for the XSUBs, lib/p5/p5xs.c) */
  { char sig[400]; size_t o = 0; long k;
    for (k = 0; k < 12; k++) o += snprintf(sig + o, sizeof sig - o, "%sa%ld:=%ld", k ? "," : "|", k, (long)PN_INT(PN_P5NOARG));
    potion_method(P->lobby, "Exporter::import", p5_exporter_import, sig);
    potion_method(P->lobby, "Exporter::export_to_level", p5_export_level, sig);
    potion_method(P->lobby, "Exporter::export_tags", p5_export_tags, sig);
    potion_method(P->lobby, "Exporter::export_ok_tags", p5_export_ok_tags, sig); }
  { static const char *const en[] = { "Exporter::import", "Exporter::export_to_level", "Exporter::export_tags", "Exporter::export_ok_tags" };
    size_t k;
    for (k = 0; k < sizeof en / sizeof *en; k++) { PN n = potion_str(P, en[k]); potion_table_set(P, p5_subs, n, potion_bind(P, P->lobby, n)); } }
}
