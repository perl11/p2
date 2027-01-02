/**\file lib/p6/libp6.c
  p6 runtime library.

  Called from p6 syntax compiled via syn/pvip_to_pn.c.
  Loaded by core/compile.c when \c use p6 { } is first encountered.

  (c) 2026 perl11.com
*/

#ifndef _WIN32
#include <sys/wait.h>
#endif
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <errno.h>
#ifdef _WIN32
/* no lstat/symlinks in mingw's sys/stat.h: stat the target for .l,
   which is false */
#define lstat(p, st) stat(p, st)
#ifndef S_ISLNK
#define S_ISLNK(m) 0
#endif
#endif

#include "potion.h"
#ifdef _WIN32 /* msvcrt has no strndup */
static char *p6_strndup(const char *s, size_t n) {
  size_t len = 0;
  char *r;
  while (len < n && s[len]) len++;
  r = (char *)malloc(len + 1);
  if (r) { memcpy(r, s, len); r[len] = 0; }
  return r;
}
# define strndup p6_strndup
#endif
#include "p2.h"
#include "khash.h"
#include "table.h"

PN potion_tuple_length(Potion *, PN, PN);

/* ------------------------------------------------------------------ */
/* helpers */

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_E
#define M_E  2.71828182845904523536
#endif

#define P6_STUB(msg) do { \
  fprintf(stderr, "p6: %s not yet implemented\n", msg); \
  return PN_NIL; \
} while(0)

#define P6_METHOD(name, sig) potion_method(P->lobby, #name, name, sig)
/* defined in p6core.c / p6test.c (included below) */
static double p6c_dbl_(Potion *P, PN v);
#define p6c_dbl(v) p6c_dbl_(P, (v))
static int p6_is_enum(Potion *P, PN v); /* p6enum.c */
static int p6_is_enumtype(Potion *P, PN v);
static PN p6_ev(Potion *P, PN v);
static PN p6_nv(Potion *P, PN v);
static PN p6_en_iv(PN v, int i);
#define P6_LAZY_MARK "\001p6range" /* (MARK, first, count): a counting range, p6_lazy */
static int p6_is_lazy(PN obj);
static PN p6_nv(Potion *P, PN v);
static PN p6_isdef(Potion *P, PN cl, PN self, PN v);
static PN p6z(Potion *P, PN ls, PN fn, int cross);
static PN p6_mop2(Potion *P, PN fn, PN a, PN b);
static PN p6_list_flat(Potion *P, PN cl, PN self);
static int p6_mop_islist(PN v);
static PN p6_call1(Potion *P, PN m, PN el);
static PN p6_lazyfn(Potion *P, PN src, int kind, PN fn);
PN p6_range(Potion *P, PN cl, PN self, PN a, PN b);
static int p6_is_whatever(PN v);
static PN p6l_zipn(Potion *P, PN ls);
static int p6_sliceidx(PN i);
static int p6_isarr(PN v);
static PN p6_mkarr(PN v);
static int p6x_is(Potion *P, PN v);
static int p6d_kind(Potion *P, PN v);
static int p6v_is(Potion *P, PN v);
static int p6w_same(Potion *P, PN a, PN b);
static int p6w_is(Potion *P, PN v);
static PN p6w_str(Potion *P, PN cl, PN self);
static int p6v_order(Potion *P, PN *a, PN *b);
static PN p6v_accepts(Potion *P, PN a, PN v);
static PN p6v_str(Potion *P, PN cl, PN self);
static PN p6d_num(Potion *P, PN v);
static PN p6d_op(Potion *P, char op, PN a, PN b);
static int p6d_same(Potion *P, PN a, PN b);
static PN p6d_str(Potion *P, PN cl, PN self);
static PN p6d_create(Potion *P, PN vt, int k, PN l);
static PN p6d_coerce(Potion *P, int k, PN v);
static PN p6d_daterange(Potion *P, PN a, PN b, int flags);
static int p6f_is(Potion *P, PN v);
static PN p6_exc_msg(Potion *P, PN err);
static PN p6f_msg(Potion *P, const char *m);
static PN p6f_new(Potion *P, PN exc);
static PN p6f_throw(Potion *P, PN cl, PN self);
static PN p6f_exception(Potion *P, PN cl, PN self);
static PN p6e_from(Potion *P, PN err);
static int p6e_any(PN err);
static int p6e_isa(Potion *P, PN v, const char *cls);
static int p6e_family(const char *n);
static PN p6e_create(Potion *P, const char *type, PN l);
static PN p6e_str(Potion *P, PN cl, PN self);
static int p6x_eq(Potion *P, PN a, PN b);
static PN p6x_op(Potion *P, char op, PN a, PN b);
static PN p6x_math(Potion *P, const char *nm, PN v);
static PN p6x_m_abs(Potion *P, PN cl, PN self);
static PN p6x_m_real(Potion *P, PN cl, PN self);
static PN p6x_m_cmp(Potion *P, PN cl, PN self, PN o);
static PN p6x_logb(Potion *P, PN cl, PN self, PN b);
static PN p6x_expb(Potion *P, PN cl, PN self, PN b);
static PN p6x_str(Potion *P, PN cl, PN self);
static PN p6x_mk(Potion *P, double re, double im);
static double p6x_dist(Potion *P, PN a, PN b, double *mag);
static int p6x_parse(const char *s, double *re, double *im);
static PN p6c_strnum(Potion *P, PN s);
static PN p6c_tbl_pairs(Potion *P, PN cl, PN self);
PN p6_radix(Potion *P, PN cl, PN self, PN base, PN v);
static PN p6c_add(Potion *P, PN cl, PN self, PN x);
static PN p6l_crossn(Potion *P, PN ls);
static int p6_isrng(PN v);
static int p6s_kind(PN v);
static int p6ty_isa(PN v, const char *t);
static const char *p6ty_parent(const char *n);
static int p6ty_does(const char *n, const char *role);
static PN p6ty(Potion *P, const char *name);
static int p6s_op(const char *s, int *neg);
static PN p6_setop(Potion *P, PN cl, PN self, PN op, PN l);
static int p6s_tkind(PN v);
static int p6s_isa(PN v, const char *t);
static PN p6s_eq(Potion *P, PN a, PN b);
static PN p6s_accepts(Potion *P, PN a, PN s);
static PN p6s_put(Potion *P, PN cl, PN self, PN key, PN w);
static PN p6s_delete(Potion *P, PN cl, PN self, PN key);
static PN p6s_exists(Potion *P, PN cl, PN self, PN key);
static PN p6s_at(Potion *P, PN cl, PN self, PN key);
static PN p6s_tohash(Potion *P, PN cl, PN self);
static int p6_isarr(PN v);
static int p6l_ispair(PN v);
static int p6_isinf(PN v);
static PN p6_lazyat(Potion *P, PN l, long i);
static PN p6_firstn(Potion *P, PN l, long n);
static int p6_rng(PN v, PN *lo, PN *hi, int *f);
static PN p6_rng_mark(Potion *P, PN t, PN lo, PN hi, int flags);
static PN p6_rng_raku(Potion *P, PN v);
static int p6_rng_has(Potion *P, PN a, PN r);
static int p6_rng_same(Potion *P, PN a, PN b);
static PN p6u_nfc(Potion *P, PN s);
static int p6c_less(Potion *P, PN a, PN b);
static PN p6_raku(Potion *P, PN v, int arr);
static PN p6_rest(Potion *P, PN cl, PN self, PN l, PN i);
static PN p6_strval(Potion *P, PN a);
static int p6n_isbuf(Potion *P, PN v);
static int p6n_buf_same(Potion *P, PN a, PN b);
static PN p6_bufop(Potion *P, PN a, PN b, char kind);
static const char *p6n_buf_canon(const char *k, char *b, size_t sz);
static PN p6_invoke(Potion *P, PN closure, PN recv, PN args);
static int p6_doesrole(Potion *P, PN cls, const char *nm, int depth);
static PN p6_empty(Potion *P, PN cl, PN self, PN a);
static long p6_gathd;
PN p6_bool(Potion *P, PN cl, PN self, PN a);
PN p6_meta(Potion *P, PN cl, PN self, PN a, PN b);
static PN p6_subset_rec(Potion *P, const char *t);
static int p6_subset_ok(Potion *P, PN v, PN rec);
static PN p6_en_str(Potion *P, PN cl, PN self);
static PN p6_en_vals(Potion *P, PN vt);
static PN p6_enumat(Potion *P, PN cl, PN self, PN type, PN key);
static PN p6c_str(Potion *P, PN v);
static PN p6c_num(Potion *P, double d);
static PN p6c_gcd_(Potion *P, PN cl, PN self, PN o);
static PN p6c_lcm_(Potion *P, PN cl, PN self, PN o);
static PN p6c_str_succ(Potion *P, PN cl, PN self);
static PN p6c_str_pred(Potion *P, PN cl, PN self);
static PN p6_table_bool(Potion *P, PN cl, PN self);
static PN p6_invoke(Potion *P, PN closure, PN recv, PN args);
PN p6_die(Potion *P, PN cl, PN self, PN msg);
static const char *p6t_str(Potion *P, PN v, char *buf, size_t sz);

/* ------------------------------------------------------------------ */
/* 1. Constants */

PN p6_pi(Potion *P, PN cl, PN self) {
  return potion_double(P, M_PI);
}

PN p6_e(Potion *P, PN cl, PN self) {
  return potion_double(P, M_E);
}


/* ------------------------------------------------------------------ */
/* 2. Runtime values */

PN p6_rand(Potion *P, PN cl, PN self) { /* a Num in [0, 1) */
  return potion_double(P, potion_rand_double());
}

PN p6_now(Potion *P, PN cl, PN self); /* p6time.c */

PN p6_time(Potion *P, PN cl, PN self) { return PN_NUM((int64_t)time(NULL)); }


/* ------------------------------------------------------------------ */
/* 3. Whatever / Stub */

/* a bare `*` value (not a WhateverCode): the string "*"; .pick(*) and @a[*] read it */
static int p6_is_whatever(PN v) { return PN_IS_STR(v) && PN_STR_LEN(v) == 1 && PN_STR_PTR(v)[0] == '*'; }
static int p6_is_hyperwhatever(PN v) { return PN_IS_STR(v) && PN_STR_LEN(v) == 2 && !memcmp(PN_STR_PTR(v), "**", 2); }
PN p6_whatever(Potion *P, PN cl, PN self) {
  return potion_str(P, "*");
}

PN p6_stub(Potion *P, PN cl, PN self) {
  /* Stub ("...") - used in p6 for incomplete code / yada yada */
  P6_STUB("Stub");
}

/* ------------------------------------------------------------------ */
/* 4. Special variables ($*OUT, $*ERR, @*ARGS, %*ENV, ...) */

PN p6_stdout(Potion *P, PN cl, PN self) {
  return PN_NUM(1); /* fd 1 */
}

PN p6_stderr(Potion *P, PN cl, PN self) {
  return PN_NUM(2); /* fd 2 */
}

PN p6_argv(Potion *P, PN cl, PN self) {
  /* @*ARGS - command line args as tuple; read from @ARGV global */
  return potion_send(P->lobby, PN_STR("@ARGV"));
}

static PN p6_iopath_new(Potion *P, PN path);
PN p6_exename(Potion *P, PN cl, PN self) {
  return potion_send(P->lobby, PN_STR("$^X"));
}

PN p6_program_name(Potion *P, PN cl, PN self) {
  /* $*PROGRAM-NAME - the running script's full path (or -e / -E); stored as a
   * lobby global by front/p2.c at parse time */
  return potion_send(P->lobby, PN_STR("$*PROGRAM-NAME"));
}

PN p6_inc(Potion *P, PN cl, PN self) {
  /* @*INC - include paths. Return pn_loader_path */
  return pn_filenames;
}

PN p6_env(Potion *P, PN cl, PN self) {
  /* %*ENV - environment hash */
#ifndef _WIN32 /* mingw declares it */
  extern char **environ;
#endif
  PN t = potion_table_empty(P);
  char **e;
  for (e = environ; *e; e++) {
    char *eq = strchr(*e, '=');
    if (eq) {
      PN key = potion_str2(P, *e, eq - *e);
      PN val = potion_str(P, eq + 1);
      potion_table_put(P, PN_NIL, t, key, val);
    }
  }
  return t;
}

PN p6_tmpdir(Potion *P, PN cl, PN self) {
  const char *tmp = getenv("TMPDIR");
  if (!tmp) tmp = "/tmp";
  return p6_iopath_new(P, potion_str(P, tmp));
}

PN p6_vm(Potion *P, PN cl, PN self) {
  return potion_str(P, "p2");
}

PN p6_os(Potion *P, PN cl, PN self) {
#ifdef __linux__
  return potion_str(P, "linux");
#elif defined(__APPLE__)
  return potion_str(P, "darwin");
#elif defined(_WIN32)
  return potion_str(P, "win32");
#else
  return potion_str(P, "unix");
#endif
}

static PN p6_distro_vt;
PN p6_executable(Potion *P, PN cl, PN self) {
  return p6_iopath_new(P, potion_send(P->lobby, PN_STR("$^X")));
}
static PN p6_distro_name(Potion *P, PN cl, PN self) { return ((struct PNObject *)self)->ivars[0]; }
static PN p6_distro_iswin(Potion *P, PN cl, PN self) { return ((struct PNObject *)self)->ivars[1]; }
static PN p6_iopath_new(Potion *P, PN path);
PN p6_distro(Potion *P, PN cl, PN self) {
  /* $*DISTRO: an object with name and is-win (ivars with accessors) */
  PN o = potion_object_new(P, PN_NIL, p6_distro_vt);
#ifdef _WIN32
  ((struct PNObject *)o)->ivars[0] = PN_STR("mswin32");
  ((struct PNObject *)o)->ivars[1] = PN_TRUE;
#else
  ((struct PNObject *)o)->ivars[0] = PN_STR("linux");
  ((struct PNObject *)o)->ivars[1] = PN_FALSE;
#endif
  PN_TOUCH(o);
  return o;
}

/* shell(CMD): run through sh -c, the exit code (a signal is 128+signal) */
PN p6_shell(Potion *P, PN cl, PN self, PN cmd) {
  char *c;
  int st;
  if (!PN_IS_STR(cmd)) return PN_NUM(-1);
  { /* a command that starts with this interpreter runs it in p6 mode: $*EXECUTABLE is the raku of p6 programs */
    PN x = potion_send(P->lobby, PN_STR("$^X"));
    size_t xl = PN_IS_STR(x) ? PN_STR_LEN(x) : 0;
    if (xl && PN_STR_LEN(cmd) > xl && !memcmp(PN_STR_PTR(cmd), PN_STR_PTR(x), xl) && PN_STR_PTR(cmd)[xl] == ' ') {
      c = malloc(PN_STR_LEN(cmd) + 4);
      if (!c) potion_allocation_error();
      memcpy(c, PN_STR_PTR(cmd), xl);
      memcpy(c + xl, " -6", 3);
      strcpy(c + xl + 3, PN_STR_PTR(cmd) + xl);
    } else c = strdup(PN_STR_PTR(cmd));
  }
  fflush(stdout); fflush(stderr);
  st = system(c);
  free(c);
#ifndef _WIN32
  if (st != -1 && WIFEXITED(st)) return PN_NUM(WEXITSTATUS(st));
  if (st != -1 && WIFSIGNALED(st)) return PN_NUM(128 + WTERMSIG(st));
#endif
  return PN_NUM(st);
}

static PN p6_int_exitcode(Potion *P, PN cl, PN self) { return self; } /* shell(..).exitcode: shell gives the code */

PN p6_pid(Potion *P, PN cl, PN self) {
  return PN_NUM(getpid());
}

PN p6_cwd(Potion *P, PN cl, PN self) {
  char buf[4096];
  if (getcwd(buf, sizeof(buf)))
    return potion_str(P, buf);
  return PN_NIL;
}

PN p6_perlver(Potion *P, PN cl, PN self) {
  return potion_str(P, "6.p2");
}

PN p6_osver(Potion *P, PN cl, PN self) {
  P6_STUB("$*OSVER");
}


PN p6_routine(Potion *P, PN cl, PN self) {
  P6_STUB("$?ROUTINE");
}

PN p6_package(Potion *P, PN cl, PN self) {
  P6_STUB("$?PACKAGE");
}

PN p6_class(Potion *P, PN cl, PN self) {
  P6_STUB("$?CLASS");
}

PN p6_module(Potion *P, PN cl, PN self) {
  P6_STUB("$?MODULE");
}

/* ------------------------------------------------------------------ */
/* 5. Special regexp variables */

/* $/: the grammar match being handled by an action (or the last Grammar.parse) */
PN p6_match(Potion *P, PN cl, PN self) {
  return potion_send(P->lobby, potion_str(P, "$*MATCH"));
}

PN p6_exception(Potion *P, PN cl, PN self) {
  return potion_send(P->lobby, potion_str(P, "$!"));
}

/* ------------------------------------------------------------------ */
/* 6. String operations */

/* helper: coerce PN to C string for comparison */
static const char *p6_coerce_str(Potion *P, PN v, char *buf, size_t bufsz) {
  if (PN_IS_STR(v)) return PN_STR_PTR(v);
  if (PN_IS_NUM(v)) {
    double d = PN_DBL(v);
    if (isnan(d)) return "NaN"; /* printf's names differ: nan, -nan (OpenBSD), inf */
    if (isinf(d)) return d < 0 ? "-Inf" : "Inf";
    snprintf(buf, bufsz, "%.15g", d);
    return buf;
  }
  if (v == PN_TRUE)  return "True";
  if (v == PN_FALSE) return "False";
  if (v == PN_NIL)   return "";
  if (p6_is_enum(P, v)) return PN_STR_PTR(p6_en_str(P, PN_NIL, v));
  if (p6x_is(P, v)) { snprintf(buf, bufsz, "%s", PN_STR_PTR(p6x_str(P, PN_NIL, v))); return buf; }
  if (p6w_is(P, v)) return PN_STR_PTR(p6w_str(P, PN_NIL, v));
  if (p6v_is(P, v)) { snprintf(buf, bufsz, "%s", PN_STR_PTR(p6v_str(P, PN_NIL, v))); return buf; }
  if (p6d_kind(P, v)) { snprintf(buf, bufsz, "%s", PN_STR_PTR(p6d_str(P, PN_NIL, v))); return buf; }
  if (PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER && p6e_isa(P, v, "Exception")) { /* kept in a root: the caller holds the C string */
    static PN keep[2];
    static int at = -1;
    if (at < 0) { potion_gc_root(P, &keep[0]); potion_gc_root(P, &keep[1]); at = 0; }
    at = !at;
    keep[at] = p6e_str(P, PN_NIL, v);
    return PN_STR_PTR(keep[at]);
  }
  if (PN_IS_TABLE(v)) { /* a match: its text ("$text" is interned once, the lookup does not allocate after that) */
    PN t = potion_table_at(P, PN_NIL, v, potion_str(P, "$text"));
    if (PN_IS_STR(t)) return PN_STR_PTR(t);
  }
  return "";
}

/* compare two values as strings, by code point (a NUL is a character) */
static int p6_str_cmp_val(Potion *P, PN a, PN b) {
  char bufa[64], bufb[64];
  const char *x = p6_coerce_str(P, a, bufa, sizeof(bufa)), *y = p6_coerce_str(P, b, bufb, sizeof(bufb));
  size_t n = PN_IS_STR(a) ? PN_STR_LEN(a) : strlen(x), m = PN_IS_STR(b) ? PN_STR_LEN(b) : strlen(y);
  int c = memcmp(x, y, n < m ? n : m);
  return c ? c : n < m ? -1 : n > m;
}
PN p6_streq(Potion *P, PN cl, PN self, PN a, PN b) { return PN_BOOL(p6_str_cmp_val(P, a, b) == 0); }
PN p6_strne(Potion *P, PN cl, PN self, PN a, PN b) { return PN_BOOL(p6_str_cmp_val(P, a, b) != 0); }

PN p6_strlt(Potion *P, PN cl, PN self, PN a, PN b) {
  return p6_str_cmp_val(P, a, b) < 0 ? PN_TRUE : PN_FALSE;
}

PN p6_strle(Potion *P, PN cl, PN self, PN a, PN b) {
  return p6_str_cmp_val(P, a, b) <= 0 ? PN_TRUE : PN_FALSE;
}

PN p6_strgt(Potion *P, PN cl, PN self, PN a, PN b) {
  return p6_str_cmp_val(P, a, b) > 0 ? PN_TRUE : PN_FALSE;
}

PN p6_strge(Potion *P, PN cl, PN self, PN a, PN b) {
  return p6_str_cmp_val(P, a, b) >= 0 ? PN_TRUE : PN_FALSE;
}

/* +$m: a grammar match numifies by its text, a list by its number of elements (a counting range by its count),
 * everything else is unchanged */
PN p6_matchstr(Potion *P, PN cl, PN self, PN a) {
  if (PN_IS_TABLE(a)) {
    PN t = potion_table_at(P, PN_NIL, a, potion_str(P, "$text"));
    if (PN_IS_STR(t)) return t;
  }
  if (PN_IS_TUPLE(a)) {
    PN m = PN_TUPLE_LEN(a) == 3 ? PN_TUPLE_AT(a, 0) : PN_NIL;
    if (PN_IS_STR(m) && PN_STR_LEN(m) == 8 && !memcmp(PN_STR_PTR(m), "\001p6range", 8)) return PN_TUPLE_AT(a, 2);
    return PN_NUM((int64_t)PN_TUPLE_LEN(a));
  }
  return a;
}

/* the string value: a grammar match (a table with "$text") is the matched text */
#define P6_PAIRUNIQ 0xFFFFFFFCu /* the uniq of a Pair tuple (p6_pair) */
/* a Junction is the tuple of its eigenstates, the kind is the uniq: any, all, none, one */
#define P6_JANY  0xFFFFFFF6u
#define P6_JALL  0xFFFFFFF7u
#define P6_JNONE 0xFFFFFFF8u
#define P6_JONE  0xFFFFFFF9u
static int p6_jkind(PN v) {
  unsigned int u;
  if (!PN_IS_TUPLE(v)) return 0;
  u = ((struct PNObject *)potion_fwd(v))->uniq;
  return u >= P6_JANY && u <= P6_JONE ? (int)u : 0;
}
static const char *p6_jname(int k) { return k == (int)P6_JANY ? "any" : k == (int)P6_JALL ? "all" : k == (int)P6_JNONE ? "none" : "one"; }
static PN p6_jmake(PN elems, int kind) { ((struct PNObject *)potion_fwd(elems))->uniq = (unsigned int)kind; return elems; }
PN p6_bool(Potion *P, PN cl, PN self, PN a);
/* Raku's truth of a plain value: 0 and "" are false. PN_TEST is potion's (only nil and false) */
#define P6_TRUTH(v) (p6_bool(P, PN_NIL, PN_NIL, (v)) == PN_TRUE)
/* the truth of a junction: any element true, all, none, exactly one (nested junctions collapse first) */
static int p6_jtruth(Potion *P, PN j) {
  int k = p6_jkind(j);
  PN_SIZE i, n = PN_TUPLE_LEN(j), t = 0;
  for (i = 0; i < n; i++) {
    PN e = PN_TUPLE_AT(j, i);
    t += p6_jkind(e) ? p6_jtruth(P, e) : p6_bool(P, PN_NIL, PN_NIL, e) == PN_TRUE;
  }
  return k == (int)P6_JANY ? t > 0 : k == (int)P6_JALL ? t == n : k == (int)P6_JNONE ? t == 0 : t == 1;
}
static PN p6_strval(Potion *P, PN a);
static PN p6_gist(Potion *P, PN v, int arr);
static int p6_keys_cmp(const void *a, const void *b) {
  return strcmp(PN_STR_PTR(*(const PN *)a), PN_STR_PTR(*(const PN *)b));
}
/* the keys of a hash, sorted by their Str (gist and Str print them in this order): (Str, key, Str, key, ..) */
static PN p6_sorted_keys(Potion *P, PN h) {
  PN keys = potion_send(h, potion_str(P, "keys")), ks = PN_TUP0();
  PN_SIZE i, n = PN_IS_TUPLE(keys) ? PN_TUPLE_LEN(keys) : 0;
  PN *a;
  for (i = 0; i < n; i++) { ks = PN_PUSH(ks, p6_strval(P, PN_TUPLE_AT(keys, i))); ks = PN_PUSH(ks, PN_TUPLE_AT(keys, i)); }
  a = malloc((n ? n : 1) * 2 * sizeof(PN));
  for (i = 0; i < 2 * n; i++) a[i] = PN_TUPLE_AT(ks, i);
  qsort((void *)a, n, 2 * sizeof(PN), p6_keys_cmp); /* no allocation while the raw pointers are in use */
  for (i = 0; i < 2 * n; i++) PN_TUPLE_AT(ks, i) = a[i];
  PN_TOUCH(ks);
  free((void *)a);
  return ks;
}

static PN p6_strval_(Potion *P, PN a);
/* the method NAME of the class of the object V (or of the type object V) or of a parent class, not the one of every
 * object; nil if there is none */
static PN p6_ownmeth(Potion *P, PN v, const char *name) {
  PN vt, m, nm;
  if (!PN_IS_PTR(v) || (PN_TYPE(v) < PN_TUSER && PN_TYPE(v) != PN_TVTABLE)) return PN_NIL;
  nm = potion_str(P, name);
  vt = PN_TYPE(v) == PN_TVTABLE ? v : PN_VTABLE(PN_TYPE(v));
  while (PN_IS_PTR(vt) && ((struct PNVtable *)potion_fwd(vt))->type >= PN_TUSER) {
    m = potion_lookup(P, 0, vt, nm);
    if (PN_IS_CLOSURE(m) && (PN_TYPE(v) != PN_TVTABLE || (PN_CLOSURE(m)->extra > 0 && PN_IS_PROTO(PN_CLOSURE(m)->data[0])))) return m; /* natives expect an instance */
    if (!((struct PNVtable *)potion_fwd(vt))->parent) break;
    vt = PN_VTABLE(((struct PNVtable *)potion_fwd(vt))->parent);
  }
  return PN_NIL;
}
static PN p6_strval(Potion *P, PN a) {
  static int depth; /* a hash or array that contains itself */
  PN r;
  if (PN_IS_STR(a)) return a;
  if (depth > 200) return PN_STR("...");
  depth++;
  r = p6_strval_(P, a);
  depth--;
  return r;
}
static PN p6_strval_(Potion *P, PN a) {
  if (PN_IS_TUPLE(a) && ((struct PNObject *)potion_fwd(a))->uniq == P6_PAIRUNIQ && PN_TUPLE_LEN(a) == 2) { /* a Pair: "key\tvalue" */
    PN k = p6_strval(P, PN_TUPLE_AT(a, 0)), v = p6_strval(P, PN_TUPLE_AT(a, 1));
    PN r = potion_strcat(P, PN_STR_PTR(k), "\t");
    return potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(v));
  }
  if (p6_jkind(a)) return p6_gist(P, a, 0);
  if (p6_is_lazy(a)) return p6_isrng(a) ? p6_rng_raku(P, a) : PN_STR("...");
  if (PN_IS_TUPLE(a)) { /* Str of a List: the items joined by a space */
    PN r = PN_STR(""), sp = PN_STR(" ");
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(a); i++) {
      PN es = p6_strval(P, PN_TUPLE_AT(a, i));
      if (i) r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(sp));
      r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(es));
    }
    return r;
  }
  if (PN_IS_TABLE(a)) {
    PN t = potion_table_at(P, PN_NIL, a, potion_str(P, "$text")), ks, r = PN_STR("");
    PN_SIZE i;
    if (PN_IS_STR(t)) return t;
    ks = p6_sorted_keys(P, a); /* a hash: "key\tvalue" lines */
    for (i = 0; i < PN_TUPLE_LEN(ks); i += 2) {
      PN vs = p6_strval(P, potion_table_at(P, PN_NIL, a, PN_TUPLE_AT(ks, i + 1)));
      if (i) r = potion_strcat(P, PN_STR_PTR(r), "\n");
      r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(PN_TUPLE_AT(ks, i)));
      r = potion_strcat(P, PN_STR_PTR(r), "\t");
      r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(vs));
    }
    return r;
  }
  { PN m = p6_ownmeth(P, a, "Str"); /* the class's own .Str */
    if (m != PN_NIL) { m = p6_invoke(P, m, a, PN_TUP0()); if (PN_IS_STR(m)) return m; } }
  return potion_send(a, PN_string);
}

PN p6_concat(Potion *P, PN cl, PN self, PN a, PN b) {
  /* ~ operator: string concatenation with coercion */
  if (p6n_isbuf(P, a) && p6n_isbuf(P, b)) return p6_bufop(P, a, b, '~');
  a = p6_strval(P, a);
  b = p6_strval(P, b);
  if (PN_STR_LEN(b) && (unsigned char)PN_STR_PTR(b)[0] >= 0xcc) return p6u_nfc(P, PN_STRCAT(PN_STR_PTR(a), PN_STR_PTR(b))); /* a mark may compose with the end of A */
  return PN_STRCAT(PN_STR_PTR(a), PN_STR_PTR(b));
}

PN p6_stringify(Potion *P, PN cl, PN self, PN a) {
  return p6_strval(P, a);
}

PN p6_repeat(Potion *P, PN cl, PN self, PN a, PN b) {
  /* x operator: string repeat */
  if (p6n_isbuf(P, a)) return p6_bufop(P, a, b, 'x');
  if (!PN_IS_STR(a)) a = p6_strval(P, a);
  double cnt = p6c_dbl(PN_IS_STR(b) ? p6c_strnum(P, b) : b);
  long n;
  if (isnan(cnt) || isinf(cnt)) return p6_die(P, cl, self, potion_str(P, isnan(cnt) ? "Cannot convert NaN to Int" : cnt < 0 ? "Cannot convert -Inf to Int" : "Cannot convert Inf to Int"));
  n = (long)cnt;
  if (n <= 0) return potion_str(P, "");
  char *s = PN_STR_PTR(a);
  size_t len = PN_STR_LEN(a);
  if (len && (size_t)n > (1UL << 28) / len) return p6_die(P, cl, self, PN_STR("repeat count is too large"));
  char *buf = malloc(len * n + 1);
  if (!buf) potion_allocation_error();
  size_t i;
  for (i = 0; i < (size_t)n; i++)
    memcpy(buf + i * len, s, len);
  buf[len * n] = '\0';
  PN r = potion_str(P, buf);
  free(buf);
  return r;
}

/* ------------------------------------------------------------------ */
/* 7. Logical / boolean operations */

PN p6_dor(Potion *P, PN cl, PN self, PN a, PN b) {
  /* // defined-or: return a if defined, else b */
  if (a != PN_NIL) return a;
  return b;
}

PN p6_xor(Potion *P, PN cl, PN self, PN a, PN b) {
  /* ^^ logical xor */
  int ta = P6_TRUTH(a);
  int tb = P6_TRUTH(b);
  if (ta && !tb) return a;
  if (!ta && tb) return b;
  return PN_FALSE;
}

PN p6_with(Potion *P, PN cl, PN self, PN c, PN th) { /* (EXPR with COND): EXPR with $_ = COND when COND is defined, else Empty */
  if (c == PN_NIL) return potion_send(P->lobby, PN_STR("p6_empty"), PN_NIL);
  if (!PN_IS_CLOSURE(th)) return th;
  { PN argv[2] = { th, c }; return potion_call(P, th, 2, argv); }
}
PN p6_without(Potion *P, PN cl, PN self, PN c, PN th) {
  if (c != PN_NIL) return potion_send(P->lobby, PN_STR("p6_empty"), PN_NIL);
  if (!PN_IS_CLOSURE(th)) return th;
  { PN argv[2] = { th, c }; return potion_call(P, th, 2, argv); }
}
PN p6_with_list(Potion *P, PN cl, PN self, PN c) { /* STMT with EXPR: the loop list, the one value when defined */
  return c == PN_NIL ? PN_TUP0() : PN_PUSH(PN_TUP0(), c);
}
PN p6_without_list(Potion *P, PN cl, PN self, PN c) { /* STMT without EXPR: topic EXPR, when undefined */
  return c == PN_NIL ? PN_PUSH(PN_TUP0(), PN_NIL) : PN_TUP0();
}
/* a andthen B: B(a) when a is defined, else Empty; a notandthen B: the reverse */
PN p6_andthen(Potion *P, PN cl, PN self, PN a, PN th) {
  PN argv[2] = { th, a };
  return p6_isdef(P, cl, self, a) == PN_TRUE ? potion_call(P, th, 2, argv) : p6_empty(P, cl, self, PN_NIL);
}
PN p6_notandthen(Potion *P, PN cl, PN self, PN a, PN th) {
  PN argv[2] = { th, a };
  return p6_isdef(P, cl, self, a) == PN_TRUE ? p6_empty(P, cl, self, PN_NIL) : potion_call(P, th, 2, argv);
}
/* A ff B, number ID in the program: on from the step A is true to the one B is true; `fff` does not test B in the step
 * that turned it on; a ^ excludes that end */
static PN p6_ff(Potion *P, PN cl, PN self, PN id, PN op, PN a, PN b) {
  static unsigned char on[256];
  const char *o = PN_STR_PTR(op);
  int i = (int)PN_INT(id) & 255, xl = o[0] == '^', xr = o[PN_STR_LEN(op) - 1] == '^', three = strstr(o, "fff") != NULL, start = 0;
  if (!on[i]) {
    if (p6_bool(P, cl, self, p6_invoke(P, a, P->lobby, PN_TUP0())) != PN_TRUE) return PN_FALSE;
    on[i] = 1; start = 1;
    if (three) return PN_BOOL(!xl);
  }
  if (p6_bool(P, cl, self, p6_invoke(P, b, P->lobby, PN_TUP0())) == PN_TRUE) { on[i] = 0; return PN_BOOL(!xr && !(start && xl)); }
  return PN_BOOL(!(start && xl));
}
/* gather BLOCK: the list of the values the block takes (at once, there are no lazy lists). The open gathers are a
 * stack of lists; a die that leaves one is undone by p6_try / p6_catch */
static PN p6_gath = PN_NIL;
static PN p6_gather(Potion *P, PN cl, PN self, PN block) {
  long d = p6_gathd;
  PN r;
  if (!PN_IS_CLOSURE(block)) return block;
  if ((long)PN_TUPLE_LEN(p6_gath) > d) PN_TUPLE_AT(p6_gath, d) = PN_NIL; else p6_gath = PN_PUSH(p6_gath, PN_NIL);
  r = PN_TUP0();
  PN_TUPLE_AT(p6_gath, d) = r;
  PN_TOUCH(p6_gath);
  p6_gathd = d + 1;
  p6_invoke(P, block, P->lobby, PN_TUP0());
  p6_gathd = d;
  r = PN_TUPLE_AT(p6_gath, d);
  PN_TUPLE_AT(p6_gath, d) = PN_NIL;
  return r;
}
static PN p6_take(Potion *P, PN cl, PN self, PN v, PN b, PN c, PN d) {
  PN more[3], l;
  int i;
  more[0] = b; more[1] = c; more[2] = d;
  for (i = 0; i < 3; i++) if (more[i] == PN_P5NOARG) more[i] = PN_NIL; /* a jitted call site of a program with multi subs */
  b = more[0];
  if (b != PN_NIL) { v = PN_TUP(v); for (i = 0; i < 3 && more[i] != PN_NIL; i++) v = PN_PUSH(v, more[i]); }
  if (!p6_gathd) return p6_die(P, cl, self, potion_str(P, "take without gather"));
  l = PN_TUPLE_AT(p6_gath, p6_gathd - 1);
  l = potion_tuple_push_skipnil(P, l, v);
  PN_TUPLE_AT(p6_gath, p6_gathd - 1) = l;
  PN_TOUCH(p6_gath);
  return v;
}
static PN p6_take_m(Potion *P, PN cl, PN self) { return p6_take(P, cl, self, self, PN_NIL, PN_NIL, PN_NIL); }
/* :B<digits>, :B("digits"), :B[1, 2, 3]: the number in base B, also with a fraction */
/* a number inside a radix literal: 12 or :2<10> */
PN p6_radix(Potion *P, PN cl, PN self, PN base, PN v);
static double p6_rxnum(const char *s) {
  while (*s == ' ' || *s == '*') s++;
  if (*s == ':') { char *e; long b = strtol(s + 1, &e, 10); return *e == '<' && b > 1 && b <= 36 ? (double)strtol(e + 1, NULL, (int)b) : 0; }
  return strtod(s, NULL);
}
PN p6_radix(Potion *P, PN cl, PN self, PN base, PN v) {
  long b = PN_IS_INT(base) ? PN_INT(base) : (long)p6c_dbl(p6_nv(P, base));
  double d = 0, f = 1;
  int64_t n = 0; /* long has 32 bits on win64 */
  int frac = 0, dbl = 0, neg = 0;
  if (PN_IS_TUPLE(v)) {
    PN_SIZE i;
    PN r = PN_ZERO;
    for (i = 0; i < PN_TUPLE_LEN(v); i++) if (PN_IS_STR(PN_TUPLE_AT(v, i)) && !strcmp(PN_STR_PTR(PN_TUPLE_AT(v, i)), ".")) { /* :100[3, '.', 14, 16] */
      d = 0;
      for (n = 0; n < (int64_t)i; n++) d = d * (double)b + p6c_dbl(PN_TUPLE_AT(v, n));
      for (i++; i < PN_TUPLE_LEN(v); i++) { f /= (double)b; d += f * p6c_dbl(PN_TUPLE_AT(v, i)); }
      return p6c_num(P, d);
    }
    for (i = 0; i < PN_TUPLE_LEN(v); i++) r = potion_send(potion_send(r, PN_STR("*"), PN_NUM(b)), PN_STR("+"), PN_TUPLE_AT(v, i));
    return r;
  }
  if (!PN_IS_STR(v)) v = p6_strval(P, v);
  { const char *s = PN_STR_PTR(v); /* :10(":2<1110>") */
    char in[128], *q, *e;
    if (*s == ':' && isdigit((unsigned char)s[1]) && (q = strchr(s, '<')) && (e = strrchr(s, '>')) && e > q && e - q < (long)sizeof in && !strchr(s, '*')) {
      b = atol(s + 1);
      memcpy(in, q + 1, (size_t)(e - q - 1)); in[e - q - 1] = 0;
      v = potion_str(P, in);
    }
  }
  { char m[128]; /* :16<dead_beef*16**8> */
    const char *st = strchr(PN_STR_PTR(v), '*'), *pw = st ? strstr(st + 1, "**") : NULL;
    size_t k = st ? (size_t)(st - PN_STR_PTR(v)) : 0;
    if (pw && k && k < sizeof m) {
      double x = p6_rxnum(st + 1), y = p6_rxnum(pw + 2);
      PN r;
      memcpy(m, PN_STR_PTR(v), k); m[k] = 0;
      while (k && m[k-1] == ' ') m[--k] = 0;
      r = p6_radix(P, cl, self, base, potion_str(P, m));
      if (fabs(pow(x, y)) < 1e15 && y >= 0) return potion_send(r, PN_STR("*"), PN_NUM((int64_t)pow(x, y)));
      if (y >= 0) { PN w = potion_send(PN_NUM((int64_t)x), PN_STR("**"), PN_NUM((int64_t)y)); return potion_send(r, PN_STR("*"), w); }
      return p6c_num(P, p6c_dbl(r) * pow(x, y));
    }
  }
  { const char *s = PN_STR_PTR(v), *t = s;
    if (*s == '-' || *s == '+') neg = *s++ == '-';
    if (s[0] == '0' && s[1] && !isdigit((unsigned char)s[1]) && s[2]) { /* :10("0x1F"): the prefix wins */
      b = s[1] == 'x' ? 16 : s[1] == 'o' ? 8 : s[1] == 'b' ? 2 : s[1] == 'd' ? 10 : b;
      if (strchr("xobd", s[1])) s += 2;
    }
    for (; *s; s++) {
      int c = isdigit((unsigned char)*s) ? *s - '0' : isalpha((unsigned char)*s) ? tolower((unsigned char)*s) - 'a' + 10 : -1;
      if (*s == '_') continue;
      if (*s == '.' && !frac) { frac = dbl = 1; d = d ? d : (double)n; continue; }
      if (c < 0 || c >= b) {
        char msg[160];
        snprintf(msg, sizeof msg, "Cannot convert string to number: malformed base-%ld number in '%.60s'", b, t);
        return p6_die(P, cl, self, potion_str(P, msg));
      }
      if (frac) { f /= (double)b; d += c * f; }
      else if (dbl || n > (INT64_MAX / 8 - c) / b) { d = (dbl ? d : (double)n) * (double)b + c; dbl = 1; }
      else n = n * b + c;
    }
  }
  if (dbl) return potion_double(P, neg ? -d : d);
  return PN_NUM(neg ? -n : n);
}

/* True / False, not true / false */
static PN p6_bool_str(Potion *P, PN cl, PN self) { return PN_STR(self == PN_TRUE ? "True" : "False"); }

/* ? / so prefix: boolean coercion; an array or hash is true when it has elements */
static PN p6_obj_bool(Potion *P, PN cl, PN self) { return p6_bool(P, cl, self, self); }
PN p6_bool(Potion *P, PN cl, PN self, PN a) {
  if (p6_jkind(a)) return p6_jtruth(P, a) ? PN_TRUE : PN_FALSE;
  if (PN_IS_TUPLE(a)) return PN_TUPLE_LEN(a) ? PN_TRUE : PN_FALSE;
  if (PN_IS_TABLE(a)) return p6_table_bool(P, cl, a);
  a = p6_ev(P, a);
  if (PN_IS_STR(a)) return PN_BOOL(PN_STR_LEN(a) > 0); /* "0" is true */
  if (PN_IS_PTR(a) && PN_TYPE(a) >= PN_TUSER) {
    PN m = potion_bind(P, a, PN_STR("Bool"));
    if (PN_IS_CLOSURE(m) && PN_CLOSURE(m)->method != (PN_F)p6_obj_bool && m != potion_bind(P, P->lobby, PN_STR("Bool"))) /* the class's own */ return potion_send(a, PN_STR("Bool"));
    m = p6_nv(P, a);
    if (m != a) return p6_bool(P, cl, self, m);
  }
  if (PN_IS_PTR(a) && PN_TYPE(a) == PN_TVTABLE) return PN_FALSE; /* a type object */
  return PN_TEST(a) && a != PN_ZERO ? PN_TRUE : PN_FALSE;
}

PN p6_so(Potion *P, PN cl, PN self, PN a) {
  return p6_bool(P, cl, self, a);
}

/* ------------------------------------------------------------------ */
/* 8. Numeric operations */

PN p6_intdiv(Potion *P, PN cl, PN self, PN a, PN b) {
  /* div: integer division (floor division for positive, per p6 spec) */
  double da = p6c_dbl(a);
  double db = p6c_dbl(b);
  if (db == 0.0) { potion_fatal("Division by zero"); return PN_NIL; }
  return PN_NUM(floor(da / db));
}

static long p6_gcd_impl(long a, long b) {
  while (b) { long t = b; b = a % b; a = t; }
  return a < 0 ? -a : a;
}

PN p6_gcd(Potion *P, PN cl, PN self, PN a, PN b) {
  intptr_t la = PN_IS_INT(a) ? PN_INT(a) : (intptr_t)p6c_dbl(a);
  intptr_t lb = PN_IS_INT(b) ? PN_INT(b) : (intptr_t)p6c_dbl(b);
  return PN_NUM(p6_gcd_impl(la, lb));
}

PN p6_lcm(Potion *P, PN cl, PN self, PN a, PN b) {
  intptr_t la = PN_IS_INT(a) ? PN_INT(a) : (intptr_t)p6c_dbl(a);
  intptr_t lb = PN_IS_INT(b) ? PN_INT(b) : (intptr_t)p6c_dbl(b);
  if (la == 0 || lb == 0) return PN_ZERO;
  return PN_NUM((la / p6_gcd_impl(la, lb)) * lb);
}

PN p6_divisible(Potion *P, PN cl, PN self, PN a, PN b) {
  double da = p6c_dbl(a);
  double db = p6c_dbl(b);
  if (db == 0.0) return PN_FALSE;
  return fmod(da, db) == 0.0 ? PN_TRUE : PN_FALSE;
}

PN p6_not_divisible(Potion *P, PN cl, PN self, PN a, PN b) {
  PN r = p6_divisible(P, cl, self, a, b);
  return r == PN_TRUE ? PN_FALSE : PN_TRUE;
}

/* ------------------------------------------------------------------ */
/* 9. Value / reference identity and comparison */

PN p6_val_eq(Potion *P, PN cl, PN self, PN a, PN b) {
  /* === value identity: the same object, or the same type and value (5 === 5, "a" === "a") */
  if (a == b) return PN_TRUE;
  if (PN_IS_INT(a) && PN_IS_INT(b)) return PN_FALSE;
  if (PN_IS_NUM(a) && PN_IS_NUM(b)) return PN_IS_INT(a) == PN_IS_INT(b) && PN_DBL(a) == PN_DBL(b) ? PN_TRUE : PN_FALSE;
  if (PN_IS_STR(a) && PN_IS_STR(b))
    return PN_STR_LEN(a) == PN_STR_LEN(b) && !memcmp(PN_STR_PTR(a), PN_STR_PTR(b), PN_STR_LEN(a)) ? PN_TRUE : PN_FALSE;
  if (p6x_is(P, a) && p6x_is(P, b)) return PN_BOOL(p6x_eq(P, a, b));
  if (p6d_kind(P, a) && p6d_kind(P, b)) return PN_BOOL(p6d_same(P, a, b));
  if (p6v_order(P, &a, &b)) return PN_BOOL(a == b);
  if (p6w_same(P, a, b)) return PN_TRUE;
  if (PN_IS_PTR(a) && PN_IS_PTR(b) && PN_TYPE(a) == PN_TBIGINT && PN_TYPE(b) == PN_TBIGINT)
    return potion_send(a, PN_cmp, b) == PN_ZERO ? PN_TRUE : PN_FALSE;
  return PN_FALSE;
}

PN p6_ref_eq(Potion *P, PN cl, PN self, PN a, PN b) {
  /* =:= container identity (same object ptr) */
  if (PN_IS_PTR(a) && PN_IS_PTR(b))
    return a == b ? PN_TRUE : PN_FALSE;
  return a == b ? PN_TRUE : PN_FALSE; /* numbers, booleans, Nil */
}

PN p6_eqv(Potion *P, PN cl, PN self, PN a, PN b) {
  /* eqv: canonical equivalence */
  if (p6_is_enum(P, a) || p6_is_enum(P, b)) return PN_BOOL(a == b); /* Mon eqv 1 is False */
  if (p6n_isbuf(P, a) && p6n_isbuf(P, b)) return PN_BOOL(p6n_buf_same(P, a, b));
  if (p6x_is(P, a) || p6x_is(P, b)) return PN_BOOL(p6x_is(P, a) && p6x_is(P, b) && p6x_eq(P, a, b));
  if (p6d_kind(P, a) || p6d_kind(P, b)) return PN_BOOL(p6d_kind(P, a) && p6d_kind(P, b) && p6d_same(P, a, b));
  if (p6v_order(P, &a, &b)) return PN_BOOL(a == b);
  if (p6_isrng(a) || p6_isrng(b)) return PN_BOOL(p6_rng_same(P, a, b));
  if (p6s_kind(a) >= 0 && p6s_kind(b) >= 0) return p6s_eq(P, a, b);
  return potion_send(a, PN_cmp, b) == PN_ZERO ? PN_TRUE : PN_FALSE;
}

PN p6_leg(Potion *P, PN cl, PN self, PN a, PN b) {
  int c = p6_str_cmp_val(P, a, b);
  return PN_NUM(c < 0 ? -1 : c > 0); /* Less, Same, More: -1, 0, 1 as cmp and <=> (there is no Order enum) */
}
/* `cmp`: numbers by value, anything else as strings (the vm cmp reads a number as a string and crashes) */
PN p6_cmp(Potion *P, PN cl, PN self, PN a, PN b) {
  if (p6n_isbuf(P, a) && p6n_isbuf(P, b)) return potion_send(a, PN_cmp, b);
  int c;
  if (p6v_order(P, &a, &b)) return a;
  a = p6_ev(P, a); b = p6_ev(P, b);
  if (PN_IS_PTR(a) && PN_TYPE(a) >= PN_TUSER) a = p6_nv(P, a);
  if (PN_IS_PTR(b) && PN_TYPE(b) >= PN_TUSER) b = p6_nv(P, b);
  if (p6x_is(P, a) || (p6x_is(P, b) && PN_IS_NUM(a))) return p6x_m_cmp(P, cl, a, b);
  if (PN_IS_NUM(a) && PN_IS_NUM(b) && !(PN_IS_DBL(a) && isnan(PN_DBL(a))) && !(PN_IS_DBL(b) && isnan(PN_DBL(b)))) return potion_send(a, PN_cmp, b); /* a NaN sorts as the text */
  if (p6_mop_islist(a) && (PN_IS_NUM(b) || PN_IS_STR(b))) b = PN_TUP(b); /* (5, 6) cmp 4: with the list (4) */
  else if (p6_mop_islist(b) && (PN_IS_NUM(a) || PN_IS_STR(a))) a = PN_TUP(a);
  if (PN_IS_TUPLE(a) && PN_IS_TUPLE(b)) { /* element by element */
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(a) && i < PN_TUPLE_LEN(b); i++) {
      PN r = p6_cmp(P, cl, self, PN_TUPLE_AT(a, i), PN_TUPLE_AT(b, i));
      if (r != PN_ZERO) return r;
    }
    return PN_NUM(PN_TUPLE_LEN(a) < PN_TUPLE_LEN(b) ? -1 : PN_TUPLE_LEN(a) > PN_TUPLE_LEN(b));
  }
  c = p6_str_cmp_val(P, a, b);
  return PN_NUM(c < 0 ? -1 : c > 0 ? 1 : 0);
}
/* ------------------------------------------------------------------ */
/* 10. Smartmatch */

static PN p6_regex_apply(Potion *, PN, PN, PN);
static PN p6_isa(Potion *P, PN cl, PN self, PN v, PN type);
static int p6_sm_true(PN r);

PN p6_smartmatch(Potion *P, PN cl, PN self, PN a, PN b);
static int p6_sm_list(Potion *P, PN a, long i, PN b, long j) { /* A from I on matches the list B from J on */
  long n = (long)PN_TUPLE_LEN(a), m = (long)PN_TUPLE_LEN(b);
  for (; j < m; i++, j++) {
    PN w = PN_TUPLE_AT(b, j);
    if (p6_is_hyperwhatever(w)) { for (; i <= n; i++) if (p6_sm_list(P, a, i, b, j + 1)) return 1; return 0; }
    if (i >= n || !p6_sm_true(p6_smartmatch(P, PN_NIL, PN_NIL, PN_TUPLE_AT(a, i), w))) return 0;
  }
  return i == n;
}
PN p6_smartmatch(Potion *P, PN cl, PN self, PN a, PN b) {
  /* ~~ smartmatch: table-driven; basic fallback is eqv */
  if (p6_is_whatever(b)) return PN_TRUE; /* $x ~~ *, when * {..}: Whatever accepts everything */
  { int ja = p6_jkind(a), jb = p6_jkind(b);
    if (ja || jb) { /* a junction on either side threads, the result collapses to a Bool */
      int k = ja ? ja : jb;
      PN j = ja ? a : b;
      PN_SIZE i, n = PN_TUPLE_LEN(j), t = 0;
      for (i = 0; i < n; i++)
        t += p6_sm_true(ja ? p6_smartmatch(P, cl, self, PN_TUPLE_AT(a, i), b) : p6_smartmatch(P, cl, self, a, PN_TUPLE_AT(b, i)));
      return (k == (int)P6_JANY ? t > 0 : k == (int)P6_JALL ? t == n : k == (int)P6_JNONE ? t == 0 : t == 1) ? PN_TRUE : PN_FALSE;
    } }
  if (p6_is_enum(P, b)) { /* X ~~ Mon: the very value for one of the same enum, else its number or string */
    if (p6_is_enum(P, a) && PN_TYPE(a) == PN_TYPE(b)) return PN_BOOL(a == b);
    b = p6_ev(P, b);
  }
  if (p6_is_enum(P, a) && (PN_IS_NUM(b) || PN_IS_STR(b))) a = PN_IS_STR(b) ? p6_en_str(P, PN_NIL, a) : p6_ev(P, a);
  if (PN_IS_PTR(b) && PN_TYPE(b) == PN_TVTABLE && PN_IS_STR(((struct PNVtable *)potion_fwd(b))->name)) /* X ~~ $type */
    return p6_isa(P, cl, self, a, ((struct PNVtable *)potion_fwd(b))->name);
  if (PN_IS_STR(b) && PN_IS_PTR(a) && PN_TYPE(a) >= PN_TUSER && p6e_isa(P, a, "Exception")) a = p6e_str(P, cl, a); /* when 'text' */
  if (p6_isrng(b)) return PN_BOOL(p6_rng_has(P, a, b));
  if (p6s_kind(b) >= 0) return p6s_accepts(P, a, b);
  if (p6v_is(P, b)) return p6v_accepts(P, a, b);
  if (p6d_kind(P, a) == 2 && p6d_kind(P, b) == 1) return PN_BOOL(p6_cmp(P, cl, self, potion_send(a, PN_STR("Date")), b) == PN_ZERO); /* a DateTime of that Date */
  if (p6d_kind(P, b)) return PN_BOOL(p6d_kind(P, a) && !PN_IS_STR(a) && p6_cmp(P, cl, self, a, b) == PN_ZERO);
  if (p6x_is(P, b) || (p6x_is(P, a) && PN_IS_NUM(b))) return PN_BOOL((p6x_is(P, a) || PN_IS_NUM(a) || PN_IS_STR(a)) && p6x_eq(P, a, b));
  if (PN_IS_DBL(b) && isnan(PN_DBL(b))) return PN_BOOL((PN_IS_DBL(a) && isnan(PN_DBL(a))) || (PN_IS_STR(a) && !strcmp(PN_STR_PTR(a), "NaN")));
  if (PN_IS_NUM(b)) {
    /* Numeric: match by value (a string only when it is a number) */
    if (PN_IS_STR(a)) {
      char *end;
      double d = strtod(PN_STR_PTR(a), &end);
      if (end == PN_STR_PTR(a) || *end) return PN_FALSE;
      return d == (PN_IS_INT(b) ? (double)PN_INT(b) : PN_DBL(b)) ? PN_TRUE : PN_FALSE;
    }
    if (!PN_IS_NUM(a)) return PN_FALSE;
    return p6c_dbl(a) == p6c_dbl(b) ? PN_TRUE : PN_FALSE;
  }
  if (PN_IS_STR(b)) {
    /* String: do string equality */
    const char *sa = PN_IS_STR(a) ? PN_STR_PTR(a) : "";
    const char *sb = PN_STR_PTR(b);
    return strcmp(sa, sb) == 0 ? PN_TRUE : PN_FALSE;
  }
  if (PN_IS_PTR(b) && PN_TYPE(b) == PN_TTABLE) /* Cool ~~ Hash: the key exists */
    return potion_send(b, potion_str(P, "exists"), PN_IS_STR(a) ? a : p6c_str(P, a)) == PN_TRUE ? PN_TRUE : PN_FALSE;
  if (PN_IS_TUPLE(b)) { /* a list: element by element, ** is any number of elements */
    if (((struct PNObject *)potion_fwd(b))->uniq == P6_PAIRUNIQ && PN_TUPLE_LEN(b) == 2) { /* X ~~ :key(v): the method */
      PN m = PN_TUPLE_AT(b, 0), r;
      if (PN_IS_TABLE(a)) return p6_smartmatch(P, cl, self, potion_table_at(P, PN_NIL, a, p6_strval(P, m)), PN_TUPLE_AT(b, 1));
      if (PN_IS_TUPLE(a) && ((struct PNObject *)potion_fwd(a))->uniq == P6_PAIRUNIQ)
        return PN_BOOL(p6_eqv(P, cl, self, a, b) == PN_TRUE);
      r = PN_IS_STR(m) ? potion_send(a, potion_str(P, PN_STR_PTR(m))) : PN_NIL;
      if (PN_TUPLE_AT(b, 1) == PN_TRUE || PN_TUPLE_AT(b, 1) == PN_FALSE) return PN_BOOL(P6_TRUTH(r) == (PN_TUPLE_AT(b, 1) == PN_TRUE));
      return p6_smartmatch(P, cl, self, r, PN_TUPLE_AT(b, 1));
    }
    if (!PN_IS_TUPLE(a)) a = PN_IS_TABLE(a) ? potion_send(a, potion_str(P, "list")) : PN_TUP(a);
    return PN_BOOL(p6_sm_list(P, a, 0, b, 0));
  }
  if (b == PN_TRUE || b == PN_FALSE) {
    return b; /* Bool.ACCEPTS is the Bool itself, whatever the topic is (`when .so`, `0 ~~ True`) */
  }
  if (PN_IS_CLOSURE(b)) {
    PN r;
    if (PN_CLOSURE(b)->method == (PN_F)p6_regex_apply) { /* a regex: the match ($/), or false */
      if (p6_regex_apply(P, b, P->lobby, a) != PN_TRUE) return PN_FALSE;
      if (PN_CLOSURE(b)->data[1] == PN_FALSE) return PN_TRUE; /* a perl regex has no $/ */
      r = potion_send(P->lobby, potion_str(P, "$*MATCH"));
      return r == PN_NIL ? PN_TRUE : r;
    }
    r = p6_invoke(P, b, P->lobby, PN_TUP(a));
    return P6_TRUTH(r) ? PN_TRUE : PN_FALSE;
  }
  return PN_FALSE; /* conservative fallback */
}

/* a smartmatch result is true: true, a match, a non-empty list of matches */
static int p6_sm_true(PN r) {
  return r != PN_NIL && r != PN_FALSE && !(PN_IS_TUPLE(r) && PN_TUPLE_LEN(r) == 0) && PN_TEST(r);
}
/* X ~~ .meth: the method of X, then the match; CODE is { .meth } */
static PN p6_smtopic(Potion *P, PN cl, PN self, PN a, PN code) {
  PN r = p6_invoke(P, code, P->lobby, PN_TUP(a));
  return p6_smartmatch(P, cl, self, a, r);
}

PN p6_not_smartmatch(Potion *P, PN cl, PN self, PN a, PN b) {
  return p6_sm_true(p6_smartmatch(P, cl, self, a, b)) ? PN_FALSE : PN_TRUE;
}

/* ------------------------------------------------------------------ */
/* 11. Bitwise operations */

static PN p6_bigint(Potion *P, PN v) { /* the operand as an integer, a bigint if it needs one */
  v = p6_nv(P, v);
  return PN_IS_INT(v) || PN_IS_BIG(v) ? v : PN_NUM((int64_t)p6c_dbl(v));
}
static int p6_negint(PN v) { return potion_big_cmp(v, PN_ZERO) < 0; }
static PN p6_compl(Potion *P, PN v) { return potion_big_sub(P, PN_NUM(-1), v); }
/* +& +| +^ : two's complement of any width; the bigint functions take non-negative operands, so ~x stands for a negative x */
static PN p6_bits(Potion *P, PN a, PN b, char op) {
  int na, nb;
  PN r;
  a = p6_bigint(P, a); b = p6_bigint(P, b);
  if (PN_IS_INT(a) && PN_IS_INT(b)) {
    intptr_t x = PN_INT(a), y = PN_INT(b);
    return PN_NUM(op == '&' ? x & y : op == '|' ? x | y : x ^ y);
  }
  na = p6_negint(a); nb = p6_negint(b);
  if (na) a = p6_compl(P, a);
  if (nb) b = p6_compl(P, b);
  if (op == '^') { r = potion_big_xor(P, a, b); return na != nb ? p6_compl(P, r) : r; }
  if (na && nb) return p6_compl(P, op == '&' ? potion_big_or(P, a, b) : potion_big_and(P, a, b));
  if (!na && !nb) return op == '&' ? potion_big_and(P, a, b) : potion_big_or(P, a, b);
  if (nb) { PN t = a; a = b; b = t; } /* a is ~a */
  if (op == '&') return potion_big_sub(P, b, potion_big_and(P, a, b));
  return p6_compl(P, potion_big_sub(P, a, potion_big_and(P, a, b)));
}
PN p6_bwor(Potion *P, PN cl, PN self, PN a, PN b) { return p6_bits(P, a, b, '|'); }
PN p6_bwand(Potion *P, PN cl, PN self, PN a, PN b) { return p6_bits(P, a, b, '&'); }
PN p6_bwxor(Potion *P, PN cl, PN self, PN a, PN b) { return p6_bits(P, a, b, '^'); }
static PN p6_bwnot(Potion *P, PN cl, PN self, PN a) { return p6_compl(P, p6_bigint(P, a)); }
/* a +< n, a +> n (floor); a negative count shifts the other way */
static PN p6_shift(Potion *P, PN a, long n) {
  a = p6_bigint(P, a);
  if (n >= 0) return a == PN_ZERO || !n ? a : potion_big_mul(P, a, potion_big_pow(P, PN_NUM(2), (unsigned long)n));
  if (PN_IS_INT(a)) return PN_NUM(n <= -63 ? (PN_INT(a) < 0 ? -1 : 0) : PN_INT(a) >> -n);
  return p6_negint(a) ? p6_compl(P, potion_big_shr(P, p6_compl(P, a), (unsigned long)-n)) : potion_big_shr(P, a, (unsigned long)-n);
}
static PN p6_shl(Potion *P, PN cl, PN self, PN a, PN b) { return p6_shift(P, a, (long)p6c_dbl(p6_nv(P, b))); }
static PN p6_shr(Potion *P, PN cl, PN self, PN a, PN b) { return p6_shift(P, a, -(long)p6c_dbl(p6_nv(P, b))); }

/* ------------------------------------------------------------------ */
/* 12. List and range operations */

/* UTF-8 <-> codepoints for the Str ranges: decode s into a malloc'ed array, *n characters */
static unsigned long *p6_cps(PN s, long *n) {
  const unsigned char *p = (const unsigned char *)PN_STR_PTR(s);
  long len = (long)PN_STR_LEN(s), i = 0, k = 0;
  unsigned long *cp = malloc((len + 1) * sizeof(unsigned long));
  if (!cp) potion_allocation_error();
  while (i < len) {
    unsigned long c = p[i];
    int extra = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0, j;
    if (extra) c &= 0x3f >> extra;
    for (j = 1; j <= extra && i + j < len; j++) c = (c << 6) | (p[i + j] & 0x3f);
    cp[k++] = c; i += 1 + extra;
  }
  *n = k;
  return cp;
}
static int p6_cp_enc(unsigned long c, char *u);
/* ~& ~| ~^ : two Bufs, or two strings character by character (& the shorter one's length) */
static PN p6_strbits(Potion *P, PN a, PN b, char op) {
  unsigned long *x, *y;
  long n, m, i, k, o = 0;
  char *t;
  PN r;
  if (p6n_isbuf(P, a) && p6n_isbuf(P, b)) return p6_bufop(P, a, b, op);
  a = p6_strval(P, a); x = p6_cps(a, &n);
  b = p6_strval(P, b); y = p6_cps(b, &m);
  k = op == '&' ? (n < m ? n : m) : (n > m ? n : m);
  t = malloc((size_t)k * 4 + 1);
  if (!t) potion_allocation_error();
  for (i = 0; i < k; i++) {
    unsigned long p = i < n ? x[i] : 0, q = i < m ? y[i] : 0;
    o += p6_cp_enc(op == '&' ? p & q : op == '|' ? p | q : p ^ q, t + o);
  }
  r = PN_STRN(t, (size_t)o);
  free(t); free(x); free(y);
  return r;
}
static PN p6_strand(Potion *P, PN cl, PN self, PN a, PN b) { return p6_strbits(P, a, b, '&'); }
static PN p6_stror(Potion *P, PN cl, PN self, PN a, PN b) { return p6_strbits(P, a, b, '|'); }
static PN p6_strxor(Potion *P, PN cl, PN self, PN a, PN b) { return p6_strbits(P, a, b, '^'); }
static int p6_cp_enc(unsigned long c, char *u) {
  if (c < 0x80) { u[0] = (char)c; return 1; }
  if (c < 0x800) { u[0] = (char)(0xc0 | (c >> 6)); u[1] = (char)(0x80 | (c & 0x3f)); return 2; }
  if (c < 0x10000) { u[0] = (char)(0xe0 | (c >> 12)); u[1] = (char)(0x80 | ((c >> 6) & 0x3f)); u[2] = (char)(0x80 | (c & 0x3f)); return 3; }
  u[0] = (char)(0xf0 | (c >> 18)); u[1] = (char)(0x80 | ((c >> 12) & 0x3f)); u[2] = (char)(0x80 | ((c >> 6) & 0x3f)); u[3] = (char)(0x80 | (c & 0x3f));
  return 4;
}

/* Str .. Str, as rakudo: empty when a is after b; two single characters are a codepoint range; strings of the
 * same length are the cross product of the per-position codepoint ranges (each one ascending or descending:
 * "ay".."bb" is a,b X y..b); else a, a.succ, ... while the value is not after b */
static PN p6_str_range(Potion *P, PN a, PN b) {
  PN t = PN_TUP0();
  long na, nb, i;
  unsigned long *ca, *cb;
  if (strcmp(PN_STR_PTR(a), PN_STR_PTR(b)) > 0) return t;
  ca = p6_cps(a, &na); cb = p6_cps(b, &nb);
  if (na == nb && na > 0) {
    unsigned long *cur = malloc(na * sizeof(unsigned long));
    char *buf = malloc(na * 4 + 1);
    if (!cur || !buf) potion_allocation_error();
    memcpy(cur, ca, na * sizeof(unsigned long));
    for (;;) {
      int len = 0;
      for (i = 0; i < na; i++) len += p6_cp_enc(cur[i], buf + len);
      PN_PUSH(t, potion_str2(P, buf, len));
      for (i = na - 1; i >= 0; i--) { /* odometer: the last position moves fastest */
        if (cur[i] != cb[i]) { cur[i] += ca[i] < cb[i] ? 1 : -1; break; }
        cur[i] = ca[i];
      }
      if (i < 0) break;
    }
    free(cur); free(buf);
  } else if (na > 0) {
    PN s = a;
    while (strcmp(PN_STR_PTR(s), PN_STR_PTR(b)) <= 0 && (long)PN_STR_LEN(s) <= (long)PN_STR_LEN(b)) {
      PN_PUSH(t, s);
      s = p6c_str_succ(P, PN_NIL, s);
    }
  }
  free(ca); free(cb);
  return t;
}

static PN p6_range_(Potion *P, PN cl, PN self, PN a, PN b) { /* the elements */
  PN t;
  if (PN_IS_STR(a) && PN_IS_STR(b)) return p6_str_range(P, a, b);
  t = PN_TUP0();
  if (PN_IS_DBL(b) && isinf(PN_DBL(b)) && PN_DBL(b) > 0 && !(PN_IS_DBL(a) && !isfinite(PN_DBL(a)))) /* 1 .. Inf: the counting range */
    return PN_PUSH(PN_PUSH(PN_TUP(PN_STRN(P6_LAZY_MARK, sizeof(P6_LAZY_MARK) - 1)), a), b);
  if ((PN_IS_DBL(a) && !isfinite(PN_DBL(a))) || (PN_IS_DBL(b) && !isfinite(PN_DBL(b)))) return t;
  if (PN_IS_DBL(a) && PN_DBL(a) != floor(PN_DBL(a))) { /* 1.5 .. 3 is 1.5, 2.5 */
    double x, hi = p6c_dbl(b);
    for (x = PN_DBL(a); x <= hi; x += 1) PN_PUSH(t, p6c_num(P, x));
    return t;
  }
  {
    PN n = PN_IS_BIG(a) || PN_IS_BIG(b) ? potion_big_add(P, potion_big_sub(P, p6_bigint(P, b), p6_bigint(P, a)), PN_NUM(1)) : PN_NIL;
    int64_t la, lb, i; /* long has 32 bits on win64 */
    if (n == PN_NIL) {
      la = (int64_t)p6c_dbl(a); lb = (int64_t)floor(p6c_dbl(b));
      if (lb > la && (uint64_t)(lb - la) > 10000000UL) n = potion_big_sub(P, PN_NUM(lb), PN_NUM(la - 1));
    }
    if (n != PN_NIL) { /* no list of so many: the counting range */
      if (PN_IS_INT(n) && PN_INT(n) <= 10000000) { for (i = 0; i < PN_INT(n); i++) { PN x = potion_big_add(P, a, PN_NUM(i)); t = PN_PUSH(t, x); } return t; }
      return PN_PUSH(PN_PUSH(PN_TUP(PN_STRN(P6_LAZY_MARK, sizeof(P6_LAZY_MARK) - 1)), a), n);
    }
    for (i = la; i <= lb; i++) PN_PUSH(t, PN_NUM(i)); /* 5 .. 1 is empty */
  }
  return t;
}
PN p6_range(Potion *P, PN cl, PN self, PN a, PN b) { /* a .. b */
  if (p6d_kind(P, a) == 1 && p6d_kind(P, b) == 1) return p6d_daterange(P, a, b, 0);
  PN lo, hi;
  int f;
  a = p6_ev(P, a); b = p6_ev(P, b);
  if (p6_rng(a, &lo, &hi, &f)) a = PN_NUM(PN_TUPLE_LEN(a));
  if (PN_IS_TUPLE(a)) a = p6_nv(P, a);
  if (PN_IS_TUPLE(b)) b = p6_nv(P, b);
  if (p6_is_whatever(b)) b = potion_double(P, HUGE_VAL);
  if (p6_is_whatever(a)) a = potion_double(P, -HUGE_VAL);
  if (PN_IS_NUM(a) && PN_IS_STR(b) && !(PN_IS_STR(a))) b = p6c_num(P, p6c_dbl(b));
  return p6_rng_mark(P, p6_range_(P, cl, self, a, b), a, b, 0);
}
/* an end of a range equals its endpoint (a number or a string) */
static int p6_range_at(Potion *P, PN v, PN end) {
  end = p6_nv(P, end);
  if (PN_IS_STR(v) && PN_IS_STR(end))
    return PN_STR_LEN(v) == PN_STR_LEN(end) && !memcmp(PN_STR_PTR(v), PN_STR_PTR(end), PN_STR_LEN(v));
  if (PN_IS_NUM(v) && PN_IS_NUM(end)) return p6c_dbl(v) == p6c_dbl(end);
  return 0;
}
/* a ^.. b (flags 1), a ..^ b (2), a ^..^ b (3): the range without the excluded endpoints */
PN p6_range_x(Potion *P, PN cl, PN self, PN a, PN b, PN flags) {
  if (p6d_kind(P, a) == 1 && p6d_kind(P, b) == 1) return p6d_daterange(P, a, b, (int)PN_INT(flags));
  PN t = p6_range(P, cl, self, a, b), r;
  long f = PN_IS_INT(flags) ? PN_INT(flags) : 0, lo = 0, hi, i;
  if (!PN_IS_TUPLE(t)) return t;
  if (p6_is_lazy(t)) {
    PN x, y, c = PN_TUPLE_AT(t, 2), st = PN_TUPLE_AT(t, 1);
    int g;
    p6_rng(t, &x, &y, &g);
    if (f & 1) { st = potion_big_add(P, p6_bigint(P, st), PN_NUM(1)); if (!PN_IS_DBL(c)) c = potion_big_sub(P, c, PN_NUM(1)); }
    if ((f & 2) && !PN_IS_DBL(c)) c = potion_big_sub(P, c, PN_NUM(1));
    r = PN_PUSH(PN_PUSH(PN_TUP(PN_STRN(P6_LAZY_MARK, sizeof(P6_LAZY_MARK) - 1)), st), c);
    return p6_rng_mark(P, r, x, y, (int)f);
  }
  hi = (long)PN_TUPLE_LEN(t);
  if ((f & 1) && hi > lo && p6_range_at(P, PN_TUPLE_AT(t, lo), a)) lo++;
  if ((f & 2) && hi > lo && p6_range_at(P, PN_TUPLE_AT(t, hi - 1), b)) hi--;
  r = PN_TUP0();
  for (i = lo; i < hi; i++) r = PN_PUSH(r, PN_TUPLE_AT(t, i));
  { PN x, y; int g; return p6_rng(t, &x, &y, &g) ? p6_rng_mark(P, r, x, y, (int)f) : r; }
}
/* $0, $1, ..: the text of the positional capture n of $/ (a match of a p5 regex: group n+1 of @^M) */
PN p6_capture(Potion *P, PN cl, PN self, PN n) {
  PN m = potion_send(P->lobby, potion_str(P, "$*MATCH"));
  long i = PN_IS_INT(n) ? PN_INT(n) : 0;
  if (PN_IS_TABLE(m)) {
    PN c = potion_table_at(P, PN_NIL, m, PN_NUM(i));
    /* the text, so that it works as a string and a number; a capture with captures of its own stays the match ($0[1]) */
    if (PN_IS_TABLE(c) && potion_table_at(P, PN_NIL, c, PN_NUM(0)) == PN_NIL)
      return potion_table_at(P, PN_NIL, c, potion_str(P, "$text"));
    return c;
  }
  m = potion_send(P->lobby, potion_str(P, "@^M"));
  return PN_IS_TUPLE(m) && i + 1 < (long)PN_TUPLE_LEN(m) ? PN_TUPLE_AT(m, i + 1) : PN_NIL;
}
/* %h in boolean context (p6_cond): true when it has keys */
static PN p6_table_bool(Potion *P, PN cl, PN self) {
  PN n = potion_send(self, PN_STR("length"));
  return PN_IS_INT(n) && PN_INT(n) ? PN_TRUE : PN_FALSE;
}

/* sum(LIST), sort(LIST), elems(LIST), ..: the list method NAME of the arguments (lists among them are flattened one level,
 * as a slurpy parameter does) */
static PN p6l_fn(Potion *P, PN name, PN items);
static PN p6l_zc(Potion *P, PN items, int cross);
PN p6_elems(Potion *P, PN cl, PN self, PN obj);
/* the test of `for @a { $_++ }`: stores the loop variables (the bits of MASK) back into the N elements in front of index I */
static PN p6_for_wb(Potion *P, PN cl, PN self, PN arr, PN i, PN n, PN mask, PN v0, PN v1) {
  long b = PN_INT(i) - PN_INT(n), k;
  if (b >= 0 && PN_IS_TUPLE(arr) && !p6_is_lazy(arr) && !p6_isrng(arr))
    for (k = 0; k < 2; k++)
      if ((PN_INT(mask) >> k & 1) && b + k < (long)PN_TUPLE_LEN(arr)) { PN_TUPLE_AT(arr, b + k) = k ? v1 : v0; PN_TOUCH(arr); }
  return p6_elems(P, cl, self, arr);
}
static PN p6_zipl(Potion *P, PN cl, PN self, PN ls) { return p6l_zipn(P, ls); }
static PN p6_crossl(Potion *P, PN cl, PN self, PN ls) { return p6l_crossn(P, ls); }
/* !!! MSG and ... MSG die, ??? MSG warns */
static PN p6_stubmsg(Potion *P, PN cl, PN self, PN k, PN m) {
  m = p6_strval(P, m);
  if (PN_STR_PTR(k)[0] != '?') return p6_die(P, cl, self, m);
  return potion_send(P->lobby, PN_STR("warn"), m);
}
static PN p6_listfn(Potion *P, PN cl, PN self, PN name, PN items) {
  PN l = PN_TUP0();
  PN_SIZE i, j;
  if (!PN_IS_STR(name)) return PN_NIL;
  PN by = PN_NIL;
  i = 0;
  if (!strcmp(PN_STR_PTR(name), "flat") && PN_IS_TUPLE(items)) return p6_list_flat(P, cl, items);
  if (!strcmp(PN_STR_PTR(name), "zip") || !strcmp(PN_STR_PTR(name), "cross")) return p6l_zc(P, items, PN_STR_PTR(name)[0] == 'c');
  if (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) > 1 && PN_IS_CLOSURE(PN_TUPLE_AT(items, 0)) && !strcmp(PN_STR_PTR(name), "sort")) by = PN_TUPLE_AT(items, i++); /* sort { $^a <=> $^b }, LIST */
  if (!strcmp(PN_STR_PTR(name), "unique") || !strcmp(PN_STR_PTR(name), "squish") || !strcmp(PN_STR_PTR(name), "repeated")
      || PN_STR_PTR(name)[0] == 'm') return p6l_fn(P, name, items);
  if (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) > 1 && (!strcmp(PN_STR_PTR(name), "pick") || !strcmp(PN_STR_PTR(name), "roll"))) by = PN_TUPLE_AT(items, i++); /* pick 3, LIST */
  for (; PN_IS_TUPLE(items) && i < PN_TUPLE_LEN(items); i++) {
    PN it = PN_TUPLE_AT(items, i);
    if (PN_IS_TUPLE(it) && ((struct PNObject *)potion_fwd(it))->uniq < 0xFFFFFFF0u)
      for (j = 0; j < PN_TUPLE_LEN(it); j++) l = PN_PUSH(l, PN_TUPLE_AT(it, j));
    else l = PN_PUSH(l, it);
  }
  return by == PN_NIL ? potion_send(l, potion_str(P, PN_STR_PTR(name))) : potion_send(l, potion_str(P, PN_STR_PTR(name)), by);
}
/* ---- metaoperators: FN is the base operator as a closure of two arguments (the translator's p6_metaop_fn) ---- */
static PN p6_mop2(Potion *P, PN fn, PN a, PN b) { return p6_invoke(P, fn, P->lobby, PN_PUSH(PN_TUP(a), b)); }
static int p6_mop_islist(PN v) { return PN_IS_TUPLE(v) && ((struct PNObject *)potion_fwd(v))->uniq < 0xFFFFFFF0u; }
/* a >>op<< b: the operator on each pair of elements, into nested lists; a scalar side goes with every element.
 * dl/dr: that side may be the shorter one (the << / >> point at it), its elements repeat */
static PN p6_asgop_apply(Potion *P, PN cl, PN self, PN a, PN b) { return p6_mop2(P, PN_CLOSURE(cl)->data[0], a, b); }
static int p6_is_asgop(PN fn) { return PN_IS_CLOSURE(fn) && PN_CLOSURE(fn)->method == (PN_F)p6_asgop_apply; }
static PN p6_asgop(Potion *P, PN cl, PN self, PN fn) { /* &[+=]: the operator; a hyper stores its result (p6_hkeep) */
  PN c = potion_closure_new(P, (PN_F)p6_asgop_apply, potion_sig(P, "a=o,b=o"), 1);
  PN_CLOSURE(c)->data[0] = fn;
  PN_TOUCH(c);
  return c;
}
/* $v = p6_hkeep(OP, $v, RESULT) after $v >>[&op]>> x: the result when OP assigns, else $v; a container is changed in place */
static PN p6_hkeep(Potion *P, PN cl, PN self, PN fn, PN v, PN r) {
  PN_SIZE i;
  if (!p6_is_asgop(fn)) return v;
  if (PN_IS_TUPLE(v) && PN_IS_TUPLE(r) && PN_TUPLE_LEN(v) == PN_TUPLE_LEN(r)) { for (i = 0; i < PN_TUPLE_LEN(v); i++) PN_TUPLE_AT(v, i) = PN_TUPLE_AT(r, i); PN_TOUCH(v); return v; }
  if (PN_IS_TABLE(v) && PN_IS_TABLE(r)) {
    PN ks = potion_send(v, PN_STR("keys"));
    for (i = 0; i < PN_TUPLE_LEN(ks); i++) if (potion_send(r, PN_STR("exists"), PN_TUPLE_AT(ks, i)) != PN_TRUE) potion_send(v, PN_STR("delete"), PN_TUPLE_AT(ks, i));
    ks = potion_send(r, PN_STR("keys"));
    for (i = 0; i < PN_TUPLE_LEN(ks); i++) potion_table_put(P, PN_NIL, v, PN_TUPLE_AT(ks, i), potion_table_at(P, PN_NIL, r, PN_TUPLE_AT(ks, i)));
    return v;
  }
  return r;
}
static PN p6_hyper_len(Potion *P, const char *op, long la, long lb) {
  char m[200];
  snprintf(m, sizeof m, "Lists on either side of non-dwimmy hyperop of infix:<%.20s> are not of the same length while recursing\nleft: %ld elements, right: %ld elements\n", op, la, lb);
  return potion_send(P->lobby, PN_STR("die"), potion_str(P, m));
}
static PN p6_hyper(Potion *P, PN fn, const char *op, PN a, PN b, int dl, int dr) {
  PN out;
  PN_SIZE i, n, la, lb;
  int ta = PN_IS_TABLE(a), tb = PN_IS_TABLE(b);
  if (!p6_mop_islist(a) && !p6_mop_islist(b) && !ta && !tb) return p6_mop2(P, fn, a, b);
  if (p6_is_asgop(fn) && !p6_mop_islist(a) && !ta) return p6_die(P, PN_NIL, P->lobby, PN_STR("Cannot modify an immutable value"));
  if (ta || tb) { /* %a >>op<< %b: by key. The keys of both, of the side no arrow points at, or the common ones (<<op>>) */
    PN ka = ta ? potion_send(a, PN_STR("keys")) : PN_NIL, kb = tb ? potion_send(b, PN_STR("keys")) : PN_NIL;
    out = potion_table_empty(P);
    if (ta && tb) {
      for (i = 0; i < PN_TUPLE_LEN(ka); i++) {
        PN k = PN_TUPLE_AT(ka, i);
        if (dl && potion_send(b, PN_STR("exists"), k) != PN_TRUE) continue;
        potion_table_put(P, PN_NIL, out, k, p6_hyper(P, fn, op, potion_table_at(P, PN_NIL, a, k), potion_table_at(P, PN_NIL, b, k), dl, dr));
      }
      for (i = 0; !dr && i < PN_TUPLE_LEN(kb); i++) {
        PN k = PN_TUPLE_AT(kb, i);
        if (potion_send(a, PN_STR("exists"), k) != PN_TRUE) potion_table_put(P, PN_NIL, out, k, p6_hyper(P, fn, op, PN_NIL, potion_table_at(P, PN_NIL, b, k), dl, dr));
      }
      return out;
    }
    if (ta ? !dr : !dl) return p6_hyper_len(P, op, ta ? (long)PN_TUPLE_LEN(ka) : 1, tb ? (long)PN_TUPLE_LEN(kb) : 1);
    if (ta) ka = ka; else ka = kb;
    for (i = 0; i < PN_TUPLE_LEN(ka); i++) {
      PN k = PN_TUPLE_AT(ka, i), v = potion_table_at(P, PN_NIL, ta ? a : b, k);
      potion_table_put(P, PN_NIL, out, k, ta ? p6_hyper(P, fn, op, v, b, dl, dr) : p6_hyper(P, fn, op, a, v, dl, dr));
    }
    return out;
  }
  if (p6_mop_islist(a) && p6_mop_islist(b)) { /* an endless list is as long as the other one */
    int za = p6_is_lazy(a), zb = p6_is_lazy(b);
    if ((za && !(dl && !dr)) || (zb && !(dr && !dl))) { /* the endless side would give the length */
      char m[160];
      snprintf(m, sizeof m, "List on %s side of hyperop of infix:<%.20s> is known to be infinite", za && zb ? "both" : za ? "left" : "right", op);
      return p6_die(P, PN_NIL, P->lobby, potion_str(P, m));
    }
    if (za) a = p6_firstn(P, a, (long)PN_TUPLE_LEN(b));
    else if (zb) b = p6_firstn(P, b, (long)PN_TUPLE_LEN(a));
  }
  out = PN_TUP0();
  if (p6_isarr(a) || (!p6_mop_islist(a) && p6_isarr(b))) out = p6_mkarr(out); /* an Array gives one */
  if ((dl || dr) && ((p6_mop_islist(a) && !PN_TUPLE_LEN(a)) || (p6_mop_islist(b) && !PN_TUPLE_LEN(b)))) return out; /* an empty side */
  if (!p6_mop_islist(a)) {
    if (!dl && PN_TUPLE_LEN(b) != 1) return p6_hyper_len(P, op, 1, (long)PN_TUPLE_LEN(b));
    for (i = 0; i < PN_TUPLE_LEN(b); i++) out = PN_PUSH(out, p6_hyper(P, fn, op, a, PN_TUPLE_AT(b, i), dl, dr));
    return out;
  }
  if (!p6_mop_islist(b)) {
    if (!dr && PN_TUPLE_LEN(a) != 1) return p6_hyper_len(P, op, (long)PN_TUPLE_LEN(a), 1);
    for (i = 0; i < PN_TUPLE_LEN(a); i++) out = PN_PUSH(out, p6_hyper(P, fn, op, PN_TUPLE_AT(a, i), b, dl, dr));
    return out;
  }
  la = PN_TUPLE_LEN(a); lb = PN_TUPLE_LEN(b);
  { int wa = la > 1 && p6_is_whatever(PN_TUPLE_AT(a, la - 1)), wb = lb > 1 && p6_is_whatever(PN_TUPLE_AT(b, lb - 1));
    if (wa || wb) { /* (1, 2, *): the element in front of the star goes on */
      la -= wa; lb -= wb;
      n = (wa && !wb) ? lb : (wb && !wa) ? la : la > lb ? la : lb;
      for (i = 0; i < n; i++) out = PN_PUSH(out, p6_hyper(P, fn, op, PN_TUPLE_AT(a, i < la ? i : la - 1), PN_TUPLE_AT(b, i < lb ? i : lb - 1), dl, dr));
      return out;
    } }
  if (la != lb && !dl && !dr) return p6_hyper_len(P, op, (long)la, (long)lb);
  n = dl && dr ? (la > lb ? la : lb) : dl ? lb : dr ? la : la;
  if (!la || !lb) return out;
  for (i = 0; i < n; i++) out = PN_PUSH(out, p6_hyper(P, fn, op, PN_TUPLE_AT(a, i % la), PN_TUPLE_AT(b, i % lb), dl, dr));
  return out;
}
/* LIST>>.method, -<<LIST: F on every element; into nested lists and hashes unless NODAL. A hash keeps its keys, an Array is one again */
static PN p6_hymap(Potion *P, PN cl, PN self, PN l, PN f, PN nodal) {
  PN out;
  PN_SIZE i;
  if (PN_IS_TABLE(l) && !PN_IS_STR(potion_table_at(P, PN_NIL, l, potion_str(P, "$text")))) {
    PN ks = potion_send(l, PN_STR("keys"));
    out = potion_table_empty(P);
    for (i = 0; i < PN_TUPLE_LEN(ks); i++) {
      PN v = potion_table_at(P, PN_NIL, l, PN_TUPLE_AT(ks, i));
      v = nodal == PN_ZERO && (p6_mop_islist(v) || PN_IS_TABLE(v)) ? p6_hymap(P, cl, self, v, f, nodal) : p6_call1(P, f, v);
      potion_table_put(P, PN_NIL, out, PN_TUPLE_AT(ks, i), v);
    }
    return out;
  }
  if (p6s_kind(l) >= 0 || p6_is_lazy(l) || p6_isrng(l)) return potion_send(l, PN_STR("map"), f);
  if (!PN_IS_TUPLE(l) || p6l_ispair(l)) return p6_call1(P, f, l);
  out = PN_TUP0();
  if (p6_isarr(l) && nodal == PN_ZERO) out = p6_mkarr(out);
  for (i = 0; i < PN_TUPLE_LEN(l); i++) {
    PN v = PN_TUPLE_AT(l, i);
    out = PN_PUSH(out, nodal == PN_ZERO && (p6_mop_islist(v) || PN_IS_TABLE(v)) && !p6_isrng(v) ? p6_hymap(P, cl, self, v, f, nodal) : p6_call1(P, f, v));
  }
  return out;
}
static PN p6_deepmap(Potion *P, PN cl, PN self, PN f) { return p6_hymap(P, cl, P->lobby, self, f, PN_ZERO); }
static PN p6_nodemap(Potion *P, PN cl, PN self, PN f) { return p6_hymap(P, cl, P->lobby, self, f, PN_NUM(1)); }
static PN p6_metaop(Potion *P, PN cl, PN self, PN kind, PN op, PN fn, PN a, PN b) {
  char k[8]; /* a copy: the calls and lists made below move the string */
  snprintf(k, sizeof k, "%s", PN_IS_STR(kind) ? PN_STR_PTR(kind) : "");
  if (!PN_IS_CLOSURE(fn)) return PN_NIL;
  if (k[0] == 'I') return p6_mop2(P, fn, a, b);
  if (k[0] == 'R') return p6_mop2(P, fn, b, a);
  if (k[0] == 'h') {
    char ob[32];
    snprintf(ob, sizeof ob, "%s", PN_IS_STR(op) ? PN_STR_PTR(op) : "");
    return p6_hyper(P, fn, ob, a, b, k[1] == '<', k[2] == '>');
  }
  return p6z(P, PN_PUSH(PN_TUP(a), b), fn, k[0] == 'X');
}
/* [op] LIST with a closure; tri: [\op], the list of the partial results */
/* the value of an operator without operands ([*]() is 1); the chaining ones: True */
static int p6_op_chains(const char *o) {
  static const char *t[] = { "==", "!=", "<", "<=", ">", ">=", "eq", "ne", "lt", "le", "gt", "ge", "===", "=:=", "eqv", "before", "after", "~~", "(elem)", "(cont)", "(<=)", "(<)", "(>=)", "(>)", "(==)", 0 };
  int i;
  if (*o == '!' && o[1] && strcmp(o, "!=")) return 1;
  for (i = 0; t[i]; i++) if (!strcmp(t[i], o)) return 1;
  return 0;
}
static PN p6_op_empty(Potion *P, const char *o) {
  static const struct { const char *o; int k; } t[] = { { "+", 0 }, { "-", 0 }, { "*", 1 }, { "**", 1 }, { "+&", -1 }, { "+|", 0 }, { "+^", 0 }, { "lcm", 1 }, { "+<", 0 }, { "+>", 0 }, { 0, 0 } };
  int i;
  for (i = 0; t[i].o; i++) if (!strcmp(t[i].o, o)) return PN_NUM(t[i].k);
  if (p6_op_chains(o) || !strcmp(o, "&&") || !strcmp(o, "and") || !strcmp(o, "?&")) return PN_TRUE;
  if (!strcmp(o, "||") || !strcmp(o, "or") || !strcmp(o, "^^") || !strcmp(o, "xor") || !strcmp(o, "?|") || !strcmp(o, "?^")) return PN_FALSE;
  if (!strcmp(o, "~") || !strcmp(o, "~|") || !strcmp(o, "~^") || !strcmp(o, "~&")) return PN_STR("");
  if (!strcmp(o, "min")) return potion_double(P, HUGE_VAL);
  if (!strcmp(o, "max")) return potion_double(P, -HUGE_VAL);
  if (!strcmp(o, ",") || *o == 'Z' || *o == 'X') return PN_TUP0();
  return PN_NIL;
}
static PN p6_reduce_step(Potion *P, PN cl, PN self, PN x) {
  PN v = PN_CLOSURE(cl)->data[2] == PN_TRUE ? p6_mop2(P, PN_CLOSURE(cl)->data[0], PN_CLOSURE(cl)->data[1], x) : x;
  PN_CLOSURE(cl)->data[1] = v; PN_CLOSURE(cl)->data[2] = PN_TRUE;
  PN_TOUCH(cl);
  return v;
}
static PN p6_reduce_fn(Potion *P, PN cl, PN self, PN fn, PN list, PN tri, PN name) {
  PN acc, out = PN_TUP0();
  long i, n;
  int t = PN_IS_INT(tri) && PN_INT(tri);
  char o[32]; /* a copy: the operator's calls move the string */
  snprintf(o, sizeof o, "%s", PN_IS_STR(name) ? PN_STR_PTR(name) : "");
  if (!PN_IS_CLOSURE(fn)) return PN_NIL;
  if (!p6_mop_islist(list)) list = PN_TUP(list);
  n = (long)PN_TUPLE_LEN(list);
  if (p6_is_lazy(list)) { /* [\+] 1..*: each element when it is asked for, in order */
    PN c;
    if (!t) return p6_die(P, cl, self, PN_STR("Cannot reduce an endless list"));
    c = potion_closure_new(P, (PN_F)p6_reduce_step, potion_sig(P, "x=o"), 3);
    PN_CLOSURE(c)->data[0] = fn; PN_CLOSURE(c)->data[1] = PN_NIL; PN_CLOSURE(c)->data[2] = PN_FALSE;
    PN_TOUCH(c);
    return p6_lazyfn(P, list, 'm', c);
  }
  if (!n) return t ? out : p6_op_empty(P, o);
  if (!strcmp(o, "Z") || !strcmp(o, "X")) { /* of any number of lists */
    if (!t) return *o == 'Z' ? p6l_zipn(P, list) : p6l_crossn(P, list);
  }
  if (!strcmp(o, ",")) {
    for (i = 1; i <= n; i++) { acc = p6_firstn(P, list, i); out = PN_PUSH(out, acc); }
    return t ? out : list;
  }
  if (p6_op_chains(o)) { /* a < b < c: each pair */
    int ok = 1;
    if (t) out = PN_PUSH(out, PN_TRUE);
    for (i = 1; i < n; i++) {
      if (ok) ok = p6_sm_true(p6_bool(P, cl, self, p6_mop2(P, fn, PN_TUPLE_AT(list, i - 1), PN_TUPLE_AT(list, i))));
      if (!ok && !t) return PN_FALSE;
      if (t) out = PN_PUSH(out, PN_BOOL(ok));
    }
    return t ? out : PN_TRUE;
  }
  if (!strcmp(o, "**") || !strcmp(o, "=>") || !strcmp(o, "xx")) { /* right associative: from the end */
    acc = PN_TUPLE_AT(list, n - 1);
    if (t) out = PN_PUSH(out, acc);
    for (i = n - 2; i >= 0; i--) { acc = p6_mop2(P, fn, PN_TUPLE_AT(list, i), acc); if (t) out = PN_PUSH(out, acc); }
    return t ? out : acc;
  }
  acc = PN_TUPLE_AT(list, 0);
  if (t) out = PN_PUSH(out, acc);
  for (i = 1; i < n; i++) {
    acc = p6_mop2(P, fn, acc, PN_TUPLE_AT(list, i));
    if (t) out = PN_PUSH(out, acc);
  }
  return t ? out : acc;
}

/* [op] LIST: the operands are folded with the operator named OP; comparison operators chain */
PN p6_reduce(Potion *P, PN cl, PN self, PN op, PN list) {
  { int neg; if (PN_IS_STR(op) && p6s_op(PN_STR_PTR(op), &neg)) return p6_setop(P, cl, self, op, PN_IS_TUPLE(list) ? list : PN_TUP(list)); }
  char o[32]; /* a copy: the operator's calls move the string */
  PN_SIZE i, n;
  PN acc;
  snprintf(o, sizeof o, "%s", PN_IS_STR(op) ? PN_STR_PTR(op) : "+");
  if (!PN_IS_TUPLE(list)) list = PN_TUP(list);
  n = PN_TUPLE_LEN(list);
  if (!n) return p6_op_empty(P, o);
  if (!strcmp(o, "**")) { /* right associative */
    acc = PN_TUPLE_AT(list, n - 1);
    for (i = n - 1; i > 0; i--) acc = potion_send(p6_nv(P, PN_TUPLE_AT(list, i - 1)), PN_STR("**"), p6_nv(P, acc));
    return acc;
  }
  acc = PN_TUPLE_AT(list, 0);
  for (i = 1; i < n; i++) {
    PN b = PN_TUPLE_AT(list, i);
    double x = p6c_dbl(acc), y = p6c_dbl(b);
    int cmp = 0;
    if (!strcmp(o, "+")) acc = potion_send(p6_nv(P, acc), PN_STR("+"), p6_nv(P, b));
    else if (!strcmp(o, "-")) acc = potion_send(p6_nv(P, acc), PN_STR("-"), p6_nv(P, b));
    else if (!strcmp(o, "*")) acc = potion_send(p6_nv(P, acc), PN_STR("*"), p6_nv(P, b));
    else if (!strcmp(o, "/")) acc = p6c_num(P, y ? x / y : 0);
    else if (!strcmp(o, "**")) acc = potion_send(p6_nv(P, acc), PN_STR("**"), p6_nv(P, b));
    else if (!strcmp(o, "%")) acc = p6c_num(P, y ? fmod(x, y) : 0);
    else if (!strcmp(o, "~")) { char b1[64], b2[64]; acc = potion_strcat(P, (char*)p6t_str(P, acc, b1, sizeof b1), (char*)p6t_str(P, b, b2, sizeof b2)); }
    else if ((acc == PN_NIL || b == PN_NIL) && (!strcmp(o, "min") || !strcmp(o, "max"))) acc = acc == PN_NIL ? b : acc; /* an undefined value does not count */
    else if (!strcmp(o, "min")) acc = p6c_less(P, b, acc) ? b : acc;
    else if (!strcmp(o, "max")) acc = p6c_less(P, acc, b) ? b : acc;
    else if (!strcmp(o, "gcd")) acc = p6c_gcd_(P, cl, acc, b);
    else if (!strcmp(o, "lcm")) acc = p6c_lcm_(P, cl, acc, b);
    else if (!strcmp(o, "&&") || !strcmp(o, "and")) acc = P6_TRUTH(acc) ? b : acc;
    else if (!strcmp(o, "||") || !strcmp(o, "or")) acc = P6_TRUTH(acc) ? acc : b;
    else { /* chaining comparisons */
      char b1[64], b2[64];
      int sc = strcmp(p6t_str(P, acc, b1, sizeof b1), p6t_str(P, b, b2, sizeof b2));
      if (!strcmp(o, "<=")) cmp = x <= y; else if (!strcmp(o, ">=")) cmp = x >= y;
      else if (!strcmp(o, "<")) cmp = x < y; else if (!strcmp(o, ">")) cmp = x > y;
      else if (!strcmp(o, "==")) cmp = x == y; else if (!strcmp(o, "!=")) cmp = x != y;
      else if (!strcmp(o, "eq")) cmp = sc == 0; else if (!strcmp(o, "ne")) cmp = sc != 0;
      else if (!strcmp(o, "lt")) cmp = sc < 0; else if (!strcmp(o, "gt")) cmp = sc > 0;
      else if (!strcmp(o, "le")) cmp = sc <= 0; else if (!strcmp(o, "ge")) cmp = sc >= 0;
      else return PN_NIL;
      if (!cmp) return PN_FALSE;
      acc = b;
      if (i == n - 1) return PN_TRUE;
    }
  }
  if (n == 1 && p6_op_chains(o)) return PN_TRUE;
  return acc;
}

PN p6_chain(Potion *P, PN cl, PN self, PN a, PN b) {
  /* chained comparison: a op b op c with "is looser" chain semantics.
   * Called with all operand/op pairs as tuple args.
   * For now: just return boolean. */
  return PN_TRUE;
}

/* SEEDS ... END: the sequence operator, eager. One seed counts up or down by 1 (a string by its
 * succ / pred character), two seeds give the step, three a constant ratio (a geometric sequence).
 * END is a value (the sequence stops before passing it) or a closure (it stops after the first
 * value the closure takes as true); an INF end (`*`, `Inf`) stops after 10000 values: there are
 * no lazy lists here. */
static PN p6_seq_cmp_end(Potion *P, PN v, PN end, int up) {
  double x = p6c_dbl(v), e = p6c_dbl(end);
  return PN_BOOL(up ? x > e : x < e);
}
/* the last K values of the tuple OUT as a tuple, nil when it has fewer */
static PN p6_seq_last(Potion *P, PN out, long k) {
  PN t = PN_TUP0();
  long n = (long)PN_TUPLE_LEN(out), i;
  if (n < k) return PN_NIL;
  for (i = n - k; i < n; i++) t = PN_PUSH(t, PN_TUPLE_AT(out, i));
  return t;
}
/* a terminator closure of arity K (a block without parameters takes the topic: 1) on the last K values */
static int p6_seq_term(Potion *P, PN b, PN out) {
  long k = PN_CLOSURE(b)->arity > 0 ? PN_CLOSURE(b)->arity : 1;
  PN args = p6_seq_last(P, out, k);
  return args != PN_NIL && P6_TRUTH(p6_invoke(P, b, P->lobby, args));
}
PN p6_seq(Potion *P, PN cl, PN self, PN a, PN b, PN inf, PN excl) {
  PN out = PN_TUP0(), seeds = PN_IS_TUPLE(a) ? a : PN_TUP(a), v, gen = PN_NIL;
  PN_SIZE n = PN_TUPLE_LEN(seeds), i;
  long count = 0, limit = PN_TEST(inf) || !PN_IS_NUM(b) ? 10000 : 10000000; /* no end value: at most 10000 */
  int hit = 0;
  int is_cl = PN_IS_CLOSURE(b), geo = 0, up = 1;
  double step = 1, ratio = 1;
  if (n && PN_IS_CLOSURE(PN_TUPLE_AT(seeds, n - 1))) { gen = PN_TUPLE_AT(seeds, n - 1); n--; } /* 1, * + 2 ... : a generator */
  for (i = 0; i < n; i++) {
    out = PN_PUSH(out, PN_TUPLE_AT(seeds, i));
    if (is_cl && p6_seq_term(P, b, out)) { hit = 1; goto done; } /* the terminator may hit a seed already */
  }
  if (gen != PN_NIL) { /* each next value is the generator on the last values (its arity) */
    long k = PN_CLOSURE(gen)->arity;
    if (limit > 10000) limit = 10000; /* a generator need not reach the end value */
    while (count++ < limit) {
      PN args = p6_seq_last(P, out, k), nv;
      if (args == PN_NIL) break;
      nv = p6_invoke(P, gen, P->lobby, args);
      /* an explicit generator stops only on an exact hit of the end value: 1, 1, &[+] ... 9 misses it */
      out = PN_PUSH(out, nv);
      if (is_cl && p6_seq_term(P, b, out)) { hit = 1; break; }
      if (!is_cl && !PN_TEST(inf) && PN_IS_NUM(b) && PN_IS_NUM(nv) && p6c_dbl(nv) == p6c_dbl(b)) { hit = 1; break; }
    }
    goto done;
  }
  if (n == 0) return out;
  v = PN_TUPLE_AT(seeds, n - 1);
  if (PN_IS_STR(v) && !is_cl && PN_IS_STR(b)) { /* "a" ... "e", "e" ... "a": codepoints */
    unsigned long c, e;
    char u[8];
    long k1, k2;
    unsigned long *ca = p6_cps(v, &k1), *cb = p6_cps(b, &k2);
    if (k1 != 1 || k2 != 1) { free(ca); free(cb); return out; }
    c = ca[0]; e = cb[0]; free(ca); free(cb);
    while (c != e && count++ < limit) {
      c = c < e ? c + 1 : c - 1;
      out = PN_PUSH(out, potion_str2(P, u, p6_cp_enc(c, u)));
    }
    hit = 1;
    goto done;
  }
  if (!PN_IS_NUM(v)) return out;
  if (n >= 3) {
    double s1 = p6c_dbl(PN_TUPLE_AT(seeds, n - 3)), s2 = p6c_dbl(PN_TUPLE_AT(seeds, n - 2)), s3 = p6c_dbl(v);
    if (s2 - s1 != s3 - s2 && s1 != 0 && s2 != 0 && s2 / s1 == s3 / s2) { geo = 1; ratio = s3 / s2; }
    else step = s3 - s2;
  } else if (n == 2) step = p6c_dbl(v) - p6c_dbl(PN_TUPLE_AT(seeds, 0));
  else if (!is_cl && !PN_TEST(inf) && PN_IS_NUM(b)) step = p6c_dbl(b) >= p6c_dbl(v) ? 1 : -1;
  up = geo ? (ratio >= 1) : step >= 0;
  if (!is_cl && !PN_TEST(inf) && PN_IS_NUM(b)) { /* the seeds may already pass the end */
    PN t = PN_TUP0();
    for (i = 0; i < n; i++) {
      PN s = PN_TUPLE_AT(seeds, i);
      if (PN_TEST(p6_seq_cmp_end(P, s, b, up))) return t;
      t = PN_PUSH(t, s);
    }
  }
  while (count++ < limit) {
    double x = geo ? p6c_dbl(v) * ratio : p6c_dbl(v) + step;
    PN nv = p6c_num(P, x);
    if (!is_cl && !PN_TEST(inf) && PN_IS_NUM(b) && PN_TEST(p6_seq_cmp_end(P, nv, b, up))) break;
    out = PN_PUSH(out, nv);
    v = nv;
    if (is_cl && p6_seq_term(P, b, out)) { hit = 1; break; }
    if (!is_cl && !PN_TEST(inf) && PN_IS_NUM(b) && x == p6c_dbl(b)) { hit = 1; break; }
  }
done:
  if (PN_TEST(excl) && hit && PN_TUPLE_LEN(out) > 0) { /* ...^ : without the value that ends it */
    PN t = PN_TUP0(); PN_SIZE j;
    for (j = 0; j + 1 < PN_TUPLE_LEN(out); j++) t = PN_PUSH(t, PN_TUPLE_AT(out, j));
    return t;
  }
  return out;
}

/* a minmax b: the range from the smallest to the largest item of both */
PN p6_minmax(Potion *P, PN cl, PN self, PN a, PN b) {
  PN all = PN_TUP0(), lo = PN_NIL, hi = PN_NIL, two[2];
  PN_SIZE i;
  int k;
  two[0] = a; two[1] = b;
  for (k = 0; k < 2; k++)
    if (!PN_IS_TUPLE(two[k])) all = PN_PUSH(all, two[k]);
    else for (i = 0; i < PN_TUPLE_LEN(two[k]); i++) all = PN_PUSH(all, PN_TUPLE_AT(two[k], i));
  for (i = 0; i < PN_TUPLE_LEN(all); i++) {
    PN v = PN_TUPLE_AT(all, i);
    if (v == PN_NIL) continue;
    if (lo == PN_NIL || potion_send(lo, PN_cmp, v) == PN_NUM(1)) lo = v;
    if (hi == PN_NIL || potion_send(v, PN_cmp, hi) == PN_NUM(1)) hi = v;
  }
  return potion_send(P->lobby, potion_str(P, "p6_range"), lo, hi);
}

/* Z and X of any number of lists, each row reduced with the operator FN (nil: the row). A list that ends with `*` repeats
 * its last element; an endless result is a lazy list */
static long p6z_len(PN l) {
  long n;
  if (!PN_IS_TUPLE(l) || (((struct PNObject *)potion_fwd(l))->uniq == P6_PAIRUNIQ)) return 1;
  if (p6_is_lazy(l)) return PN_IS_INT(PN_TUPLE_AT(l, 2)) ? (long)PN_INT(PN_TUPLE_AT(l, 2)) : LONG_MAX;
  n = (long)PN_TUPLE_LEN(l);
  return n > 1 && p6_is_whatever(PN_TUPLE_AT(l, n - 1)) ? LONG_MAX : n;
}
static PN p6z_at(Potion *P, PN l, long i) {
  long n;
  if (!PN_IS_TUPLE(l) || (((struct PNObject *)potion_fwd(l))->uniq == P6_PAIRUNIQ)) return l;
  if (p6_is_lazy(l)) return p6_lazyat(P, l, i);
  n = (long)PN_TUPLE_LEN(l);
  return PN_TUPLE_AT(l, i >= n - 1 && n > 1 && p6_is_whatever(PN_TUPLE_AT(l, n - 1)) ? n - 2 : i);
}
static PN p6z_row(Potion *P, PN ls, PN fn, int cross, long i) {
  long n = (long)PN_TUPLE_LEN(ls), k, at[64];
  PN row = PN_TUP0(), acc;
  if (n > 64) n = 64;
  for (k = n - 1; k >= 0; k--) {
    long q = p6z_len(PN_TUPLE_AT(ls, k));
    if (!cross) at[k] = i;
    else if (q == LONG_MAX) { at[k] = i; i = 0; }
    else { at[k] = i % q; i /= q; }
  }
  for (k = 0; k < n; k++) { PN v = p6z_at(P, PN_TUPLE_AT(ls, k), at[k]); row = PN_PUSH(row, v); }
  if (!PN_IS_CLOSURE(fn)) return row;
  acc = PN_TUPLE_AT(row, 0);
  for (k = 1; k < n; k++) acc = p6_mop2(P, fn, acc, PN_TUPLE_AT(row, k));
  return acc;
}
static PN p6z_lazyrow(Potion *P, PN cl, PN self, PN i) {
  return p6z_row(P, PN_CLOSURE(cl)->data[0], PN_CLOSURE(cl)->data[1], PN_CLOSURE(cl)->data[2] == PN_TRUE, (long)PN_INT(i));
}
static PN p6z(Potion *P, PN ls, PN fn, int cross) {
  long n = (long)PN_TUPLE_LEN(ls), k, len = cross ? 1 : LONG_MAX, i;
  PN out = PN_TUP0();
  if (!n) return out;
  for (k = 0; k < n; k++) {
    long q = p6z_len(PN_TUPLE_AT(ls, k));
    if (!cross) { if (q < len) len = q; }
    else if (q == 0) return out;
    else len = len == LONG_MAX || q == LONG_MAX || len > LONG_MAX / q ? LONG_MAX : len * q;
  }
  if (len == LONG_MAX) {
    PN c = potion_closure_new(P, (PN_F)p6z_lazyrow, potion_sig(P, "i=o"), 3), rg;
    PN_CLOSURE(c)->data[0] = ls; PN_CLOSURE(c)->data[1] = fn; PN_CLOSURE(c)->data[2] = PN_BOOL(cross);
    PN_TOUCH(c);
    rg = p6_range(P, PN_NIL, PN_NIL, PN_ZERO, potion_double(P, HUGE_VAL));
    return p6_lazyfn(P, rg, 'm', c);
  }
  for (i = 0; i < len; i++) { PN v = p6z_row(P, ls, fn, cross, i); out = PN_PUSH(out, v); }
  return out;
}
PN p6_cross(Potion *P, PN cl, PN self, PN a, PN b) { return p6z(P, PN_PUSH(PN_TUP(a), b), PN_NIL, 1); }
PN p6_zip(Potion *P, PN cl, PN self, PN a, PN b) { return p6z(P, PN_PUSH(PN_TUP(a), b), PN_NIL, 0); }

/* ------------------------------------------------------------------ */
/* 13. Conversion / context operations */

PN p6_upto(Potion *P, PN cl, PN self, PN a) { /* ^N: 0 ..^ N */
  return p6_range_x(P, cl, self, PN_ZERO, p6_nv(P, a), PN_NUM(2));
}

PN p6_flatten(Potion *P, PN cl, PN self, PN a) {
  /* prefix |: flatten object into arg list */
  return a;
}
/* (1, |@a, 9): a slip inside a list literal. p6_slip marks a copy of the list (the array itself stays a plain
 * list) with the uniq P6_SLIPUNIQ, potion_tuple_push_skipnil (core/table.c, OP_SETTUPLE) splices the marked items into the list. A marker, not a position
 * mask: a list literal drops its nil items, positions would shift. */
PN p6_slip(Potion *P, PN cl, PN self, PN a) {
  PN t = PN_TUP0();
  PN_SIZE i;
  if (PN_IS_TABLE(a)) a = potion_send(a, PN_STR("pairs")); /* |%h */
  if (!PN_IS_TUPLE(a) || p6l_ispair(a)) return a;
  for (i = 0; i < PN_TUPLE_LEN(a); i++) t = PN_PUSH(t, PN_TUPLE_AT(a, i));
  ((struct PNObject *)potion_fwd(t))->uniq = P6_SLIPUNIQ;
  return t;
}
PN p6_chr(Potion *P, PN cl, PN self, PN a) {
  /* chr: codepoint to character string */
  if (!PN_IS_NUM(a)) return potion_str(P, "");
  int cp = (int)p6c_dbl(a);
  char buf[5] = {0};
  if (cp < 0x80) {
    buf[0] = (char)cp;
  } else if (cp < 0x800) {
    buf[0] = (char)(0xC0 | (cp >> 6));
    buf[1] = (char)(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    buf[0] = (char)(0xE0 | (cp >> 12));
    buf[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
    buf[2] = (char)(0x80 | (cp & 0x3F));
  } else {
    buf[0] = (char)(0xF0 | (cp >> 18));
    buf[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    buf[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    buf[3] = (char)(0x80 | (cp & 0x3F));
  }
  return potion_str(P, buf);
}

PN p6_scalar_deref(Potion *P, PN cl, PN self, PN a) {
  return a;
}

PN p6_array_deref(Potion *P, PN cl, PN self, PN a) {
  return a;
}

PN p6_ctx_scalar(Potion *P, PN cl, PN self, PN a) {
  return a;
}

PN p6_ctx_array(Potion *P, PN cl, PN self, PN a) {
  return a;
}

PN p6_ctx_hash(Potion *P, PN cl, PN self, PN a) { /* %(..): a Hash of the pairs or of keys and values */
  if (PN_IS_TABLE(a)) return a;
  if (a == PN_NIL) return potion_table_empty(P);
  return potion_send(P->lobby, PN_STR("p6_tohash"), PN_IS_TUPLE(a) && ((struct PNObject *)potion_fwd(a))->uniq == P6_PAIRUNIQ ? PN_TUP(a) : a);
}

/* ------------------------------------------------------------------ */
/* 14. Conditional ternary (?? !!) */

PN p6_conditional(Potion *P, PN cl, PN self, PN cond, PN t, PN f) {
  if (PN_TEST(cond)) return t;
  return f;
}

/* ------------------------------------------------------------------ */
/* 15. Pair / indexing */

/* key => value: a Pair is the tuple (key, value) marked with the uniq P6_PAIRUNIQ (.WHAT, .^name);
 * below p5's reserved list uniqs (P5_LISTUNIQ_K..), so p5 code sees a plain list */
PN p6_pair(Potion *P, PN cl, PN self, PN key, PN val) {
  PN t = PN_TUP0();
  t = PN_PUSH(t, key);
  t = PN_PUSH(t, val);
  ((struct PNObject *)potion_fwd(t))->uniq = P6_PAIRUNIQ;
  return t;
}

/* @a.splice(start = 0, count = rest, replacement..): the removed elements; @a changes in place (the translator
 * passes the arguments as one list). The new contents are built in a new list, which keeps the elements alive
 * while @a is emptied and filled again (a push keeps the identity of @a: the GC forwards a grown tuple) */
PN p6_splicem(Potion *P, PN cl, PN self, PN a, PN args) {
  PN removed = PN_TUP0(), nt = PN_TUP0();
  long n, start = 0, cnt, k, na = PN_IS_TUPLE(args) ? (long)PN_TUPLE_LEN(args) : 0;
  if (p6n_isbuf(P, a)) return potion_send(a, potion_str(P, "splice"), na > 0 ? PN_TUPLE_AT(args, 0) : PN_NIL, na > 1 ? PN_TUPLE_AT(args, 1) : PN_NIL, na > 2 ? p6_rest(P, cl, self, args, PN_NUM(2)) : PN_NIL);
  if (!PN_IS_TUPLE(a)) return removed;
  n = (long)PN_TUPLE_LEN(a);
  if (na > 0 && PN_IS_NUM(PN_TUPLE_AT(args, 0))) start = (long)p6c_dbl(PN_TUPLE_AT(args, 0));
  if (start < 0) start += n;
  if (start < 0) start = 0;
  if (start > n) start = n;
  cnt = na > 1 && PN_IS_NUM(PN_TUPLE_AT(args, 1)) ? (long)p6c_dbl(PN_TUPLE_AT(args, 1)) : n - start;
  if (cnt < 0) cnt = 0;
  if (start + cnt > n) cnt = n - start;
  for (k = 0; k < start; k++) nt = PN_PUSH(nt, PN_TUPLE_AT(a, k));
  for (k = start; k < start + cnt; k++) removed = PN_PUSH(removed, PN_TUPLE_AT(a, k));
  for (k = 2; k < na; k++) { /* the replacement: one list argument is flattened */
    PN r = PN_TUPLE_AT(args, k);
    if (na == 3 && PN_IS_TUPLE(r)) { PN_SIZE q; for (q = 0; q < PN_TUPLE_LEN(r); q++) nt = PN_PUSH(nt, PN_TUPLE_AT(r, q)); }
    else nt = PN_PUSH(nt, r);
  }
  for (k = start + cnt; k < n; k++) nt = PN_PUSH(nt, PN_TUPLE_AT(a, k));
  PN_GET_TUPLE(a)->len = 0;
  for (k = 0; k < (long)PN_TUPLE_LEN(nt); k++) potion_tuple_push(P, a, PN_TUPLE_AT(nt, k));
  PN_TOUCH(a);
  return removed;
}

/* OBJ[IDX]: a list of indexes (a range, 1,2) is a slice */
PN p6_index(Potion *P, PN cl, PN self, PN obj, PN idx) {
  idx = p6_ev(P, idx);
  if (PN_IS_CLOSURE(idx) && PN_IS_TUPLE(obj)) /* @a[*-2]: the code gets the number of elements */
    idx = p6_invoke(P, idx, P->lobby, PN_TUP(PN_NUM(PN_TUPLE_LEN(obj))));
  if (p6_is_whatever(idx) && PN_IS_TUPLE(obj)) return obj; /* @a[*]: all of it */
  if (PN_IS_TUPLE(idx)) {
    PN out = PN_TUP0();
    PN_SIZE i;
    if (p6_is_lazy(idx) && PN_IS_TUPLE(obj)) idx = p6_firstn(P, idx, (long)PN_TUPLE_LEN(obj) - (long)p6c_dbl(PN_TUPLE_AT(idx, 1))); /* @a[2..*] */
    for (i = 0; i < PN_TUPLE_LEN(idx); i++) out = PN_PUSH(out, p6_index(P, cl, self, obj, PN_TUPLE_AT(idx, i)));
    return out;
  }
  if (PN_IS_TUPLE(obj)) {
    long i = PN_IS_INT(idx) ? PN_INT(idx) : PN_IS_NUM(idx) ? (long)PN_DBL(idx) : 0;
    if (p6_is_lazy(obj)) return p6_lazyat(P, obj, i);
    if (i < 0) i += (long)PN_TUPLE_LEN(obj);
    if (i < 0 || i >= (long)PN_TUPLE_LEN(obj)) return PN_NIL;
    return PN_TUPLE_AT(obj, i);
  }
  return potion_send(obj, PN_STRN("at", 2), idx);
}

/* @a[lazy IDX]: the elements that exist, without the undefined ones past the end that @a[IDX] has */
static PN p6_lazyidx(Potion *P, PN cl, PN self, PN obj, PN idx) {
  if (PN_IS_TUPLE(obj) && PN_IS_TUPLE(idx)) {
    PN out = PN_TUP0();
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(idx); i++) {
      PN k = PN_TUPLE_AT(idx, i);
      if (PN_IS_INT(k) && PN_INT(k) >= (long)PN_TUPLE_LEN(obj)) break;
      out = PN_PUSH(out, k);
    }
    idx = out;
  }
  return p6_index(P, cl, self, obj, idx);
}

/* `for A..B` / `for ^N` over integers does not build the list: the loop source is the counting
 * range (MARK, first, count), which only p6_atpos and p6_elems (the for desugaring) read */
/* map and grep of an endless (or huge) range: (P6_LAZY_FN, 0, Inf, source, 'm' or 'g', function, the elements so far, the
 * position in the source); p6_lazyat computes as many elements as it needs */
#define P6_LAZY_FN "\001p6lazyf"
static int p6_is_lazyfn(PN obj) {
  PN m;
  if (!PN_IS_TUPLE(obj) || PN_TUPLE_LEN(obj) != 8) return 0;
  m = PN_TUPLE_AT(obj, 0);
  return PN_IS_STR(m) && PN_STR_LEN(m) == sizeof(P6_LAZY_FN) - 1 && !memcmp(PN_STR_PTR(m), P6_LAZY_FN, sizeof(P6_LAZY_FN) - 1);
}
static int p6_is_lazy(PN obj) {
  PN m;
  if (PN_IS_TUPLE(obj) && PN_TUPLE_LEN(obj) == 8) return p6_is_lazyfn(obj);
  if (!PN_IS_TUPLE(obj) || PN_TUPLE_LEN(obj) != 3) return 0;
  m = PN_TUPLE_AT(obj, 0);
  return PN_IS_STR(m) && PN_STR_LEN(m) == sizeof(P6_LAZY_MARK) - 1 && !memcmp(PN_STR_PTR(m), P6_LAZY_MARK, sizeof(P6_LAZY_MARK) - 1);
}
static int p6_intval(PN v, int64_t *out) {
  if (PN_IS_INT(v)) { *out = PN_INT(v); return 1; }
  if (PN_IS_DBL(v) && PN_DBL(v) == floor(PN_DBL(v)) && fabs(PN_DBL(v)) < 4e18) { *out = (int64_t)PN_DBL(v); return 1; }
  return 0;
}
static PN p6_call1(Potion *P, PN m, PN el);
static PN p6_lazyfn(Potion *P, PN src, int kind, PN fn) {
  PN t = PN_PUSH(PN_PUSH(PN_TUP(PN_STRN(P6_LAZY_FN, sizeof(P6_LAZY_FN) - 1)), PN_ZERO), potion_double(P, HUGE_VAL)), c;
  t = PN_PUSH(PN_PUSH(PN_PUSH(t, src), PN_NUM(kind)), fn);
  c = PN_TUP0();
  return PN_PUSH(PN_PUSH(t, c), PN_ZERO);
}
static PN p6_lazyat(Potion *P, PN l, long i) { /* element I of a counting range */
  PN c = PN_TUPLE_AT(l, 2), f = PN_TUPLE_AT(l, 1);
  if (p6_is_lazyfn(l) && PN_TUPLE_AT(l, 4) == PN_NUM('r')) { /* .roll(*): each element anew */
    while (i >= (long)PN_TUPLE_LEN(PN_TUPLE_AT(l, 6))) {
      PN v = potion_send(PN_TUPLE_AT(l, 3), PN_STR("roll"));
      c = PN_TUPLE_AT(l, 6);
      c = PN_PUSH(c, v);
      PN_TUPLE_AT(l, 6) = c;
      PN_TOUCH(l);
    }
    return i < 0 ? PN_NIL : PN_TUPLE_AT(PN_TUPLE_AT(l, 6), i);
  }
  if (p6_is_lazyfn(l)) {
    int kind = (int)PN_INT(PN_TUPLE_AT(l, 4));
    while (i >= (long)PN_TUPLE_LEN(PN_TUPLE_AT(l, 6))) {
      long pos = PN_INT(PN_TUPLE_AT(l, 7));
      PN el = p6_lazyat(P, PN_TUPLE_AT(l, 3), pos), v;
      if (el == PN_NIL) return PN_NIL;
      PN_TUPLE_AT(l, 7) = PN_NUM(pos + 1);
      v = p6_call1(P, PN_TUPLE_AT(l, 5), el);
      if (kind == 'g') { if (p6_bool(P, PN_NIL, PN_NIL, v) != PN_TRUE) continue; v = el; }
      c = PN_TUPLE_AT(l, 6);
      c = PN_PUSH(c, v);
      PN_TUPLE_AT(l, 6) = c;
      PN_TOUCH(l);
    }
    return i < 0 ? PN_NIL : PN_TUPLE_AT(PN_TUPLE_AT(l, 6), i);
  }
  if (i < 0 || (PN_IS_BIG(c) ? 0 : (double)i >= p6c_dbl(c))) return PN_NIL;
  return PN_IS_DBL(f) ? p6c_num(P, PN_DBL(f) + (double)i) : potion_big_add(P, f, PN_NUM(i));
}
/* the first N elements of a list; a counting range is made a list */
static PN p6_firstn(Potion *P, PN l, long n) {
  PN out = PN_TUP0();
  long i;
  int lz = p6_is_lazy(l);
  for (i = 0; i < n && (lz || i < (long)PN_TUPLE_LEN(l)); i++) {
    PN v = lz ? p6_lazyat(P, l, i) : PN_TUPLE_AT(l, i);
    if (lz && v == PN_NIL) break;
    out = PN_PUSH(out, v);
  }
  return out;
}
static PN p6_lazy(Potion *P, int64_t first, int64_t count) {
  return PN_PUSH(PN_PUSH(PN_TUP(PN_STRN(P6_LAZY_MARK, sizeof(P6_LAZY_MARK) - 1)), PN_NUM(first)), PN_NUM(count < 0 ? 0 : count));
}
PN p6_range(Potion *P, PN cl, PN self, PN a, PN b);
PN p6_upto(Potion *P, PN cl, PN self, PN a);
static PN p6_for_range(Potion *P, PN cl, PN self, PN a, PN b) {
  int64_t la, lb;
  if (p6_intval(a, &la) && PN_IS_NUM(b) && (PN_IS_INT(b) || isfinite(PN_DBL(b)))) {
    lb = PN_IS_INT(b) ? PN_INT(b) : (int64_t)floor(PN_DBL(b));
    return p6_lazy(P, la, lb - la + 1);
  }
  return p6_range(P, cl, self, a, b);
}
static PN p6_for_upto(Potion *P, PN cl, PN self, PN a) {
  int64_t n;
  if (p6_intval(a, &n)) return p6_lazy(P, 0, n);
  return p6_upto(P, cl, self, a);
}

PN p6_atpos(Potion *P, PN cl, PN self, PN obj, PN idx) {
  /* @ indexing (positional) */
  idx = p6_ev(P, idx);
  if (PN_IS_TUPLE(obj)) {
    long i = PN_IS_NUM(idx) ? (long)PN_DBL(idx) : 0;
    if (p6_is_lazy(obj))
      return p6_lazyat(P, obj, i);
    if (i < 0 || i >= (long)PN_TUPLE_LEN(obj)) return PN_NIL;
    return PN_TUPLE_AT(obj, i);
  }
  if (PN_IS_STR(obj) || PN_IS_NUM(obj) || PN_IS_BOOL(obj)) /* an item is a list of itself: "a"[0], for "a" -> $x */
    return (PN_IS_NUM(idx) ? (long)PN_DBL(idx) : 0) == 0 ? obj : PN_NIL;
  return potion_send(obj, PN_STRN("at", 2), idx);
}

PN p6_elems(Potion *P, PN cl, PN self, PN obj) {
  /* .elems / number of positional items, for `for` loop desugaring */
  if (p6_is_lazy(obj)) return PN_TUPLE_AT(obj, 2);
  if (PN_IS_TUPLE(obj)) return PN_NUM(PN_TUPLE_LEN(obj));
  if (obj == PN_NIL) return PN_NUM(0);
  return PN_NUM(1);
}

/* slurp(PATH) / PATH.IO.slurp: the contents of a file (undef if it cannot be read) */
static PN p6_slurp(Potion *P, PN cl, PN self, PN path) {
  FILE *fp;
  char *buf;
  long sz;
  PN r;
  if (!PN_IS_STR(path)) path = potion_send(path, PN_string);
  fp = fopen(PN_STR_PTR(path), "rb");
  if (!fp) return PN_NIL;
  fseek(fp, 0, SEEK_END); sz = ftell(fp); fseek(fp, 0, SEEK_SET);
  buf = malloc(sz + 1);
  if (!buf || fread(buf, 1, sz, fp) != (size_t)sz) { fclose(fp); free(buf); return PN_NIL; }
  fclose(fp);
  r = potion_str2(P, buf, sz);
  free(buf);
  return r;
}
/* spurt(PATH, TEXT) / PATH.IO.spurt(TEXT): write (replace) a file, true on success */
static PN p6_spurt(Potion *P, PN cl, PN self, PN path, PN text) {
  FILE *fp;
  PN ok;
  if (!PN_IS_STR(path)) path = potion_send(path, PN_string);
  if (!PN_IS_STR(text)) text = potion_send(text, PN_string);
  fp = fopen(PN_STR_PTR(path), "wb");
  if (!fp) return PN_FALSE;
  ok = PN_BOOL(fwrite(PN_STR_PTR(text), 1, PN_STR_LEN(text), fp) == PN_STR_LEN(text));
  fclose(fp);
  return ok;
}
static PN p6_str_chars(Potion *P, PN cl, PN self) {
  long i, n = 0;
  for (i = 0; i < (long)PN_STR_LEN(self); i++) if ((((unsigned char)PN_STR_PTR(self)[i]) & 0xC0) != 0x80) n++;
  return PN_NUM(n);
}
/* "a\nb\n".lines: the lines without their newline */
static PN p6_str_lines(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0();
  long i, start = 0, len = PN_STR_LEN(self);
  for (i = 0; i <= len; i++) {
    if (i == len || PN_STR_PTR(self)[i] == '\n') {
      if (i < len || i > start) {
        long e = i;
        if (e > start && PN_STR_PTR(self)[e - 1] == '\r') e--;
        out = PN_PUSH(out, potion_str2(P, PN_STR_PTR(self) + start, e - start));
      }
      start = i + 1;
    }
  }
  return out;
}
static PN p6_str_words(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0();
  long i = 0, len = PN_STR_LEN(self);
  while (i < len) {
    long st;
    while (i < len && isspace((unsigned char)PN_STR_PTR(self)[i])) i++;
    st = i;
    while (i < len && !isspace((unsigned char)PN_STR_PTR(self)[i])) i++;
    if (i > st) out = PN_PUSH(out, potion_str2(P, PN_STR_PTR(self) + st, i - st));
  }
  return out;
}
static PN p6_unlink(Potion *P, PN cl, PN self, PN path) {
  if (!PN_IS_STR(path)) path = potion_send(path, PN_string);
  return PN_BOOL(remove(PN_STR_PTR(path)) == 0);
}
static int p6_last_flag; /* `last` in a block called by map/grep */
/* Empty: the slip of no items (also what `next` gives in a map block) */
static PN p6_empty(Potion *P, PN cl, PN self, PN a) {
  PN t = PN_TUP0();
  ((struct PNObject *)potion_fwd(t))->uniq = P6_SLIPUNIQ;
  return t;
}
static PN p6_slip_fn(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d, PN e, PN f) {
  PN v[6] = { a, b, c, d, e, f }, t = PN_TUP0();
  int i;
  for (i = 0; i < 6; i++) if (v[i] != PN_NIL && v[i] != PN_P5NOARG) t = PN_PUSH(t, v[i]);
  if (PN_TUPLE_LEN(t) == 1 && PN_IS_TUPLE(PN_TUPLE_AT(t, 0))) return p6_slip(P, cl, self, PN_TUPLE_AT(t, 0));
  ((struct PNObject *)potion_fwd(t))->uniq = P6_SLIPUNIQ;
  return t;
}
static PN p6_last(Potion *P, PN cl, PN self, PN a) { p6_last_flag = 1; return PN_NIL; }
/* list methods taking a block: the block is called with each element (it is the topic $_ of a bare block) */
static PN p6_isa(Potion *P, PN cl, PN self, PN v, PN type);
/* the matcher of grep / sort is resolved once per call: a closure is called with each element;
 * a type (a vtable object or its name string; a bare Int etc. is the class itself) is an isa
 * test per element; any other value is a smartmatch. Calling a non-Code matcher crashed
 * (potion_call on a vtable). */
static PN p6_match_setup(Potion *P, PN block) {
  if (PN_IS_CLOSURE(block) || PN_IS_STR(block) || !PN_IS_PTR(block)) return block;
  if (PN_TYPE(block) == PN_TVTABLE) { /* a type object: its name */
    PN s = potion_send(block, PN_string);
    if (PN_IS_STR(s)) return s;
  }
  return block;
}
static PN p6_call1(Potion *P, PN mode, PN el) {
  if (PN_IS_CLOSURE(mode)) {
    PN argv[2] = { P->lobby, el };
    return potion_call(P, mode, 2, argv);
  }
  if (PN_IS_STR(mode)) return p6_isa(P, PN_NIL, P->lobby, el, mode);
  return p6_smartmatch(P, PN_NIL, P->lobby, el, mode);
}
static PN p6_mapper(Potion *P, PN self, PN block, int flat) {
  PN out = PN_TUP0(), mode = p6_match_setup(P, block);
  /* a bare scalar list (grep(Int, 2)) is a one-element list, like Raku */
  if (!PN_IS_TUPLE(self)) self = PN_TUP(self);
  if (p6_is_lazy(self) && !flat) return p6_lazyfn(P, self, 'm', mode);
  PN_SIZE i, k = 1;
  /* -> $a, $b { }: each call takes as many elements as the block has parameters */
  if (PN_IS_CLOSURE(mode) && PN_CLOSURE(mode)->arity > 1) k = (PN_SIZE)PN_CLOSURE(mode)->arity;
  for (i = 0; i < PN_TUPLE_LEN(self); i += k) {
    PN r;
    if (k > 1) {
      PN args = PN_TUP0();
      PN_SIZE j;
      for (j = 0; j < k; j++) args = PN_PUSH(args, i + j < PN_TUPLE_LEN(self) ? PN_TUPLE_AT(self, i + j) : PN_NIL);
      r = p6_invoke(P, mode, P->lobby, args);
    } else
      r = p6_call1(P, mode, PN_TUPLE_AT(self, i));
    if (p6_last_flag) { p6_last_flag = 0; break; }
    if (PN_IS_TUPLE(r) && (flat || ((struct PNObject *)potion_fwd(r))->uniq == P6_SLIPUNIQ)) { PN_SIZE j; for (j = 0; j < PN_TUPLE_LEN(r); j++) out = PN_PUSH(out, PN_TUPLE_AT(r, j)); } /* a slip, or `next` */
    else out = PN_PUSH(out, r);
  }
  return out;
}
static PN p6_list_map(Potion *P, PN cl, PN self, PN block) { return p6_mapper(P, self, block, 0); }
static PN p6_list_flatmap(Potion *P, PN cl, PN self, PN block) { return p6_mapper(P, self, block, 1); }
/* the grep flags: :k the original indices, :kv index,value pairs flattened,
 * :p index => value pairs. The translator passes a small int for the function
 * form and the (key, true) pair the method-call path translates for the other. */
static int p6_grep_flag(PN f) {
  if (PN_IS_INT(f)) return (int)PN_INT(f);
  if (PN_IS_TUPLE(f) && PN_TUPLE_LEN(f) == 2 && PN_IS_STR(PN_TUPLE_AT(f, 0))) {
    const char *k = PN_STR_PTR(PN_TUPLE_AT(f, 0));
    size_t l = PN_STR_LEN(PN_TUPLE_AT(f, 0));
    if (l == 1 && k[0] == 'k') return 1;
    if (l == 2 && !memcmp(k, "kv", 2)) return 2;
    if (l == 1 && k[0] == 'p') return 3;
  }
  return 0; /* :v / absent: the plain values */
}
static PN p6_list_grep(Potion *P, PN cl, PN self, PN block, PN flag) {
  int fl = p6_grep_flag(flag);
  PN out = PN_TUP0(), mode = p6_match_setup(P, block);
  if (!PN_IS_TUPLE(self)) self = PN_TUP(self);
  if (p6_is_lazy(self) && !fl) return p6_lazyfn(P, self, 'g', mode);
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) {
    PN el = PN_TUPLE_AT(self, i), r = p6_call1(P, mode, el);
    if (p6_last_flag) { p6_last_flag = 0; break; }
    if (p6_bool(P, cl, self, r) == PN_TRUE) {
      if (fl == 1) out = PN_PUSH(out, PN_NUM((int64_t)i));
      else if (fl == 2) out = PN_PUSH(out, PN_NUM((int64_t)i)), out = PN_PUSH(out, el);
      else if (fl == 3) {
        PN pr = PN_TUP(PN_NUM((int64_t)i));
        out = PN_PUSH(out, PN_PUSH(pr, el));
      }
      else out = PN_PUSH(out, el);
    }
  }
  return out;
}
/* the function forms grep(BLOCK, LIST...) / map(BLOCK, LIST): the same logic as the tuple
 * methods; grep takes an optional :k/:kv/:p flag as the third argument */
static PN p6_grep_fn(Potion *P, PN cl, PN self, PN block, PN list, PN flag) {
  if (self != P->lobby) list = self, flag = PN_NIL; /* 5.grep(..) */
  return p6_list_grep(P, cl, list, block, flag);
}
/* @l.first(MATCHER [, :k | :kv | :p] [, :end]): the first (or with :end the last) element the
 * matcher accepts, Nil when none; without a matcher the first element */
static int p6_is_end_flag(PN f) {
  return PN_IS_TUPLE(f) && PN_TUPLE_LEN(f) == 2 && PN_IS_STR(PN_TUPLE_AT(f, 0))
    && PN_STR_LEN(PN_TUPLE_AT(f, 0)) == 3 && !memcmp(PN_STR_PTR(PN_TUPLE_AT(f, 0)), "end", 3) && PN_TEST(PN_TUPLE_AT(f, 1));
}
static PN p6_list_elems(Potion *P, PN cl, PN self) {
  if (p6_is_lazy(self)) return p6_isinf(PN_TUPLE_AT(self, 2)) ? p6_die(P, cl, self, PN_STR("Cannot .elems a lazy list")) : PN_TUPLE_AT(self, 2);
  return PN_NUM(PN_TUPLE_LEN(self));
}
static PN p6_list_first(Potion *P, PN cl, PN self, PN block, PN f1, PN f2) {
  int end = p6_is_end_flag(f1) || p6_is_end_flag(f2), fl = p6_grep_flag(p6_is_end_flag(f1) ? f2 : f1);
  PN mode;
  long n, i;
  if (!PN_IS_TUPLE(self)) self = PN_TUP(self);
  n = (long)PN_TUPLE_LEN(self);
  if (p6_is_lazy(self)) n = LONG_MAX;
  if (block == PN_NIL) return n == LONG_MAX ? p6_lazyat(P, self, 0) : n ? PN_TUPLE_AT(self, 0) : PN_NIL;
  mode = p6_match_setup(P, block);
  for (i = 0; i < n; i++) {
    long ix = end ? n - 1 - i : i;
    PN el = n == LONG_MAX ? p6_lazyat(P, self, i) : PN_TUPLE_AT(self, ix), r;
    if (n == LONG_MAX && el == PN_NIL) break;
    r = p6_call1(P, mode, el);
    if (p6_bool(P, cl, self, r) == PN_TRUE) {
      if (fl == 1) return PN_NUM(ix);
      if (fl == 2 || fl == 3) return PN_PUSH(PN_TUP(PN_NUM(ix)), el); /* :kv and :p (a pair is a 2-tuple) */
      return el;
    }
  }
  return PN_NIL;
}
/* first(MATCHER, ITEMS..., :end, :k): ITEMS is the tuple of the other arguments, the ones whose bit is
 * set in MASK are slips (spread); a colon pair flag (:end, :k, :kv, :p, value True) is an option, a
 * single unslipped list item is the list */
static PN p6_first_fn(Potion *P, PN cl, PN self, PN m, PN items, PN mask) {
  PN list = PN_TUP0(), f[2] = { PN_NIL, PN_NIL };
  long mk = PN_IS_INT(mask) ? PN_INT(mask) : 0;
  PN_SIZE i, n = PN_IS_TUPLE(items) ? PN_TUPLE_LEN(items) : 0, nf = 0, plain = 0;
  PN last = PN_NIL;
  for (i = 0; i < n; i++) {
    PN it = PN_TUPLE_AT(items, i);
    if (PN_IS_TUPLE(it) && PN_TUPLE_LEN(it) == 2 && PN_IS_STR(PN_TUPLE_AT(it, 0)) && PN_TUPLE_AT(it, 1) == PN_TRUE) {
      if (nf < 2) f[nf++] = it;
      continue;
    }
    if (i < 62 && (mk >> i) & 1 && PN_IS_TUPLE(it)) {
      PN_SIZE j;
      for (j = 0; j < PN_TUPLE_LEN(it); j++) list = PN_PUSH(list, PN_TUPLE_AT(it, j));
    } else { list = PN_PUSH(list, it); plain++; last = it; }
  }
  if (plain == 1 && PN_TUPLE_LEN(list) == 1 && PN_IS_TUPLE(last)) list = last;
  return p6_list_first(P, cl, list, m, f[0], f[1]);
}
/* @a Z+= @b: the result R of the zip, then the rest of @a */
static PN p6_zkeep(Potion *P, PN cl, PN self, PN a, PN r) {
  PN_SIZE i;
  if (PN_IS_TUPLE(a) && PN_IS_TUPLE(r)) for (i = PN_TUPLE_LEN(r); i < PN_TUPLE_LEN(a); i++) r = PN_PUSH(r, PN_TUPLE_AT(a, i));
  return r;
}
static PN p6_map_fn(Potion *P, PN cl, PN self, PN block, PN list) {
  if (self != P->lobby) list = self; /* 5.map(..) */
  return p6_list_map(P, cl, list, block);
}
#define p6_numval(v) p6_numval_(p6_ev(P, (v)))
static double p6_numval_(PN v) { return PN_IS_INT(v) ? (double)PN_INT(v) : PN_IS_NUM(v) ? PN_DBL(v) : 0; }
static PN p6_list_sum(Potion *P, PN cl, PN self) {
  double t = 0; int dbl = 0;
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) { PN v = PN_TUPLE_AT(self, i); t += p6_numval(v); if (!PN_IS_INT(v)) dbl = 1; }
  return dbl ? potion_send(PN_NUM(0), PN_STR("+"), PN_NUM(t)) : PN_NUM((int64_t)t);
}
static PN p6_flat_in(Potion *P, PN out, PN l) { /* the items of an Array are containers: a list in one stays an item */
  PN_SIZE i;
  int arr = p6_isarr(l);
  for (i = 0; i < PN_TUPLE_LEN(l); i++) {
    PN v = PN_TUPLE_AT(l, i);
    if (!arr && PN_IS_TUPLE(v) && !p6l_ispair(v) && !p6_jkind(v) && !p6_is_lazy(v)) out = p6_flat_in(P, out, v);
    else out = PN_PUSH(out, v);
  }
  return out;
}
static PN p6_list_flat(Potion *P, PN cl, PN self) { return p6_is_lazy(self) ? self : p6_flat_in(P, PN_TUP0(), self); }
/* List / scalar: Raku coerces a List to its .elems (count) in a numeric
 * context, so @a / 2 == @a.elems / 2 (a number), not a per-element op. */
/* .Str .Int .Numeric .Num: the conversions of numbers and strings */
static PN p6_conv_str(Potion *P, PN cl, PN self) { return PN_IS_STR(self) ? self : self == PN_NIL ? PN_STR("") : p6_strval(P, self); }
static PN p6_conv_num(Potion *P, PN cl, PN self) {
  double d;
  if (PN_IS_NUM(self)) return self;
  if (!PN_IS_STR(self)) return PN_NUM(0);
  d = strtod(PN_STR_PTR(self), NULL);
  return d == (double)(long)d ? PN_NUM((int64_t)d) : potion_double(P, d);
}
static PN p6_conv_int(Potion *P, PN cl, PN self) {
  PN n = p6_conv_num(P, cl, self);
  return PN_IS_INT(n) ? n : PN_NUM((int64_t)p6c_dbl(n));
}
/* ---- IO::Path: "f".IO, $*PROGRAM; an object with one ivar, the path string ---- */
static PN p6_iopath_vt;
#define P6_IOPATH(self) (((struct PNObject *)(self))->ivars[0])
static PN p6_iopath_new(Potion *P, PN path) {
  PN o;
  if (!PN_IS_STR(path)) path = p6_strval(P, path);
  o = potion_object_new(P, PN_NIL, p6_iopath_vt);
  P6_IOPATH(o) = path;
  PN_TOUCH(o);
  return o;
}
static int p6_is_iopath(Potion *P, PN v) { return PN_IS_PTR(v) && PN_TYPE(v) == potion_class_type(P, p6_iopath_vt); }
/* the path text of an IO::Path or any value, as a malloc'ed C string (no GC pointer kept over allocations) */
static char *p6_pathdup(Potion *P, PN v) {
  PN s = p6_is_iopath(P, v) ? P6_IOPATH(v) : p6_strval(P, v);
  char *r = malloc(PN_STR_LEN(s) + 1);
  if (!r) potion_allocation_error();
  memcpy(r, PN_STR_PTR(s), PN_STR_LEN(s)); r[PN_STR_LEN(s)] = 0;
  return r;
}
static PN p6_str_io(Potion *P, PN cl, PN self) { return p6_iopath_new(P, self); }
static PN p6_io_string(Potion *P, PN cl, PN self) { return P6_IOPATH(self); }
static PN p6_io_self(Potion *P, PN cl, PN self) { return self; }
static PN p6_io_gist(Potion *P, PN cl, PN self) { PN s = potion_strcat(P, "\"", PN_STR_PTR(P6_IOPATH(self))); return potion_strcat(P, PN_STR_PTR(s), "\".IO"); }
static size_t p6_path_trim(const char *s, size_t n) { while (n > 1 && s[n - 1] == '/') n--; return n; } /* trailing slashes, not the root */
/* the parent directory, as IO::Spec::Unix: "a/b" -> "a", "b" -> ".", "." -> "..", "/a" -> "/" */
static char *p6_path_parent(const char *s) {
  size_t n = p6_path_trim(s, strlen(s));
  char *r = malloc(n + 4);
  long i;
  if (!r) potion_allocation_error();
  if (n == 1 && s[0] == '/') { strcpy(r, "/"); return r; }
  if (n == 1 && s[0] == '.') { strcpy(r, ".."); return r; }
  if (n >= 2 && s[n - 1] == '.' && s[n - 2] == '.' && (n == 2 || s[n - 3] == '/')) { memcpy(r, s, n); strcpy(r + n, "/.."); return r; }
  for (i = (long)n - 1; i >= 0 && s[i] != '/'; i--) ;
  if (i < 0) strcpy(r, ".");
  else if (i == 0) strcpy(r, "/");
  else { n = p6_path_trim(s, (size_t)i); memcpy(r, s, n); r[n] = 0; }
  return r;
}
static PN p6_io_parent(Potion *P, PN cl, PN self, PN levels) {
  long k = PN_IS_INT(levels) ? PN_INT(levels) : 1;
  char *p = p6_pathdup(P, self);
  PN r;
  while (k-- > 0) { char *q = p6_path_parent(p); free(p); p = q; }
  r = p6_iopath_new(P, PN_STR(p));
  free(p);
  return r;
}
static PN p6_path_join(Potion *P, const char *dir, PN name) {
  char *nm = p6_pathdup(P, name), *buf = malloc(strlen(dir) + strlen(nm) + 2);
  PN r;
  if (!buf) potion_allocation_error();
  sprintf(buf, "%s%s%s", dir, *dir && dir[strlen(dir) - 1] == '/' ? "" : "/", nm);
  r = p6_iopath_new(P, PN_STR(buf));
  free(buf); free(nm);
  return r;
}
static PN p6_io_add(Potion *P, PN cl, PN self, PN name) {
  char *p = p6_pathdup(P, self);
  PN r = p6_path_join(P, p, name);
  free(p);
  return r;
}
static PN p6_io_sibling(Potion *P, PN cl, PN self, PN name) {
  char *p = p6_pathdup(P, self), *d = p6_path_parent(p);
  PN r = !strcmp(d, ".") ? p6_iopath_new(P, name) : p6_path_join(P, d, name);
  free(p); free(d);
  return r;
}
static PN p6_io_basename(Potion *P, PN cl, PN self) {
  char *p = p6_pathdup(P, self);
  size_t n = p6_path_trim(p, strlen(p));
  long i;
  PN r;
  for (i = (long)n - 1; i >= 0 && p[i] != '/'; i--) ;
  r = n == 1 && p[0] == '/' ? PN_STR("/") : potion_str2(P, p + i + 1, n - i - 1);
  free(p);
  return r;
}
static int p6l_pair(PN v, const char *key, PN *val);
/* .extension: the text behind the last dot; :parts(N or RANGE): of so many dots, '' without them; .extension(NEW, :parts, :joiner): that
 * replaced by JOINER ~ NEW, the same path when it has not so many */
static PN p6_io_extension(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2) {
  PN b = p6_io_basename(P, cl, self), a[3], sub = PN_NIL, parts = PN_NIL, join = PN_NIL, v, r;
  double lo = 1, hi = 1;
  long n, dots = 0, len = (long)PN_STR_LEN(b), at = len, i;
  a[0] = a0; a[1] = a1; a[2] = a2;
  for (i = 0; i < 3; i++) {
    if (a[i] == PN_NIL || a[i] == PN_P5NOARG) continue;
    if (p6l_pair(a[i], "parts", &v)) parts = v;
    else if (p6l_pair(a[i], "joiner", &v)) join = v;
    else if (sub == PN_NIL) sub = p6_strval(P, a[i]);
  }
  if (PN_IS_TUPLE(parts)) {
    if (p6_is_lazy(parts)) {
      PN c = PN_TUPLE_AT(parts, 2);
      lo = p6c_dbl(p6_lazyat(P, parts, 0)); hi = lo + (PN_IS_NUM(c) ? PN_DBL(c) - 1 : 1e18);
      if (isnan(hi)) return p6_die(P, cl, self, PN_STR("Cannot use NaN as the end point of the range of parts"));
      if (hi < lo) hi = INFINITY;
    } else if (!PN_TUPLE_LEN(parts)) { lo = 1; hi = 0; }
    else {
      if (!PN_IS_NUM(PN_TUPLE_AT(parts, 0))) return p6_die(P, cl, self, PN_STR("The range of parts must be numeric"));
      lo = PN_DBL(PN_TUPLE_AT(parts, 0)); hi = PN_DBL(PN_TUPLE_AT(parts, PN_TUPLE_LEN(parts) - 1));
    }
  } else if (parts != PN_NIL) lo = hi = p6c_dbl(p6_nv(P, parts));
  else if (sub != PN_NIL) lo = 0; /* 0..1: "foo".IO.extension("x") is foo.x */
  for (i = len - 1; i >= 0; i--) if (PN_STR_PTR(b)[i] == '.') { if (dots >= hi) break; dots++; at = i; }
  n = dots;
  if (sub == PN_NIL) return n < lo || n > hi || !n ? PN_STR("") : potion_str(P, PN_STR_PTR(b) + at + 1);
  if (n < lo || n > hi) return self;
  join = join == PN_NIL ? PN_STR(PN_STR_LEN(sub) ? "." : "") : p6_strval(P, join);
  { PN p = P6_IOPATH(self);
    r = potion_str2(P, PN_STR_PTR(p), PN_STR_LEN(p) - (len - at)); }
  r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(join));
  r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(sub));
  return p6_str_io(P, cl, r);
}
/* file tests: e f d s r w x l */
static PN p6_io_test(Potion *P, PN self, char t) {
  char *p = p6_pathdup(P, self);
  struct stat st;
  int ok = (t == 'l' ? lstat(p, &st) : stat(p, &st)) == 0;
  PN r = PN_FALSE;
  if (ok) switch (t) {
    case 'e': r = PN_TRUE; break;
    case 'f': r = PN_BOOL(S_ISREG(st.st_mode)); break;
    case 'd': r = PN_BOOL(S_ISDIR(st.st_mode)); break;
    case 'l': r = PN_BOOL(S_ISLNK(st.st_mode)); break;
    case 's': r = PN_NUM(st.st_size); break;
    case 'r': r = PN_BOOL(access(p, R_OK) == 0); break;
    case 'w': r = PN_BOOL(access(p, W_OK) == 0); break;
    case 'x': r = PN_BOOL(access(p, X_OK) == 0); break;
  }
  free(p);
  return r;
}
static PN p6_io_e(Potion *P, PN cl, PN self) { return p6_io_test(P, self, 'e'); }
static PN p6_io_f(Potion *P, PN cl, PN self) { return p6_io_test(P, self, 'f'); }
static PN p6_io_d(Potion *P, PN cl, PN self) { return p6_io_test(P, self, 'd'); }
static PN p6_io_l(Potion *P, PN cl, PN self) { return p6_io_test(P, self, 'l'); }
static PN p6_io_s(Potion *P, PN cl, PN self) { return p6_io_test(P, self, 's'); }
static PN p6_io_r(Potion *P, PN cl, PN self) { return p6_io_test(P, self, 'r'); }
static PN p6_io_w(Potion *P, PN cl, PN self) { return p6_io_test(P, self, 'w'); }
static PN p6_io_x(Potion *P, PN cl, PN self) { return p6_io_test(P, self, 'x'); }
static PN p6_io_absolute(Potion *P, PN cl, PN self) {
  char *p = p6_pathdup(P, self), cwd[4096];
  PN r;
  if (p[0] == '/' || !getcwd(cwd, sizeof cwd)) { r = PN_STR(p); free(p); return r; }
  r = P6_IOPATH(p6_path_join(P, cwd, PN_STR(p)));
  free(p);
  return r;
}
static PN p6_io_slurp(Potion *P, PN cl, PN self) { return p6_slurp(P, cl, self, P6_IOPATH(self)); }
static PN p6_io_spurt(Potion *P, PN cl, PN self, PN text) { return p6_spurt(P, cl, self, P6_IOPATH(self), text); }
/* .lines / .lines(N): the lines without their newline (the call sites pad the optional limit) */
static PN p6_io_lines(Potion *P, PN cl, PN self, PN limit) {
  PN s = p6_slurp(P, cl, self, P6_IOPATH(self)), out;
  if (s == PN_NIL) return PN_TUP0();
  out = p6_str_lines(P, cl, s);
  if (PN_IS_INT(limit) && PN_INT(limit) >= 0 && PN_INT(limit) < (long)PN_TUPLE_LEN(out)) {
    PN t = PN_TUP0();
    long i;
    for (i = 0; i < PN_INT(limit); i++) t = PN_PUSH(t, PN_TUPLE_AT(out, i));
    return t;
  }
  return out;
}
static PN p6_io_unlink(Potion *P, PN cl, PN self) { return p6_unlink(P, cl, self, P6_IOPATH(self)); }

/* open(PATH, :r / :w / :a / :rw ...): a file handle (a PNFile, read and written through the p5 natives);
 * the named arguments arrive as (key, value) pairs. Dies when the file cannot be opened. */
static PN p6_open(Potion *P, PN cl, PN self, PN path, PN m1, PN m2, PN m3) {
  PN ms[3] = { m1, m2, m3 }, fh;
  const char *mode = "<";
  char *p;
  int i;
  for (i = 0; i < 3; i++) {
    PN m = ms[i];
    if (PN_IS_TUPLE(m) && PN_TUPLE_LEN(m) == 2 && PN_IS_STR(PN_TUPLE_AT(m, 0)) && PN_TEST(PN_TUPLE_AT(m, 1))) {
      const char *k = PN_STR_PTR(PN_TUPLE_AT(m, 0));
      if (!strcmp(k, "w")) mode = ">";
      else if (!strcmp(k, "a")) mode = ">>";
      else if (!strcmp(k, "rw")) mode = "+<";
    }
  }
  p = p6_pathdup(P, path);
  fh = potion_send(P->lobby, PN_STR("p5open3"), PN_STR(mode), PN_STR(p));
  if (fh == PN_NIL) {
    char msg[4200];
    snprintf(msg, sizeof msg, "Failed to open file %s: %s", p, strerror(errno));
    free(p);
    return p6_die(P, cl, self, PN_STR(msg));
  }
  free(p);
  return fh;
}
static PN p6_io_open(Potion *P, PN cl, PN self, PN m1, PN m2, PN m3) { return p6_open(P, cl, self, self, m1, m2, m3); }
/* the handle methods: lines without their newline */
static PN p6_fh_get(Potion *P, PN cl, PN self) {
  PN l = potion_send(self, PN_STR("p5readline"));
  long n;
  if (!PN_IS_STR(l)) return PN_NIL;
  n = PN_STR_LEN(l);
  if (n && PN_STR_PTR(l)[n - 1] == '\n') n--;
  if (n && PN_STR_PTR(l)[n - 1] == '\r') n--;
  return n == (long)PN_STR_LEN(l) ? l : potion_str2(P, PN_STR_PTR(l), n);
}
static PN p6_fh_lines(Potion *P, PN cl, PN self, PN limit) {
  PN out = PN_TUP0(), l;
  long n = PN_IS_INT(limit) ? PN_INT(limit) : -1;
  while (n-- != 0 && (l = p6_fh_get(P, cl, self)) != PN_NIL) out = PN_PUSH(out, l);
  return out;
}
static PN p6_fh_slurp(Potion *P, PN cl, PN self) {
  PN all = potion_send(self, PN_STR("p5readall")), r = PN_STR("");
  PN_SIZE i;
  for (i = 0; PN_IS_TUPLE(all) && i < PN_TUPLE_LEN(all); i++) {
    PN l = PN_TUPLE_AT(all, i);
    r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(l));
  }
  return r;
}
static PN p6_fh_eof(Potion *P, PN cl, PN self) { return potion_send(self, PN_STR("p5eof")); }
static PN p6_fh_close(Potion *P, PN cl, PN self) { return potion_send(self, PN_STR("p5close")); }
static PN p6_fh_print(Potion *P, PN cl, PN self, PN s) { return potion_send(self, PN_STR("p5print"), p6_strval(P, s)); }
static PN p6_m_defined(Potion *P, PN cl, PN self) { return PN_TRUE; }
static PN p6_m_undefined(Potion *P, PN cl, PN self) { return PN_FALSE; }
/* $x.?m(args): the method m of $x if there is one, else Nil */
/* $obj."$name"(args) */
static PN p6_dynmeth(Potion *P, PN cl, PN self, PN obj, PN name, PN args) {
  PN m;
  if (PN_IS_CLOSURE(name)) { /* $obj."$code"(..) */
    PN all = PN_TUP(obj);
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(args); i++) all = PN_PUSH(all, PN_TUPLE_AT(args, i));
    return p6_invoke(P, name, P->lobby, all);
  }
  m = potion_bind(P, obj, potion_str(P, PN_STR_PTR(PN_IS_STR(name) ? name : p6c_str(P, name))));
  if (!PN_IS_CLOSURE(m)) {
    char b[200], t[80];
    snprintf(b, sizeof b, "No such method '%.60s' for invocant of type '%.60s'", PN_IS_STR(name) ? PN_STR_PTR(name) : "?", p6t_str(P, p6_meta(P, cl, self, obj, PN_STR("name")), t, sizeof t));
    return p6_die(P, cl, self, potion_str(P, b));
  }
  return p6_invoke(P, m, obj, PN_IS_TUPLE(args) ? args : PN_TUP0());
}
static PN p6_safecall(Potion *P, PN cl, PN self, PN obj, PN name, PN args) {
  PN m = potion_bind(P, obj, PN_IS_STR(name) ? potion_str(P, PN_STR_PTR(name)) : name); /* the method tables key on the interned string */
  if (!PN_IS_CLOSURE(m)) return PN_NIL;
  return p6_invoke(P, m, obj, PN_IS_TUPLE(args) ? args : PN_TUP0());
}
/* $c.new(args) / ::?CLASS.new on a class object only known at run time: what calling the class does
 * (OP_CALL on a vtable): a new object, then the constructor with the arguments and the signature
 * defaults of the rest. Positional arguments only: trailing undefs count as not given. */
void potion_c_defaults(PN sig, int from, int to, PN *args);
static PN p6_class_new(Potion *P, PN cl, PN self, PN a0, PN a1, PN a2, PN a3, PN a4, PN a5, PN a6, PN a7) {
  PN in[8] = { a0, a1, a2, a3, a4, a5, a6, a7 }, argv[22], ctor;
  int n = 8, i, arity;
  if (PN_IS_PTR(self) && PN_TYPE(self) >= PN_TUSER) self = PN_VTABLE(PN_TYPE(self)); /* $obj.new(..) */
  if (!PN_IS_PTR(self) || PN_TYPE(self) != PN_TVTABLE) return PN_NIL;
  ctor = ((struct PNVtable *)self)->ctor;
  argv[0] = potion_object_new(P, PN_NIL, self);
  if (!PN_IS_CLOSURE(ctor)) return argv[0];
  while (n && (in[n - 1] == PN_NIL || in[n - 1] == PN_P5NOARG)) n--;
  for (i = 0; i < n; i++) argv[i + 1] = in[i];
  arity = PN_CLOSURE(ctor)->arity;
  if (arity > 20) arity = 20;
  { /* $class.new(x => 4), ::('C').new(..): a class the translator could not name. All arguments are Pairs: each goes
     * to the constructor parameter of its name, the others get their defaults */
    int pairs = n > 0, j;
    /* the signature of a closure run by the bytecode VM is its proto's (the closure has none there: the Pairs stayed
     * positional on OpenBSD, NetBSD and Windows, which do not JIT) */
    PN sig = potion_closure_is_vm(ctor) ? ((struct PNProto *)PN_CLOSURE(ctor)->data[0])->sig : PN_CLOSURE(ctor)->sig;
    for (i = 0; i < n; i++)
      if (!(PN_IS_TUPLE(in[i]) && PN_TUPLE_LEN(in[i]) == 2 && ((struct PNObject *)potion_fwd(in[i]))->uniq == P6_PAIRUNIQ
            && PN_IS_STR(PN_TUPLE_AT(in[i], 0)))) pairs = 0;
    if (pairs && PN_IS_TUPLE(sig)) {
      for (j = 0; j < arity; j++) {
        PN se = potion_sig_at(P, sig, j), nm = PN_IS_TUPLE(se) && PN_TUPLE_LEN(se) > 0 ? PN_TUPLE_AT(se, 0) : PN_NIL;
        PN v = PN_IS_TUPLE(se) && PN_TUPLE_LEN(se) == 3 ? PN_TUPLE_AT(se, 2) : PN_NIL;
        for (i = 0; i < n && PN_IS_STR(nm); i++) {
          PN k = PN_TUPLE_AT(in[i], 0);
          if (PN_STR_LEN(k) == PN_STR_LEN(nm) && !memcmp(PN_STR_PTR(k), PN_STR_PTR(nm), PN_STR_LEN(k))) { v = PN_TUPLE_AT(in[i], 1); break; }
        }
        argv[j + 1] = v;
      }
      { PN args = PN_TUP0(), obj = argv[0];
        for (j = 0; j < arity; j++) args = PN_PUSH(args, argv[j + 1]);
        return p6_invoke(P, ctor, obj, args); }
    }
  }
  if (n < arity && PN_IS_TUPLE(PN_CLOSURE(ctor)->sig)) {
    potion_c_defaults(PN_CLOSURE(ctor)->sig, n, arity, argv + 1 + n);
    n = arity;
  }
  return potion_call(P, ctor, n + 1, argv);
}
/* @l.permutations: all orders of the elements, the index tuples in lexicographic order (as raku) */
static PN p6_list_permutations(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0();
  long n, i, j, *ix;
  if (!PN_IS_TUPLE(self)) self = PN_TUP(self);
  n = (long)PN_TUPLE_LEN(self);
  if (n > 10) return p6_die(P, cl, self, PN_STR("permutations of more than 10 elements: the list is eager here"));
  ix = malloc((n + 1) * sizeof(long));
  if (!ix) potion_allocation_error();
  for (i = 0; i < n; i++) ix[i] = i;
  for (;;) {
    PN t = PN_TUP0();
    for (i = 0; i < n; i++) t = PN_PUSH(t, PN_TUPLE_AT(self, ix[i]));
    out = PN_PUSH(out, t);
    for (i = n - 2; i >= 0 && ix[i] > ix[i + 1]; i--) {} /* the next permutation */
    if (i < 0) break;
    for (j = n - 1; ix[j] < ix[i]; j--) {}
    { long s = ix[i]; ix[i] = ix[j]; ix[j] = s; }
    for (j = i + 1, i = n - 1; j < i; j++, i--) { long s = ix[i]; ix[i] = ix[j]; ix[j] = s; }
  }
  free(ix);
  return out;
}
/* @a.append(LIST): one argument is flattened (raku), several are pushed as they are (the translator
 * turns those into single pushes) */
static PN p6_list_append(Potion *P, PN cl, PN self, PN v) {
  if (PN_IS_TABLE(v) && p6_isdef(P, cl, self, v) == PN_TRUE && potion_table_at(P, PN_NIL, v, potion_str(P, "$text")) == PN_NIL) v = p6c_tbl_pairs(P, cl, v);
  if (PN_IS_TUPLE(v) && v != self) {
    PN_SIZE i, n = PN_TUPLE_LEN(v);
    for (i = 0; i < n; i++) self = PN_PUSH(self, PN_TUPLE_AT(v, i));
    return self;
  }
  return PN_PUSH(self, v);
}
static PN p6_list_prepend(Potion *P, PN cl, PN self, PN v) { /* @a.prepend(LIST): its elements in front */
  long i;
  if (!p6_sliceidx(v)) v = PN_TUP(v);
  for (i = (long)PN_TUPLE_LEN(v) - 1; i >= 0; i--) potion_send(self, PN_STR("unshift"), PN_TUPLE_AT(v, i));
  return self;
}
/* a Pair is the tuple (key, value) (p6_pair) */
static PN p6_pair_key(Potion *P, PN cl, PN self) { return PN_TUPLE_LEN(self) > 0 ? PN_TUPLE_AT(self, 0) : PN_NIL; }
static PN p6_pair_value(Potion *P, PN cl, PN self) { return PN_TUPLE_LEN(self) > 1 ? PN_TUPLE_AT(self, 1) : PN_NIL; }
/* @a.pick / .pick(N): one element or N distinct ones at random; .roll / .roll(N): with repetition */
static PN p6_list_pickroll(Potion *P, PN self, PN cnt, int roll) {
  long n = (long)PN_TUPLE_LEN(self), k = PN_IS_INT(cnt) ? PN_INT(cnt) : p6_is_whatever(cnt) ? n : -1, i;
  PN out = PN_TUP0();
  if (roll && p6_is_whatever(cnt) && (PN_TUPLE_LEN(self) || p6_is_lazy(self))) return p6_lazyfn(P, self, 'r', PN_NIL);
  if (p6_is_lazy(self)) { /* of a counting range: a random number below its count (so many that pick finds no number twice) */
    for (i = 0; i < (k < 0 ? 1 : k); i++) {
      PN r = PN_ZERO, c = PN_TUPLE_AT(self, 2);
      int q;
      for (q = 0; q < 6; q++) r = potion_big_add(P, potion_big_mul(P, r, PN_NUM(1LL << 31)), PN_NUM((int64_t)(potion_rand_int() & 0x7fffffff)));
      r = PN_IS_DBL(c) ? p6c_num(P, floor(fmod(p6c_dbl(r), PN_DBL(c)))) : potion_big_mod(P, r, c);
      r = potion_big_add(P, r, PN_TUPLE_AT(self, 1));
      if (k < 0) return r;
      out = PN_PUSH(out, r);
    }
    return out;
  }
  if (!n) return k < 0 ? PN_NIL : out;
  if (k < 0) return PN_TUPLE_AT(self, (long)(potion_rand_int() % n));
  if (!roll) { /* a partial Fisher-Yates over the indices */
    long *ix = malloc(n * sizeof(long));
    if (!ix) potion_allocation_error();
    for (i = 0; i < n; i++) ix[i] = i;
    if (k > n) k = n;
    for (i = 0; i < k; i++) {
      long j = i + (long)(potion_rand_int() % (n - i)), t = ix[i];
      ix[i] = ix[j]; ix[j] = t;
      out = PN_PUSH(out, PN_TUPLE_AT(self, ix[i]));
    }
    free(ix);
    return out;
  }
  for (i = 0; i < k; i++) out = PN_PUSH(out, PN_TUPLE_AT(self, (long)(potion_rand_int() % n)));
  return out;
}
static PN p6_list_pick(Potion *P, PN cl, PN self, PN cnt) { return p6_list_pickroll(P, self, cnt, 0); }
static PN p6_list_roll(Potion *P, PN cl, PN self, PN cnt) { return p6_list_pickroll(P, self, cnt, 1); }
/* @a.end: the last index */
static PN p6_list_end(Potion *P, PN cl, PN self) { return PN_NUM((int64_t)PN_TUPLE_LEN(self) - 1); }
static PN p6_fh_say(Potion *P, PN cl, PN self, PN s) { return potion_send(self, PN_STR("p5say"), p6_strval(P, s)); }
static PN p6_program(Potion *P, PN cl, PN self) { return p6_iopath_new(P, p6_program_name(P, cl, self)); }
static PN p6_str_slurp(Potion *P, PN cl, PN self) { return p6_slurp(P, cl, self, self); }
static PN p6_str_spurt(Potion *P, PN cl, PN self, PN text) { return p6_spurt(P, cl, self, self, text); }

/* multi dispatch helpers: was the argument given, is it of the named type */
static PN p6_given(Potion *P, PN cl, PN self, PN v) { return PN_BOOL(v != PN_P5NOARG && v != PN_NIL); /* a method call leaves a missing argument nil */ }
/* the same for a multi sub: the call site marks a missing argument, undef is an argument. It fits every type but T:D */
static PN p6_passed(Potion *P, PN cl, PN self, PN v) { return PN_BOOL(v != PN_P5NOARG); }
static PN p6_isarg(Potion *P, PN cl, PN self, PN v, PN type) {
  size_t n = PN_STR_LEN(type);
  if (v == PN_NIL) return PN_BOOL(!(n > 2 && !strcmp(PN_STR_PTR(type) + n - 2, ":D")));
  return p6_isa(P, cl, self, v, type);
}
/* an argument as a list item: a list literal drops undef, the mark keeps its place (p6_named mode 3 takes it off) */
static PN p6_undef_mark;
static PN p6_slot(Potion *P, PN cl, PN self, PN v) { return v == PN_NIL ? p6_undef_mark : v; }
/* named arguments arrive as pairs (key, value) in the slots after the positionals: the value of KEY in the tuple TUP */
static PN p6_named_get(Potion *P, PN cl, PN self, PN key, PN tup, PN dflt) {
  PN_SIZE i;
  if (!PN_IS_TUPLE(tup)) return PN_NIL;
  for (i = 0; i < PN_TUPLE_LEN(tup); i++) {
    PN e = PN_TUPLE_AT(tup, i);
    if (PN_IS_TUPLE(e) && PN_TUPLE_LEN(e) == 2 && PN_IS_STR(PN_TUPLE_AT(e, 0)) && PN_IS_STR(key) && PN_STR_LEN(PN_TUPLE_AT(e, 0)) == PN_STR_LEN(key)
        && !memcmp(PN_STR_PTR(PN_TUPLE_AT(e, 0)), PN_STR_PTR(key), PN_STR_LEN(key)))
      return PN_TUPLE_AT(e, 1);
  }
  /* not given by name: a plain value in the parameter's own slot was passed positionally (BUILD) */
  if (dflt != PN_P5NOARG && !(PN_IS_TUPLE(dflt) && PN_TUPLE_LEN(dflt) == 2 && PN_IS_STR(PN_TUPLE_AT(dflt, 0)))) return dflt;
  return PN_NIL;
}
/* a positional slot holding a named argument of NAMES is not a positional argument */
static PN p6_named_strip(Potion *P, PN cl, PN self, PN v, PN names) {
  PN_SIZE i;
  if (!PN_IS_TUPLE(v) || PN_TUPLE_LEN(v) != 2 || !PN_IS_STR(PN_TUPLE_AT(v, 0)) || !PN_IS_TUPLE(names)) return v;
  for (i = 0; i < PN_TUPLE_LEN(names); i++) {
    PN k = PN_TUPLE_AT(names, i);
    if (PN_STR_LEN(k) == PN_STR_LEN(PN_TUPLE_AT(v, 0)) && !memcmp(PN_STR_PTR(k), PN_STR_PTR(PN_TUPLE_AT(v, 0)), PN_STR_LEN(k))) return PN_P5NOARG;
  }
  return v;
}
/* the slurpy array of a sub: SLOTS are the values of its own and its hidden parameters, the missing-argument sentinel
 * where the call gave none. kind 1 `*@a` flattens lists (not Pairs, Junctions), 2 `**@a` / `|c` keeps the arguments,
 * 3 `+@a`: one list argument is the list. +8: the sub has named parameters, a Pair is no item. */
static void p6_slurpy_push(Potion *P, PN *out, PN v, int flat) {
  if (flat && PN_IS_TUPLE(v) && ((struct PNObject *)potion_fwd(v))->uniq < 0xFFFFFFF0u) {
    PN_SIZE i;
    if (p6_isarr(v)) flat = 0; /* its items are containers */
    for (i = 0; i < PN_TUPLE_LEN(v); i++) p6_slurpy_push(P, out, PN_TUPLE_AT(v, i), flat);
  } else *out = PN_PUSH(*out, v);
}
/* (a, b) of an operator closure called with two, one or no arguments */
static PN p6_optagg(Potion *P, PN cl, PN self, PN v, PN h) { return v != PN_P5NOARG && v != PN_NIL ? v : h == PN_TRUE ? potion_table_empty(P) : p6_mkarr(PN_TUP0()); } /* @a?, %h? not passed */
static PN p6_ouragg(Potion *P, PN cl, PN self, PN v, PN h) { return PN_IS_TUPLE(v) || PN_IS_TABLE(v) ? v : h == PN_TRUE ? potion_table_empty(P) : p6_mkarr(PN_TUP0()); }
static PN p6_opargs(Potion *P, PN cl, PN self, PN a, PN b) { PN l = PN_TUP0(); if (a != PN_NIL || b != PN_NIL) l = PN_PUSH(l, a); return b == PN_NIL ? l : PN_PUSH(l, b); }
static PN p6_slurpy(Potion *P, PN cl, PN self, PN kind, PN slots) {
  PN out = PN_TUP0();
  long k = PN_IS_INT(kind) ? PN_INT(kind) : 1;
  int nopairs = (k & 8) != 0;
  PN_SIZE i, n = PN_IS_TUPLE(slots) ? PN_TUPLE_LEN(slots) : 0, given = 0;
  k &= 7;
  for (i = 0; i < n; i++) {
    PN v = PN_TUPLE_AT(slots, i);
    if (v == PN_P5NOARG || v == PN_NIL) continue; /* a slot no argument came for */
    if (v == p6_undef_mark) v = PN_NIL;
    if (nopairs && PN_IS_TUPLE(v) && PN_TUPLE_LEN(v) == 2 && ((struct PNObject *)potion_fwd(v))->uniq == P6_PAIRUNIQ) continue;
    given++;
    p6_slurpy_push(P, &out, v, k == 1);
  }
  if (k == 3 && given == 1 && PN_TUPLE_LEN(out) == 1 && PN_IS_TUPLE(PN_TUPLE_AT(out, 0))
      && ((struct PNObject *)potion_fwd(PN_TUPLE_AT(out, 0)))->uniq < 0xFFFFFFF0u) { /* +@a given one list: a copy of it */
    PN l = PN_TUPLE_AT(out, 0), c = PN_TUP0();
    for (i = 0; i < PN_TUPLE_LEN(l); i++) c = PN_PUSH(c, PN_TUPLE_AT(l, i));
    return c;
  }
  return k == 1 || k == 2 ? p6_mkarr(out) : out; /* @rest is an Array */
}
/* p6_named(0, key, tuple, slot-value): the value of a named argument; p6_named(1, value, names): strip it from a positional slot */
static PN p6_named(Potion *P, PN cl, PN self, PN mode, PN a, PN b, PN c) {
  if (PN_INT(mode) == 2) { /* *%rest: the pairs of the tuple B whose key is not one of the NAMES A */
    PN t = potion_table_empty(P);
    PN_SIZE i;
    for (i = 0; PN_IS_TUPLE(b) && i < PN_TUPLE_LEN(b); i++) {
      PN e = PN_TUPLE_AT(b, i);
      if (PN_IS_TUPLE(e) && PN_TUPLE_LEN(e) == 2 && PN_IS_STR(PN_TUPLE_AT(e, 0)) && p6_named_strip(P, cl, self, e, a) != PN_P5NOARG)
        potion_table_put(P, PN_NIL, t, PN_TUPLE_AT(e, 0), PN_TUPLE_AT(e, 1));
    }
    return t;
  }
  if (PN_INT(mode) == 3) { /* the positional argument number A among the arguments B: the pairs named in C (true: any Pair) do not count */
    PN_SIZE i;
    long k = PN_INT(a);
    for (i = 0; PN_IS_TUPLE(b) && i < PN_TUPLE_LEN(b); i++) {
      PN e = PN_TUPLE_AT(b, i);
      if (e == PN_P5NOARG || (c == PN_TRUE ? PN_IS_TUPLE(e) && PN_TUPLE_LEN(e) == 2 && ((struct PNObject *)potion_fwd(e))->uniq == P6_PAIRUNIQ
                                           : p6_named_strip(P, cl, self, e, c) == PN_P5NOARG)) continue;
      if (k-- == 0) return e == p6_undef_mark ? PN_NIL : e;
    }
    return PN_P5NOARG;
  }
  if (PN_INT(mode) == 4) /* a positional slot that got a named argument is empty; B: a hash parameter */
    return PN_IS_TUPLE(a) && PN_TUPLE_LEN(a) == 2 && ((struct PNObject *)potion_fwd(a))->uniq == P6_PAIRUNIQ || a == PN_P5NOARG || a == PN_NIL ? (b == PN_TRUE ? potion_table_empty(P) : PN_NIL) : a;
  return PN_INT(mode) == 0 ? p6_named_get(P, cl, self, a, b, c) : p6_named_strip(P, cl, self, a, b);
}
static PN p6_isa(Potion *P, PN cl, PN self, PN v, PN type) {
  const char *t = PN_STR_PTR(type);
  char bn[40];
  if (v == PN_P5NOARG) return PN_FALSE;
  if (t[0] == 'b' && (!strncmp(t, "buf", 3) || !strncmp(t, "blob", 4)) && isdigit((unsigned char)t[t[1] == 'u' ? 3 : 4])) /* buf8 is Buf[uint8] */
    type = potion_str(P, p6n_buf_canon(t, bn, sizeof bn)), t = PN_STR_PTR(type);
  { const char *lp = strchr(t, '('); /* Int(Cool): an Int or a Cool, Int(): anything */
    if (lp && lp[1] == ')') return PN_TRUE;
    if (lp && strlen(t) < 200) {
      char b[200];
      snprintf(b, sizeof b, "%.*s", (int)(lp - t), t);
      if (p6_isa(P, cl, self, v, potion_str(P, b)) == PN_TRUE) return PN_TRUE;
      snprintf(b, sizeof b, "%.*s", (int)strlen(strchr(PN_STR_PTR(type), '(')) - 2, strchr(PN_STR_PTR(type), '(') + 1);
      return p6_isa(P, cl, self, v, potion_str(P, b));
    } }
  t = PN_STR_PTR(type);
  { size_t tl = strlen(t); /* Int:D defined, Int:U a type object (or undef), Int:_ either */
    if (tl > 2 && t[tl - 2] == ':' && (t[tl - 1] == 'D' || t[tl - 1] == 'U' || t[tl - 1] == '_')) {
      char sm = t[tl - 1];
      if (sm == 'U') return PN_BOOL(v == PN_NIL || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE));
      if (sm == 'D' && (v == PN_NIL || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE))) return PN_FALSE;
      { char base[256]; /* an interned name: the lobby lookup of a class keys on it */
        snprintf(base, sizeof base, "%.*s", (int)(tl - 2), t);
        return p6_isa(P, cl, self, v, potion_str(P, base)); }
    } }
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE && PN_IS_STR(((struct PNVtable *)potion_fwd(v))->name)
      && !strcmp(PN_STR_PTR(((struct PNVtable *)potion_fwd(v))->name), t)) return PN_TRUE; /* Str ~~ Str */
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE && PN_IS_STR(((struct PNVtable *)potion_fwd(v))->name)) { /* MyStr ~~ Str: the base of a subset */
    PN rec = p6_subset_rec(P, PN_STR_PTR(((struct PNVtable *)potion_fwd(v))->name));
    int depth;
    for (depth = 0; depth < 32 && rec != PN_NIL && PN_IS_STR(PN_TUPLE_AT(rec, 0)); depth++) {
      if (!strcmp(PN_STR_PTR(PN_TUPLE_AT(rec, 0)), t)) return PN_TRUE;
      rec = p6_subset_rec(P, PN_STR_PTR(PN_TUPLE_AT(rec, 0)));
    }
  }
  if (p6_is_enum(P, v) || p6_is_enumtype(P, v)) { /* an enum value is also what its value is; its type an Int */
    PN ev = PN_TYPE(v) == PN_TVTABLE ? PN_ZERO : p6_ev(P, v);
    if (!strcmp(t, "Enumeration") || !strcmp(t, "Cool")) return PN_TRUE;
    if (!strcmp(t, "Int") || !strcmp(t, "Num") || !strcmp(t, "Numeric") || !strcmp(t, "Real") || !strcmp(t, "Str"))
      return p6_isa(P, cl, self, ev, type);
  }
  if (PN_IS_PTR(v) && (PN_TYPE(v) == PN_TVTABLE || PN_TYPE(v) >= PN_TUSER) && p6_doesrole(P, PN_TYPE(v) == PN_TVTABLE ? v : PN_VTABLE(PN_TYPE(v)), t, 0)) return PN_TRUE;
  if ((t[0] == 'i' && !strncmp(t, "int", 3)) || !strcmp(t, "byte") || (t[0] == 'u' && !strncmp(t, "uint", 4))) return PN_BOOL(PN_IS_INT(v) || PN_IS_PTR(v) && PN_TYPE(v) == PN_TBIGINT); /* native types */
  if (!strncmp(t, "num", 3)) return PN_BOOL(PN_IS_NUM(v));
  if (!strcmp(t, "str")) return PN_BOOL(PN_IS_STR(v));
  if (!strcmp(t, "Int")) return PN_BOOL(PN_IS_INT(v) || PN_IS_BIG(v));
  if (!strcmp(t, "Dateish") && PN_TYPE(v) != PN_TVTABLE) { int q = p6d_kind(P, v); return PN_BOOL(q == 1 || q == 2); }
  if (!strcmp(t, "Real") || !strcmp(t, "Numeric")) { if (p6d_kind(P, v) >= 3) return PN_TRUE; }
  if (p6x_is(P, v)) return PN_BOOL(!strcmp(t, "Complex") || !strcmp(t, "Numeric") || !strcmp(t, "Cool") || !strcmp(t, "Any") || !strcmp(t, "Mu"));
  if (!strcmp(t, "Numeric") && PN_IS_BIG(v)) return PN_TRUE;
  if ((!strcmp(t, "Num") || !strcmp(t, "Numeric") || !strcmp(t, "Rat")) && !(PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER)) return PN_BOOL(PN_IS_NUM(v));
  if (!strcmp(t, "Str")) return PN_BOOL(PN_IS_STR(v));
  if (!strcmp(t, "Bool")) return PN_BOOL(v == PN_TRUE || v == PN_FALSE);
  { int q = p6s_isa(v, t); if (q >= 0) return PN_BOOL(q); }
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE && PN_IS_STR(((struct PNVtable *)potion_fwd(v))->name)) { /* Int ~~ Cool, Array ~~ List */
    char n1[64];
    const char *p;
    snprintf(n1, sizeof n1, "%s", PN_STR_PTR(((struct PNVtable *)potion_fwd(v))->name));
    if (p6ty_does(n1, t)) return PN_TRUE;
    for (p = p6ty_parent(n1); p; p = p6ty_parent(n1)) { if (!strcmp(p, t) || p6ty_does(p, t)) return PN_TRUE; snprintf(n1, sizeof n1, "%s", p); }
  }
  if (!(PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE)) { int q = p6ty_isa(v, t); if (q >= 0) return PN_BOOL(q); }
  if (!strcmp(t, "Pair") && !(PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE)) return PN_BOOL(PN_IS_TUPLE(v) && PN_TUPLE_LEN(v) == 2 && ((struct PNObject *)potion_fwd(v))->uniq == P6_PAIRUNIQ);
  if (!strcmp(t, "Junction")) return PN_BOOL(p6_jkind(v));
  if (!strcmp(t, "Real") && !(PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER)) return PN_BOOL(PN_IS_NUM(v) || PN_IS_BIG(v));
  if (!strcmp(t, "Range")) return PN_BOOL(p6_isrng(v));
  if (p6_isrng(v) && (!strcmp(t, "Array") || !strcmp(t, "List"))) return PN_FALSE;
  if (!strcmp(t, "Array") && p6_isarr(v)) return PN_TRUE;
  if (!strcmp(t, "Iterable")) return PN_BOOL(PN_IS_TUPLE(v) || PN_IS_TABLE(v));
  if (!strcmp(t, "Array") || !strcmp(t, "List") || !strcmp(t, "Positional")) return PN_BOOL(PN_IS_TUPLE(v));
  if (!strcmp(t, "Hash") || !strcmp(t, "Map") || !strcmp(t, "Associative")) return PN_BOOL(PN_IS_TABLE(v));
  if (!strcmp(t, "Any") || !strcmp(t, "Mu")) return PN_TRUE;
  if (!strcmp(t, "Cool")) return PN_BOOL(PN_IS_NUM(v) || PN_IS_BIG(v) || PN_IS_STR(v) || PN_IS_BOOL(v) || PN_IS_TUPLE(v) || PN_IS_TABLE(v));
  if (PN_IS_PTR(v)) { /* an object of the class T or of a subclass: the vtable names (p6_classname) along the parent chain */
    PNType ty = PN_TYPE(v) == PN_TVTABLE ? ((struct PNVtable *)potion_fwd(v))->type : PN_TYPE(v);
    int depth;
    for (depth = 0; depth < 64 && ty >= PN_TUSER; depth++) {
      struct PNVtable *vt = (struct PNVtable *)PN_VTABLE(ty);
      if (PN_IS_STR(vt->name) && !strcmp(PN_STR_PTR(vt->name), PN_STR_PTR(type))) return PN_TRUE;
      if (vt->parent == ty) break;
      ty = vt->parent;
    }
  }
  { PN rec = p6_subset_rec(P, t);
    if (rec != PN_NIL) return PN_BOOL(p6_subset_ok(P, v, rec)); }
  return PN_FALSE;
}

/* make X inside a grammar action: X becomes the .made of the match being handled */
PN p6_make(Potion *P, PN cl, PN self, PN x) {
  PN m = potion_send(P->lobby, potion_str(P, "$*MATCH"));
  if (PN_IS_TABLE(m)) potion_table_put(P, PN_NIL, m, potion_str(P, "$made"), x);
  return x;
}
static PN p6_from(Potion *P, PN cl, PN self) {
  return PN_IS_TABLE(self) ? potion_table_at(P, PN_NIL, self, potion_str(P, "$from")) : PN_NIL;
}
static PN p6_to(Potion *P, PN cl, PN self) {
  return PN_IS_TABLE(self) ? potion_table_at(P, PN_NIL, self, potion_str(P, "$to")) : PN_NIL;
}
static PN p6_made(Potion *P, PN cl, PN self) {
  return PN_IS_TABLE(self) ? potion_table_at(P, PN_NIL, self, potion_str(P, "$made")) : PN_NIL;
}
/* .Str of a match: the matched text; of another hash its string */
static PN p6_table_str(Potion *P, PN cl, PN self) {
  return p6_strval(P, self);
}

/* {k => v, ...}: the pairs (two element lists, other items are skipped) as a table */
static void p6_hash_add(Potion *P, PN t, PN l) {
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(l); i++) {
    PN e = PN_TUPLE_AT(l, i);
    if (PN_IS_TABLE(e)) p6_hash_add(P, t, potion_send(e, PN_STR("pairs"))); /* { a => 1, %h } */
    else if (PN_IS_TUPLE(e) && PN_TUPLE_LEN(e) == 2 && (((struct PNObject *)potion_fwd(e))->uniq == P6_PAIRUNIQ || !PN_IS_TUPLE(PN_TUPLE_AT(e, 0)))) potion_table_put(P, PN_NIL, t, PN_TUPLE_AT(e, 0), PN_TUPLE_AT(e, 1));
    else if (PN_IS_TUPLE(e)) p6_hash_add(P, t, e); /* { @pairs } */
  }
}
PN p6_hash(Potion *P, PN cl, PN self, PN args) {
  PN t = potion_table_empty(P);
  if (PN_IS_TUPLE(args)) p6_hash_add(P, t, args);
  return t;
}

/* %h = LIST: pairs (two element lists) or alternating keys and values, as a table */
PN p6_tohash(Potion *P, PN cl, PN self, PN list);
static PN p6_hashasg(Potion *P, PN cl, PN self, PN v) { /* %h = V: the pairs of another hash, not that hash */
  PN t, ks;
  PN_SIZE i;
  if (!PN_IS_TABLE(v)) return p6_tohash(P, cl, self, v);
  t = potion_table_empty(P);
  ks = potion_send(v, PN_STR("keys"));
  for (i = 0; i < PN_TUPLE_LEN(ks); i++) potion_table_put(P, PN_NIL, t, PN_TUPLE_AT(ks, i), potion_table_at(P, PN_NIL, v, PN_TUPLE_AT(ks, i)));
  return t;
}
PN p6_tohash(Potion *P, PN cl, PN self, PN list) {
  PN t = potion_table_empty(P);
  PN_SIZE i;
  if (PN_IS_TABLE(list)) return list;
  if (p6s_kind(list) >= 0) return p6s_tohash(P, cl, list);
  if (!PN_IS_TUPLE(list)) return t;
  for (i = 0; i < PN_TUPLE_LEN(list); i++) {
    PN e = PN_TUPLE_AT(list, i);
    if (PN_IS_TUPLE(e) && PN_TUPLE_LEN(e) == 2) potion_table_put(P, PN_NIL, t, PN_TUPLE_AT(e, 0), PN_TUPLE_AT(e, 1));
    else if (i + 1 < PN_TUPLE_LEN(list)) { potion_table_put(P, PN_NIL, t, e, PN_TUPLE_AT(list, i + 1)); i++; }
    else potion_table_put(P, PN_NIL, t, e, PN_NIL);
  }
  return t;
}

/* %h<k> = v: a table puts, a list of pairs replaces or appends the pair */
/* @a[i] = v as an expression (@a[i]++, @a[i] += 1): the value stored */
PN p6_putkey(Potion *P, PN cl, PN self, PN obj, PN key, PN val);
PN p6_putpos(Potion *P, PN cl, PN self, PN obj, PN idx, PN val);
static int p6_sliceidx(PN i) { return PN_IS_TUPLE(i) && ((struct PNObject *)potion_fwd(i))->uniq != P6_PAIRUNIQ && !p6_jkind(i); }
/* @a[1, 2] = 5, 6; %h<a b> = 1, 2: the values in turn, undefined where there is none (the values are copied first: the slice
 * may be of the same array) */
static PN p6_putslice(Potion *P, PN obj, PN idx, PN val, int key) {
  PN vals = PN_TUP0(), v;
  long i, n, m = PN_IS_TUPLE(obj) ? (long)PN_TUPLE_LEN(obj) : 0;
  if (p6_sliceidx(val)) { n = p6_is_lazy(val) ? 0 : (long)PN_TUPLE_LEN(val); if (p6_is_lazy(val)) vals = val; for (i = 0; i < n; i++) vals = PN_PUSH(vals, PN_TUPLE_AT(val, i)); }
  else vals = PN_PUSH(vals, val);
  if (p6_is_lazy(idx)) { /* 1..*: up to the end of the array */
    PN all = PN_TUP0();
    for (i = 0; i < m + 1; i++) { v = p6_lazyat(P, idx, i); if (!PN_IS_INT(v) || PN_INT(v) >= m) break; all = PN_PUSH(all, v); }
    idx = all;
  }
  n = (long)PN_TUPLE_LEN(idx);
  for (i = 0; i < n; i++) {
    v = p6_is_lazy(vals) ? p6_lazyat(P, vals, i) : i < (long)PN_TUPLE_LEN(vals) ? PN_TUPLE_AT(vals, i) : PN_NIL;
    if (key) p6_putkey(P, PN_NIL, P->lobby, obj, PN_TUPLE_AT(idx, i), v);
    else p6_putpos(P, PN_NIL, P->lobby, obj, PN_TUPLE_AT(idx, i), v);
  }
  return val;
}
PN p6_putpos(Potion *P, PN cl, PN self, PN obj, PN idx, PN val) {
  idx = p6_ev(P, idx);
  if (PN_IS_CLOSURE(idx)) idx = p6_call1(P, idx, PN_NUM(PN_IS_TUPLE(obj) ? PN_TUPLE_LEN(obj) : 0)); /* @a[*-1] = v */
  if (p6_is_whatever(idx)) { /* @a[*] = LIST */
    long i, n = PN_IS_TUPLE(obj) ? (long)PN_TUPLE_LEN(obj) : 0;
    idx = PN_TUP0();
    for (i = 0; i < n; i++) idx = PN_PUSH(idx, PN_NUM(i));
    return p6_putslice(P, obj, idx, val, 0);
  }
  if (p6_sliceidx(idx)) return p6_putslice(P, obj, idx, val, 0);
  if (PN_IS_DBL(idx)) idx = PN_NUM((int64_t)PN_DBL(idx));
  if (PN_IS_STR(idx)) idx = PN_NUM((int64_t)p6c_dbl(idx));
  if (PN_IS_INT(idx) && PN_INT(idx) < 0) return p6_die(P, cl, self, PN_STR("Effective index out of range. Is: negative, should be in 0..^Inf"));
  if (PN_IS_PTR(obj)) potion_send(obj, PN_STR("put"), idx, val);
  return val;
}
PN p6_putkey(Potion *P, PN cl, PN self, PN obj, PN key, PN val) {
  if (PN_IS_TUPLE(key) && PN_TUPLE_LEN(key) == 1) key = PN_TUPLE_AT(key, 0);
  if (p6_sliceidx(key)) return p6_putslice(P, obj, key, val, 1);
  if (p6_is_enum(P, key)) key = p6_en_str(P, PN_NIL, key);
  if (PN_IS_TABLE(obj)) { potion_table_put(P, PN_NIL, obj, key, val); return val; }
  if (p6s_kind(obj) >= 0) return p6s_put(P, cl, obj, key, val);
  if (PN_IS_TUPLE(obj)) {
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(obj); i++) {
      PN e = PN_TUPLE_AT(obj, i);
      if (PN_IS_TUPLE(e) && PN_TUPLE_LEN(e) == 2 && PN_IS_STR(PN_TUPLE_AT(e, 0)) && PN_IS_STR(key) &&
          PN_STR_LEN(PN_TUPLE_AT(e, 0)) == PN_STR_LEN(key) && !memcmp(PN_STR_PTR(PN_TUPLE_AT(e, 0)), PN_STR_PTR(key), PN_STR_LEN(key))) {
        PN_TUPLE_AT(e, 1) = val; PN_TOUCH(e); return val;
      }
    }
    potion_tuple_push(P, obj, PN_PUSH(PN_PUSH(PN_TUP0(), key), val));
  }
  return val;
}

/* true if s is a canonical base-10 integer (optional '-', digits, no leading
 * zeros unless it is "0"): raku's hash keys match coercively, so %h<"1"> and a
 * word-list slice %h<1 3> hit an int key 1 */
static int p6_str_is_int(const char *s, size_t len, int64_t *out) {
  size_t i = 0;
  if (len == 0 || len > 20) return 0;
  if (s[0] == '-') i = 1;
  if (i == len) return 0;
  if (s[i] == '0' && len - i > 1) return 0; /* leading zero */
  for (; i < len; i++)
    if (s[i] < '0' || s[i] > '9') return 0;
  *out = strtoll(s, NULL, 10);
  return 1;
}
/* %h<k>:exists / :!exists / :delete, @a[i]:exists / :delete */
/* one key of OBJ[KEY]:exists / :delete / :p / :kv ..: *V is its value (deleted when DEL), the result is existence */
static int p6_subadv1(Potion *P, PN cl, PN obj, PN key, int del, PN *v) {
  PN_SIZE i;
  int ex = 0;
  *v = PN_NIL;
  if (p6s_kind(obj) >= 0) {
    ex = p6s_exists(P, cl, obj, key) == PN_TRUE;
    *v = del ? p6s_delete(P, cl, obj, key) : p6s_at(P, cl, obj, key);
    return ex;
  }
  if (PN_IS_TUPLE(obj)) {
    if (PN_IS_STR(key)) { /* a list of pairs used as a hash */
      for (i = 0; i < PN_TUPLE_LEN(obj); i++) {
        PN e = PN_TUPLE_AT(obj, i), k;
        if (!(PN_IS_TUPLE(e) && PN_TUPLE_LEN(e) == 2)) continue;
        k = PN_TUPLE_AT(e, 0);
        if (PN_IS_STR(k) && PN_STR_LEN(k) == PN_STR_LEN(key) && !memcmp(PN_STR_PTR(k), PN_STR_PTR(key), PN_STR_LEN(key))) {
          *v = PN_TUPLE_AT(e, 1);
          if (del) {
            for (; i + 1 < PN_TUPLE_LEN(obj); i++) PN_TUPLE_AT(obj, i) = PN_TUPLE_AT(obj, i + 1);
            PN_GET_TUPLE(obj)->len--;
          }
          return 1;
        }
      }
    } else if (PN_IS_NUM(key)) {
      long ix = PN_INT(key);
      ex = ix >= 0 && ix < (long)PN_TUPLE_LEN(obj);
      if (ex) *v = PN_TUPLE_AT(obj, ix);
      if (ex && del) potion_send(obj, PN_STR("p5delete"), key);
    }
  } else if (PN_IS_TABLE(obj) && (PN_IS_STR(key) || PN_IS_NUM(key))) {
    PN k2 = key;
    ex = potion_send(obj, PN_STR("exists"), key) == PN_TRUE;
    if (!ex && PN_IS_STR(key)) { int64_t iv; if (p6_str_is_int(PN_STR_PTR(key), PN_STR_LEN(key), &iv)) { k2 = PN_NUM(iv); ex = potion_send(obj, PN_STR("exists"), k2) == PN_TRUE; } }
    if (!ex && PN_IS_NUM(key)) { k2 = p6_strval(P, key); ex = potion_send(obj, PN_STR("exists"), k2) == PN_TRUE; }
    if (ex) *v = potion_table_at(P, PN_NIL, obj, k2);
    if (ex && del) potion_send(obj, PN_STR("p5delete"), k2);
  }
  return ex;
}
/* OBJ[KEY]:exists, :!exists, :delete, :k, :v, :p, :kv (ADV: the adverbs, "delete:p"); KEY is a value, a list (a slice) or
 * Whatever; `!` keeps the missing elements of a slice */
/* the adverbs of a subscript: ":exists:kv", ":!exists", ":delete(0)" */
typedef struct { int del, exs, neg, miss, f; } p6_adv_t; /* f: 'p' 'k' 'v' 'K' (kv) */
static p6_adv_t p6_adv(const char *a) {
  p6_adv_t r = { 0, 0, 0, 0, 0 };
  while (*a) {
    int no = 0, on = 1;
    size_t l;
    if (*a == ':') { a++; continue; }
    if (*a == '!') { no = 1; a++; }
    l = strcspn(a, ":(");
    if (a[l] == '(') { on = !strstr(a + l, "False") && !strstr(a + l, "0"); }
    if (l == 6 && !memcmp(a, "delete", 6)) r.del = on && !no;
    else if (l == 6 && !memcmp(a, "exists", 6)) { r.exs = 1; r.neg = no || !on; }
    else { r.f = l == 2 ? 'K' : *a; r.miss = no || !on; }
    a += l;
    a += strcspn(a, ":");
  }
  return r;
}
/* ---- @a[0; 1, 2; *], %h{'a'; 'b'}, @a[|| @i] ----
 * each dimension is one key, a list of keys, `*` or a closure of the size; a list makes the result a (flat) list */
typedef struct { p6_adv_t a; int slice, key, put; PN out, vals; long vi; } p6_md_t;
static PN p6_md_key(Potion *P, PN obj, PN k, int key) {
  if (PN_IS_CLOSURE(k)) k = p6_call1(P, k, PN_NUM(PN_IS_TUPLE(obj) ? PN_TUPLE_LEN(obj) : 0));
  if (key) return p6_is_enum(P, k) ? p6_en_str(P, PN_NIL, k) : k;
  return PN_IS_INT(k) ? k : PN_NUM((int64_t)p6c_dbl(PN_IS_STR(k) ? p6c_strnum(P, k) : p6_nv(P, k)));
}
static PN p6_md_keys(Potion *P, PN obj, PN k, p6_md_t *m) {
  PN ks = PN_TUP0(), v;
  long i, n = PN_IS_TUPLE(obj) ? (long)PN_TUPLE_LEN(obj) : 0;
  if (p6_is_whatever(k)) {
    m->slice = 1;
    if (PN_IS_TABLE(obj)) return potion_send(obj, PN_STR("keys"));
    for (i = 0; i < n; i++) ks = PN_PUSH(ks, PN_NUM(i));
    return ks;
  }
  if (!p6_sliceidx(k)) { v = p6_md_key(P, obj, k, m->key); return PN_TUP(v); }
  m->slice = 1;
  for (i = 0; p6_is_lazy(k) ? i < n : i < (long)PN_TUPLE_LEN(k); i++) {
    v = p6_md_key(P, obj, p6_is_lazy(k) ? p6_lazyat(P, k, i) : PN_TUPLE_AT(k, i), m->key);
    if (p6_is_lazy(k) && PN_IS_INT(v) && PN_INT(v) >= n) break;
    ks = PN_PUSH(ks, v);
  }
  return ks;
}
static void p6_md_walk(Potion *P, PN obj, PN dims, long d, PN path, p6_md_t *m) {
  PN ks = p6_md_keys(P, obj, PN_TUPLE_AT(dims, d), m);
  long i, j, last = d == (long)PN_TUPLE_LEN(dims) - 1;
  for (i = 0; i < (long)PN_TUPLE_LEN(ks); i++) {
    PN k = PN_TUPLE_AT(ks, i), p = PN_TUP0(), v = PN_NIL;
    for (j = 0; j < (long)PN_TUPLE_LEN(path); j++) p = PN_PUSH(p, PN_TUPLE_AT(path, j));
    p = PN_PUSH(p, k);
    if (!last) {
      if (PN_IS_TABLE(obj) || PN_IS_TUPLE(obj)) p6_subadv1(P, PN_NIL, obj, k, 0, &v);
      if (v == PN_NIL && m->put) { /* a container on the way */
        v = m->key ? potion_table_empty(P) : p6_mkarr(PN_TUP0());
        if (m->key) p6_putkey(P, PN_NIL, P->lobby, obj, k, v); else p6_putpos(P, PN_NIL, P->lobby, obj, k, v);
      }
      p6_md_walk(P, v, dims, d + 1, p, m);
    } else if (m->put) {
      v = m->vi < (long)PN_TUPLE_LEN(m->vals) ? PN_TUPLE_AT(m->vals, m->vi) : PN_NIL;
      m->vi++;
      if (m->key) p6_putkey(P, PN_NIL, P->lobby, obj, k, v); else p6_putpos(P, PN_NIL, P->lobby, obj, k, v);
    } else {
      int ex = PN_IS_TABLE(obj) || PN_IS_TUPLE(obj) ? p6_subadv1(P, PN_NIL, obj, k, m->a.del, &v) : 0;
      if (m->a.exs) v = PN_BOOL(ex != m->a.neg);
      if (!m->a.f) m->out = PN_PUSH(m->out, v);
      else if (ex || m->a.miss) {
        if (m->a.f == 'k' || m->a.f == 'K') m->out = PN_PUSH(m->out, p);
        if (m->a.f == 'v' || m->a.f == 'K') m->out = PN_PUSH(m->out, v);
        if (m->a.f == 'p') m->out = PN_PUSH(m->out, p6_pair(P, PN_NIL, P->lobby, p, v));
      }
    }
  }
}
/* @a[0]:$delete: the adverb of that name with the truth of the variable */
static PN p6_advv(Potion *P, PN cl, PN self, PN name, PN v) {
  char b[40];
  snprintf(b, sizeof b, ":%.20s%s", PN_STR_PTR(name), p6_bool(P, cl, self, v) == PN_TRUE ? "" : "(False)");
  return potion_str(P, b);
}
static PN p6_multi_at(Potion *P, PN cl, PN self, PN obj, PN dims, PN adv, PN key) {
  p6_md_t m;
  memset(&m, 0, sizeof m);
  m.a = p6_adv(PN_IS_STR(adv) ? PN_STR_PTR(adv) : ""); m.key = key == PN_TRUE; m.out = PN_TUP0();
  if (!PN_IS_TUPLE(dims)) { dims = PN_TUP(dims); m.slice = 1; }
  if (!PN_TUPLE_LEN(dims)) return obj;
  p6_md_walk(P, obj, dims, 0, PN_TUP0(), &m);
  if (m.slice || m.a.f == 'K' || (m.a.f && !PN_TUPLE_LEN(m.out))) return m.out;
  return PN_TUPLE_LEN(m.out) ? PN_TUPLE_AT(m.out, 0) : PN_NIL;
}
static PN p6_multi_put(Potion *P, PN cl, PN self, PN obj, PN dims, PN key, PN val) {
  p6_md_t m;
  PN_SIZE i;
  memset(&m, 0, sizeof m);
  m.key = key == PN_TRUE; m.put = 1; m.vals = PN_TUP0();
  if (!PN_IS_TUPLE(dims)) { dims = PN_TUP(dims); m.slice = 1; }
  for (i = 0; i < PN_TUPLE_LEN(dims); i++) if (p6_sliceidx(PN_TUPLE_AT(dims, i)) || p6_is_whatever(PN_TUPLE_AT(dims, i))) m.slice = 1;
  if (m.slice && p6_sliceidx(val) && !p6_is_lazy(val)) for (i = 0; i < PN_TUPLE_LEN(val); i++) m.vals = PN_PUSH(m.vals, PN_TUPLE_AT(val, i));
  else m.vals = PN_PUSH(m.vals, val);
  if (PN_TUPLE_LEN(dims)) p6_md_walk(P, obj, dims, 0, PN_TUP0(), &m);
  return val;
}
PN p6_subadv(Potion *P, PN cl, PN self, PN obj, PN key, PN adv) {
  p6_adv_t ad = p6_adv(PN_STR_PTR(adv));
  int del = ad.del, exs = ad.exs, neg = ad.neg, miss = ad.miss, f = ad.f, slice = 0;
  PN keys, out = PN_TUP0();
  PN_SIZE n;
  if (PN_IS_CLOSURE(key)) key = p6_call1(P, key, PN_NUM(PN_IS_TUPLE(obj) ? PN_TUPLE_LEN(obj) : 0)); /* @a[*-1]:k */
  else if (PN_IS_TUPLE(key) && p6_is_lazy(key)) { /* @a[lazy 2..9]:k stops at the end */
    p6_md_t m;
    memset(&m, 0, sizeof m);
    key = p6_md_keys(P, obj, key, &m);
  }
  if (p6_is_whatever(key)) {
    slice = 1;
    if (PN_IS_TABLE(obj) || p6s_kind(obj) >= 0) keys = potion_send(obj, PN_STR("keys"));
    else {
      keys = PN_TUP0();
      for (n = 0; PN_IS_TUPLE(obj) && n < PN_TUPLE_LEN(obj); n++) {
        PN e = PN_TUPLE_AT(obj, n);
        int pr = PN_IS_TUPLE(e) && ((struct PNObject *)potion_fwd(e))->uniq == P6_PAIRUNIQ;
        keys = PN_PUSH(keys, pr ? PN_TUPLE_AT(e, 0) : PN_NUM((int64_t)n));
      }
    }
  } else if (PN_IS_TUPLE(key) && ((struct PNObject *)potion_fwd(key))->uniq != P6_PAIRUNIQ) { slice = 1; keys = key; }
  else keys = PN_TUP(key);
  for (n = 0; n < PN_TUPLE_LEN(keys); n++) {
    PN k = PN_TUPLE_AT(keys, n), v, r;
    int ex = p6_subadv1(P, cl, obj, k, del, &v);
    r = exs ? (ex != neg ? PN_TRUE : PN_FALSE) : v;
    if (!f) out = PN_PUSH(out, r);
    else if (ex || miss) {
      if (f == 'k' || f == 'K') out = PN_PUSH(out, k);
      if (f == 'v' || f == 'K') out = PN_PUSH(out, r);
      if (f == 'p') out = PN_PUSH(out, p6_pair(P, cl, self, k, r));
    }
  }
  if (slice || (f && !PN_TUPLE_LEN(out)) || f == 'K') return out;
  return PN_TUPLE_LEN(out) ? PN_TUPLE_AT(out, 0) : PN_NIL;
}

PN p6_atkey(Potion *P, PN cl, PN self, PN obj, PN key) {
  /* % indexing (associative); %h<a> is the word list ("a"), a longer list is a slice */
  if (PN_IS_TUPLE(key) && PN_TUPLE_LEN(key) == 1 && !p6_isarr(key)) key = PN_TUPLE_AT(key, 0);
  if (p6_is_whatever(key) && PN_IS_TABLE(obj)) return potion_send(obj, PN_STR("values")); /* %h{*} */
  if (p6_is_enum(P, key)) key = p6_en_str(P, PN_NIL, key);
  if (PN_IS_TUPLE(key)) {
    PN out = PN_TUP0();
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(key); i++) out = PN_PUSH(out, p6_atkey(P, cl, self, obj, PN_TUPLE_AT(key, i)));
    return out;
  }
  if (PN_IS_TUPLE(obj)) { /* a list of pairs: my %h = (a => 1) */
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(obj); i++) {
      PN e = PN_TUPLE_AT(obj, i);
      if (PN_IS_TUPLE(e) && PN_TUPLE_LEN(e) == 2 && PN_IS_STR(PN_TUPLE_AT(e, 0)) && PN_IS_STR(key) &&
          PN_STR_LEN(PN_TUPLE_AT(e, 0)) == PN_STR_LEN(key) && !memcmp(PN_STR_PTR(PN_TUPLE_AT(e, 0)), PN_STR_PTR(key), PN_STR_LEN(key)))
        return PN_TUPLE_AT(e, 1);
    }
    return PN_NIL;
  }
  if (PN_IS_TABLE(obj)) {
    PN v = potion_table_at(P, PN_NIL, obj, key);
    if (v != PN_NIL) return v;
    /* raku's hash keys match coercively, either way: a numeric string key (word
     * slice %h<1 3> / %h<"1">) hits an int key, and an int key hits a string key */
    if (PN_IS_STR(key)) {
      int64_t ival;
      if (p6_str_is_int(PN_STR_PTR(key), PN_STR_LEN(key), &ival)) {
        PN iv = potion_table_at(P, PN_NIL, obj, PN_NUM(ival));
        if (iv != PN_NIL) return iv;
      }
    }
    else if (PN_IS_INT(key)) {
      char buf[32];
      PN iv = potion_table_at(P, PN_NIL, obj,
        PN_STRN(buf, snprintf(buf, sizeof buf, "%lld", (long long)PN_INT(key))));
      if (iv != PN_NIL) return iv;
    }
    return v;
  }
  return potion_send(obj, PN_STRN("at", 2), key);
}

/* ------------------------------------------------------------------ */
/* 16. Die / Redo */

PN p6_die(Potion *P, PN cl, PN self, PN msg) {
  /* the p5 die: caught by an enclosing eval frame (lives-ok, try), else it prints and exits */
  if (!PN_IS_STR(msg) && !p6e_isa(P, msg, "Exception")) msg = potion_send(msg, PN_string);
  return potion_send(P->lobby, potion_str(P, "die"), msg);
}

PN p6_redo(Potion *P, PN cl, PN self) {
  P6_STUB("redo");
}

#include "p6test.c"
#include "p6core.c"
#include "p6native.c"
#include "p6enum.c"
#include "p6range.c"
#include "p6list.c"
#include "p6uni.c"
#include "p6set.c"
#include "p6types.c"
#include "p6complex.c"
#include "p6exc.c"
#include "p6time.c"
#include "p6version.c"
#include "p6which.c"
static PN p6d_subinit(Potion *P, PN cl, PN self, PN o, PN l, PN now) { /* the date of an object of a subclass: new(LIST), today/now */
  int k = p6d_kind(P, o);
  PN d;
  if (!k) return o;
  if (now == PN_TRUE) l = PN_TUP(k == P6D_DATE ? p6d_c_today(P, cl, p6d_vt[k], l) : p6d_c_now(P, cl, p6d_vt[k], l));
  d = p6d_create(P, p6d_vt[k], k, l);
  P6D_IV(o, 0) = P6D_IV(d, 0);
  P6D_IV(o, 1) = P6D_IV(d, 1);
  PN_TOUCH(o);
  return o;
}
static PN p6_dcoerce(Potion *P, PN cl, PN self, PN k, PN v) { return p6d_coerce(P, (int)PN_INT(k), v); }

/* ---- test functions for roast6 (plan,ok,is,skip,todo) ---- */

/* ------------------------------------------------------------------ */
/* 17. Complex number */

PN p6_complex(Potion *P, PN cl, PN self, PN re, PN im); /* p6complex.c */

/* ------------------------------------------------------------------ */
/* 18. Phasers BEGIN / END */

PN p6_begin(Potion *P, PN cl, PN self, PN a, PN b) {
  /* BEGIN { ... } phaser - return the phaser block for compile-time */
  return b;
}

PN p6_end(Potion *P, PN cl, PN self, PN a, PN b) {
  /* END { ... } phaser */
  return b;
}

/* ------------------------------------------------------------------ */
/* 19. Regex */

#include "p6regex.c"


/* ------------------------------------------------------------------ */
/* 20. Object system (OO) - stubs for now */

/* copy the methods of the class or role FROM, which CLS does not define itself, into CLS */
static void p6_copy_methods(Potion *P, PN cls, PN from) {
  unsigned k;
  if (!PN_IS_PTR(cls) || !PN_IS_PTR(from) || PN_TYPE(cls) != PN_TVTABLE
      || PN_TYPE(from) != PN_TVTABLE || potion_fwd(cls) == potion_fwd(from)) return;
  for (k = 0; ; k++) {
    /* potion_def_method may allocate and move the table: fetch it again */
    struct PNTable *t = (struct PNTable *)potion_fwd((PN)((struct PNVtable *)potion_fwd(from))->methods);
    PN key, val;
    if (k >= kh_end(t)) break;
    if (!kh_exist(PN, t, k)) continue;
    key = kh_key(PN, t, k); val = kh_val(PN, t, k);
    if (potion_lookup(P, PN_NIL, potion_fwd(cls), key) == PN_NIL)
      potion_def_method(P, PN_NIL, potion_fwd(cls), key, val);
  }
}

/* p6_compose(Class, (classes in C3 order behind Class), (roles)): the Potion class has a single
 * parent chain, so the methods of a multiple `is A is B` hierarchy and of `does R` roles are
 * copied into the class. The own methods win, then the roles (a role method overrides an
 * inherited one), then the first class in the C3 order that has the method. */
static PN p6_does_tab; /* class (its PNType, as for p6_mro_tab) => tuple of the roles it does */
/* does the class CLS (or a parent, or a role of them) do the role named NM? */
static int p6_doesrole(Potion *P, PN cls, const char *nm, int depth) {
  PN rs, par;
  PN_SIZE i;
  if (!PN_IS_PTR(cls) || PN_TYPE(cls) != PN_TVTABLE || depth > 20) return 0;
  rs = potion_table_at(P, PN_NIL, p6_does_tab, PN_NUM((int64_t)((struct PNVtable *)potion_fwd(cls))->type));
  for (i = 0; PN_IS_TUPLE(rs) && i < PN_TUPLE_LEN(rs); i++) {
    PN r = PN_TUPLE_AT(rs, i), n = PN_IS_PTR(r) && PN_TYPE(r) == PN_TVTABLE ? ((struct PNVtable *)potion_fwd(r))->name : PN_NIL;
    if ((PN_IS_STR(n) && !strcmp(PN_STR_PTR(n), nm)) || p6_doesrole(P, r, nm, depth + 1)) return 1;
  }
  par = ((struct PNVtable *)potion_fwd(cls))->parent;
  return par ? p6_doesrole(P, PN_VTABLE(par), nm, depth + 1) : 0;
}
PN p6_compose(Potion *P, PN cl, PN self, PN cls, PN mro, PN roles) {
  PN_SIZE i;
  if (PN_IS_TUPLE(roles) && PN_IS_PTR(cls) && PN_TYPE(cls) == PN_TVTABLE)
    potion_table_set(P, p6_does_tab, PN_NUM((int64_t)((struct PNVtable *)potion_fwd(cls))->type), roles);
  if (PN_IS_TUPLE(roles))
    for (i = 0; i < PN_TUPLE_LEN(roles); i++) p6_copy_methods(P, cls, PN_TUPLE_AT(roles, i));
  if (PN_IS_TUPLE(mro))
    for (i = 0; i < PN_TUPLE_LEN(mro); i++) p6_copy_methods(P, cls, PN_TUPLE_AT(mro, i));
  return cls;
}

static PN p6_mro_tab; /* class (vtable address) => tuple of the classes behind it in the C3 order */

/* p6_mro(Class, (classes behind it)) */
PN p6_mro(Potion *P, PN cl, PN self, PN cls, PN mro) {
  if (PN_IS_PTR(cls) && PN_TYPE(cls) == PN_TVTABLE) {
    /* key by the stable PNType (vtable->type), not the vtable address: vtables are GC-movable,
     * so the address changes after a collection and the lookup would miss (falling back to the
     * single-parent chain, which is wrong for multiple inheritance). */
    potion_table_set(P, p6_mro_tab, PN_NUM((int64_t)((struct PNVtable *)potion_fwd(cls))->type), mro);
  }
  return cls;
}

/* call the method closure of a class on RECV with ARGS (a tuple); the missing arguments take the
 * defaults of the signature. A VM closure gets its argument tuple directly: potion_call's vararg
 * heuristic would drop strings. */
static PN p6_invoke(Potion *P, PN closure, PN recv, PN args) {
  PN_SIZE i, n = PN_IS_TUPLE(args) ? PN_TUPLE_LEN(args) : 0;
  vPN(Closure) c = PN_CLOSURE(closure);
  if (c->method == (PN_F)potion_c_proto)
    return potion_c_method(P, closure, recv, args);
  if (potion_closure_is_vm(closure) || (c->arity > 14 && c->extra && PN_IS_PROTO(c->data[0]))) { /* potion_call passes at most 14 arguments to jitted code */
    PN ary = PN_TUP0();
    PN sig = ((struct PNProto *)c->data[0])->sig;
    for (i = 0; i < (PN_SIZE)c->arity; i++) {
      PN d = PN_NIL, s;
      if (i < n) d = PN_TUPLE_AT(args, i);
      else if (PN_IS_TUPLE(sig) && (s = potion_sig_at(P, sig, (int)i)) != PN_NIL && PN_IS_TUPLE(s))
        d = PN_TUPLE_LEN(s) == 3 ? PN_TUPLE_AT(s, 2) : PN_NIL;
      ary = PN_PUSH(ary, d);
    }
    return potion_vm(P, c->data[0], recv, ary, c->extra - 1, &c->data[1]);
  } else {
    PN argv[16];
    if (n > 14) n = 14;
    argv[0] = recv;
    for (i = 0; i < n; i++) argv[i + 1] = PN_TUPLE_AT(args, i);
    if (c->extra && PN_IS_PROTO(c->data[0])) { /* a JIT compiled sub: the defaults of its omitted parameters, as a call site fills them */
      PN sig = ((struct PNProto *)c->data[0])->sig, s;
      for (; n < (PN_SIZE)c->arity && n < 14; n++)
        argv[n + 1] = PN_IS_TUPLE(sig) && (s = potion_sig_at(P, sig, (int)n)) != PN_NIL && PN_IS_TUPLE(s) && PN_TUPLE_LEN(s) == 3 ? PN_TUPLE_AT(s, 2) : PN_NIL;
    }
    return potion_call(P, closure, n + 1, argv);
  }
}

/* (EXPR)(args): call the code value FN with the ARGS tuple; another object with its `call` method */
static PN p6_callv(Potion *P, PN cl, PN self, PN fn, PN args) {
  args = PN_IS_TUPLE(args) ? args : PN_TUP0();
  if (PN_IS_CLOSURE(fn)) return p6_invoke(P, fn, P->lobby, args);
  if (p6_is_enum(P, fn)) return fn; /* a bare name that is a sub elsewhere */
  { PN m = potion_bind(P, fn, potion_str(P, "CALL-ME"));
    if (!PN_IS_CLOSURE(m)) m = potion_bind(P, fn, PN_call);
    return PN_IS_CLOSURE(m) ? p6_invoke(P, m, fn, args) : PN_NIL; }
}
/* FN(): a bare block, whose only parameter is $_, gets the topic */
static PN p6_callv0(Potion *P, PN cl, PN self, PN fn, PN topic) {
  PN sig = PN_IS_CLOSURE(fn) ? PN_CLOSURE(fn)->sig : PN_NIL, n = PN_IS_TUPLE(sig) && PN_TUPLE_LEN(sig) == 1 ? PN_TUPLE_AT(sig, 0) : PN_NIL;
  return p6_callv(P, cl, self, fn, PN_IS_STR(n) && !strcmp(PN_STR_PTR(n), "$_") ? PN_PUSH(PN_TUP0(), topic) : PN_TUP0());
}
/* the pointy block FN of `if EXPR -> $a, *@b {..}` with the elements of the value V */
static PN p6_callspread(Potion *P, PN cl, PN self, PN fn, PN v) {
  return p6_callv(P, cl, self, fn, PN_IS_TUPLE(v) && ((struct PNObject *)potion_fwd(v))->uniq != P6_PAIRUNIQ ? v : PN_PUSH(PN_TUP0(), v));
}
/* f(a, |@b, c): the items whose bit is set in MASK are spread into the arguments; FN is the code
 * value of a sub (a local), nil for a lobby function, which is then found by NAME */
static PN p6_slipcall(Potion *P, PN cl, PN self, PN name, PN fn, PN items, PN mask) {
  PN args = PN_TUP0(); /* the items are p6_slot values: undef has its mark */
  long m = PN_IS_INT(mask) ? PN_INT(mask) : 0;
  PN_SIZE i, n = PN_IS_TUPLE(items) ? PN_TUPLE_LEN(items) : 0;
  for (i = 0; i < n; i++) {
    PN it = PN_TUPLE_AT(items, i);
    if (i < 62 && (m >> i) & 1 && PN_IS_TABLE(it)) it = potion_send(it, potion_str(P, "pairs")); /* |%o: named arguments */
    if (i < 62 && (m >> i) & 1 && PN_IS_TUPLE(it)) {
      PN_SIZE j;
      for (j = 0; j < PN_TUPLE_LEN(it); j++) args = PN_PUSH(args, PN_TUPLE_AT(it, j));
    } else args = PN_PUSH(args, it == p6_undef_mark ? PN_NIL : it);
  }
  if (!PN_IS_CLOSURE(fn) && PN_IS_STR(name)) fn = potion_bind(P, P->lobby, potion_str(P, PN_STR_PTR(name))); /* lookups want the interned string */
  if (!PN_IS_CLOSURE(fn)) return PN_NIL; /* an unknown function is Nil, as a plain call of it */
  return p6_invoke(P, fn, P->lobby, args);
}

/* p6_callnext(self, Class, "meth", (args)): callsame, nextsame, callwith and SUPER::meth: the method
 * behind Class in the C3 order of the class of self (a class without registered order: its parent
 * chain) */
static int p6_next_found; /* the last p6_callnext had a method to call */
PN p6_callnext(Potion *P, PN cl, PN self, PN obj, PN cls, PN name, PN args) {
  PN chain[PN_C3_MAX], vt = PN_VTABLE(PN_TYPE(obj)), mro;
  int n = 0, i, start = 1;
  chain[n++] = vt;
  mro = potion_table_at(P, PN_NIL, p6_mro_tab, PN_NUM((int64_t)((struct PNVtable *)potion_fwd(vt))->type));
  if (PN_IS_TUPLE(mro)) {
    for (i = 0; i < (int)PN_TUPLE_LEN(mro) && n < PN_C3_MAX; i++) chain[n++] = PN_TUPLE_AT(mro, i);
  } else {
    PNType t = ((struct PNVtable *)potion_fwd(vt))->parent;
    while (t && n < PN_C3_MAX && t != PN_TOBJECT) {
      vt = PN_VTABLE(t);
      chain[n++] = vt;
      t = ((struct PNVtable *)potion_fwd(vt))->parent;
    }
  }
  for (i = 0; i < n; i++)
    if (PN_IS_PTR(cls) && potion_fwd(chain[i]) == potion_fwd(cls)) { start = i + 1; break; }
  for (i = start; i < n; i++) {
    PN m = potion_lookup(P, PN_NIL, potion_fwd(chain[i]), name), r;
    if (!PN_IS_CLOSURE(m)) continue;
    r = p6_invoke(P, m, obj, args);
    p6_next_found = 1;
    return r;
  }
  p6_next_found = 0;
  return PN_NIL;
}

/* p6_calldirect(obj, Class, "meth", (args)): obj.Class::meth(args) */
PN p6_calldirect(Potion *P, PN cl, PN self, PN obj, PN cls, PN name, PN args) {
  PN vt = cls;
  while (PN_IS_PTR(vt) && PN_TYPE(vt) == PN_TVTABLE) {
    PN m = potion_lookup(P, PN_NIL, potion_fwd(vt), name);
    PNType t;
    if (PN_IS_CLOSURE(m)) return p6_invoke(P, m, obj, args);
    t = ((struct PNVtable *)potion_fwd(vt))->parent;
    if (!t || t == PN_TOBJECT) break;
    vt = PN_VTABLE(t);
  }
  return PN_NIL;
}

PN p6_is(Potion *P, PN cl, PN self, PN a, PN b) {
  /* is trait application */
  return a;
}

PN p6_does(Potion *P, PN cl, PN self, PN a, PN b) {
  return a;
}

PN p6_has(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("has");
}

PN p6_submethod(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("submethod");
}

PN p6_multi(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("multi");
}

PN p6_augment(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("augment");
}

PN p6_export(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("export");
}

PN p6_is_copy(Potion *P, PN cl, PN self, PN a, PN b) {
  return a;
}

PN p6_is_rw(Potion *P, PN cl, PN self, PN a, PN b) {
  return a;
}

PN p6_is_ref(Potion *P, PN cl, PN self, PN a, PN b) {
  return a;
}

PN p6_keep(Potion *P, PN cl, PN self, PN a, PN b) {
  return a;
}

PN p6_undo(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("undo");
}

PN p6_need(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("need");
}

PN p6_our(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("our");
}

PN p6_slang(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("slang");
}

PN p6_path(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("path");
}


/* ------------------------------------------------------------------ */
/* 21. Control flow / binding */

/* the exception of a die as $!: its message without the newline p6's die appends (that newline keeps
 * p5_die from adding " at FILE line N.") */
static PN p6_exc_msg(Potion *P, PN err) {
  size_t len = PN_STR_LEN(err);
  if (len && PN_STR_PTR(err)[len - 1] == '\n') return potion_str2(P, PN_STR_PTR(err), len - 1);
  return err;
}

/* the dynamic variables: lobby globals named $*x. A block that declares some saves the values it hides here */
static PN p6_gistof(Potion *P, PN cl, PN self, PN v, PN arr);
static PN p6_gist_say(Potion *P, PN cl, PN self);
static PN p6_dynstk; /* name, value, name, value .. */
static void p6_dynback(Potion *P, long depth) {
  PN s = PN_TUP0();
  long i, n = (long)PN_TUPLE_LEN(p6_dynstk);
  if (depth >= n) return;
  for (i = n - 2; i >= depth; i -= 2) potion_define_global(P, PN_TUPLE_AT(p6_dynstk, i), PN_TUPLE_AT(p6_dynstk, i + 1));
  for (i = 0; i < depth; i++) s = PN_PUSH(s, PN_TUPLE_AT(p6_dynstk, i));
  p6_dynstk = s;
}
static PN p6_dynmark(Potion *P, PN cl, PN self, PN names) { /* the depth to go back to */
  long depth = (long)PN_TUPLE_LEN(p6_dynstk);
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(names); i++) {
    PN k = potion_str(P, PN_STR_PTR(PN_TUPLE_AT(names, i))), v = potion_send(P->lobby, k);
    p6_dynstk = PN_PUSH(p6_dynstk, k); p6_dynstk = PN_PUSH(p6_dynstk, v);
  }
  return PN_NUM(depth);
}
static PN p6_old(Potion *P, PN cl, PN self, PN v, PN n) { return v; } /* @a>>++: the list before the assignment of the new one */
static PN p6_dynb(Potion *P, PN cl, PN self, PN name, PN dflt) { PN v = potion_send(P->lobby, potion_str(P, PN_STR_PTR(name))); return v == PN_NIL ? dflt : v; }
/* say, put, print, printf, note of ITEMS to the program's $*OUT or $*ERR */
static PN p6_out_to(Potion *P, const char *how, PN text) {
  int err = !strcmp(how, "note");
  PN o = potion_send(P->lobby, potion_str(P, err ? "$*ERR" : "$*OUT"));
  if (o == PN_NIL) { fflush(stdout); fwrite(PN_STR_PTR(text), 1, PN_STR_LEN(text), err ? stderr : stdout); fflush(err ? stderr : stdout); return PN_TRUE; }
  { PN m = potion_bind(P, o, PN_STR("print"));
    return PN_IS_CLOSURE(m) ? p6_invoke(P, m, o, PN_TUP(text)) : PN_NIL; }
}
static PN p6_outfn(Potion *P, PN cl, PN self, PN how, PN items) {
  char h[8];
  PN s = PN_STR("");
  PN_SIZE i;
  snprintf(h, sizeof h, "%s", PN_STR_PTR(how));
  if (!strcmp(h, "printf")) s = p6_strval(P, p6_invoke(P, potion_bind(P, P->lobby, PN_STR("sprintf")), P->lobby, items));
  else for (i = 0; i < PN_TUPLE_LEN(items); i++) {
    PN v = PN_TUPLE_AT(items, i), t = !strcmp(h, "say") || !strcmp(h, "note") ? p6_gistof(P, cl, self, v, PN_FALSE) : p6_strval(P, v);
    s = potion_strcat(P, PN_STR_PTR(s), PN_STR_PTR(t));
  }
  if (!PN_TUPLE_LEN(items) && !strcmp(h, "note")) s = PN_STR("Noted");
  if (strncmp(h, "print", 5)) s = potion_strcat(P, PN_STR_PTR(s), "\n");
  return p6_out_to(P, h, s);
}
static PN p6_outm(Potion *P, PN cl, PN self, PN how, PN v) { /* V.say: a handle or a class with a method of its own does it itself */
  if (PN_IS_PTR(v) && (PN_TYPE(v) == PN_TFILE || (PN_TYPE(v) >= PN_TUSER && !PN_IS_STR(v)))) {
    PN m = potion_bind(P, v, potion_str(P, PN_STR_PTR(how)));
    if (PN_TYPE(v) == PN_TFILE || (PN_IS_CLOSURE(m) && PN_CLOSURE(m)->method != (PN_F)p6_gist_say && potion_closure_is_vm(m))) return p6_invoke(P, m, v, PN_TUP0());
  }
  return p6_outfn(P, cl, self, how, PN_TUP(v));
}
static PN p6_dynpop(Potion *P, PN cl, PN self, PN depth, PN v) { p6_dynback(P, (long)PN_INT(depth)); return v; }
/* BLOCK under an eval frame; a die out of it leaves the blocks with dynamic variables */
static PN p6_eval(Potion *P, PN block) {
  long depth = (long)PN_TUPLE_LEN(p6_dynstk);
  PN r = potion_send(P->lobby, potion_str(P, "p5eval"), block);
  p6_dynback(P, depth);
  return r;
}
PN p6_try(Potion *P, PN cl, PN self, PN a, PN b) {
  /* try BLOCK: the value of the block, or undef with $! set when it died */
  PN r, err;
  long gd = p6_gathd;
  if (!PN_IS_CLOSURE(a)) return a;
  potion_define_global(P, PN_STR("$@"), PN_STR(""));
  r = p6_eval(P, a);
  p6_gathd = gd;
  err = potion_send(P->lobby, potion_str(P, "$@"));
  if (p6f_is(P, r)) err = p6f_exception(P, cl, r); /* try is `use fatal` */
  if (p6e_any(err)) { PN x = p6e_from(P, err); potion_define_global(P, PN_STR("$!"), x); return PN_NIL; }
  potion_define_global(P, PN_STR("$!"), PN_NIL);
  return r;
}

PN p6_catch(Potion *P, PN cl, PN self, PN a, PN b) {
  /* BODY closure under an eval frame; when it dies, $! and $_ are the exception and the HANDLER closure runs */
  long gd = p6_gathd;
  PN r, err;
  if (!PN_IS_CLOSURE(a)) return a;
  potion_define_global(P, PN_STR("$@"), PN_STR(""));
  r = p6_eval(P, a);
  p6_gathd = gd;
  err = potion_send(P->lobby, potion_str(P, "$@"));
  if (p6e_any(err)) {
    { PN x = p6e_from(P, err); potion_define_global(P, PN_STR("$!"), x); }
    potion_define_global(P, PN_STR("$@"), PN_STR(""));
    /* the handler returns its unhandled flag: no `when`/`default` took the exception, it propagates
     * (err still ends with the newline: no p5 location suffix) */
    if (PN_IS_CLOSURE(b) && PN_TEST(p6_eval(P, b)))
      potion_send(P->lobby, potion_str(P, "die"), err);
    return PN_NIL;
  }
  return r;
}

/* `return X` inside a CATCH-wrapped body (syn/pvip_to_pn.c p6_catchd): the closure returns the box (X),
 * the code after p6_catch returns X from the routine */
#define P6_RETUNIQ 0xFFFFFFFBu
static PN p6_ident1(Potion *P, PN cl, PN self, PN v) { return v; }
#define P6_JMPUNIQ 0xFFFFFFF4u
static PN p6_jbox(Potion *P, PN cl, PN self, PN n) { /* a next / last out of the body: the number of the jump */
  PN t = PN_TUP(n);
  ((struct PNObject *)potion_fwd(t))->uniq = P6_JMPUNIQ;
  return t;
}
static PN p6_isjmp(Potion *P, PN cl, PN self, PN v, PN n) {
  return PN_BOOL(PN_IS_TUPLE(v) && ((struct PNObject *)potion_fwd(v))->uniq == P6_JMPUNIQ && PN_TUPLE_AT(v, 0) == n);
}
static PN p6_retbox(Potion *P, PN cl, PN self, PN v) {
  PN t = PN_PUSH(PN_TUP0(), v);
  ((struct PNObject *)potion_fwd(t))->uniq = P6_RETUNIQ;
  return t;
}
static PN p6_isret(Potion *P, PN cl, PN self, PN v) {
  return PN_BOOL(PN_IS_TUPLE(v) && ((struct PNObject *)potion_fwd(v))->uniq == P6_RETUNIQ);
}
static PN p6_retval(Potion *P, PN cl, PN self, PN v) {
  return PN_IS_TUPLE(v) && PN_TUPLE_LEN(v) > 0 ? PN_TUPLE_AT(v, 0) : PN_NIL;
}

/* $!.message: an exception is its die string */
static PN p6_str_message(Potion *P, PN cl, PN self) { return self; }

PN p6_ref(Potion *P, PN cl, PN self, PN a) {
  return a;
}

PN p6_bind(Potion *P, PN cl, PN self, PN a, PN b) {
  return b;
}

PN p6_bind_ro(Potion *P, PN cl, PN self, PN a, PN b) {
  return b;
}

/* ------------------------------------------------------------------ */
/* 22. Metaprogramming / introspection */

/* X.^name (the type name; the other meta methods are not done: Nil) */
PN p6_meta(Potion *P, PN cl, PN self, PN a, PN b) {
  const char *m = PN_IS_STR(b) ? PN_STR_PTR(b) : "";
  if (!strcmp(m, "enum_value_list") && p6_is_enumtype(P, a)) return p6_en_vals(P, a);
  if (!strcmp(m, "enum_value_list") && p6_is_enum(P, a)) return p6_en_vals(P, PN_VTABLE(PN_TYPE(a)));
  if (strcmp(m, "name")) return PN_NIL;
  if (a == PN_NIL || a == PN_P5NOARG) return PN_STR("Any");
  if (PN_IS_INT(a) || PN_TYPE(a) == PN_TBIGINT) return PN_STR("Int");
  if (PN_IS_DBL(a)) return PN_STR("Num");
  if (a == PN_TRUE || a == PN_FALSE) return PN_STR("Bool");
  if (PN_IS_STR(a)) return PN_STR("Str");
  if (PN_IS_TUPLE(a)) return PN_STR(p6_jkind(a) ? "Junction" : ((struct PNObject *)potion_fwd(a))->uniq == P6_PAIRUNIQ ? "Pair" : p6_isrng(a) ? "Range" : p6_isarr(a) ? "Array" : "List");
  if (PN_IS_TABLE(a)) return PN_STR("Hash");
  if (PN_IS_CLOSURE(a)) return PN_STR("Sub");
  if (p6_is_iopath(P, a)) return PN_STR("IO::Path");
  if (PN_IS_PTR(a)) {
    struct PNVtable *vt = (struct PNVtable *)(PN_TYPE(a) == PN_TVTABLE ? a : PN_VTABLE(PN_TYPE(a)));
    if (PN_IS_STR(vt->name)) return vt->name;
  }
  return PN_STR("Mu");
}
/* X.WHAT: the type object where the type name is a class (Int, a user class: `1.WHAT === Int`), else
 * the text say prints for it ("(Pair)"; Nil is "Nil"): Array, Hash, Pair, .. are no values in p2 */
static PN p6_what(Potion *P, PN cl, PN self, PN a) {
  char buf[256];
  PN name, t;
  if (a == PN_NIL) return PN_STR("Nil");
  if (PN_IS_PTR(a) && PN_TYPE(a) == PN_TVTABLE) return a;
  if (PN_IS_PTR(a) && PN_TYPE(a) >= PN_TUSER) return PN_VTABLE(PN_TYPE(a)); /* the class may be a lexical */
  name = p6_meta(P, cl, self, a, PN_STR("name"));
  t = potion_send(P->lobby, name);
  if (PN_IS_PTR(t) && PN_TYPE(t) == PN_TVTABLE) return t;
  snprintf(buf, sizeof buf, "%s", PN_STR_PTR(name));
  return p6ty(P, buf);
}
/* .gist, what say prints: a list "(1 2)" (ARR: an array, "[1 2]"), a Pair "a => 1", a hash "{a => 1, b => 2}"
 * (keys sorted, as raku), a match "｢text｣", the undefined value "(Any)", else the Str */
static PN p6_gist_(Potion *P, PN v, int arr);
static PN p6_raku(Potion *P, PN v, int arr);
static PN p6_gist_m(Potion *P, PN cl, PN self);
static PN p6_gist(Potion *P, PN v, int arr) {
  static int depth; /* a hash or array that contains itself */
  PN r;
  if (depth > 200) return PN_STR("...");
  depth++;
  r = p6_gist_(P, v, arr);
  depth--;
  return r;
}
static PN p6_gist_(Potion *P, PN v, int arr) {
  if (p6_isarr(v)) arr = 1;
  if (v == PN_NIL) return PN_STR("(Any)");
  if (!arr && p6_isrng(v)) return p6_rng_raku(P, v);
  if (p6_is_lazy(v)) return PN_STR(arr ? "[...]" : "(...)");
  if (PN_IS_TUPLE(v)) {
    PN r;
    PN_SIZE i;
    if (p6_jkind(v)) { /* any(1, 2) */
      r = potion_strcat(P, p6_jname(p6_jkind(v)), "(");
      for (i = 0; i < PN_TUPLE_LEN(v); i++) {
        PN g = p6_gist(P, PN_TUPLE_AT(v, i), 0);
        if (i) r = potion_strcat(P, PN_STR_PTR(r), ", ");
        r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(g));
      }
      return potion_strcat(P, PN_STR_PTR(r), ")");
    }
    if (((struct PNObject *)potion_fwd(v))->uniq == P6_PAIRUNIQ && PN_TUPLE_LEN(v) == 2) {
      PN k = p6_gist(P, PN_TUPLE_AT(v, 0), 0), val = p6_gist(P, PN_TUPLE_AT(v, 1), 0);
      r = potion_strcat(P, PN_STR_PTR(k), " => ");
      return potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(val));
    }
    r = PN_STR(arr ? "[" : "(");
    for (i = 0; i < PN_TUPLE_LEN(v); i++) {
      PN g = p6_gist(P, PN_TUPLE_AT(v, i), 0);
      if (i) r = potion_strcat(P, PN_STR_PTR(r), " ");
      r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(g));
    }
    return potion_strcat(P, PN_STR_PTR(r), arr ? "]" : ")");
  }
  if (PN_IS_TABLE(v)) {
    PN t = potion_table_at(P, PN_NIL, v, potion_str(P, "$text")), ks, r;
    PN_SIZE i, n;
    if (PN_IS_STR(t)) { /* a match */
      r = potion_strcat(P, "｢", PN_STR_PTR(t));
      return potion_strcat(P, PN_STR_PTR(r), "｣");
    }
    ks = p6_sorted_keys(P, v);
    n = PN_TUPLE_LEN(ks) / 2;
    r = PN_STR("{");
    for (i = 0; i < n; i++) {
      PN g = p6_gist(P, potion_table_at(P, PN_NIL, v, PN_TUPLE_AT(ks, 2 * i + 1)), 0);
      if (i) r = potion_strcat(P, PN_STR_PTR(r), ", ");
      r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(PN_TUPLE_AT(ks, 2 * i)));
      r = potion_strcat(P, PN_STR_PTR(r), " => ");
      r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(g));
    }
    return potion_strcat(P, PN_STR_PTR(r), "}");
  }
  if (p6_is_enum(P, v)) return p6_en_iv(v, 0);
  { PN m = p6_ownmeth(P, v, "gist"); /* the class's own .gist */
    if (m != PN_NIL && PN_CLOSURE(m)->method != (PN_F)p6_gist_m) { m = p6_invoke(P, m, v, PN_TUP0()); if (PN_IS_STR(m)) return m; }
    else if (PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER && p6_ownmeth(P, v, "string") == PN_NIL) return p6_raku(P, v, 0); /* Foo.new(x => 1) */
  }
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE && PN_IS_STR(((struct PNVtable *)potion_fwd(v))->name)) { /* (Int) */
    char nb[160]; /* the last part: (Path) of IO::Path; Foo[A::B] is one name */
    const char *q;
    snprintf(nb, sizeof nb, "%s", PN_STR_PTR(((struct PNVtable *)potion_fwd(v))->name));
    for (q = nb + strcspn(nb, "["); q > nb && q[-1] != ':'; q--) ;
    PN r = potion_strcat(P, "(", (char *)q);
    return potion_strcat(P, PN_STR_PTR(r), ")");
  }
  return p6_strval(P, v);
}
static PN p6_gist_m(Potion *P, PN cl, PN self) { return p6_gist(P, self, 0); }

/* .raku (.perl): the value as raku source. ARR: the list is an array ("[1, 2]"). A Str key that is an
 * identifier makes a Pair ":k(v)" (":k" / ":!k" for True / False), a hash "{:a(1), :b(2)}" (keys sorted) */
static PN p6_raku(Potion *P, PN v, int arr);
static PN p6_raku_str(Potion *P, PN s) {
  const char *p = PN_STR_PTR(s);
  size_t len = PN_STR_LEN(s), i, o = 0;
  char *buf = malloc(len * 6 + 3); /* worst case \x[NN] per byte */
  PN r;
  buf[o++] = '"';
  for (i = 0; i < len; i++) {
    unsigned char c = (unsigned char)p[i];
    if (c == '"' || c == '\\' || c == '$' || c == '@' || c == '{') { buf[o++] = '\\'; buf[o++] = c; }
    else if (c == '\n') { buf[o++] = '\\'; buf[o++] = 'n'; }
    else if (c == '\t') { buf[o++] = '\\'; buf[o++] = 't'; }
    else if (c == '\r') { buf[o++] = '\\'; buf[o++] = 'r'; }
    else if (c < 0x20 || c == 0x7f) o += sprintf(buf + o, "\\x[%X]", c);
    else buf[o++] = c;
  }
  buf[o++] = '"';
  r = potion_str2(P, buf, o);
  free(buf);
  return r;
}
static int p6_is_ident(PN k) {
  const char *p;
  size_t i, n;
  if (!PN_IS_STR(k) || !(n = PN_STR_LEN(k))) return 0;
  p = PN_STR_PTR(k);
  if (!(isalpha((unsigned char)p[0]) || p[0] == '_')) return 0;
  for (i = 1; i < n; i++)
    if (!(isalnum((unsigned char)p[i]) || p[i] == '_' || (p[i] == '-' && i + 1 < n && isalpha((unsigned char)p[i + 1])))) return 0;
  return 1;
}
static PN p6_raku_pair(Potion *P, PN k, PN v) {
  PN r, vs;
  if (p6_is_ident(k)) {
    if (v == PN_TRUE) return potion_strcat(P, ":", PN_STR_PTR(k));
    if (v == PN_FALSE) return potion_strcat(P, ":!", PN_STR_PTR(k));
    vs = p6_raku(P, v, 0);
    r = potion_strcat(P, ":", PN_STR_PTR(k));
    r = potion_strcat(P, PN_STR_PTR(r), "(");
    r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(vs));
    return potion_strcat(P, PN_STR_PTR(r), ")");
  }
  r = p6_raku(P, k, 0);
  vs = p6_raku(P, v, 0);
  r = potion_strcat(P, PN_STR_PTR(r), " => ");
  return potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(vs));
}
static PN p6_raku_in(Potion *P, PN v, int arr);
static PN p6_raku_m(Potion *P, PN cl, PN self);
static PN p6_raku(Potion *P, PN v, int arr) { /* a list that contains itself has no end: "..." below this depth */
  static int depth = 0;
  PN r;
  if (depth >= 100) return PN_STR("...");
  depth++;
  r = p6_raku_in(P, v, arr);
  depth--;
  return r;
}
static PN p6_raku_in(Potion *P, PN v, int arr) {
  if (v == PN_NIL) return PN_STR("Any");
  if (p6_is_enum(P, v)) return potion_send(v, potion_str(P, "raku"));
  if (v == PN_TRUE) return PN_STR("Bool::True");
  if (v == PN_FALSE) return PN_STR("Bool::False");
  if (PN_IS_STR(v)) return p6_raku_str(P, v);
  if (p6_isrng(v)) return p6_rng_raku(P, v);
  if (PN_IS_TUPLE(v)) {
    PN r;
    PN_SIZE i, n = PN_TUPLE_LEN(v);
    if (((struct PNObject *)potion_fwd(v))->uniq == P6_PAIRUNIQ && n == 2)
      return p6_raku_pair(P, PN_TUPLE_AT(v, 0), PN_TUPLE_AT(v, 1));
    if (p6_jkind(v)) {
      r = potion_strcat(P, p6_jname(p6_jkind(v)), "(");
      for (i = 0; i < n; i++) {
        PN g = p6_raku(P, PN_TUPLE_AT(v, i), 0);
        if (i) r = potion_strcat(P, PN_STR_PTR(r), ", ");
        r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(g));
      }
      return potion_strcat(P, PN_STR_PTR(r), ")");
    }
    if (p6_isarr(v)) arr = 1;
    r = PN_STR(arr ? "[" : "(");
    for (i = 0; i < n; i++) {
      PN g = p6_raku(P, PN_TUPLE_AT(v, i), 0);
      if (i) r = potion_strcat(P, PN_STR_PTR(r), ", ");
      r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(g));
    }
    if (n == 1 && (!arr || (p6_sliceidx(PN_TUPLE_AT(v, 0)) && !p6_isrng(PN_TUPLE_AT(v, 0))))) r = potion_strcat(P, PN_STR_PTR(r), ","); /* (1,) [[1, 2],]: one element */
    return potion_strcat(P, PN_STR_PTR(r), arr ? "]" : ")");
  }
  if (PN_IS_TABLE(v)) {
    PN t = potion_table_at(P, PN_NIL, v, potion_str(P, "$text")), ks, r;
    PN_SIZE i;
    if (PN_IS_STR(t)) return p6_raku_str(P, t); /* a match: its text */
    ks = p6_sorted_keys(P, v);
    r = PN_STR("{");
    for (i = 0; i < PN_TUPLE_LEN(ks); i += 2) {
      PN g = p6_raku_pair(P, PN_TUPLE_AT(ks, i + 1), potion_table_at(P, PN_NIL, v, PN_TUPLE_AT(ks, i + 1)));
      if (i) r = potion_strcat(P, PN_STR_PTR(r), ", ");
      r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(g));
    }
    return potion_strcat(P, PN_STR_PTR(r), "}");
  }
  if (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE) {
    PN n = ((struct PNVtable *)potion_fwd(v))->name;
    return PN_IS_STR(n) ? n : PN_STR("Mu");
  }
  { PN m = p6_ownmeth(P, v, "raku");
    if (m != PN_NIL && PN_CLOSURE(m)->method != (PN_F)p6_raku_m) { m = p6_invoke(P, m, v, PN_TUP0()); if (PN_IS_STR(m)) return m; } }
  if (PN_IS_PTR(v) && PN_TYPE(v) >= PN_TUSER && p6_ownmeth(P, v, "string") == PN_NIL) { /* Foo.new(x => 1): the public attributes */
    PN iv = ((struct PNVtable *)potion_fwd(PN_VTABLE(PN_TYPE(v))))->ivars, n = ((struct PNVtable *)potion_fwd(PN_VTABLE(PN_TYPE(v))))->name, r;
    PN_SIZE i, k = 0;
    r = potion_strcat(P, PN_IS_STR(n) ? PN_STR_PTR(n) : "", ".new");
    for (i = 0; PN_IS_TUPLE(iv) && i < PN_TUPLE_LEN(iv); i++) {
      PN a = PN_TUPLE_AT(iv, i), x;
      if (!PN_IS_STR(a) || p6_ownmeth(P, v, PN_STR_PTR(a)) == PN_NIL) continue;
      r = potion_strcat(P, PN_STR_PTR(r), k++ ? ", " : "(");
      a = PN_TUPLE_AT(((struct PNVtable *)potion_fwd(PN_VTABLE(PN_TYPE(v))))->ivars, i);
      r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(a));
      r = potion_strcat(P, PN_STR_PTR(r), " => ");
      x = p6_raku(P, potion_obj_get(P, PN_NIL, v, PN_TUPLE_AT(((struct PNVtable *)potion_fwd(PN_VTABLE(PN_TYPE(v))))->ivars, i)), 1);
      r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(x));
    }
    return k ? potion_strcat(P, PN_STR_PTR(r), ")") : r;
  }
  return p6_strval(P, v);
}
/* the string of an object: its .Str, else Foo<address> */
PN potion_object_string(Potion *P, PN cl, vPN(Object) self);
static PN p6_obj_str(Potion *P, PN cl, PN self) {
  PN m = p6_ownmeth(P, self, "Str"), n;
  char b[200];
  if (!PN_IS_PTR(self) || PN_TYPE(self) < PN_TUSER) return PN_TYPE(self) == PN_TVTABLE || self == PN_NIL ? PN_STR("") : potion_object_string(P, cl, (struct PNObject *)self);
  if (m != PN_NIL) { m = p6_invoke(P, m, self, PN_TUP0()); if (PN_IS_STR(m)) return m; }
  m = p6_nv(P, self); /* a Cool or Real object: its number */
  if (m != self) return p6c_str(P, m);
  n = ((struct PNVtable *)potion_fwd(PN_VTABLE(PN_TYPE(self))))->name;
  snprintf(b, sizeof b, "%.150s<%lu>", PN_IS_STR(n) ? PN_STR_PTR(n) : "Mu", (unsigned long)((struct PNObject *)self)->uniq);
  return potion_str(P, b);
}
static PN p6_raku_m(Potion *P, PN cl, PN self) { return p6_raku(P, self, 0); }

/* LIST xx N: N copies of the value (a list stays one item each: (1, 2) xx 2 is ((1 2) (1 2))) */
static PN p6_rw_tab; /* class (its PNType, as for p6_mro_tab) => tuple of the names of its `is rw` attributes */
static PN p6_rwattr(Potion *P, PN cl, PN self, PN cls, PN name) {
  if (PN_IS_PTR(cls) && PN_TYPE(cls) == PN_TVTABLE) {
    PN k = PN_NUM((int64_t)((struct PNVtable *)potion_fwd(cls))->type), t = potion_table_at(P, PN_NIL, p6_rw_tab, k);
    potion_table_set(P, p6_rw_tab, k, PN_PUSH(PN_IS_TUPLE(t) ? t : PN_TUP0(), name));
  }
  return cls;
}
static int p6_isrw(Potion *P, PN cls, PN name, int depth) {
  PN t, k;
  PN_SIZE i;
  PNType par;
  int pass;
  if (!PN_IS_PTR(cls) || PN_TYPE(cls) != PN_TVTABLE || depth > 20) return 0;
  k = PN_NUM((int64_t)((struct PNVtable *)potion_fwd(cls))->type);
  t = potion_table_at(P, PN_NIL, p6_rw_tab, k);
  for (i = 0; PN_IS_TUPLE(t) && i < PN_TUPLE_LEN(t); i++) if (!strcmp(PN_STR_PTR(PN_TUPLE_AT(t, i)), PN_STR_PTR(name))) return 1;
  for (pass = 0; pass < 2; pass++) { /* its roles, its other parents */
    t = potion_table_at(P, PN_NIL, pass ? p6_mro_tab : p6_does_tab, k);
    for (i = 0; PN_IS_TUPLE(t) && i < PN_TUPLE_LEN(t); i++) if (p6_isrw(P, PN_TUPLE_AT(t, i), name, depth + 1)) return 1;
  }
  par = ((struct PNVtable *)potion_fwd(cls))->parent;
  return par ? p6_isrw(P, PN_VTABLE(par), name, depth + 1) : 0;
}
/* $obj.name = v */
static PN p6_setattr(Potion *P, PN cl, PN self, PN obj, PN name, PN v) {
  char b[160];
  if (PN_IS_TUPLE(obj) && ((struct PNObject *)potion_fwd(obj))->uniq == P6_PAIRUNIQ && !strcmp(PN_STR_PTR(name), "value")) {
    PN_TUPLE_AT(obj, 1) = v;
    PN_TOUCH(obj);
    return v;
  }
  if (PN_IS_PTR(obj) && PN_TYPE(obj) >= PN_TUSER && p6_isrw(P, PN_VTABLE(PN_TYPE(obj)), name, 0))
    return potion_obj_set(P, PN_NIL, obj, potion_str(P, PN_STR_PTR(name)), v);
  snprintf(b, sizeof b, PN_IS_PTR(obj) && PN_IS_CLOSURE(potion_bind(P, obj, potion_str(P, PN_STR_PTR(name)))) ? "Cannot modify an immutable value (.%.80s)" : "No such method '%.80s'", PN_STR_PTR(name));
  return p6_die(P, cl, self, potion_str(P, b));
}
/* the items of LIST from I on */
/* the value of a scalar container in list context: one item, also when it is a list */
static PN p6_item1(Potion *P, PN cl, PN self, PN v) { return (PN_IS_TUPLE(v) && !p6_is_lazyfn(v)) || PN_IS_TABLE(v) ? PN_TUP(v) : v; }
/* N elements of the list L from I on: the part of a slice in (@a[1, 2], $x) = LIST */
static PN p6_part(Potion *P, PN cl, PN self, PN l, PN i, PN n) {
  PN r = PN_TUP0();
  long k;
  for (k = PN_INT(i); k < PN_INT(i) + PN_INT(n); k++) { PN v = p6_atpos(P, cl, self, l, PN_NUM(k)); r = PN_PUSH(r, v); }
  return r;
}
static PN p6_rest(Potion *P, PN cl, PN self, PN l, PN i) {
  PN r = PN_TUP0();
  PN_SIZE k;
  if (PN_IS_TUPLE(l)) for (k = (PN_SIZE)PN_INT(i); k < PN_TUPLE_LEN(l); k++) r = PN_PUSH(r, PN_TUPLE_AT(l, k));
  else if (PN_INT(i) == 0 && l != PN_NIL) r = PN_PUSH(r, l);
  return r;
}
static PN p6_resthash(Potion *P, PN cl, PN self, PN l, PN i) {
  return potion_send(P->lobby, potion_str(P, "p6_tohash"), p6_rest(P, cl, self, l, i));
}
static PN p6_xx_const(Potion *P, PN cl, PN self, PN i) {
  PN v = PN_CLOSURE(cl)->data[0];
  return PN_IS_TUPLE(v) && PN_TUPLE_LEN(v) && ((struct PNObject *)potion_fwd(v))->uniq == P6_SLIPUNIQ ? PN_TUPLE_AT(v, PN_INT(i) % (long)PN_TUPLE_LEN(v)) : v; /* Slip(1, 2) xx * */
}
static PN p6_xx_call(Potion *P, PN cl, PN self, PN i) { return p6_invoke(P, PN_CLOSURE(cl)->data[0], P->lobby, PN_TUP0()); }
/* V xx *: an endless list; F (a thunk: each element is computed anew) */
static PN p6_xx_lazy(Potion *P, PN v, int thunk) {
  PN c = potion_closure_new(P, (PN_F)(thunk ? p6_xx_call : p6_xx_const), potion_sig(P, "i=o"), 1), rg;
  PN_CLOSURE(c)->data[0] = v;
  PN_TOUCH(c);
  rg = p6_range(P, PN_NIL, PN_NIL, PN_ZERO, potion_double(P, HUGE_VAL));
  return p6_lazyfn(P, rg, 'm', c);
}
static int p6_xx_endless(PN n) { return p6_is_whatever(n) || (PN_IS_DBL(n) && PN_DBL(n) == HUGE_VAL); }
static PN p6_xxt(Potion *P, PN cl, PN self, PN f, PN n) {
  PN r = PN_TUP0();
  long i, cnt;
  if (p6_xx_endless(n)) return p6_xx_lazy(P, f, 1);
  if (PN_IS_DBL(n) && !(PN_DBL(n) > -HUGE_VAL)) return p6_die(P, cl, self, PN_STR("Cannot convert NaN or -Inf to Int"));
  cnt = (long)p6c_dbl(PN_IS_STR(n) ? p6c_strnum(P, n) : n);
  for (i = 0; i < cnt; i++) { PN v = p6_invoke(P, f, P->lobby, PN_TUP0()); r = PN_PUSH(r, v); }
  return r;
}
static PN p6_xx(Potion *P, PN cl, PN self, PN v, PN n) {
  if (p6_xx_endless(n)) return p6_xx_lazy(P, v, 0);
  if (!PN_IS_NUM(n)) n = PN_IS_STR(n) ? p6c_strnum(P, n) : p6_nv(P, n);
  PN r = PN_TUP0();
  long i, cnt = PN_IS_NUM(n) ? (long)PN_DBL(n) : 0;
  if (PN_IS_DBL(n) && !(PN_DBL(n) > -HUGE_VAL)) return p6_die(P, cl, self, PN_STR("Cannot convert NaN or -Inf to Int"));
  if (cnt > 1L << 26) return p6_die(P, cl, self, potion_str(P, "xx: the list would be too long (there are no lazy lists)"));
  for (i = 0; i < cnt; i++) r = PN_PUSH(r, v);
  return r;
}
/* X.fmt(FORMAT): sprintf(FORMAT, X); a list formats each item, joined by SEP (default " ") */
static PN p6_fmt(Potion *P, PN cl, PN self, PN fmt, PN sep) {
  PN f = PN_IS_STR(fmt) ? fmt : PN_STR("%s");
  if (PN_IS_TUPLE(self)) {
    PN r = PN_STR(""), sp = PN_IS_STR(sep) ? sep : PN_STR(" ");
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(self); i++) {
      PN g = potion_send(P->lobby, potion_str(P, "sprintf"), f, PN_TUPLE_AT(self, i));
      if (i) r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(sp));
      r = potion_strcat(P, PN_STR_PTR(r), PN_STR_PTR(p6_strval(P, g)));
    }
    return r;
  }
  return potion_send(P->lobby, potion_str(P, "sprintf"), f, self);
}
/* X.Bool: the truth of a scalar (a list and a hash have their own) */
static PN p6_bool_m(Potion *P, PN cl, PN self) {
  if (self == PN_NIL || self == PN_FALSE) return PN_FALSE;
  if (PN_IS_NUM(self)) return PN_BOOL(PN_DBL(self) != 0); /* 0 and 0.0 are false */
  if (PN_IS_STR(self)) return PN_BOOL(PN_STR_LEN(self) > 0); /* "0" is true in raku */
  return PN_TRUE;
}
/* .so / .not: the truth of a value, an object by its Bool method */
static PN p6_so_m(Potion *P, PN cl, PN self) {
  return p6_bool(P, cl, self, self);
}
static PN p6_not_m(Potion *P, PN cl, PN self) { return p6_so_m(P, cl, self) == PN_TRUE ? PN_FALSE : PN_TRUE; }
/* INT.base(B): the digits in base 2..36, upper case, a leading '-' */
static PN p6_base(Potion *P, PN cl, PN self, PN b) {
  char buf[80], *p = buf + sizeof buf - 1;
  long base = PN_IS_NUM(b) ? (long)PN_DBL(b) : 10;
  long long v = PN_IS_INT(self) ? (long long)PN_INT(self) : (long long)PN_DBL(self);
  unsigned long long u = v < 0 ? -(unsigned long long)v : (unsigned long long)v;
  if (base < 2 || base > 36) return PN_NIL;
  *p = 0;
  do { int d = (int)(u % base); *--p = d < 10 ? '0' + d : 'A' + d - 10; u /= base; } while (u);
  if (v < 0) *--p = '-';
  return potion_str(P, p);
}
/* @a.raku: the translator knows it is an array */
static PN p6_raku_arr(Potion *P, PN cl, PN self, PN v) { return p6_raku(P, v, PN_IS_TUPLE(v)); }
static PN p6_gist_say(Potion *P, PN cl, PN self) {
  PN g = p6_gist(P, self, 0);
  fwrite(PN_STR_PTR(g), 1, PN_STR_LEN(g), stdout);
  fputc('\n', stdout);
  return PN_TRUE;
}
/* say @a / say [..]: the translator knows it is an array */
static PN p6_say_arr(Potion *P, PN cl, PN self, PN v) {
  PN g = p6_gist(P, v, PN_IS_TUPLE(v));
  fwrite(PN_STR_PTR(g), 1, PN_STR_LEN(g), stdout);
  fputc('\n', stdout);
  return PN_TRUE;
}

/* the undefined value (p2 has one for Nil and Any): its Str is "" (raku warns), say prints "(Any)", the
 * text of an unset variable or element (`say Nil` prints "Nil" in raku: no separate value here) */
static PN p6_nil_string(Potion *P, PN cl, PN self) { return PN_STR(""); }
static PN p6_nil_say(Potion *P, PN cl, PN self) { fputs("(Any)\n", stdout); return PN_TRUE; }
/* say Int / say 1.WHAT: a type object prints as "(Int)" */
static PN p6_type_say(Potion *P, PN cl, PN self) {
  char buf[256];
  PN n = ((struct PNVtable *)potion_fwd(self))->name;
  snprintf(buf, sizeof buf, "(%s)\n", PN_IS_STR(n) ? PN_STR_PTR(n) : "Mu");
  fputs(buf, stdout);
  return PN_TRUE;
}
/* ::('Name'): the class of that name; with a sigil the global variable ($::('x')) or the function (&::('f')) */
static PN p6ty(Potion *P, const char *name);
#include "p6names.h"
static PN p6_indirect(Potion *P, PN cl, PN self, PN name, PN sigil) {
  char b[256];
  if (!PN_IS_STR(name)) return PN_NIL;
  if (PN_IS_STR(sigil) && PN_STR_LEN(sigil) == 1 && PN_STR_PTR(sigil)[0] == '&') {
    PN f = potion_bind(P, P->lobby, potion_str(P, PN_STR_PTR(name)));
    return PN_IS_CLOSURE(f) ? f : PN_NIL;
  }
  if (PN_IS_STR(sigil) && PN_STR_LEN(sigil) == 1) {
    snprintf(b, sizeof b, "%c%s", PN_STR_PTR(sigil)[0], PN_STR_PTR(name));
    return potion_send(P->lobby, potion_str(P, b));
  }
  snprintf(b, sizeof b, "%s", PN_STR_PTR(name));
  { PN c = potion_class_find(P, potion_str(P, b));
    int k;
    if (c) return c;
    for (k = 0; p6_core_names[k]; k++) if (!strcmp(p6_core_names[k], b)) return p6ty(P, b); /* ::("IO::Path") */
    return PN_NIL; }
}
/* $x but ROLE / $x but VALUE: a copy of the object X whose class is a new subclass with the methods of the role (they
 * win over the class's own), or with the method Bool / Str / Int / Num returning VALUE. Only for objects of p6 classes:
 * a number, string or list has no class of its own to derive from and is returned as it is. */
static PN p6_but_const(Potion *P, PN cl, PN self) { return PN_CLOSURE(cl)->data[0]; }
static PN p6_callv(Potion *P, PN cl, PN self, PN fn, PN args);
static PN p6_but(Potion *P, PN cl, PN self, PN a, PN b) {
  PN vt, nvt, o, iv, ro = PN_NIL, riv = PN_NIL;
  PN_SIZE i, n;
  char nb[256];
  if (!PN_IS_PTR(a) || PN_TYPE(a) < PN_TUSER || PN_TYPE(a) == PN_TVTABLE) return a;
  vt = PN_VTABLE(PN_TYPE(a));
  if (!vt) return a;
  if (PN_IS_PTR(b) && PN_TYPE(b) == PN_TVTABLE && PN_IS_TUPLE(((struct PNVtable *)potion_fwd(b))->ivars) && PN_TUPLE_LEN(((struct PNVtable *)potion_fwd(b))->ivars)) {
    { PN ct; /* an object of the role: the defaults of its attributes */
      ro = potion_object_new(P, PN_NIL, b);
      ct = ((struct PNVtable *)potion_fwd(b))->ctor;
      if (PN_IS_CLOSURE(ct)) p6_invoke(P, ct, ro, PN_TUP0()); }
    iv = ((struct PNVtable *)potion_fwd(b))->ivars;
    riv = PN_TUP0();
    for (i = 0; i < PN_TUPLE_LEN(iv); i++) riv = PN_PUSH(riv, PN_TUPLE_AT(iv, i));
    if (!PN_IS_PTR(ro) || PN_TYPE(ro) < PN_TUSER) ro = PN_NIL;
    vt = PN_VTABLE(PN_TYPE(a));
  }
  nvt = potion_class(P, PN_NIL, vt, riv);
  vt = PN_VTABLE(PN_TYPE(a)); /* potion_class allocates */
  { PN pn = ((struct PNVtable *)potion_fwd(vt))->name, rn = PN_IS_PTR(b) && PN_TYPE(b) == PN_TVTABLE ? ((struct PNVtable *)potion_fwd(b))->name : PN_NIL;
    snprintf(nb, sizeof nb, "%s+{%s}", PN_IS_STR(pn) ? PN_STR_PTR(pn) : "Any", PN_IS_STR(rn) && strncmp(PN_STR_PTR(rn), "__p6_anon", 9) ? PN_STR_PTR(rn) : "<anon>"); }
  { PN nm = potion_str(P, nb);
    ((struct PNVtable *)potion_fwd(nvt))->name = nm;
    PN_TOUCH(nvt); }
  if (PN_IS_PTR(b) && PN_TYPE(b) == PN_TVTABLE) {
    unsigned k;
    for (k = 0; ; k++) { /* potion_def_method may allocate and move the table: fetch it again */
      struct PNTable *t = (struct PNTable *)potion_fwd((PN)((struct PNVtable *)potion_fwd(b))->methods);
      if (k >= kh_end(t)) break;
      if (!kh_exist(PN, t, k)) continue;
      potion_def_method(P, PN_NIL, potion_fwd(nvt), kh_key(PN, t, k), kh_val(PN, t, k));
    }
  } else {
    const char *mn = b == PN_TRUE || b == PN_FALSE ? "Bool" : PN_IS_STR(b) ? "Str" : PN_IS_INT(b) ? "Int" : PN_IS_NUM(b) ? "Num" : NULL;
    if (mn) {
      PN c = potion_closure_new(P, (PN_F)p6_but_const, potion_sig(P, 0), 1);
      PN_CLOSURE(c)->data[0] = b;
      PN_TOUCH(c);
      potion_def_method(P, PN_NIL, potion_fwd(nvt), potion_str(P, mn), c);
    }
  }
  o = potion_object_new(P, PN_NIL, potion_fwd(nvt));
  iv = ((struct PNVtable *)potion_fwd(PN_VTABLE(PN_TYPE(a))))->ivars;
  n = PN_IS_TUPLE(iv) ? PN_TUPLE_LEN(iv) : 0;
  if (riv != PN_NIL) { /* the attributes of the role, then those of A */
    PN niv = ((struct PNVtable *)potion_fwd(PN_VTABLE(PN_TYPE(o))))->ivars;
    PN_SIZE j;
    for (j = 0; j < PN_TUPLE_LEN(niv); j++) {
      PN v = PN_NIL;
      if (ro != PN_NIL && j < PN_TUPLE_LEN(((struct PNVtable *)potion_fwd(b))->ivars)) v = ((struct PNObject *)potion_fwd(ro))->ivars[j];
      else {
        for (i = 0; i < n && PN_TUPLE_AT(iv, i) != PN_TUPLE_AT(niv, j); i++) ;
        if (i < n) v = ((struct PNObject *)potion_fwd(a))->ivars[i];
      }
      ((struct PNObject *)potion_fwd(o))->ivars[j] = v;
    }
  } else
  for (i = 0; i < n; i++) ((struct PNObject *)o)->ivars[i] = ((struct PNObject *)potion_fwd(a))->ivars[i];
  PN_TOUCH(o);
  return o;
}
/* X.isa(T), X.does(T): T is a type, its name or an enum value */
static PN p6_m_isa(Potion *P, PN cl, PN self, PN t) {
  if (PN_IS_STR(t)) return p6_isa(P, cl, self, self, t);
  return p6_is_enum(P, t) || (PN_IS_PTR(t) && PN_TYPE(t) == PN_TVTABLE) ? PN_BOOL(p6_smartmatch(P, cl, self, self, t) == PN_TRUE) : PN_FALSE;
}
/* X.defined: false for undef and a type object, else the class's own method; an object without one is defined (its
 * inherited `defined` is the lobby function defined(x), which would see no argument) */
static PN p6c_f_defined(Potion *P, PN cl, PN self, PN a);
static PN p6_isdef(Potion *P, PN cl, PN self, PN v) {
  PN m;
  if (v == PN_NIL || v == PN_P5NOARG || (PN_IS_PTR(v) && PN_TYPE(v) == PN_TVTABLE)) return PN_FALSE;
  if (PN_IS_TUPLE(v) && !PN_TUPLE_LEN(v) && ((struct PNObject *)potion_fwd(v))->uniq == P6_SLIPUNIQ) return PN_FALSE; /* Empty */
  m = potion_bind(P, v, potion_str(P, "defined"));
  if (!PN_IS_CLOSURE(m) || PN_CLOSURE(m)->method == (PN_F)p6c_f_defined) return PN_TRUE;
  return p6_invoke(P, m, v, PN_TUP0());
}
/* no multi candidate of NAME takes ARGS. FN is the merged sub: a Junction argument threads over it. OBJ, CLS: the invocant
 * and the class of a multi method, the method of the next class is tried. Else it dies as raku does */
static PN p6_nomulti(Potion *P, PN cl, PN self, PN name, PN args, PN fn, PN obj, PN cls) {
  PN m = PN_NIL;
  PN_SIZE i, k, n = 0;
  int meth = PN_IS_PTR(cls) && PN_TYPE(cls) == PN_TVTABLE;
  if (meth) { const char *d = strrchr(PN_STR_PTR(name), '.'); fn = potion_bind(P, obj, potion_str(P, d ? d + 1 : PN_STR_PTR(name))); }
  for (i = 0; PN_IS_CLOSURE(fn) && PN_IS_TUPLE(args) && i < PN_TUPLE_LEN(args); i++) {
    PN j = PN_TUPLE_AT(args, i), r;
    if (!p6_jkind(j)) continue;
    r = PN_TUP0();
    for (k = 0; k < PN_TUPLE_LEN(j); k++) {
      PN a2 = PN_TUP0(), v;
      for (n = 0; n < PN_TUPLE_LEN(args); n++) {
        v = PN_TUPLE_AT(args, n);
        if (v == PN_P5NOARG) break;
        a2 = PN_PUSH(a2, n == i ? PN_TUPLE_AT(j, k) : v);
      }
      v = p6_invoke(P, fn, meth ? obj : P->lobby, a2);
      r = PN_PUSH(r, v);
    }
    return p6_jmake(r, p6_jkind(j));
  }
  if (meth) {
    const char *dot = strrchr(PN_STR_PTR(name), '.');
    PN a2 = PN_TUP0(), r;
    for (i = 0; PN_IS_TUPLE(args) && i < PN_TUPLE_LEN(args); i++) if (PN_TUPLE_AT(args, i) != PN_P5NOARG) a2 = PN_PUSH(a2, PN_TUPLE_AT(args, i));
    r = p6_callnext(P, PN_NIL, PN_NIL, obj, cls, potion_str(P, dot ? dot + 1 : PN_STR_PTR(name)), a2);
    if (p6_next_found) return r;
  }
  m = potion_strcat(P, "Cannot resolve caller ", PN_STR_PTR(name));
  n = 0;
  m = potion_strcat(P, PN_STR_PTR(m), "(");
  for (i = 0; PN_IS_TUPLE(args) && i < PN_TUPLE_LEN(args); i++) {
    PN t;
    if (PN_TUPLE_AT(args, i) == PN_P5NOARG) continue;
    t = p6_meta(P, PN_NIL, PN_NIL, PN_TUPLE_AT(args, i), PN_STR("name"));
    if (n++) m = potion_strcat(P, PN_STR_PTR(m), ", ");
    m = potion_strcat(P, PN_STR_PTR(m), PN_STR_PTR(t));
  }
  m = potion_strcat(P, PN_STR_PTR(m), "); none of these signatures matches");
  return p6_die(P, PN_NIL, PN_NIL, m);
}
/* a plain value is a list of itself */
static PN p6_one_elems(Potion *P, PN cl, PN self) { return PN_NUM(1); }
static PN p6_one_list(Potion *P, PN cl, PN self) { return PN_PUSH(PN_TUP0(), self); }
static PN p6_one_item(Potion *P, PN cl, PN self) { return self; }
static PN p6_bool_int(Potion *P, PN cl, PN self) { return PN_NUM(self == PN_TRUE); }
/* an item of say A, B: its gist; ARR: the translator knows it is an array */
static PN p6_gistof(Potion *P, PN cl, PN self, PN v, PN arr) { return p6_gist(P, v, arr == PN_TRUE && PN_IS_TUPLE(v)); }
static PN p6_type_gist(Potion *P, PN cl, PN self) { return p6_gist(P, self, 0); }
/* p6_classname(Class, "Name"): a class declaration names its vtable (X.^name) */
static PN p6_classname(Potion *P, PN cl, PN self, PN cls, PN name) {
  if (PN_IS_PTR(cls) && PN_TYPE(cls) == PN_TVTABLE && PN_IS_STR(name)) {
    ((struct PNVtable *)cls)->name = name;
    PN_TOUCH(cls);
  }
  return cls;
}

PN p6_attr(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("attribute");
}

/* &name; &infix:<op> also passes the builtin op closure, taken when no user sub has the name */
PN p6_funcref(Potion *P, PN cl, PN self, PN a, PN dflt) {
  return PN_IS_CLOSURE(a) || dflt == PN_NIL || !PN_IS_CLOSURE(dflt) ? a : dflt;
}

PN p6_vargs(Potion *P, PN cl, PN self, PN a) {
  return a;
}

PN p6_param(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("param");
}

/* ------------------------------------------------------------------ */
/* 23. Junctions: any all none one, | & (the infix ops), the autothreading of the operators (p6_jt2) */

/* the elements of the arguments, one level of lists flattened (any(@a) is the elements of @a) */
static PN p6_jflat(Potion *P, PN args, int into_kind) {
  PN r = PN_TUP0(), x;
  PN_SIZE i, k;
  if (!PN_IS_TUPLE(args)) return PN_PUSH(r, args);
  for (i = 0; i < PN_TUPLE_LEN(args); i++) {
    x = PN_TUPLE_AT(args, i);
    if (PN_IS_TUPLE(x) && ((struct PNObject *)potion_fwd(x))->uniq != P6_PAIRUNIQ && (!p6_jkind(x) || p6_jkind(x) == into_kind)) {
      for (k = 0; k < PN_TUPLE_LEN(x); k++) r = PN_PUSH(r, PN_TUPLE_AT(x, k));
    } else r = PN_PUSH(r, x);
  }
  return r;
}
PN p6_junction(Potion *P, PN cl, PN self, PN kind, PN args) {
  const char *k = PN_STR_PTR(kind);
  int kd = !strcmp(k, "any") ? (int)P6_JANY : !strcmp(k, "all") ? (int)P6_JALL : !strcmp(k, "none") ? (int)P6_JNONE : (int)P6_JONE;
  return p6_jmake(p6_jflat(P, args, 0), kd);
}
PN p6_junc_and(Potion *P, PN cl, PN self, PN a, PN b) { /* a & b */
  PN l = PN_PUSH(PN_TUP0(), a);
  return p6_jmake(p6_jflat(P, PN_PUSH(l, b), (int)P6_JALL), (int)P6_JALL);
}
PN p6_junc_or(Potion *P, PN cl, PN self, PN a, PN b) { /* a | b */
  PN l = PN_PUSH(PN_TUP0(), a);
  return p6_jmake(p6_jflat(P, PN_PUSH(l, b), (int)P6_JANY), (int)P6_JANY);
}
PN p6_junc_xor(Potion *P, PN cl, PN self, PN a, PN b) { /* a ^ b */
  PN l = PN_PUSH(PN_TUP0(), a);
  return p6_jmake(p6_jflat(P, PN_PUSH(l, b), (int)P6_JONE), (int)P6_JONE);
}
/* do BLOCK: the value of the block */
PN p6_do(Potion *P, PN cl, PN self, PN f) {
  PN argv[2];
  if (!PN_IS_CLOSURE(f)) return f;
  argv[0] = f; argv[1] = PN_NIL;
  return potion_call(P, f, 1, argv);
}
PN p6_junc_sand(Potion *P, PN cl, PN self, PN a, PN b) {
  P6_STUB("junction & (short-circuit)");
}
/* a junction in a condition: its truth; any other value as it is */
PN p6_jb(Potion *P, PN cl, PN self, PN a) {
  if (a == PN_TRUE || a == PN_FALSE || a == PN_NIL) return a;
  if (PN_IS_INT(a)) return PN_BOOL(a != PN_ZERO);
  return p6_bool(P, cl, self, a);
}
/* A OP B with a junction on either side: the op runs on every eigenstate (the left one outermost), the result is a
 * junction of the same kind. F is the closure of the operator over two parameters; p6_jt2c collapses the result
 * (the smartmatch) */
static PN p6_jthread(Potion *P, PN a, PN b, PN f) {
  int ka = p6_jkind(a), kb = ka ? 0 : p6_jkind(b);
  if (ka || kb) {
    PN j = ka ? a : b, r = PN_TUP0();
    PN_SIZE i, n = PN_TUPLE_LEN(j);
    for (i = 0; i < n; i++) {
      PN e = PN_TUPLE_AT(j, i);
      r = PN_PUSH(r, ka ? p6_jthread(P, e, b, f) : p6_jthread(P, a, e, f));
    }
    return p6_jmake(r, ka ? ka : kb);
  }
  { PN argv[3]; argv[0] = f; argv[1] = a; argv[2] = b; return potion_call(P, f, 3, argv); }
}
PN p6_jt2(Potion *P, PN cl, PN self, PN a, PN b, PN f) { return p6_jthread(P, a, b, f); }
PN p6_jt2c(Potion *P, PN cl, PN self, PN a, PN b, PN f) {
  PN r = p6_jthread(P, a, b, f);
  return p6_jkind(r) ? (p6_jtruth(P, r) ? PN_TRUE : PN_FALSE) : r;
}
/* @list.any / .all / .none / .one, $junction.eigenstates */
static PN p6_jfrom(Potion *P, PN self, int kind) {
  PN r = PN_TUP0();
  PN_SIZE i;
  if (!PN_IS_TUPLE(self)) return p6_jmake(PN_PUSH(r, self), kind);
  for (i = 0; i < PN_TUPLE_LEN(self); i++) r = PN_PUSH(r, PN_TUPLE_AT(self, i));
  return p6_jmake(r, kind);
}
static PN p6_m_any(Potion *P, PN cl, PN self)  { return p6_jfrom(P, self, (int)P6_JANY); }
static PN p6_m_all(Potion *P, PN cl, PN self)  { return p6_jfrom(P, self, (int)P6_JALL); }
static PN p6_m_none(Potion *P, PN cl, PN self) { return p6_jfrom(P, self, (int)P6_JNONE); }
static PN p6_m_one(Potion *P, PN cl, PN self)  { return p6_jfrom(P, self, (int)P6_JONE); }
static PN p6_m_eigenstates(Potion *P, PN cl, PN self) {
  PN r = PN_TUP0();
  PN_SIZE i;
  if (!PN_IS_TUPLE(self)) return PN_PUSH(r, self);
  for (i = 0; i < PN_TUPLE_LEN(self); i++) r = PN_PUSH(r, PN_TUPLE_AT(self, i));
  return r;
}

/* ================================================================== */
/* Registration */

/* ------------------------------------------------------------------ */
/* Runtime Raku Grammar -> greg compiler.
 *
 * Grammar declarations are lowered by pvip_to_pn into triples
 * (declarator, name, Raku-regex body). This translation deliberately
 * accepts a small, explicit regex subset; unsupported assertions fail at
 * declaration time rather than silently changing the language accepted. */

typedef struct {
  char *s;
  size_t len, cap;
} p6_greg_buf;

static int p6_greg_reserve(p6_greg_buf *b, size_t extra) {
  size_t cap;
  char *s;
  if (b->len + extra + 1 <= b->cap) return 1;
  cap = b->cap ? b->cap : 64;
  while (cap < b->len + extra + 1) cap *= 2;
  s = (char *)realloc(b->s, cap);
  if (!s) return 0;
  b->s = s; b->cap = cap;
  return 1;
}

static int p6_greg_putn(p6_greg_buf *b, const char *s, size_t n) {
  if (!p6_greg_reserve(b, n)) return 0;
  memcpy(b->s + b->len, s, n);
  b->len += n; b->s[b->len] = 0;
  return 1;
}

static int p6_greg_putc(p6_greg_buf *b, char c) {
  return p6_greg_putn(b, &c, 1);
}

static int p6_greg_name(const char *s, size_t n) {
  size_t i;
  if (!n || !(isalpha((unsigned char)s[0]) || s[0] == '_')) return 0;
  for (i = 1; i < n; i++)
    if (!(isalnum((unsigned char)s[i]) || s[i] == '_' || s[i] == '-'))
      return 0;
  return 1;
}

/* every terminal is a leaf of the match tree: ( < TERMINAL > { gm_leaf(..) } ) */
static int p6_term_open(p6_greg_buf *out) { return p6_greg_putn(out, "( < ", 4); }
static int p6_term_close(p6_greg_buf *out) { return p6_greg_putn(out, " > { gm_leaf(P, yytext, yyleng); } )", 36); }
static int p6_greg_literal(p6_greg_buf *out, const char *s, size_t n) {
  size_t i;
  if (!p6_greg_putc(out, '\'')) return 0;
  for (i = 0; i < n; i++) {
    if ((s[i] == '\\' || s[i] == '\'') && !p6_greg_putc(out, '\\')) return 0;
    if (!p6_greg_putc(out, s[i])) return 0;
  }
  return p6_greg_putc(out, '\'');
}

/* `A ~ B C` (goal matching): A, then C, then the goal B. Rewritten as the sequence `A C B` on the rule text
 * before it is translated; an atom is a quoted literal, <..>, [..], (..), \x or a word, with its quantifier. */
static size_t p6_atom_end(const char *s, size_t i, size_t len) {
  size_t j = i;
  if (s[j] == '\'' || s[j] == '"') {
    char q = s[j++];
    while (j < len && s[j] != q) j += (s[j] == '\\' && j + 1 < len) ? 2 : 1;
    if (j < len) j++;
  } else if (s[j] == '<' || s[j] == '[' || s[j] == '(') {
    char open = s[j], close = open == '<' ? '>' : open == '[' ? ']' : ')';
    int depth = 0;
    for (; j < len; j++) {
      if (s[j] == '\'' ) { j++; while (j < len && s[j] != '\'') j++; continue; }
      if (s[j] == open) depth++;
      else if (s[j] == close && --depth == 0) { j++; break; }
    }
  } else if (s[j] == '\\') j += j + 1 < len ? 2 : 1;
  else if (isalnum((unsigned char)s[j]) || s[j] == '_') { while (j < len && (isalnum((unsigned char)s[j]) || s[j] == '_')) j++; }
  else j++;
  while (j < len && (s[j] == '+' || s[j] == '*' || s[j] == '?')) j++;
  return j;
}
static char *p6_goal(const char *src, size_t len) {
  size_t st[256], en[256], n = 0, i = 0, k;
  char *out;
  size_t o = 0;
  int any = 0;
  while (i < len && n < 250) {
    if (isspace((unsigned char)src[i])) { i++; continue; }
    st[n] = i; en[n] = p6_atom_end(src, i, len);
    if (en[n] == i) en[n]++;
    if (src[i] == '~' && en[n] - i == 1) any = 1;
    i = en[n]; n++;
  }
  if (!any) return NULL;
  out = (char *)malloc(len * 2 + 8);
  if (!out) return NULL;
  for (k = 0; k < n; k++) {
    size_t a = st[k], b = en[k];
    if (k > 0 && src[a] == '~' && b - a == 1 && k + 2 < n + 0 && k + 1 < n) {
      /* the previous atom was already copied: B and C follow */
      size_t bs = st[k + 1], be = en[k + 1];
      if (k + 2 < n) { size_t cs = st[k + 2], ce = en[k + 2]; out[o++] = ' '; memcpy(out + o, src + cs, ce - cs); o += ce - cs; out[o++] = ' '; memcpy(out + o, src + bs, be - bs); o += be - bs; k += 2; continue; }
    }
    if (o) out[o++] = ' ';
    memcpy(out + o, src + a, b - a); o += b - a;
  }
  out[o] = 0;
  return out;
}

static char *p6_regex_to_greg(const char *kind, const char *src, size_t len,
                              const char **why) {
  p6_greg_buf out = {0, 0, 0};
  size_t i = 0;
  int sigspace = !strcmp(kind, "rule");
  while (i < len) {
    unsigned char c = (unsigned char)src[i];
    if (isspace(c)) {
      size_t j = i + 1;
      while (j < len && isspace((unsigned char)src[j])) j++;
      if (sigspace && !p6_greg_putn(&out, " ws ", 4)) goto oom;
      i = j; continue;
    }
    if (c == '\'' || c == '"') {
      char quote = (char)c;
      size_t start = i++;
      while (i < len && src[i] != quote) {
        if (src[i] == '\\' && i + 1 < len) i += 2; else i++;
      }
      if (i == len) { *why = "unterminated quoted literal"; goto fail; }
      i++;
      if (!p6_term_open(&out) || !p6_greg_putn(&out, src + start, i - start) || !p6_term_close(&out)) goto oom;
      continue;
    }
    if (c == '<') {
      size_t end = i + 1, start;
      int nocap = 0;
      { int depth = 1;
        while (end < len) { if (src[end] == '<') depth++; else if (src[end] == '>' && --depth == 0) break; end++; } }
      if (end == len) { *why = "unterminated subrule assertion"; goto fail; }
      start = i + 1;
      if (start + 7 < end && (src[start] == '?' || src[start] == '!') && !strncmp(src + start + 1, "before", 6) && isspace((unsigned char)src[start + 7])) {
        /* <?before X> / <!before X>: a lookahead; its leaf actions are dropped with the predicate */
        char *inner = p6_regex_to_greg(kind, src + start + 8, end - start - 8, why);
        int ok;
        if (!inner) goto fail;
        ok = p6_greg_putn(&out, src[start] == '?' ? "&( " : "!( ", 3) && p6_greg_putn(&out, inner, strlen(inner)) && p6_greg_putn(&out, " )", 2);
        free(inner);
        if (!ok) goto oom;
        i = end + 1; continue;
      }
      if (start + 1 < end && (src[start] == '?' || src[start] == '!') && src[start + 1] == '[' && src[end - 1] == ']') {
        /* <?[a..z]> / <![0..9]>: a lookahead on a character class */
        char *inner = p6_regex_to_greg(kind, src + start + 1, end - start - 1, why);
        int ok;
        if (!inner) goto fail;
        ok = p6_greg_putn(&out, src[start] == '?' ? "&( " : "!( ", 3) && p6_greg_putn(&out, inner, strlen(inner)) && p6_greg_putn(&out, " )", 2);
        free(inner);
        if (!ok) goto oom;
        i = end + 1; continue;
      }
      if (start < end && src[start] == '.') { nocap = 1; start++; }
      if (start < end && src[start] == '[' && src[end - 1] == ']') {
        size_t j;
        if (!p6_term_open(&out) || !p6_greg_putc(&out, '[')) goto oom;
        for (j = start + 1; j + 1 < end; j++) {
          if (j + 2 < end && src[j] == '.' && src[j + 1] == '.') {
            if (!p6_greg_putc(&out, '-')) goto oom;
            j++;
          } else if (!p6_greg_putc(&out, src[j])) goto oom;
        }
        if (!p6_greg_putc(&out, ']') || !p6_term_close(&out)) goto oom;
      } else if (p6_greg_name(src + start, end - start)) {
        if (nocap) { /* <.rule>: its text counts, its node is not a submatch */
          if (!p6_greg_putn(&out, "( ", 2) || !p6_greg_putn(&out, src + start, end - start) || !p6_greg_putn(&out, " { gm_hide(P); } )", 18)) goto oom;
        } else if (!p6_greg_putn(&out, src + start, end - start) || !p6_greg_putc(&out, ' ')) goto oom;
      } else {
        *why = "unsupported angle assertion"; goto fail;
      }
      i = end + 1; continue;
    }
    if (c == '\\') {
      if (++i == len) { *why = "trailing backslash"; goto fail; }
      if (!p6_term_open(&out)) goto oom;
      switch (src[i]) {
      case 'd': if (!p6_greg_putn(&out, "[0-9]", 5)) goto oom; break;
      case 'w': if (!p6_greg_putn(&out, "[A-Za-z0-9_]", 12)) goto oom; break;
      case 's': if (!p6_greg_putn(&out, "[ \\t\\r\\n]", 8)) goto oom; break;
      case 'h': if (!p6_greg_putn(&out, "[ \\t]", 4)) goto oom; break;
      default: if (!p6_greg_literal(&out, src + i, 1)) goto oom; break;
      }
      if (!p6_term_close(&out)) goto oom;
      i++; continue;
    }
    if (c == '[') c = '(';
    else if (c == ']') c = ')';
    if (c == '|' && i + 1 < len && src[i + 1] == '|') i++;
    if (c == '.') {
      if (!p6_term_open(&out) || !p6_greg_putc(&out, '.') || !p6_term_close(&out)) goto oom;
      i++; continue;
    }
    if (strchr("()*+?|", c)) {
      if (!p6_greg_putc(&out, (char)c)) goto oom;
      i++; continue;
    }
    if (c == '^' || c == '$') { i++; continue; }
    if (c == ':' && (i + 1 == len || src[i + 1] != ':')) { i++; continue; } /* a ratchet marker: matching is already without backtracking into tokens */
    if (c == ':' || c == '~' || c == '{' || c == '}') {
      *why = "unsupported regex assertion or interpolation"; goto fail;
    }
    {
      size_t start = i++;
      while (i < len && !isspace((unsigned char)src[i]) &&
             !strchr("'\"<>\\[]()*+?|.^$:~{}", src[i])) i++;
      if (!p6_term_open(&out) || !p6_greg_literal(&out, src + start, i - start) || !p6_term_close(&out)) goto oom;
    }
  }
  if (!out.s) {
    out.s = strdup("");
    if (!out.s) goto oom;
  }
  return out.s;
oom:
  *why = "out of memory";
fail:
  free(out.s);
  return NULL;
}

PN p6_grammar(Potion *P, PN cl, PN self, PN name, PN rules) {
  static const char header[] =
    "%{\n#include \"p2.h\"\n#include \"internal.h\"\n"
    "#define YYSTYPE PN\n#define YY_XTYPE Potion *\n#define YY_XVAR P\n"
    "#define YY_INPUT(buf, result, max) { Potion *P = G->data; \\\n"
    "  if (P->yypos < PN_STR_LEN(P->input)) { \\\n"
    "    result = max; \\\n"
    "    if (P->yypos + max > PN_STR_LEN(P->input)) result = PN_STR_LEN(P->input) - P->yypos; \\\n"
    "    PN_MEMCPY_N(buf, PN_STR_PTR(P->input) + P->yypos, char, result); \\\n"
    "    if (result < max) ((char *)buf)[result] = 0; \\\n"
    "    P->yypos += max; \\\n"
    "  } else result = 0; }\n"
    "#define YY_NAME(N) p6_user_##N\n"
    "/* the match tree: leaves (strings) and finished rules (tables) pile up on gm_items; a rule\n"
    " * takes everything since its gm_begin as its children. \"$text\" is the matched text, a child\n"
    " * is stored under its rule name (a tuple when the rule matched several times). */\n"
    "static PN gm_items; static long gm_marks[128], gm_starts[128], gm_pos; static int gm_depth, gm_rooted;\n"
    "static void gm_reset(Potion *P) { if (!gm_rooted) { potion_gc_root(P, &gm_items); gm_rooted = 1; } gm_items = PN_TUP0(); gm_depth = 0; gm_pos = 0; }\n"
    "static void gm_begin(Potion *P) { if (gm_depth < 128) { gm_marks[gm_depth] = PN_TUPLE_LEN(gm_items); gm_starts[gm_depth] = gm_pos; } gm_depth++; }\n"
    "static void gm_leaf(Potion *P, const char *t, int n) { gm_items = PN_PUSH(gm_items, PN_STRN(t, n)); gm_pos += n; }\n"
    "static void gm_end(Potion *P, const char *name) {\n"
    "  long mark, n, i, len = 0, o = 0; PN node, rest = PN_TUP0(); char *buf;\n"
    "  gm_depth--; mark = gm_depth < 128 ? gm_marks[gm_depth] : 0; n = PN_TUPLE_LEN(gm_items);\n"
    "  node = potion_table_empty(P); PN key = PN_STR(\"$text\");\n"
    "  for (i = mark; i < n; i++) { PN it = PN_TUPLE_AT(gm_items, i);\n"
    "    len += PN_IS_STR(it) ? PN_STR_LEN(it) : PN_STR_LEN(potion_table_at(P, PN_NIL, it, key)); }\n"
    "  buf = malloc(len + 1);\n"
    "  for (i = mark; i < n; i++) { PN it = PN_TUPLE_AT(gm_items, i), t;\n"
    "    if (PN_IS_STR(it)) t = it; else { t = potion_table_at(P, PN_NIL, it, key);\n"
    "      PN cn = potion_table_at(P, PN_NIL, it, PN_STR(\"$name\"));\n"
    "      if (strcmp(PN_STR_PTR(cn), \"ws\") && potion_table_at(P, PN_NIL, it, PN_STR(\"$hidden\")) == PN_NIL) { PN old = potion_table_at(P, PN_NIL, node, cn);\n"
    "        if (old == PN_NIL) potion_table_put(P, PN_NIL, node, cn, it);\n"
    "        else if (PN_IS_TUPLE(old)) potion_table_put(P, PN_NIL, node, cn, PN_PUSH(old, it));\n"
    "        else potion_table_put(P, PN_NIL, node, cn, PN_PUSH(PN_PUSH(PN_TUP0(), old), it)); } }\n"
    "    memcpy(buf + o, PN_STR_PTR(t), PN_STR_LEN(t)); o += PN_STR_LEN(t); }\n"
    "  potion_table_put(P, PN_NIL, node, key, PN_STRN(buf, o)); free(buf);\n"
    "  potion_table_put(P, PN_NIL, node, PN_STR(\"$name\"), PN_STR(name));\n"
    "  potion_table_put(P, PN_NIL, node, PN_STR(\"$from\"), PN_NUM(gm_depth < 128 ? gm_starts[gm_depth] : 0)); potion_table_put(P, PN_NIL, node, PN_STR(\"$to\"), PN_NUM(gm_pos));\n"
    "  for (i = 0; i < mark; i++) rest = PN_PUSH(rest, PN_TUPLE_AT(gm_items, i));\n"
    "  gm_items = PN_PUSH(rest, node);\n"
    "}\n"
    "static void gm_hide(Potion *P) { long n = PN_TUPLE_LEN(gm_items); if (n && !PN_IS_STR(PN_TUPLE_AT(gm_items, n - 1))) potion_table_put(P, PN_NIL, PN_TUPLE_AT(gm_items, n - 1), PN_STR(\"$hidden\"), PN_TRUE); }\n"
    "static PN gm_result(Potion *P) { long n = PN_TUPLE_LEN(gm_items); return n ? PN_TUPLE_AT(gm_items, n - 1) : PN_TRUE; }\n"
    "%}\n"
    "start = { gm_reset(P); } TOP end-of-file { $$ = P->source = gm_result(P); } | !. substart\n"
    "substart = { gm_reset(P); } TOP { $$ = P->source = gm_result(P); }\n";
  static const char footer[] =
    "end-of-file = !.\n%%\n"
    "PN p6_grammar_parse(Potion *P, PN code, char *filename) {\n"
    "  GREG *G = p6_user_parse_new(P); int oldpos = P->yypos; PN oldin = P->input, oldsrc = P->source, out;\n"
    "  P->yypos = 0; P->input = code; P->source = PN_NIL;\n"
    "  out = (filename && filename[0] == 1 ? p6_user_parse_from(G, yy_substart) : p6_user_parse(G)) ? P->source : PN_FALSE; p6_user_parse_free(G);\n"
    "  P->source = oldsrc; P->yypos = oldpos; P->input = oldin; return out;\n}\n";
  PN out;
  int has_top = 0, has_ws = 0, uses_ws = 0, nsyms = 0;
  char *symbase[64], *symname[64], *base_for_node = NULL;
  long i;
  (void)cl; (void)self;
  if (!PN_IS_STR(name) || !PN_IS_TUPLE(rules))
    return potion_type_error_want(P, "grammar", rules, "String name and Tuple rules");
  out = potion_byte_str(P, (char *)header);
  for (i = 0; i < (long)PN_TUPLE_LEN(rules); i++) {
    PN triple = PN_TUPLE_AT(rules, i);
    PN kind, rule_name, body;
    char *kcopy, *ncopy, *bcopy, *translated;
    const char *why = NULL;
    if (!PN_IS_TUPLE(triple) || PN_TUPLE_LEN(triple) != 3)
      return potion_type_error_want(P, "rule", triple, "(kind,name,body)");
    kind = PN_TUPLE_AT(triple, 0);
    rule_name = PN_TUPLE_AT(triple, 1);
    body = PN_TUPLE_AT(triple, 2);
    if (!PN_IS_STR(kind) || !PN_IS_STR(rule_name) || !PN_IS_STR(body))
      return potion_type_error_want(P, "rule", triple, "String rule fields");
    kcopy = strndup(PN_STR_PTR(kind), PN_STR_LEN(kind));
    ncopy = strndup(PN_STR_PTR(rule_name), PN_STR_LEN(rule_name));
    bcopy = strndup(PN_STR_PTR(body), PN_STR_LEN(body));
    if (!kcopy || !ncopy || !bcopy) potion_allocation_error();
    if (strcmp(kcopy, "token") && strcmp(kcopy, "rule") && strcmp(kcopy, "regex") && strcmp(kcopy, "proto")) {
      free(kcopy); free(ncopy); free(bcopy);
      return potion_error(P, potion_str(P, "Unknown grammar rule declarator"), 0, 0, PN_NIL);
    }
    if (!strcmp(kcopy, "proto")) { free(kcopy); free(ncopy); free(bcopy); continue; }
    { /* op:sym<+> is the alternative `op_sym_N` of the rule op */
      char *sym = strstr(ncopy, ":sym<");
      if (sym) {
        char alt[200];
        snprintf(alt, sizeof alt, "%.*s_sym_%d", (int)(sym - ncopy), ncopy, nsyms);
        symbase[nsyms] = strndup(ncopy, sym - ncopy);
        symname[nsyms++] = strdup(alt);
        base_for_node = symbase[nsyms - 1];
        free(ncopy); ncopy = strdup(alt);
      } else base_for_node = NULL;
    }
    if (!p6_greg_name(ncopy, strlen(ncopy))) {
      PN err = potion_error(P, potion_str_format(P, "Invalid grammar rule name: %s", ncopy), 0, 0, PN_NIL);
      free(kcopy); free(ncopy); free(bcopy); return err;
    }
    { char *g = p6_goal(bcopy, strlen(bcopy)); /* A ~ B C */
      translated = p6_regex_to_greg(kcopy, g ? g : bcopy, strlen(g ? g : bcopy), &why);
      free(g); }
    free(bcopy);
    if (!translated) {
      PN err = potion_error(P, potion_str_format(P, "Unsupported grammar rule %s: %s", ncopy, why), 0, 0, PN_NIL);
      free(kcopy); free(ncopy); return err;
    }
    if (!strcmp(ncopy, "TOP")) has_top = 1;
    if (!strcmp(ncopy, "ws")) has_ws = 1;
    if (!strcmp(kcopy, "rule")) uses_ws = 1;
    pn_printf(P, out, "%s = { gm_begin(P); } %s { gm_end(P, \"%s\"); }\n", ncopy, translated, base_for_node ? base_for_node : ncopy);
    free(kcopy); free(ncopy); free(translated);
  }
  { /* the alternatives of every proto rule: base = base_sym_0 | base_sym_1 ... */
    int a, b;
    for (a = 0; a < nsyms; a++) {
      int first = 1;
      for (b = 0; b < a; b++) if (!strcmp(symbase[a], symbase[b])) first = 0;
      if (!first) continue;
      pn_printf(P, out, "%s = ", symbase[a]);
      for (b = 0, first = 1; b < nsyms; b++)
        if (!strcmp(symbase[a], symbase[b])) { pn_printf(P, out, "%s%s", first ? "" : " | ", symname[b]); first = 0; }
      pn_printf(P, out, "\n");
      if (!strcmp(symbase[a], "TOP")) has_top = 1;
    }
    for (a = 0; a < nsyms; a++) { free(symbase[a]); free(symname[a]); }
  }
  if (!has_top)
    return potion_error(P, potion_str(P, "A grammar requires token, rule, or regex TOP"), 0, 0, PN_NIL);
  if (uses_ws && !has_ws) pn_printf(P, out, "ws = [ \\t\\r\\n]*\n");
  pn_printf(P, out, "%s", footer);
  return potion_syntax_compile(P, name, PN_STR_B(out));
}

DLLEXPORT
void Potion_Init_libp6(Potion *P) {
  /* Grammar is another name of Syntax: potion_define_global would rename the vtable (and leave its name an
   * unrooted young string behind, which crashed the next major gc of big programs) */
  { PN syn = potion_send(P->lobby, PN_STR("Syntax")); potion_send(P->lobby, PN_def, PN_STR("Grammar"), syn); }
  P6_METHOD(p6_grammar,  "name=S,rules=u");
  p6_native_init(P);
  /* 1. Constants */
  P6_METHOD(p6_pi,       0);
  P6_METHOD(p6_e,        0);
  P6_METHOD(p6_rand,     0);
  P6_METHOD(p6_now,      0);
  P6_METHOD(p6_time,     0);
  P6_METHOD(p6_stub,     0);

  /* 2. Special variables */
  P6_METHOD(p6_stdout,   0);
  P6_METHOD(p6_stderr,   0);
  P6_METHOD(p6_argv,     0);
  P6_METHOD(p6_inc,      0);
  P6_METHOD(p6_env,      0);
  P6_METHOD(p6_tmpdir,   0);
  P6_METHOD(p6_vm,       0);
  P6_METHOD(p6_os,       0);
  P6_METHOD(p6_pid,      0);
  P6_METHOD(p6_distro,   0);
  potion_method(PN_VTABLE(PN_TNUMBER), "exitcode", p6_int_exitcode, 0);
  P6_METHOD(p6_subadv, "obj=o,key=o,adv=o");
  potion_method(P->lobby, "p6_optagg", p6_optagg, "v=o,h=o");
  potion_method(P->lobby, "p6_opargs", p6_opargs, "|a=o,b=o");
  potion_gc_root(P, &p6_dynstk);
  p6_dynstk = PN_TUP0();
  potion_method(P->lobby, "p6_dynmark", p6_dynmark, "names=o");
  potion_method(P->lobby, "p6_asgop", p6_asgop, "f=o");
  potion_method(P->lobby, "p6_hkeep", p6_hkeep, "f=o,v=o,r=o");
  potion_method(P->lobby, "p6_which", p6_which, "v=o");
  potion_method(P->lobby, "p6_hashasg", p6_hashasg, "v=o");
  potion_method(P->lobby, "p6_hymap", p6_hymap, "l=o,f=o,nodal=o");
  potion_method(P->lobby, "p6_old", p6_old, "v=o,n=o");
  { PN vt[2] = { PN_VTABLE(PN_TTUPLE), PN_VTABLE(PN_TTABLE) };
    int k;
    for (k = 0; k < 2; k++) { potion_method(vt[k], "deepmap", p6_deepmap, "f=o"); potion_method(vt[k], "nodemap", p6_nodemap, "f=o"); } }
  potion_method(P->lobby, "p6_ouragg", p6_ouragg, "v=o,h=o");
  potion_method(P->lobby, "p6_dynb", p6_dynb, "name=o,v=o");
  potion_method(P->lobby, "p6_outfn", p6_outfn, "how=o,items=o");
  potion_method(P->lobby, "p6_outm", p6_outm, "how=o,v=o");
  potion_method(P->lobby, "p6_dynpop", p6_dynpop, "depth=o,v=o");
  potion_method(P->lobby, "p6_advv", p6_advv, "n=o,v=o");
  potion_method(P->lobby, "p6_multi_at", p6_multi_at, "obj=o,dims=o,adv=o,key=o");
  potion_method(P->lobby, "p6_multi_put", p6_multi_put, "obj=o,dims=o,key=o,val=o");
  potion_method(P->lobby, "shell", p6_shell, "cmd=o");
  P6_METHOD(p6_cwd,      0);
  P6_METHOD(p6_perlver,  0);
  P6_METHOD(p6_osver,    0);
  P6_METHOD(p6_exename,  0);
  P6_METHOD(p6_program_name, 0);
  P6_METHOD(p6_routine,  0);
  P6_METHOD(p6_package,  0);
  P6_METHOD(p6_class,    0);
  P6_METHOD(p6_module,   0);
  P6_METHOD(p6_match,    0);
  P6_METHOD(p6_exception,0);

  /* 3. String ops */
  P6_METHOD(p6_streq,     "a=o,b=o");
  P6_METHOD(p6_strne,     "a=o,b=o");
  P6_METHOD(p6_strlt,     "a=o,b=o");
  P6_METHOD(p6_cmp,       "a=o,b=o");
  P6_METHOD(p6_strle,     "a=o,b=o");
  P6_METHOD(p6_strgt,     "a=o,b=o");
  P6_METHOD(p6_strge,     "a=o,b=o");
  P6_METHOD(p6_concat,    "a=o,b=o");
  P6_METHOD(p6_stringify, "a=o");
  P6_METHOD(p6_repeat,    "a=o,b=o");

  /* 4. Logical / boolean */
  P6_METHOD(p6_dor,       "a=o,b=o");
  P6_METHOD(p6_xor,       "a=o,b=o");
  P6_METHOD(p6_with,      "a=o,b=o");
  P6_METHOD(p6_with_list, "a=o");
  P6_METHOD(p6_without_list, "a=o");
  P6_METHOD(p6_without,   "a=o,b=o");
  P6_METHOD(p6_andthen,   "a=o,b=o");
  P6_METHOD(p6_bool,      "a=o");
  P6_METHOD(p6_so,        "a=o");

  /* 5. Numeric */
  P6_METHOD(p6_intdiv,    "a=o,b=o");
  P6_METHOD(p6_gcd,       "a=o,b=o");
  P6_METHOD(p6_lcm,       "a=o,b=o");
  P6_METHOD(p6_divisible, "a=o,b=o");
  P6_METHOD(p6_not_divisible, "a=o,b=o");

  /* 6. Identity / comparison */
  P6_METHOD(p6_val_eq,    "a=o,b=o");
  P6_METHOD(p6_ref_eq,    "a=o,b=o");
  P6_METHOD(p6_eqv,       "a=o,b=o");
  P6_METHOD(p6_leg,       "a=o,b=o");
  P6_METHOD(p6_smartmatch,"a=o,b=o");
  P6_METHOD(p6_not_smartmatch, "a=o,b=o");

  /* 7. Bitwise */
  P6_METHOD(p6_bwor,      "a=o,b=o");
  P6_METHOD(p6_bwand,     "a=o,b=o");
  P6_METHOD(p6_bwnot,     "a=o");
  P6_METHOD(p6_shl,       "a=o,b=o");
  P6_METHOD(p6_shr,       "a=o,b=o");
  P6_METHOD(p6_strand,    "a=o,b=o");
  P6_METHOD(p6_stror,     "a=o,b=o");
  P6_METHOD(p6_strxor,    "a=o,b=o");
  P6_METHOD(p6_bwxor,     "a=o,b=o");

  /* 8. List / range */
  P6_METHOD(p6_range,     "a=o,b=o");
  P6_METHOD(p6_range_x,   "a=o,b=o,f=o");
  P6_METHOD(p6_capture,   "n=o");
  P6_METHOD(p6_splicem,   "a=o,args=o");
  P6_METHOD(p6_cross,     "a=o,b=o");
  P6_METHOD(p6_reduce,    "a=o,b=o");
  P6_METHOD(p6_chain,     "a=o,b=o");
  P6_METHOD(p6_seq,       "a=o,b=o|inf=o,excl=o");
  P6_METHOD(p6_minmax,    "a=o,b=o");
  P6_METHOD(p6_zip,       "a=o,b=o");
  P6_METHOD(p6_upto,      "a=o");
  P6_METHOD(p6_for_range, "a=o,b=o");
  P6_METHOD(p6_for_upto,  "a=o");
  P6_METHOD(p6_flatten,   "a=o");
  P6_METHOD(p6_slip,      "a=o");
  P6_METHOD(p6_elems,     "a=o");
  P6_METHOD(p6_chr,       "a=o");

  /* 9. Context / deref */
  P6_METHOD(p6_scalar_deref, "a=o");
  P6_METHOD(p6_array_deref,  "a=o");
  P6_METHOD(p6_ctx_scalar,   "a=o");
  P6_METHOD(p6_ctx_array,    "a=o");
  P6_METHOD(p6_ctx_hash,     "a=o");

  /* 10. Conditional */
  P6_METHOD(p6_conditional, "a=o,b=o,c=o");

  /* 11. Pair / indexing */
  P6_METHOD(p6_pair,    "a=o,b=o");
  /* @a.elems: the number of elements */
  potion_method(PN_VTABLE(PN_TTUPLE), "elems", p6_list_elems, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "end", p6_list_end, 0);
  P6_METHOD(p6_whatever, 0);
  p6_gath = PN_TUP0();
  potion_gc_root(P, &p6_gath);
  potion_method(P->lobby, "gather", p6_gather, "block=o");
  potion_method(P->lobby, "take", p6_take, "v=o|b=o,c=o,d=o");
  { PNType tt[] = { PN_TSTRING, PN_TINTEGER, PN_TDOUBLE, PN_TNUMBER, PN_TTUPLE, PN_TTABLE, PN_TOBJECT };
    int ti;
    for (ti = 0; ti < (int)(sizeof tt / sizeof tt[0]); ti++) potion_method(PN_VTABLE(tt[ti]), "take", p6_take_m, 0);
  }
  P6_METHOD(p6_notandthen, "a=o,th=o");
  P6_METHOD(p6_ff, "id=o,op=o,a=o,b=o");
  p6_rw_tab = potion_table_empty(P); potion_gc_root(P, &p6_rw_tab);
  P6_METHOD(p6_rwattr, "cls=o,name=o");
  P6_METHOD(p6_setattr, "obj=o,name=o,v=o");
  P6_METHOD(p6_rest, "l=o,i=o");
  P6_METHOD(p6_resthash, "l=o,i=o");
  P6_METHOD(p6_dynmeth, "obj=o,name=o,args=o");
  P6_METHOD(p6_zkeep, "a=o,r=o");
  P6_METHOD(p6_radix, "base=o,v=o");
  P6_METHOD(p6_atpos,   "a=o,b=o");
  P6_METHOD(p6_lazyidx, "a=o,b=o");
  P6_METHOD(p6_smtopic, "a=o,b=o");
  P6_METHOD(p6_index,   "a=o,b=o");
  P6_METHOD(p6_atkey,   "a=o,b=o");
  P6_METHOD(p6_hash,    "args=u");
  P6_METHOD(p6_tohash,  "list=o");
  potion_method(P->lobby, "p6_given", p6_given, "v=o");
  potion_method(P->lobby, "p6_passed", p6_passed, "v=o");
  potion_method(P->lobby, "p6_isarg", p6_isarg, "v=o,type=o");
  potion_method(P->lobby, "p6_slot", p6_slot, "v=o");
  p6_undef_mark = PN_PUSH(PN_TUP0(), PN_STR("undef"));
  potion_gc_root(P, &p6_undef_mark);
  potion_method(P->lobby, "p6_safecall", p6_safecall, "obj=o,name=o,args=o");
  potion_method(P->lobby, "p6_named", p6_named, "mode=o,a=o,b=o,c=o");
  potion_method(P->lobby, "p6_slurpy", p6_slurpy, "kind=o,slots=o");
  potion_method(P->lobby, "p6_putpos", p6_putpos, "obj=o,idx=o,val=o");
  potion_method(P->lobby, "p6_listfn", p6_listfn, "name=o,items=o");
  potion_method(P->lobby, "p6_metaop", p6_metaop, "kind=o,op=o,fn=o,a=o,b=o");
  potion_method(P->lobby, "p6_reduce_fn", p6_reduce_fn, "fn=o,list=o,tri=o,name=o");
  potion_method(P->lobby, "p6_for_wb", p6_for_wb, "a=o,i=o,n=o,m=o,v=o,w=o");
  potion_method(P->lobby, "p6_xxt", p6_xxt, "f=o,n=o");
  potion_method(P->lobby, "p6_item1", p6_item1, "v=o");
  potion_method(P->lobby, "p6_part", p6_part, "l=o,i=o,n=o");
  potion_method(P->lobby, "p6_zipl", p6_zipl, "l=o");
  potion_method(P->lobby, "p6_crossl", p6_crossl, "l=o");
  potion_method(P->lobby, "p6_stubmsg", p6_stubmsg, "k=o,m=o");
  potion_method(P->lobby, "p6_isa", p6_isa, "v=o,type=o");
  potion_method(P->lobby, "p6_what", p6_what, "v=o");
  potion_method(P->lobby, "p6_retbox", p6_retbox, "v=o");
  potion_method(P->lobby, "p6_jbox", p6_jbox, "n=o");
  potion_method(P->lobby, "p6_isjmp", p6_isjmp, "v=o,n=o");
  potion_method(P->lobby, "eager", p6_ident1, "v=o"); /* there are no lazy lists */
  potion_method(P->lobby, "lazy", p6_ident1, "v=o");
  potion_method(P->lobby, "hyper", p6_ident1, "v=o");
  potion_method(P->lobby, "race", p6_ident1, "v=o");
  potion_method(P->lobby, "p6_isret", p6_isret, "v=o");
  potion_method(P->lobby, "p6_retval", p6_retval, "v=o");
  P6_METHOD(p6_matchstr, "a=o");
  potion_method(P->lobby, "make", p6_make, "x=o");
  potion_method(P->lobby, "slurp", p6_slurp, "path=o");
  potion_method(P->lobby, "spurt", p6_spurt, "path=o,text=o");
  potion_method(P->lobby, "unlink", p6_unlink, "path=o");
  p6_distro_vt = potion_class(P, 0, 0, PN_PUSH(PN_TUP(PN_STR("name")), PN_STR("is-win")));
  potion_gc_root(P, &p6_distro_vt);
  potion_method(p6_distro_vt, "name", p6_distro_name, 0);
  potion_method(p6_distro_vt, "is-win", p6_distro_iswin, 0);
  P6_METHOD(p6_executable, 0);
  p6_iopath_vt = potion_class(P, 0, 0, PN_TUP(PN_STR("path")));
  potion_gc_root(P, &p6_iopath_vt); /* right after its creation: the next allocation may move it */
  potion_method(PN_VTABLE(PN_TSTRING), "IO", p6_str_io, 0);
  potion_method(PN_VTABLE(PN_TSTRING), "message", p6_str_message, 0);
  potion_method(P->lobby, "open", p6_open, "path=o|m1=o,m2=o,m3=o");
  potion_method(P->lobby, "p6_program", p6_program, 0);
  { static struct { const char *n; PN_F f; char *sig; } io[] = {
      { "string", (PN_F)p6_io_string, 0 }, { "Str", (PN_F)p6_io_string, 0 }, { "path", (PN_F)p6_io_string, 0 }, { "gist", (PN_F)p6_io_gist, 0 },
      { "IO", (PN_F)p6_io_self, 0 }, { "parent", (PN_F)p6_io_parent, "|levels=o" }, { "add", (PN_F)p6_io_add, "name=o" },
      { "child", (PN_F)p6_io_add, "name=o" }, { "sibling", (PN_F)p6_io_sibling, "name=o" },
      { "basename", (PN_F)p6_io_basename, 0 }, { "extension", (PN_F)p6_io_extension, "|a=o,b=o,c=o" },
      { "e", (PN_F)p6_io_e, 0 }, { "f", (PN_F)p6_io_f, 0 }, { "d", (PN_F)p6_io_d, 0 }, { "l", (PN_F)p6_io_l, 0 },
      { "s", (PN_F)p6_io_s, 0 }, { "r", (PN_F)p6_io_r, 0 }, { "w", (PN_F)p6_io_w, 0 }, { "x", (PN_F)p6_io_x, 0 },
      { "absolute", (PN_F)p6_io_absolute, 0 }, { "slurp", (PN_F)p6_io_slurp, 0 }, { "spurt", (PN_F)p6_io_spurt, "text=o" },
      { "lines", (PN_F)p6_io_lines, "|limit=o" }, { "unlink", (PN_F)p6_io_unlink, 0 },
      { "open", (PN_F)p6_io_open, "|m1=o,m2=o,m3=o" } };
    PN fvt = PN_VTABLE(PN_TFILE);
    int i;
    for (i = 0; i < (int)(sizeof io / sizeof io[0]); i++) potion_method(p6_iopath_vt, io[i].n, io[i].f, io[i].sig);
    potion_method(fvt, "get", p6_fh_get, 0);
    potion_method(fvt, "lines", p6_fh_lines, "|limit=o");
    potion_method(fvt, "slurp", p6_fh_slurp, 0);
    potion_method(fvt, "eof", p6_fh_eof, 0);
    potion_method(fvt, "close", p6_fh_close, 0);
    potion_method(fvt, "print", p6_fh_print, "s=o");
    potion_method(fvt, "say", p6_fh_say, "s=o");
    potion_method(fvt, "put", p6_fh_say, "s=o");
  }
  { /* $x.defined: the lobby function defined(x) would see no argument (false); undef (nil) is the only undefined value.
     * Not on objects and closures: a bare call defined(x) inside a method or block is a message to that self */
    static const PN_SIZE dt[] = { PN_TNUMBER, PN_TBOOLEAN, PN_TDOUBLE, PN_TINTEGER, PN_TSTRING, PN_TTUPLE,
                                  PN_TFILE, PN_TTABLE, PN_TBIGINT };
    int i;
    for (i = 0; i < (int)(sizeof dt / sizeof dt[0]); i++) potion_method(PN_VTABLE(dt[i]), "defined", p6_m_defined, 0);
    potion_method(PN_VTABLE(PN_TNIL), "defined", p6_m_undefined, 0);
    potion_method(p6_iopath_vt, "defined", p6_m_defined, 0);
  }
  potion_method(PN_VTABLE(PN_TTUPLE), "Str", p6_conv_str, 0);
  { PN vts[4] = { PN_VTABLE(PN_TSTRING), PN_VTABLE(PN_TNUMBER), PN_VTABLE(PN_TINTEGER), PN_VTABLE(PN_TDOUBLE) }; int i;
    for (i = 0; i < 4; i++) {
      potion_method(vts[i], "Str", p6_conv_str, 0);
      potion_method(vts[i], "Numeric", p6_conv_num, 0);
      potion_method(vts[i], "Num", p6_conv_num, 0);
      potion_method(vts[i], "Int", p6_conv_int, 0);
    } }
  potion_method(PN_VTABLE(PN_TTUPLE), "map", p6_list_map, "block=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "flatmap", p6_list_flatmap, "block=o");
  potion_method(P->lobby, "p6_empty", p6_empty, "a=o");
  potion_method(P->lobby, "slip", p6_slip_fn, "a=o|b=o,c=o,d=o,e=o,f=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "grep", p6_list_grep, "block=o|flag=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "first", p6_list_first, "|block=o,f1=o,f2=o");
  potion_method(P->lobby, "map", p6_map_fn, "block=o,list=o");
  potion_method(P->lobby, "grep", p6_grep_fn, "block=o,list=o|flag=o");
  potion_method(P->lobby, "p6_last", p6_last, "a=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "sum", p6_list_sum, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "key", p6_pair_key, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "any", p6_m_any, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "all", p6_m_all, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "none", p6_m_none, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "one", p6_m_one, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "eigenstates", p6_m_eigenstates, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "value", p6_pair_value, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "pick", p6_list_pick, "n=o");
  potion_method(PN_VTABLE(PN_TVTABLE), "new", p6_class_new, "|a=o,b=o,c=o,d=o,e=o,f=o,g=o,h=o");
  potion_method(PN_VTABLE(PN_TVTABLE), "bless", p6_class_new, "|a=o,b=o,c=o,d=o,e=o,f=o,g=o,h=o");
  potion_method(PN_VTABLE(PN_TOBJECT), "bless", p6_class_new, "|a=o,b=o,c=o,d=o,e=o,f=o,g=o,h=o");
  potion_method(PN_VTABLE(PN_TOBJECT), "new", p6_class_new, "|a=o,b=o,c=o,d=o,e=o,f=o,g=o,h=o");
  potion_method(PN_VTABLE(PN_TVTABLE), "say", p6_gist_say, 0);
  potion_method(PN_VTABLE(PN_TOBJECT), "Bool", p6_obj_bool, 0);
  potion_method(PN_VTABLE(PN_TOBJECT), "say", p6_gist_say, 0);
  potion_method(PN_VTABLE(PN_TOBJECT), "gist", p6_gist_m, 0);
  potion_method(PN_VTABLE(PN_TOBJECT), "raku", p6_raku_m, 0);
  potion_method(PN_VTABLE(PN_TOBJECT), "perl", p6_raku_m, 0);
  potion_method(PN_VTABLE(PN_TOBJECT), "string", p6_obj_str, 0);
  potion_method(PN_VTABLE(PN_TOBJECT), "Str", p6_obj_str, 0);
  potion_method(PN_VTABLE(PN_TVTABLE), "gist", p6_type_gist, 0);
  potion_method(P->lobby, "p6_nomulti", p6_nomulti, "name=o,args=o,fn=o,obj=o,cls=o");
  potion_method(P->lobby, "p6_callv0", p6_callv0, "fn=o,topic=o");
  potion_method(P->lobby, "p6_callspread", p6_callspread, "fn=o,v=o");
  potion_method(P->lobby, "p6_isdef", p6_isdef, "a=o");
  potion_method(P->lobby, "p6_gistof", p6_gistof, "a=o,arr=o");
  potion_method(P->lobby, "isa", p6_m_isa, "type=o");
  potion_method(P->lobby, "does", p6_m_isa, "type=o");
  potion_method(PN_VTABLE(PN_TNIL), "string", p6_nil_string, 0);
  potion_method(PN_VTABLE(PN_TNIL), "say", p6_nil_say, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "say", p6_gist_say, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "say", p6_gist_say, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "gist", p6_gist_m, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "gist", p6_gist_m, 0);
  potion_method(PN_VTABLE(PN_TNIL), "gist", p6_gist_m, 0);
  { static const PNType gt[] = { PN_TNUMBER, PN_TDOUBLE, PN_TBIGINT, PN_TSTRING, PN_TBOOLEAN };
    int k;
    for (k = 0; k < 5; k++) {
      potion_method(PN_VTABLE(gt[k]), "gist", p6_gist_m, 0);
      potion_method(PN_VTABLE(gt[k]), "elems", p6_one_elems, 0);
      potion_method(PN_VTABLE(gt[k]), "list", p6_one_list, 0);
      potion_method(PN_VTABLE(gt[k]), "item", p6_one_item, 0);
    }
    potion_method(PN_VTABLE(PN_TBOOLEAN), "Str", p6_gist_m, 0);
    potion_method(PN_VTABLE(PN_TBOOLEAN), "Int", p6_bool_int, 0);
    potion_method(PN_VTABLE(PN_TBOOLEAN), "Num", p6_bool_int, 0);
    potion_method(PN_VTABLE(PN_TBOOLEAN), "Numeric", p6_bool_int, 0); }
  potion_method(P->lobby, "p6_say_arr", p6_say_arr, "v=o");
  potion_method(P->lobby, "p6_raku_arr", p6_raku_arr, "v=o");
  potion_method(P->lobby, "p6_xx", p6_xx, "v=o,n=o");
  potion_method(PN_VTABLE(PN_TNUMBER), "base", p6_base, "b=o");
  potion_method(PN_VTABLE(PN_TDOUBLE), "base", p6_base, "b=o");
  { static const PN_SIZE ft[] = { PN_TNUMBER, PN_TDOUBLE, PN_TSTRING, PN_TTUPLE, PN_TBIGINT, PN_TBOOLEAN };
    int i;
    for (i = 0; i < (int)(sizeof ft / sizeof ft[0]); i++) potion_method(PN_VTABLE(ft[i]), "fmt", p6_fmt, "|fmt=o,sep=o");
    for (i = 0; i < (int)(sizeof ft / sizeof ft[0]); i++)
      if (ft[i] != PN_TTUPLE) potion_method(PN_VTABLE(ft[i]), "Bool", p6_bool_m, 0);
    potion_method(PN_VTABLE(PN_TNIL), "Bool", p6_bool_m, 0); }
  { static const PN_SIZE rt[] = { PN_TNIL, PN_TNUMBER, PN_TBOOLEAN, PN_TDOUBLE, PN_TSTRING, PN_TTUPLE, PN_TTABLE, PN_TBIGINT,
                                  PN_TVTABLE };
    int i;
    for (i = 0; i < (int)(sizeof rt / sizeof rt[0]); i++) {
      potion_method(PN_VTABLE(rt[i]), "raku", p6_raku_m, 0);
      potion_method(PN_VTABLE(rt[i]), "so", p6_so_m, 0);
      potion_method(PN_VTABLE(rt[i]), "not", p6_not_m, 0);
      potion_method(PN_VTABLE(rt[i]), "perl", p6_raku_m, 0);
    } }
  potion_method(PN_VTABLE(PN_TTUPLE), "roll", p6_list_roll, "n=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "permutations", p6_list_permutations, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "append", p6_list_append, "value=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "prepend", p6_list_prepend, "value=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "flat", p6_list_flat, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "lazy", p6c_list_item, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "eager", p6c_list_item, 0);
  potion_method(PN_VTABLE(PN_TSTRING), "chars", p6_str_chars, 0);
  potion_method(PN_VTABLE(PN_TSTRING), "lines", p6_str_lines, 0);
  potion_method(PN_VTABLE(PN_TSTRING), "words", p6_str_words, 0);
  potion_method(PN_VTABLE(PN_TSTRING), "slurp", p6_str_slurp, 0);
  potion_method(PN_VTABLE(PN_TSTRING), "spurt", p6_str_spurt, "text=o");
  potion_method(PN_VTABLE(PN_TTABLE), "made", p6_made, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "from", p6_from, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "to", p6_to, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "Str", p6_table_str, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "Bool", p6_table_bool, 0);
  P6_METHOD(p6_putkey,  "a=o,b=o,c=o");

  /* 12. Control flow */
  P6_METHOD(p6_die,     "a=o");
  P6_METHOD(p6_redo,    0);

  /* Test functions (plan,ok,is) */
  p6t_init(P);
  p6c_init(P);
  potion_method(PN_VTABLE(PN_TBOOLEAN), "string", p6_bool_str, 0);
  /* 13. Complex */
  P6_METHOD(p6_complex, "a=o,b=o");

  /* 14. Phasers */
  P6_METHOD(p6_begin,   "a=o|b=o");
  P6_METHOD(p6_end,     "a=o|b=o");

  /* 15. Regex */
  p6_enum_init(P);
  p6_range_init(P);
  p6_list_init(P);
  p6_more_init(P);
  p6_uni_init(P);
  p6_set_init(P);
  p6_types_init(P);
  p6x_init(P);
  p6d_init(P);
  p6v_init(P);
  p6w_init(P);
  potion_method(P->lobby, "p6d_subinit", p6d_subinit, "o=o,l=o,now=o");
  potion_method(P->lobby, "p6_dcoerce", p6_dcoerce, "k=o,v=o");
  p6e_init(P);
  p6_regex_init(P); /* last: it overrides methods of the table vtable */

  /* 16. OO - stubs */
  P6_METHOD(p6_compose,    "a=o,b=o,c=o");
  P6_METHOD(p6_mro,        "a=o,b=o");
  P6_METHOD(p6_callnext,   "a=o,b=o,c=o,d=o");
  P6_METHOD(p6_calldirect, "a=o,b=o,c=o,d=o");
  p6_mro_tab = potion_table_empty(P); potion_gc_root(P, &p6_mro_tab);
  p6_does_tab = potion_table_empty(P); potion_gc_root(P, &p6_does_tab);
  P6_METHOD(p6_is,         "a=o,b=o");
  P6_METHOD(p6_does,       "a=o,b=o");
  P6_METHOD(p6_has,        "a=o,b=o");
  P6_METHOD(p6_submethod,  "a=o,b=o");
  P6_METHOD(p6_multi,      "a=o,b=o");
  P6_METHOD(p6_augment,    "a=o,b=o");
  P6_METHOD(p6_export,     "a=o,b=o");
  P6_METHOD(p6_is_copy,    "a=o,b=o");
  P6_METHOD(p6_is_rw,      "a=o,b=o");
  P6_METHOD(p6_is_ref,     "a=o,b=o");
  P6_METHOD(p6_keep,       "a=o,b=o");
  P6_METHOD(p6_undo,       "a=o,b=o");
  P6_METHOD(p6_need,       "a=o|b=o");
  P6_METHOD(p6_our,        "a=o|b=o");
  P6_METHOD(p6_slang,      "a=o|b=o");
  P6_METHOD(p6_path,       "a=o,b=o");
  P6_METHOD(p6_package,    "a=o,b=o");
  P6_METHOD(p6_module,     "a=o,b=o");

  /* 17. Control / binding */
  P6_METHOD(p6_try,      "a=o,b=o");
  P6_METHOD(p6_catch,    "a=o,b=o");
  P6_METHOD(p6_ref,      "a=o");
  P6_METHOD(p6_bind,     "a=o,b=o");
  P6_METHOD(p6_bind_ro,  "a=o,b=o");

  /* 18. Metaprogramming */
  P6_METHOD(p6_meta,     "a=o,b=o");
  P6_METHOD(p6_classname, "cls=o,name=o");
  P6_METHOD(p6_indirect, "name=o|sigil=o");
  P6_METHOD(p6_but, "a=o,b=o");
  P6_METHOD(p6_callv,    "fn=o,args=o");
  P6_METHOD(p6_slipcall, "name=o,fn=o,items=o,mask=o");
  P6_METHOD(p6_first_fn, "m=o,items=o,mask=o");
  P6_METHOD(p6_attr,     "a=o,b=o");
  P6_METHOD(p6_funcref,  "a=o|dflt=o");
  P6_METHOD(p6_vargs,    "a=o");
  P6_METHOD(p6_param,    "a=o,b=o");

  /* 19. Junctions */
  P6_METHOD(p6_junction,  "kind=o,args=o");
  P6_METHOD(p6_jb,        "a=o");
  P6_METHOD(p6_jt2,       "a=o,b=o,f=o");
  P6_METHOD(p6_jt2c,      "a=o,b=o,f=o");
  P6_METHOD(p6_junc_xor,  "a=o,b=o");
  P6_METHOD(p6_do,        "f=o");
  P6_METHOD(p6_junc_and,  "a=o,b=o");
  P6_METHOD(p6_junc_or,   "a=o,b=o");
  P6_METHOD(p6_junc_sand, "a=o,b=o");
}
