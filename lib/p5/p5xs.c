/**\file lib/p5/p5xs.c
  perl XS modules: XSLoader::load and DynaLoader::bootstrap load a module converted by
  lib/p5/ExtUtils-ParseXS (bin/p2xs): auto/Mod/Name/Name.so from @INC, whose p2xs_init (the runtime
  of the perl API emulation, compiled into the module) runs the boot function boot_Mod__Name.
  The parser boots a module at parse time already (p5xsload "quiet"), when the module's source
  calls XSLoader::load: the names of the XSUBs are then known while the rest of the module and the
  program are parsed (calls in the package are qualified, see p5_qualify_call).

  (c) 2026 perl11.com */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
# include <windows.h>
#else
# include <dlfcn.h>
#endif
#include "p5.h"

static PN p5_xs_loaded; /* "Mod::Name" => the tuple of the subs its boot defined */

static PN p5_xs_die(Potion *P, const char *msg) {
  PN die = potion_bind(P, P->lobby, PN_STR("die"));
  PN argv[2] = { P->lobby, potion_str(P, msg) };
  if (die != PN_NIL) return potion_call(P, die, 2, argv);
  fprintf(stderr, "%s", msg);
  exit(255);
}

/* p5xsload(MODULE, QUIET): load and boot MODULE once; the names of its subs, or nil (QUIET: no die) */
static PN p5_xs_load(Potion *P, PN cl, PN self, PN module, PN quiet) {
  char name[256], rel[600], sym[300], msg[900];
  const char *leaf;
  char *path, *p;
  void *h;
  PN (*init)(Potion *, void *);
  void *boot;
  PN names;
  if (!PN_IS_STR(module) || PN_STR_LEN(module) == 0 || PN_STR_LEN(module) >= (long)sizeof name) return PN_NIL;
  snprintf(name, sizeof name, "%s", PN_STR_PTR(module));
  names = potion_table_at(P, PN_NIL, p5_xs_loaded, potion_str(P, name));
  if (names != PN_NIL) return names;
  /* auto/Mod/Name/Name.so */
  leaf = strrchr(name, ':');
  leaf = leaf ? leaf + 1 : name;
  snprintf(rel, sizeof rel, "auto/%s/%s%s", name, leaf, POTION_LOADEXT);
  for (p = rel + 5; (p = strstr(p, "::")); ) memmove(p + 1, p + 2, strlen(p + 2) + 1), *p = '/';
  path = potion_find_require(P, rel);
  if (!path) {
    if (quiet == PN_TRUE) return PN_NIL;
    snprintf(msg, sizeof msg, "Can't locate loadable object for module %s in @INC (%s)\n", name, rel);
    return p5_xs_die(P, msg);
  }
#ifdef _WIN32
  h = (void *)LoadLibraryA(path);
#else
  h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
#endif
  if (!h) {
    free(path);
    if (quiet == PN_TRUE) return PN_NIL;
#ifdef _WIN32
    snprintf(msg, sizeof msg, "Can't load '%s' for module %s\n", rel, name);
#else
    snprintf(msg, sizeof msg, "Can't load '%s' for module %s: %s\n", rel, name, dlerror());
#endif
    return p5_xs_die(P, msg);
  }
  free(path);
  snprintf(sym, sizeof sym, "boot_%s", name);
  for (p = sym; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_')) *p = '_';
#ifdef _WIN32
  boot = (void *)GetProcAddress((HMODULE)h, sym);
  init = (PN (*)(Potion *, void *))GetProcAddress((HMODULE)h, "p2xs_init");
#else
  boot = dlsym(h, sym);
  init = (PN (*)(Potion *, void *))dlsym(h, "p2xs_init");
#endif
  if (!boot || !init) {
    if (quiet == PN_TRUE) return PN_NIL;
    snprintf(msg, sizeof msg, "Can't find '%s' in the loadable object of module %s: not built by p2xs?\n", boot ? "p2xs_init" : sym, name);
    return p5_xs_die(P, msg);
  }
  P->p5args = 1; /* JIT call sites compiled from now on pad with the sentinel the XSUBs count to */
  names = init(P, boot);
  if (!PN_IS_TUPLE(names)) names = PN_TUP0();
  potion_table_set(P, p5_xs_loaded, potion_str(P, name), names);
  return names;
}

PN p5_current_pkg(void); /* lib/p5/p5oo.c */
static int p5_xs_given(PN v) { return v != PN_NIL && v != PN_P5NOARG; }
/* XSLoader::load(MODULE [, VERSION]) */
static PN p5_xsloader_load(Potion *P, PN cl, PN self, PN module, PN version) {
  (void)version;
  if (!p5_xs_given(module)) module = p5_current_pkg();
  if (!p5_xs_given(module)) return p5_xs_die(P, "XSLoader::load needs the module name in p2\n");
  p5_xs_load(P, cl, self, p5_tostr(P, module), PN_FALSE);
  return PN_TRUE;
}
/* DynaLoader::bootstrap(MODULE [, VERSION]), also Module->bootstrap */
static PN p5_dynaloader_bootstrap(Potion *P, PN cl, PN self, PN module, PN version) {
  return p5_xsloader_load(P, cl, self, module, version);
}

void p5_xs_init(Potion *P) {
  p5_xs_loaded = potion_table_empty(P);
  potion_gc_root(P, &p5_xs_loaded);
  potion_method(P->lobby, "p5xsload", p5_xs_load, "module=o|quiet=o");
  potion_method(P->lobby, "XSLoader::load", p5_xsloader_load, "|module=o,version=o");
  potion_method(P->lobby, "DynaLoader::bootstrap", p5_dynaloader_bootstrap, "|module=o,version=o");
  p5_sub_set(P, PN_STR("XSLoader::load"), potion_bind(P, P->lobby, PN_STR("XSLoader::load")));
  p5_sub_set(P, PN_STR("DynaLoader::bootstrap"), potion_bind(P, P->lobby, PN_STR("DynaLoader::bootstrap")));
  p5_sub_set(P, PN_STR("DynaLoader::bootstrap_inherit"), potion_bind(P, P->lobby, PN_STR("DynaLoader::bootstrap")));
}
