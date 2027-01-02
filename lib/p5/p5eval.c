/**\file lib/p5/p5eval.c
  p5 eval/die/warn/do/caller.

  (c) 2026 perl11.com */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>
#include <signal.h>
#ifndef _WIN32
# include <sys/wait.h>
#endif
#include "p5.h"

/* p5 die/eval: eval { BLOCK } runs the block under a setjmp frame; die sets
 * $@ and longjmps to the innermost frame, or prints to stderr and exits 255
 * when there is none. */
typedef struct PNEvalFrame {
  jmp_buf jb;
  struct PNEvalFrame *prev;
} PNEvalFrame;
static PNEvalFrame *eval_top;
int p5_in_eval(void) { return eval_top != NULL; }
static int p5_in_sig; /* inside a $SIG{__WARN__/__DIE__} handler: a die in it unwinds to an eval, which resets this */

static void p5_set_errsv(Potion *P, PN val) {
  potion_define_global(P, potion_str(P, "$@"), val);
}

static PN p5_eval(Potion *P, PN cl, PN self, PN block) {
  PNEvalFrame frame;
  volatile PN result = PN_NIL;
  volatile int sig = p5_in_sig;
  volatile long lmark = p5_lmark();
  if (PN_TYPE(block) != PN_TCLOSURE)
    return PN_NIL;
  frame.prev = eval_top;
  eval_top = &frame;
  p5_set_errsv(P, PN_STR("")); /* perl clears $@ when an eval starts */
  if (setjmp(frame.jb) == 0) {
    result = PN_CLOSURE_CALL2(P, block, P->lobby, PN_NIL);
    eval_top = frame.prev;
    p5_set_errsv(P, PN_STR(""));
    return result;
  }
  eval_top = frame.prev;
  p5_in_sig = sig;
  p5_lpop_to(P, lmark);
  return PN_NIL;
}

/* eval STRING sees the lexicals of its site: the parser passes the visible `my` names ("$a @b %c", innermost first)
 * and a reference to each (p5_evalstr_ast: a scalar reference, the array or hash itself). Each name the string
 * mentions is bound to the lobby global $REPL::a (@REPL::b, %REPL::c) while the string runs, and $P2::evlex lists
 * them for the parse of the string (p5_vn maps them like the variables of the p2 -d loop). Afterwards the scalars
 * are stored back through their references, a rebound array or hash is copied into the site's container, and the
 * globals get their old values back (a nested eval of the same names). */
#define P5_EVLEX_MAX 64
struct p5_evlex { int n; PN set_old; char sig[P5_EVLEX_MAX]; PN keys[P5_EVLEX_MAX], refs[P5_EVLEX_MAX], old[P5_EVLEX_MAX]; };
static int p5_word_in(const char *s, long n, const char *w, long wl) {
  long i;
  for (i = 0; i + wl <= n; i++)
    if (!memcmp(s + i, w, wl) && (i == 0 || !(isalnum((unsigned char)s[i - 1]) || s[i - 1] == '_')) &&
        (i + wl == n || !(isalnum((unsigned char)s[i + wl]) || s[i + wl] == '_' || s[i + wl] == ':')))
      return 1;
  return 0;
}
/* the bindings of the eval strings running (nested: an eval string that runs another one) */
static struct p5_evlex *p5_evlex_stack[64];
static int p5_evlex_sp;
/* the scalars of the running eval strings are copies: store them back before a nested eval binds its own (it reads
 * the variables through the references) */
static void p5_evlex_flush(Potion *P) {
  int f, i;
  for (f = 0; f < p5_evlex_sp && f < 64; f++) {
    struct p5_evlex *e = p5_evlex_stack[f];
    for (i = 0; i < e->n; i++)
      if (e->sig[i] == '$') { PN cur = potion_send(P->lobby, e->keys[i]); potion_send(e->refs[i], PN_STR("p5assign"), cur); }
  }
}
static void p5_evlex_bind(Potion *P, PN code, PN names, PN refs, struct p5_evlex *ev) {
  char nm[P5_EVLEX_MAX][64], *set;
  long idx[P5_EVLEX_MAX], k = 0, n = 0, i, j, sl;
  const char *p, *src;
  PN fk, old;
  ev->n = 0;
  if (p5_evlex_sp > 0) p5_evlex_flush(P);
  if (!PN_IS_STR(names) || !PN_IS_TUPLE(refs) || !PN_IS_STR(code)) return;
  /* no allocation while the string pointers are used */
  src = PN_STR_PTR(code); p = PN_STR_PTR(names);
  while (*p && n < P5_EVLEX_MAX && k < (long)PN_TUPLE_LEN(refs)) {
    const char *e = strchr(p, ' ');
    long len = e ? e - p : (long)strlen(p);
    if (len > 1 && len < 64 && p5_word_in(src, PN_STR_LEN(code), p + 1, len - 1)) {
      memcpy(nm[n], p, len); nm[n][len] = 0;
      for (j = 0; j < n && strcmp(nm[j], nm[n]); j++) ;
      if (j == n) idx[n++] = k; /* a shadowed outer variable of the same name is not visible */
    }
    k++;
    if (!e) break;
    p = e + 1;
  }
  if (!n) return;
  fk = PN_STR("$P2::evlex");
  old = potion_bind(P, P->lobby, fk) == PN_NIL ? PN_NIL : potion_send(P->lobby, fk);
  ev->set_old = old;
  sl = PN_IS_STR(old) ? PN_STR_LEN(old) : 0;
  set = malloc(sl + n * 65 + 1);
  if (sl) memcpy(set, PN_STR_PTR(old), sl);
  for (i = 0; i < n; i++) { if (sl) set[sl++] = ' '; sl += sprintf(set + sl, "%s", nm[i]); }
  for (i = 0; i < n; i++) {
    char full[80];
    int fl = snprintf(full, sizeof full, "%cREPL::%s", nm[i][0], nm[i] + 1);
    PN key = potion_str2(P, full, fl), r = PN_TUPLE_AT(refs, idx[i]);
    ev->sig[i] = nm[i][0];
    ev->keys[i] = key;
    ev->refs[i] = r;
    ev->old[i] = potion_bind(P, P->lobby, key) == PN_NIL ? PN_NIL : potion_send(P->lobby, key);
    potion_define_global(P, key, nm[i][0] == '$' ? potion_send(r, PN_STR("p5deref")) : r);
    ev->n = i + 1;
  }
  potion_define_global(P, fk, potion_str2(P, set, sl));
  free(set);
  if (p5_evlex_sp < 64) p5_evlex_stack[p5_evlex_sp] = ev;
  p5_evlex_sp++;
}
static void p5_evlex_unbind(Potion *P, struct p5_evlex *ev) {
  int i, f;
  if (ev->n && p5_evlex_sp > 0) p5_evlex_sp--;
  for (i = 0; i < ev->n; i++) {
    PN cur = potion_send(P->lobby, ev->keys[i]), back = ev->old[i];
    if (ev->sig[i] == '$') potion_send(ev->refs[i], PN_STR("p5assign"), cur);
    else if (cur != ev->refs[i]) potion_send(ev->refs[i], PN_STR(ev->sig[i] == '@' ? "p5asetall" : "p5hsetall"), cur);
    if (ev->sig[i] == '$') /* the enclosing eval string's binding of the name: the current value of its variable */
      for (f = (p5_evlex_sp < 64 ? p5_evlex_sp : 64) - 1; f >= 0; f--) {
        struct p5_evlex *e = p5_evlex_stack[f];
        int k;
        for (k = 0; k < e->n; k++)
          if (e->keys[k] == ev->keys[i] || (PN_STR_LEN(e->keys[k]) == PN_STR_LEN(ev->keys[i]) &&
              !memcmp(PN_STR_PTR(e->keys[k]), PN_STR_PTR(ev->keys[i]), PN_STR_LEN(ev->keys[i])))) break;
        if (k < e->n) { back = potion_send(e->refs[k], PN_STR("p5deref")); break; }
      }
    potion_define_global(P, ev->keys[i], back);
  }
  if (ev->n) potion_define_global(P, PN_STR("$P2::evlex"), PN_IS_STR(ev->set_old) ? ev->set_old : PN_STR(""));
  ev->n = 0;
}
/* the file level variables of the main program and their references (p5evglobals, emitted by the parser at the program
 * start when it has an eval STRING): an eval string sees them after the lexicals of its site */
static PN p5_mv_names = PN_NIL, p5_mv_refs = PN_NIL;
static PN p5_evglobals(Potion *P, PN cl, PN self, PN names, PN refs) {
  static int rooted;
  if (!rooted) { potion_gc_root(P, &p5_mv_names); potion_gc_root(P, &p5_mv_refs); rooted = 1; }
  p5_mv_names = names; p5_mv_refs = refs;
  return PN_NIL;
}
static int eval_str;
/* perl names the code of an eval STRING "(eval N)", N counting the eval strings compiled so far: p5_eval_cur is the
   number of the one running (0: none), the position of its statements (p5setloc of "<eval>") uses it */
static long p5_eval_seq, p5_eval_cur;
static PN p5_evalstr(Potion *P, PN cl, PN self, PN names, PN refs) {
  PNEvalFrame frame;
  volatile PN result = PN_NIL;
  int depth = eval_str;
  volatile long outer = p5_eval_cur;
  volatile int sig = p5_in_sig;
  struct PNParseRoot *roots = P->parse_roots; /* a syntax error longjmps out of a running parse */
  struct p5_evlex ev;
  if (self == PN_TRUE || PN_IS_INT(self) || (PN_IS_PTR(self) && PN_IS_DBL(self))) self = p5_tostr(P, self); /* eval 1, eval($s =~ /x/) */
  if (!PN_IS_STR(self)) { p5_set_errsv(P, PN_STR0); return PN_NIL; } /* eval undef: as eval "", $@ is cleared */
  if (eval_str >= 3000) { /* each level takes C stack: a runaway recursion through eval STRING
                             is an error, not a stack overflow */
    p5_set_errsv(P, PN_STR("Deep recursion in eval STRING (3000 levels)\n"));
    return PN_NIL;
  }
  if (PN_IS_STR(p5_mv_names) && PN_IS_TUPLE(p5_mv_refs)) { /* the site's lexicals first, then the program's globals */
    if (PN_IS_STR(names) && PN_IS_TUPLE(refs) && PN_STR_LEN(names)) {
      PN_SIZE i;
      PN all = PN_TUP0();
      for (i = 0; i < PN_TUPLE_LEN(refs); i++) all = PN_PUSH(all, PN_TUPLE_AT(refs, i));
      for (i = 0; i < PN_TUPLE_LEN(p5_mv_refs); i++) all = PN_PUSH(all, PN_TUPLE_AT(p5_mv_refs, i));
      names = potion_strcat(P, PN_STR_PTR(potion_strcat(P, PN_STR_PTR(names), " ")), PN_STR_PTR(p5_mv_names));
      refs = all;
    } else { names = p5_mv_names; refs = p5_mv_refs; }
  }
  p5_evlex_bind(P, self, names, refs, &ev);
  frame.prev = eval_top;
  eval_top = &frame;
  eval_str++;
  p5_eval_cur = ++p5_eval_seq;
  p5_set_errsv(P, PN_STR(""));
  if (setjmp(frame.jb) == 0) {
    result = potion_send(self, potion_str(P, "eval"));
    eval_top = frame.prev;
    eval_str = depth;
    p5_eval_cur = outer;
    p5_evlex_unbind(P, &ev);
    p5_set_errsv(P, PN_STR(""));
    return result;
  }
  p5_evlex_unbind(P, &ev);
  eval_top = frame.prev;
  p5_in_sig = sig;
  eval_str = depth;
  p5_eval_cur = outer;
  while (P->parse_roots != roots) { /* the parses the longjmp left */
    struct PNParseRoot *pr = P->parse_roots;
    P->parse_roots = pr->prev;
    if (pr->abort) pr->abort(pr->parse);
  }
  return PN_NIL;
}

/* eval STRING at a site with compile time hints: the string is compiled with the hints of the site */
static PN p5_evalstrh(Potion *P, PN cl, PN self, PN idx, PN names, PN refs) {
  PN r;
  p5_hh_enter(P, idx);
  r = p5_evalstr(P, cl, self, names, refs);
  p5_hh_leave(P);
  return r;
}

static int p5_sig_call(Potion *P, const char *name, PN text);
static PN p5_synfail(Potion *P, PN cl, PN self, PN msg, PN line, PN file, PN eof) {
  PN text;
  char *cm;
  if (!eval_str || !eval_top) { /* the program itself: a $SIG{__DIE__} of a BEGIN block sees perl's message, then the error exits */
    char fb[512];
    snprintf(fb, sizeof fb, "%s", PN_IS_STR(file) ? PN_STR_PTR(file) : "-");
    if (PN_IS_INT(eof) && PN_INT(eof))
      p5_sig_call(P, "__DIE__", potion_str_format(P, "syntax error at %s line %d, at EOF\n", fb, (int)PN_INT(line)));
    else
      p5_sig_call(P, "__DIE__", potion_str_format(P, "syntax error at %s line %d\n", fb, (int)PN_INT(line)));
    return PN_FALSE;
  }
  cm = strdup(PN_STR_PTR(msg) + (strncmp(PN_STR_PTR(msg), "** ", 3) == 0 ? 3 : 0)); /* the format allocates: a GC string may move */
  if (!cm) potion_allocation_error();
  if (!strncmp(cm, "Syntax error", 12) || !strncmp(cm, "Internal parser error", 21)) { /* perl's text: $@ =~ /^syntax error/ */
    free(cm);
    cm = strdup("syntax error");
    if (!cm) potion_allocation_error();
  }
  text = potion_str_format(P, "%s at (eval %ld) line %d.\n", cm, p5_eval_cur, (int)PN_INT(line));
  free(cm);
  p5_set_errsv(P, potion_str2(P, PN_STR_PTR(text), PN_STR_LEN(text)));
  longjmp(eval_top->jb, 1);
}

/* a compile error of an eval string (the parse succeeded, the compiler rejected the AST):
 * without the hook potion_syntax_error would exit the whole process; inside an eval frame it
 * must land in $@ like a parse error. strdup before any allocation: the msg points into a GC
 * string that the format may move. */
static int p5_syntax_error_hook(Potion *P, struct PNSource *t, const char *msg) {
  char *cm;
  PN text;
  if (!eval_top) return 0; /* not inside a p5 eval: keep the fatal exit */
  cm = strdup(msg);
  if (!cm) potion_allocation_error();
  text = potion_str_format(P, "%s at (eval) line %d.\n", cm, t ? (int)t->loc.lineno : 0);
  free(cm);
  p5_set_errsv(P, potion_str2(P, PN_STR_PTR(text), PN_STR_LEN(text)));
  longjmp(eval_top->jb, 1);
  return 1; /* not reached */
}

/* 'die "x"' self-chains (the string is the receiver), 'die("x")' passes it as
 * the argument */
static PN p5_msg(PN self, PN msg) {
  return PN_IS_STR(msg) ? msg : PN_IS_STR(self) ? self : PN_NIL;
}


/* do BLOCK: the value of the block */
static PN p5_do(Potion *P, PN cl, PN self, PN block) {
  if (PN_TYPE(block) != PN_TCLOSURE) return PN_NIL;
  return PN_CLOSURE_CALL2(P, block, P->lobby, PN_NIL);
}

/* the code an @INC hook returned: a file handle to read, or nil. (Generator subs that leave each line in $_ are
 * not done: $_ assigned in a sub is a local of the sub in p2) */
static PN p5_hook_source(Potion *P, PN r) {
  PN first = PN_IS_TUPLE(r) && PN_TUPLE_LEN(r) > 0 ? PN_TUPLE_AT(r, 0) : r;
  struct { char *b; size_t n, cap; } o = { NULL, 0, 0 };
  PN code;
  if (PN_IS_PTR(first) && PN_VTYPE(first) == PN_TFILE) {
    PN last = potion_send(P->lobby, PN_STR("*^LASTFH")); /* the source read is no readline of the program: no ", <$fh> line N" */
    PN lines = potion_send(first, PN_STR("p5readall"));
    PN_SIZE k;
    potion_define_global(P, PN_STR("*^LASTFH"), last);
    for (k = 0; PN_IS_TUPLE(lines) && k < PN_TUPLE_LEN(lines); k++) {
      PN s = PN_TUPLE_AT(lines, k);
      if (!PN_IS_STR(s)) continue;
      if (o.n + PN_STR_LEN(s) + 1 > o.cap) { o.cap = (o.n + PN_STR_LEN(s) + 1) * 2; o.b = realloc(o.b, o.cap); }
      memcpy(o.b + o.n, PN_STR_PTR(s), PN_STR_LEN(s)); o.n += PN_STR_LEN(s);
    }
  } else return PN_NIL;
  code = potion_str2(P, o.b ? o.b : "", o.n);
  free(o.b);
  return code;
}

/* do FILE: the file (a relative name that does not start with ./ or ../ is searched in @INC) compiled and
 * run like an eval STRING; its last value, undef with $! when it cannot be read. A handle, a sub or [sub, state]
 * goes to the code hooks of @INC (`do $fh`) */
static int p5_dofile_missing; /* the last do FILE found no file */
static char p5_dofile_path[4096]; /* the path the last do FILE read */
static PN p5_dofile_hook = PN_NIL; /* the @INC hook that gave the source of the last do FILE, else nil: its %INC value */
/* A source file in UTF-16 (BOM FFFE/FEFF, or perl's no-BOM heuristic: the first four octets alternate NUL and non-NUL) is
 * recoded to UTF-8, a UTF-8 BOM is dropped (perl's S_swallow_bom). Returns a malloc'ed buffer (or src itself) and sets *n. */
static char *p5_source_recode(char *src, long *n) {
  unsigned char *u = (unsigned char *)src;
  long len = *n, i = 0, o = 0;
  int be;
  char *out;
  if (len >= 3 && u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF) return src; /* (p2_parse drops it: the source is UTF-8) */
  if (len >= 2 && u[0] == 0xFF && u[1] == 0xFE) { be = 0; i = 2; }
  else if (len >= 2 && u[0] == 0xFE && u[1] == 0xFF) { be = 1; i = 2; }
  else if (len >= 4 && u[0] == 0 && u[1] && u[2] == 0 && u[3]) be = 1;
  else if (len >= 4 && u[0] && u[1] == 0 && u[2] && u[3] == 0) be = 0;
  else return src;
  out = malloc(len * 2 + 4); /* 2 octets give at most 3 UTF-8 octets */
  if (!out) return src;
  memcpy(out, "\xEF\xBB\xBF", 3); o = 3; /* for p2_parse: characters, as with use utf8 */
  while (i + 1 < len) {
    unsigned long c = be ? (u[i] << 8 | u[i + 1]) : (u[i + 1] << 8 | u[i]);
    i += 2;
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < len) {
      unsigned long d = be ? (u[i] << 8 | u[i + 1]) : (u[i + 1] << 8 | u[i]);
      if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i += 2; }
    }
    if (c < 0x80) out[o++] = c;
    else if (c < 0x800) { out[o++] = 0xC0 | c >> 6; out[o++] = 0x80 | (c & 0x3F); }
    else if (c < 0x10000) { out[o++] = 0xE0 | c >> 12; out[o++] = 0x80 | ((c >> 6) & 0x3F); out[o++] = 0x80 | (c & 0x3F); }
    else { out[o++] = 0xF0 | c >> 18; out[o++] = 0x80 | ((c >> 12) & 0x3F); out[o++] = 0x80 | ((c >> 6) & 0x3F); out[o++] = 0x80 | (c & 0x3F); }
  }
  out[o] = 0;
  free(src);
  *n = o;
  return out;
}
/* fopen of a file for do FILE: a directory is no file (errno EISDIR, *isdir set) */
static FILE *p5_dofopen(const char *path, int *isdir) {
  FILE *f = fopen(path, "rb");
  struct stat st;
  if (f && fstat(fileno(f), &st) == 0 && S_ISDIR(st.st_mode)) { fclose(f); *isdir = 1; errno = EISDIR; return NULL; }
  return f;
}
static PN p5_dofile(Potion *P, PN cl, PN self, PN file) {
  char path[4096], *src;
  FILE *fp = NULL;
  long sz;
  PN code, orig = file;
  int isdir = 0;
  file = p5_tostr(P, file);
  if (!PN_IS_STR(file) || PN_STR_LEN(file) == 0 || PN_STR_LEN(file) >= (long)sizeof path - 1) return PN_NIL;
  snprintf(path, sizeof path, "%s", PN_STR_PTR(file));
  { int explicit = path[0] == '/' || !strncmp(path, "./", 2) || !strncmp(path, "../", 3) || !PN_IS_STR(orig);
  if (explicit && PN_IS_STR(orig)) fp = p5_dofopen(path, &isdir);
  if (!fp) { /* @INC: its directories for a relative name, its code hooks for any */
    PN inc = potion_send(P->lobby, PN_STR("@INC"));
    PN_SIZE i;
    char rel[4096];
    snprintf(rel, sizeof rel, "%s", path);
    for (i = 0; PN_IS_TUPLE(inc) && i < PN_TUPLE_LEN(inc) && !fp; i++) {
      PN d = PN_TUPLE_AT(inc, i), fa = PN_IS_STR(orig) ? potion_str(P, rel) : orig, r = PN_NIL;
      int hook = 0;
      if (PN_IS_PTR(d) && p5_class_of(P, d) != PN_NIL && PN_TYPE(d) != PN_TCLOSURE) { /* an object: $obj->INC($file) */
        r = potion_send(d, PN_STR("p5meth"), PN_STR("INC"), PN_TUP(fa)); hook = 1;
      } else if (PN_IS_TUPLE(d) && PN_TUPLE_LEN(d) > 0 && PN_IS_PTR(PN_TUPLE_AT(d, 0)) && PN_TYPE(PN_TUPLE_AT(d, 0)) == PN_TCLOSURE) {
        PN c = PN_TUPLE_AT(d, 0); /* [\&hook, args..]: $hook->($aref, $file) */
        r = p5_call_method(P, c, c, PN_PUSH(PN_TUP(d), fa)); hook = 1;
      } else if (PN_IS_PTR(d) && PN_TYPE(d) == PN_TCLOSURE) { r = p5_call_method(P, d, d, PN_PUSH(PN_TUP(d), fa)); hook = 1; }
      if (hook) { /* an @INC hook may return a handle to read the code from */
        PN src2 = p5_hook_source(P, r);
        if (src2 != PN_NIL) {
          static int rooted;
          if (!rooted) { potion_gc_root(P, &p5_dofile_hook); rooted = 1; }
          p5_dofile_hook = d; p5_dofile_missing = 0;
          if (!explicit) { /* do 'Foo2.pl' records the hook in %INC too */
            PN incs = potion_send(P->lobby, PN_STR("%INC"));
            if (PN_IS_TABLE(incs)) potion_table_put(P, PN_NIL, incs, potion_str(P, rel), d);
          }
          return p5_evalstr(P, cl, src2, PN_NIL, PN_NIL);
        }
        continue;
      }
      if (!PN_IS_STR(d) || explicit) continue;
      snprintf(path, sizeof path, "%s/%s", PN_STR_PTR(d), rel);
      fp = p5_dofopen(path, &isdir);
    }
    if (!fp && !explicit && !isdir) { snprintf(path, sizeof path, "%s", rel); fp = p5_dofopen(path, &isdir); }
  } }
  p5_dofile_missing = !fp;
  if (!fp) { /* $! is the error (EISDIR when a directory of the name was found), $@ is cleared */
    potion_define_global(P, PN_STR("$!"), PN_STR(strerror(isdir ? EISDIR : errno)));
    p5_set_errsv(P, PN_STR(""));
    return PN_NIL;
  }
  snprintf(p5_dofile_path, sizeof p5_dofile_path, "%s", path);
  fseek(fp, 0, SEEK_END); sz = ftell(fp); fseek(fp, 0, SEEK_SET);
  src = malloc(sz + 1);
  if (!src || fread(src, 1, sz, fp) != (size_t)sz) { fclose(fp); free(src); return PN_NIL; }
  fclose(fp);
  src[sz] = 0;
  src = p5_source_recode(src, &sz);
  code = potion_str2(P, src, sz);
  free(src);
  potion_define_global(P, PN_STR("$P5::DOFILE"), potion_str(P, path)); /* the parse names the code by the file (p2_parse) */
  code = p5_evalstr(P, cl, code, PN_NIL, PN_NIL);
  potion_define_global(P, PN_STR("$P5::DOFILE"), PN_NIL);
  return code;
}
static PN p5_die(Potion *P, PN cl, PN self, PN msg);
/* *CORE::GLOBAL::require = sub {..}: every run-time require calls it instead (with the file or version) */
static int p5_core_require; /* CORE::require: the next require does not call the override */
static int p5_require_override(Potion *P, PN arg, PN *out) {
  PN code;
  if (p5_core_require) { p5_core_require = 0; return 0; } /* a require inside the loaded file is overridden again */
  code = p5_sub_get(P, PN_STR("CORE::GLOBAL::require"));
  if (!PN_IS_PTR(code) || PN_TYPE(code) != PN_TCLOSURE) return 0;
  *out = potion_send(code, PN_STR("p5callv"), PN_TUP(arg));
  return 1;
}
/* require FILE at run time (the parser inlines a file it finds; one that does not exist yet comes here):
 * once per name (%INC), a missing file, an error and a false value die like perl */
static char p5_require_at[512]; /* "FILE line N" of the require statement (p5_requiresoft), else empty */
static char p5_require_abs[4096]; /* the file the parser found, when @INC changed since (p5requiresoft) */
static PN p5_requirefile(Potion *P, PN cl, PN self, PN file) {
  PN inc, key, r, err;
  char at[512];
  snprintf(at, sizeof at, "%s", p5_require_at); /* the loaded file may require again */
  p5_require_at[0] = 0;
  if (p5_require_override(P, file, &r)) return r;
  inc = potion_send(P->lobby, PN_STR("%INC")); key = p5_tostr(P, file);
  char name[512];
  snprintf(name, sizeof name, "%s", PN_IS_STR(key) ? PN_STR_PTR(key) : "");
  if (PN_IS_TABLE(inc) && PN_TEST(potion_send(inc, PN_STR("p5exists"), key))) {
    if (potion_table_at(P, PN_NIL, inc, key) != PN_NIL) return PN_NUM(1);
    return p5_die(P, cl, P->lobby, potion_str_format(P, "Attempt to reload %s aborted.\nCompilation failed in require", name));
  }
  potion_define_global(P, PN_STR("$@"), PN_STR(""));
  p5_dofile_missing = 0; p5_dofile_hook = PN_NIL;
  { PN df = p5_require_abs[0] ? potion_str(P, p5_require_abs) : file;
    p5_require_abs[0] = 0;
    r = p5_dofile(P, cl, self, df); }
  if (p5_dofile_missing) {
    PN incs = potion_send(P->lobby, PN_STR("@INC"));
    char dirs[1024] = "";
    PN_SIZE i;
    for (i = 0; PN_IS_TUPLE(incs) && i < PN_TUPLE_LEN(incs); i++)
      if (PN_IS_STR(PN_TUPLE_AT(incs, i)) && strlen(dirs) + PN_STR_LEN(PN_TUPLE_AT(incs, i)) + 2 < sizeof dirs) {
        if (dirs[0]) strcat(dirs, " ");
        strcat(dirs, PN_STR_PTR(PN_TUPLE_AT(incs, i)));
      }
    return p5_die(P, cl, P->lobby, potion_str_format(P, "Can't locate %s in @INC (@INC entries checked: %s)", name, dirs));
  }
  err = potion_send(P->lobby, PN_STR("$@"));
  if (PN_TEST(err) && PN_IS_STR(err) && PN_STR_LEN(err)) {
    char eb[1024];
    snprintf(eb, sizeof eb, "%s", PN_STR_PTR(err));
    if (PN_IS_TABLE(inc)) potion_table_put(P, PN_NIL, inc, key, PN_NIL);
    if (at[0]) return p5_die(P, cl, P->lobby, potion_str_format(P, "%sCompilation failed in require at %s.\n", eb, at));
    return p5_die(P, cl, P->lobby, potion_str_format(P, "%sCompilation failed in require", eb));
  }
  if (!PN_TEST(r) || (PN_IS_INT(r) && PN_INT(r) == 0) || (PN_IS_STR(r) && (PN_STR_LEN(r) == 0 || !strcmp(PN_STR_PTR(r), "0")))) {
    if (PN_IS_TABLE(inc)) potion_send(inc, PN_STR("p5delete"), key);
    return p5_die(P, cl, P->lobby, potion_str_format(P, "%s did not return a true value", name));
  }
  if (PN_IS_TABLE(inc)) potion_table_put(P, PN_NIL, inc, key, p5_dofile_hook != PN_NIL ? p5_dofile_hook : potion_str(P, p5_dofile_path));
  return r;
}
/* require VERSION: TEXT is a decimal version (5.005_63: 5.5.630) or, with VSTR, a v-string (v5.10.1 / 5.10.1);
 * a version above the one p2 emulates ($] 5.042003) dies like perl */
static PN p5_require_version(Potion *P, PN cl, const char *text, int vstr, int no) {
  long v[3] = { 0, 0, 0 };
  const char *s = text, *dot = strchr(text, '.');
  char hint[64] = "";
  int k;
  if (*s == 'v') { s++; vstr = 1; }
  if (vstr) {
    for (k = 0; k < 3 && *s; k++) {
      v[k] = strtol(s, (char **)&s, 10);
      if (*s == '.') s++; else break;
    }
  } else {
    char frac[32] = "";
    if (dot && strlen(dot + 1) > 0 && strlen(dot + 1) < 3 && dot[1] != '0') /* 5.6 is 5.600 */
      snprintf(hint, sizeof hint, " (did you mean v%ld.%ld.0?)", atol(text), atol(dot + 1));
    int n = 0;
    v[0] = strtol(s, (char **)&s, 10);
    if (*s == '.') for (s++; *s && n < 30; s++) if (*s != '_') frac[n++] = *s;
    while (n < 6) frac[n++] = '0';
    frac[n] = 0;
    for (k = 0; k < 2; k++) { char t[4] = { frac[k * 3], frac[k * 3 + 1], frac[k * 3 + 2], 0 }; v[k + 1] = strtol(t, NULL, 10); }
  }
  if (no) return v[0] > 5 || (v[0] == 5 && (v[1] > 42 || (v[1] == 42 && v[2] > 3))) ? PN_NUM(1)
    : p5_die(P, cl, P->lobby, potion_str_format(P, "Perls since v%ld.%ld.%ld too modern--this is v5.42.3, stopped", v[0], v[1], v[2]));
  if (v[0] > 5 || (v[0] == 5 && (v[1] > 42 || (v[1] == 42 && v[2] > 3))))
    return p5_die(P, cl, P->lobby, potion_str_format(P, "Perl v%ld.%ld.%ld required%s--this is only v5.42.3, stopped", v[0], v[1], v[2], hint));
  return PN_NUM(1);
}
static PN p5_requirever(Potion *P, PN cl, PN self, PN text, PN vstr) {
  char b[128];
  PN s = p5_tostr(P, text), r;
  int isv = PN_TEST(vstr) && !(PN_IS_INT(vstr) && PN_INT(vstr) == 0);
  snprintf(b, sizeof b, "%s", PN_IS_STR(s) ? PN_STR_PTR(s) : "0");
  if (isv || b[0] == 'v') { /* the override gets the v-string itself */
    char vs[128];
    int n = 0;
    const char *p = b[0] == 'v' ? b + 1 : b;
    while (*p && n < 120) { long c = strtol(p, (char **)&p, 10); vs[n++] = (char)(c < 0x80 ? c : '?'); if (*p == '.') p++; else break; }
    if (p5_require_override(P, potion_str2(P, vs, n), &r)) return r;
  } else if (p5_require_override(P, s, &r)) return r;
  return p5_require_version(P, cl, b, isv, 0);
}
static PN p5_noversion(Potion *P, PN cl, PN self, PN text, PN vstr) { /* no VERSION; */
  char b[128];
  snprintf(b, sizeof b, "%s", PN_STR_PTR(p5_tostr(P, text)));
  return p5_require_version(P, cl, b, PN_INT(vstr) != 0, 1);
}
PN potion_exit(Potion *P, PN cl, PN self, PN code); /* core/objmodel.c */
/* after the END blocks of the program: perl's exit status is $? (an END block may set it: Test::More's number of
   failures) */
static PN p5_endstatus(Potion *P, PN cl, PN self, PN x) {
  PN st = potion_send(P->lobby, PN_STR("$?"));
  long rc = PN_IS_INT(st) ? PN_INT(st) : PN_IS_STR(st) ? strtol(PN_STR_PTR(st), NULL, 10) : 0;
  if (rc) { fflush(stdout); fflush(stderr); potion_exit(P, PN_NIL, P->lobby, PN_NUM(rc & 0xff)); }
  return PN_NIL;
}
/* require EXPR at run time: a number is a version, anything else a file */
static PN p5_require(Potion *P, PN cl, PN self, PN x) {
  if (PN_IS_INT(x) || PN_IS_DBL(x)) return p5_requirever(P, cl, self, x, PN_NUM(0));
  return p5_requirefile(P, cl, self, x);
}
/* CORE::require EXPR: the builtin, also where *CORE::GLOBAL::require is set (an override calling CORE::require) */
static PN p5_corerequire(Potion *P, PN cl, PN self, PN x) {
  if (PN_IS_INT(x) || PN_IS_DBL(x)) return p5_requirever(P, cl, self, x, PN_NUM(0));
  p5_core_require = 1;
  return p5_requirefile(P, cl, self, x);
}
/* require Module (the parser did not find Foo/Bar.pm, or `use` of it): loaded if it is in @INC now, else perl's error,
 * at AT ("FILE line N", the position of the statement) */
/* "FILE line N" of a parse position (the format allocates: a copy, no GC string pointer); "<eval> line N" is the code
   of eval STRING N: "(eval N) line N" */
/* p5evalpkg(CODE, PKG): eval STRING compiles CODE in the package of its site (p5_viv_begin reads $P5::EVALPKG) */
static PN p5_evalpkg(Potion *P, PN cl, PN self, PN code, PN pkg) {
  potion_define_global(P, PN_STR("$P5::EVALPKG"), pkg);
  return code;
}
void p5_at_text(char *atb, size_t n, PN at) {
  snprintf(atb, n, "%s", PN_IS_STR(at) ? PN_STR_PTR(at) : "-");
  if (p5_eval_cur > 0 && !strncmp(atb, "<eval> ", 7)) {
    char rest[512];
    snprintf(rest, sizeof rest, "%s", atb + 6);
    snprintf(atb, n, "(eval %ld)%s", p5_eval_cur, rest);
  }
}
static PN p5_die(Potion *P, PN cl, PN self, PN msg);
/* the error ERR of a BEGIN block of run-time code (eval STRING, require): perl adds "BEGIN failed--compilation aborted at AT." */
static PN p5_beginfail(Potion *P, PN cl, PN self, PN err, PN at) {
  char atb[512];
  PN text;
  p5_at_text(atb, sizeof atb, at);
  if (!PN_IS_STR(err)) err = p5_tostr(P, err); /* die REF in BEGIN: perl's error is the stringified reference */
  text = potion_strcat(P, PN_STR_PTR(err), "BEGIN failed--compilation aborted at ");
  text = potion_strcat(P, PN_STR_PTR(text), atb);
  return p5_die(P, cl, P->lobby, potion_strcat(P, PN_STR_PTR(text), ".\n"));
}
static PN p5_requiresoft(Potion *P, PN cl, PN self, PN file, PN at, PN found) {
  PN inc = potion_send(P->lobby, PN_STR("@INC")), key = p5_tostr(P, file), r;
  if (p5_require_override(P, key, &r)) return r;
  PN_SIZE i;
  char path[4096], mod[512], dirs[2048] = "", atb[512], *d;
  const char *k;
  for (i = 0; PN_IS_TUPLE(inc) && i < PN_TUPLE_LEN(inc); i++) {
    PN e = PN_TUPLE_AT(inc, i);
    if (!PN_IS_STR(e)) return p5_requirefile(P, cl, self, key); /* an @INC hook: it may have the file (else the require dies) */
    snprintf(path, sizeof path, "%s/%s", PN_STR_PTR(e), PN_STR_PTR(key));
    if (access(path, R_OK) == 0) { p5_at_text(p5_require_at, sizeof p5_require_at, at); return p5_requirefile(P, cl, self, key); }
    if (strlen(dirs) + PN_STR_LEN(e) + 2 < sizeof dirs) {
      if (dirs[0]) strcat(dirs, " ");
      strcat(dirs, PN_STR_PTR(e));
    }
  }
  if (PN_IS_STR(found) && access(PN_STR_PTR(found), R_OK) == 0) {
    snprintf(p5_require_abs, sizeof p5_require_abs, "%s", PN_STR_PTR(found));
    p5_at_text(p5_require_at, sizeof p5_require_at, at);
    return p5_requirefile(P, cl, self, key);
  }
  /* Foo/Bar.pm: "(you may need to install the Foo::Bar module) " */
  for (k = PN_STR_PTR(key), d = mod; *k && d < mod + sizeof mod - 3; k++) {
    if (*k == '/') { *d++ = ':'; *d++ = ':'; } else *d++ = *k;
  }
  *d = 0;
  if (d - mod > 3 && !strcmp(d - 3, ".pm")) d[-3] = 0; else mod[0] = 0;
  snprintf(path, sizeof path, "%s", PN_STR_PTR(key));
  p5_at_text(atb, sizeof atb, at);
  potion_define_global(P, PN_STR("$!"), PN_STR(strerror(ENOENT))); /* perl's exit code of the uncaught error: 2 */
  return p5_die(P, cl, P->lobby, potion_str_format(P, "Can't locate %s in @INC (%s%s%s(@INC entries checked: %s) at %s.\n", path,
                mod[0] ? "you may need to install the " : "", mod, mod[0] ? " module) " : "", dirs, atb));
}
/* require "file" whose file was not there at parse time: loaded if it is there now; still missing, it is the
 * note on stderr the parse-time require prints (the roast copy lacks some support files of perl's t/) */
static PN p5_requirestatic(Potion *P, PN cl, PN self, PN file) {
  PN key = p5_tostr(P, file), r;
  if (p5_require_override(P, key, &r)) return r;
  char path[4096];
  snprintf(path, sizeof path, "%s", PN_STR_PTR(key));
  if (access(path, R_OK) != 0) {
    PN inc = potion_send(P->lobby, PN_STR("@INC"));
    PN_SIZE i;
    int found = 0;
    for (i = 0; PN_IS_TUPLE(inc) && i < PN_TUPLE_LEN(inc) && !found; i++) {
      PN d = PN_TUPLE_AT(inc, i);
      if (!PN_IS_STR(d)) continue;
      snprintf(path, sizeof path, "%s/%s", PN_STR_PTR(d), PN_STR_PTR(key));
      found = access(path, R_OK) == 0;
    }
    if (!found) { fprintf(stderr, "** Can't locate %s\n", PN_STR_PTR(key)); return PN_NIL; }
  }
  return p5_requirefile(P, cl, self, key);
}

/* the position of the statement being run (p5setloc is the first part of a statement that calls die or warn) */
static PN p5_locfile = PN_NIL;
static long p5_locline;
static PN p5_setloc(Potion *P, PN cl, PN self, PN file, PN line) {
  if (!p5_locfile) potion_gc_root(P, &p5_locfile);
  if (p5_eval_cur > 0 && PN_IS_STR(file) && !strcmp(PN_STR_PTR(file), "<eval>")) /* the code of eval STRING N */
    file = potion_str_format(P, "(eval %ld)", p5_eval_cur);
  p5_locfile = file;
  p5_locline = PN_IS_INT(line) ? PN_INT(line) : 0;
  return PN_NIL;
}
/* caller: a sub of a program that mentions caller starts with my $__cf = p5callerenter("Pkg::name"): the frame
 * (package, file, line of the calling statement, sub name, the caller's frame); every statement sets the
 * position and the frame of the code it is in (p5setlocf). At file level there is no frame: empty. */
static PN p5_curframe = PN_NIL, p5_locpkg = PN_NIL;
/* every writer roots them first: a frame kept in an unrooted static is not moved along by a collection (a BEGIN
 * block of a module runs p5callerenter before any p5setlocf) */
static void p5_frame_root(Potion *P) {
  static int rooted;
  if (!rooted) { potion_gc_root(P, &p5_curframe); potion_gc_root(P, &p5_locpkg); rooted = 1; }
}
static PN p5_setlocf(Potion *P, PN cl, PN self, PN file, PN line, PN pkg, PN frame) {
  p5_frame_root(P);
  p5_setloc(P, cl, self, file, line);
  p5_locpkg = pkg;
  p5_curframe = PN_IS_TUPLE(frame) ? frame : PN_NIL;
  return PN_NIL;
}
/* the package caller() reports for the next sub entry: Module->import called by `use` sees the use site's package */
PN p5_swap_locpkg(Potion *P, PN pkg) {
  PN old = p5_locpkg;
  p5_frame_root(P);
  p5_locpkg = pkg;
  return old;
}
/* the caller frame around a call made by a native (method combinations): the called sub's frame does not stay */
PN p5_frame_get(void) { return p5_curframe; }
void p5_frame_set(PN f) { p5_curframe = f; }
static PN p5_callerenter(Potion *P, PN cl, PN self, PN name) {
  PN f;
  p5_frame_root(P);
  f = PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(), p5_locpkg == PN_NIL ? PN_STR("main") : p5_locpkg),
           p5_locfile ? p5_locfile : PN_STR("-")), PN_NUM(p5_locline)), name), p5_curframe);
  p5_curframe = f;
  return f;
}
static PN p5_caller(Potion *P, PN cl, PN self, PN n) {
  int full = n != PN_NIL && n != PN_P5NOARG;
  long lv = full ? (PN_IS_INT(n) ? PN_INT(n) : (long)PN_DBL(potion_send(n, PN_STR("number")))) : 0;
  PN f = p5_curframe, r;
  while (lv-- > 0 && f != PN_NIL) f = PN_TUPLE_AT(f, 4);
  if (f == PN_NIL) return PN_NIL;
  r = PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(), PN_TUPLE_AT(f, 0)), PN_TUPLE_AT(f, 1)), PN_TUPLE_AT(f, 2));
  if (full) { PN sn = PN_TUPLE_AT(f, 3); /* hasargs: false for an eval frame */
    r = PN_PUSH(PN_PUSH(PN_PUSH(r, sn), PN_NUM(PN_IS_STR(sn) && !strcmp(PN_STR_PTR(sn), "(eval)") ? 0 : 1)), PN_NIL);
    /* evaltext, is_require, hints, bitmask, hinthash: perl's 11 elements */
    r = PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(r, PN_NIL), PN_NIL), PN_ZERO), PN_STR0), PN_NIL); }
  return r;
}
/* MSG without a trailing newline gets " at FILE line N.\n" (an empty message the DEFAULT text) */
static PN p5_locmsg(Potion *P, PN msg, const char *dflt) {
  PN text = PN_IS_STR(msg) && PN_STR_LEN(msg) ? msg : PN_STR(dflt);
  PN full;
  if (PN_STR_PTR(text)[PN_STR_LEN(text) - 1] == '\n') return text;
  /* strdup: PN_STR_PTR() gives a char* into a GC string; potion_str_format() measures,
   * then allocates (a GC may run), which moves text/p5_locfile and dangles the raw char*
   * on the second vsnprintf pass. The C-malloc'd copies survive the collection. */
  PN sfx = p5_lastfh_suffix(P); /* ", <$fh> line 3" */
  char *x = strdup(PN_IS_STR(sfx) ? PN_STR_PTR(sfx) : "");
  char *t = strdup(PN_STR_PTR(text));
  char *f = PN_IS_STR(p5_locfile) ? strdup(PN_STR_PTR(p5_locfile)) : NULL;
  if (f && p5_locline > 0)
    full = potion_str_format(P, "%s at %s line %ld%s.\n", t, f, p5_locline, x);
  else
    full = potion_str_format(P, "%s\n", t);
  free(t);
  free(x);
  if (f) free(f);
  return potion_str2(P, PN_STR_PTR(full), PN_STR_LEN(full)); /* interned: p5 'eq' compares identities */
}

/* $SIG{__WARN__} / $SIG{__DIE__}: the handler is a code ref in the lobby table %SIG (the parser
 * defines it as a lobby global, p5_vn). It is disabled while it runs, as in perl. */
static int p5_sig_call(Potion *P, const char *name, PN text) {
  PN k = potion_str(P, "%SIG"), tbl, h;
  if (p5_in_sig || potion_bind(P, P->lobby, k) == PN_NIL) return 0;
  tbl = potion_send(P->lobby, k);
  if (!PN_IS_PTR(tbl) || PN_TYPE(tbl) != PN_TTABLE) return 0;
  h = potion_send(tbl, PN_STR("at"), potion_str(P, name));
  if (PN_IS_STR(h) && PN_STR_LEN(h) && strcmp(PN_STR_PTR(h), "DEFAULT") && strcmp(PN_STR_PTR(h), "IGNORE")) {
    /* $SIG{__WARN__} = 'warnhook': the sub of that name (an unqualified name is main's) */
    char nb[256];
    PN s;
    snprintf(nb, sizeof nb, "%s", PN_STR_PTR(h));
    s = p5_sub_get(P, potion_str(P, nb));
    if (s == PN_NIL && !strstr(nb, "::")) s = p5_sub_get(P, PN_STRCAT("main::", nb));
    if (s == PN_NIL && !strncmp(nb, "main::", 6)) s = p5_sub_get(P, potion_str(P, nb + 6));
    if (s == PN_NIL && !strncmp(nb, "::", 2)) {
      s = p5_sub_get(P, PN_STRCAT("main", nb));
      if (s == PN_NIL) s = p5_sub_get(P, potion_str(P, nb + 2));
    }
    h = s;
  }
  if (!PN_IS_PTR(h) || PN_TYPE(h) != PN_TCLOSURE) return 0;
  p5_in_sig = 1;
  potion_send(h, PN_STR("p5callv"), PN_PUSH(PN_TUP0(), text));
  p5_in_sig = 0;
  return 1;
}

/* alarm N: SIGALRM after N seconds. The C handler only notes it; a blocking read of a handle is interrupted (no
   SA_RESTART) and runs $SIG{ALRM} (p5_sig_dispatch), whose die leaves the read. Without a handler the process
   ends like perl's (killed by SIGALRM) */
#ifndef _WIN32
static volatile sig_atomic_t p5_alrm_pending;
static void p5_alrm_handler(int sig) { (void)sig; p5_alrm_pending = 1; }
#endif
static PN p5_alarm(Potion *P, PN cl, PN self, PN n) {
#ifndef _WIN32
  struct sigaction sa;
  long secs = PN_IS_INT(n) ? PN_INT(n) : n == PN_NIL || n == PN_P5NOARG ? 0 : (long)PN_DBL(potion_send(n, PN_STR("number")));
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = p5_alrm_handler;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGALRM, &sa, NULL);
  return PN_NUM(alarm(secs < 0 ? 0 : (unsigned)secs));
#else
  return PN_ZERO;
#endif
}
void p5_sig_dispatch(Potion *P) {
#ifndef _WIN32
  if (!p5_alrm_pending) return;
  p5_alrm_pending = 0;
  if (!p5_sig_call(P, "ALRM", PN_STR("ALRM"))) { signal(SIGALRM, SIG_DFL); raise(SIGALRM); }
#endif
}

/* the operand of die: a reference or an object (die { code => 42 }, die MyErr->new(..)) is $@ itself, no position text */
static PN p5_dieref(Potion *P, PN self, PN msg) {
  PN v = msg != PN_NIL ? msg : (self != P->lobby ? self : PN_NIL);
  if (PN_IS_PTR(v) && !PN_IS_STR(v) && !PN_IS_DBL(v) && !PN_IS_BIG(v) && v != PN_TRUE && v != PN_FALSE) return v;
  return PN_NIL;
}
static PN p5_die(Potion *P, PN cl, PN self, PN msg) {
  PN ref = p5_dieref(P, self, msg), m = p5_msg(self, msg), text;
  if (ref == PN_NIL && (!PN_IS_STR(m) || PN_STR_LEN(m) == 0)) { /* die / die "": the error in $@ goes on */
    PN err = potion_send(P->lobby, PN_STR("$@"));
    if (PN_IS_PTR(err) && !PN_IS_STR(err) && p5_dieref(P, self, err) != PN_NIL) {
      PN pr = p5_method_of(P, err, "PROPAGATE"); /* $@->PROPAGATE(FILE, LINE) is the new error, else the reference itself */
      ref = pr != PN_NIL ? potion_send(pr, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(err),
              PN_IS_STR(p5_locfile) ? p5_locfile : PN_STR("-")), PN_NUM(p5_locline))) : err;
    } else if (PN_IS_STR(err) && PN_STR_LEN(err) > 0)
      m = PN_STRCAT(PN_STR_PTR(err), "\t...propagated");
  }
  text = ref != PN_NIL ? ref : p5_locmsg(P, m, "Died");
  p5_sig_call(P, "__DIE__", text); /* a handler that returns lets the die go on */
  if (eval_top) {
    p5_set_errsv(P, text);
    longjmp(eval_top->jb, 1);
  }
  { PN str = p5_tostr(P, text), bat = potion_send(P->lobby, PN_STR("$P5::BEGIN_AT"));
    if (PN_IS_STR(str)) p5_fputs(P, str, stderr);
    if (PN_IS_STR(bat)) fprintf(stderr, "BEGIN failed--compilation aborted at %s.\n", PN_STR_PTR(bat)); }
  if (PN_SYNTAX(P) == MODE_P6) {
    potion_destroy(P); /* p6's die shares this path: an uncaught exception exits 1, like raku */
    exit(1);
  }
  { /* perl's exit code of an uncaught die: $! (errno), else $? >> 8, else 255 */
    long bang = p5_ival(P, potion_send(P->lobby, PN_STR("$!"))) & 255;
    long query = (p5_ival(P, potion_send(P->lobby, PN_STR("$?"))) >> 8) & 255;
    potion_destroy(P);
    exit(bang ? (int)bang : query ? (int)query : 255); }
}

static PN p5_dieref(Potion *P, PN self, PN msg);
static PN p5_warn(Potion *P, PN cl, PN self, PN msg) {
  PN ref = p5_dieref(P, self, msg), m = p5_msg(self, msg), text;
  if (ref != PN_NIL) { /* warn $ref: the handler gets the reference */
    if (p5_sig_call(P, "__WARN__", ref)) return PN_TRUE;
    { PN str = p5_tostr(P, ref); p5_fputs(P, str, stderr); fputs("\n", stderr); }
    return PN_TRUE;
  }
  if (!PN_IS_STR(m) || PN_STR_LEN(m) == 0) { /* warn "" / warn: $@ "\t...caught" when there is one */
    PN err = potion_send(P->lobby, PN_STR("$@"));
    if (PN_IS_STR(err) && PN_STR_LEN(err) > 0) m = PN_STRCAT(PN_STR_PTR(err), "\t...caught");
  }
  text = p5_locmsg(P, m, "Warning: something's wrong");
  if (p5_sig_call(P, "__WARN__", text)) return PN_TRUE;
  p5_fputs(P, text, stderr);
  return PN_TRUE;
}

/* wantarray: the call site sets the context (p5want: 1 list, 0 scalar), a sub that asks takes it at entry
 * and resets it, so a call without an annotation is a list call */
static int p5_want = 1;
static PN p5_want_set(Potion *P, PN cl, PN self, PN ctx) {
  p5_want = PN_IS_INT(ctx) ? (int)PN_INT(ctx) : 1;
  return ctx;
}
static PN p5_want_end(Potion *P, PN cl, PN self, PN a, PN b) {
  p5_want = 1;
  return a == PN_NUM(0) ? p5_listret_scalar(b) : b; /* $n = f(): the count of a list result */
}
void p5_want_put(int w) { p5_want = w; } /* the context of the next call (method combinations: before/after are void) */
int p5_want_ctx(void) { return p5_want; } /* the context of the running sub when it did not take it (p5wantget) */
static PN p5_want_get(Potion *P, PN cl, PN self) {
  int w = p5_want;
  p5_want = 1;
  return w == 2 ? PN_NIL : w == 0 ? PN_FALSE : PN_NUM(w); /* 2: void; scalar is false but defined (a string result would be called by the VM); scalar is the empty string (false but defined) */
}

/* system(CMD): run through sh -c, $? is the wait status; the stdio buffer is flushed first */
static PN p5_set_status(Potion *P, int st) {
  potion_define_global(P, PN_STR("$?"), PN_NUM(st));
  return PN_NUM(st);
}
/* %ENV is a lobby table filled from environ at startup; before a child process starts it is copied back */
#ifdef __APPLE__
# include <crt_externs.h>
# define environ (*_NSGetEnviron())
#elif !defined(_WIN32)
extern char **environ;
#endif
#ifdef _WIN32
# define p5_setenv(k, v) _putenv_s(k, v)
#else
# define p5_setenv(k, v) setenv(k, v, 1)
#endif
static int p5_env_ready;
void p5_env_sync(Potion *P) {
  PN env, keys;
  PN_SIZE i;
  if (!p5_env_ready) return; /* %ENV was never mentioned: the process environment is as it was */
  env = potion_send(P->lobby, PN_STR("%ENV"));
  if (!PN_IS_PTR(env) || PN_TYPE(env) != PN_TTABLE) return;
  keys = potion_send(env, PN_STR("keys"));
  if (!PN_IS_TUPLE(keys)) return;
#ifndef _WIN32
  { /* no clearenv on the BSDs and macOS: unset every variable */
    char name[256];
    while (environ && environ[0]) {
      const char *eq = strchr(environ[0], '=');
      size_t n = eq ? (size_t)(eq - environ[0]) : 0;
      if (!n || n >= sizeof name) break;
      memcpy(name, environ[0], n); name[n] = 0;
      if (unsetenv(name) != 0) break;
    }
  }
#endif
  for (i = 0; i < PN_TUPLE_LEN(keys); i++) {
    PN k = PN_TUPLE_AT(keys, i), v = potion_send(env, PN_STR("at"), k);
    k = p5_tostr(P, k);
    v = p5_tostr(P, v);
    if (PN_IS_STR(k) && PN_IS_STR(v) && PN_STR_LEN(k)) p5_setenv(p5_cstr(P, k), p5_cstr(P, v));
  }
}
static PN p5_system(Potion *P, PN cl, PN self, PN cmd) {
  int st;
  p5_env_sync(P);
  cmd = p5_tostr(P, cmd);
  if (!PN_IS_STR(cmd)) return PN_NUM(-1);
  if (!PN_STR_LEN(cmd)) { p5_set_status(P, -1); return PN_NUM(-1); } /* system(): no command */
  fflush(stdout);
  st = system(p5_cstr(P, cmd));
  p5_sig_dispatch(P); /* an alarm during the command */
  return p5_set_status(P, st);
}
/* fork: the child's pid in the parent, 0 in the child, undef and $! on failure (Windows has no fork). Every stdio
   buffer is flushed first, as perl does, else the child writes out the parent's pending output a second time. */
static PN p5_fork(Potion *P, PN cl, PN self) {
#ifdef _WIN32
  potion_define_global(P, PN_STR("$!"), PN_STR(strerror(ENOSYS)));
  return PN_NIL;
#else
  pid_t pid;
  fflush(NULL);
  pid = fork();
  if (pid < 0) { potion_define_global(P, PN_STR("$!"), PN_STR(strerror(errno))); return PN_NIL; }
  if (pid == 0) potion_define_global(P, PN_STR("$$"), PN_NUM((long)getpid()));
  return PN_NUM((long)pid);
#endif
}
/* waitpid(PID, FLAGS) / wait: the pid of the reaped child (0 for WNOHANG and none ready), -1 without children;
   $? is the wait status */
static PN p5_waitpid(Potion *P, PN cl, PN self, PN pid, PN flags) {
#ifdef _WIN32
  potion_define_global(P, PN_STR("$!"), PN_STR(strerror(ECHILD)));
  return PN_NUM(-1);
#else
  int st = 0;
  pid_t r = waitpid((pid_t)p5_ival(P, pid), &st,
                    flags == PN_NIL || flags == PN_P5NOARG ? 0 : (int)p5_ival(P, flags));
  if (r < 0) { potion_define_global(P, PN_STR("$!"), PN_STR(strerror(errno))); p5_set_status(P, -1); }
  else if (r > 0) p5_set_status(P, st);
  return PN_NUM((long)r);
#endif
}
static PN p5_wait(Potion *P, PN cl, PN self) {
  return p5_waitpid(P, cl, self, PN_NUM(-1), PN_NIL);
}
/* readpipe(CMD), `CMD`: the output of the command */
static PN p5_readpipe(Potion *P, PN cl, PN self, PN cmd) {
  FILE *fp;
  p5_env_sync(P);
  char buf[4096], *acc = NULL;
  size_t n, len = 0;
  PN out;
  cmd = p5_tostr(P, cmd);
  if (!PN_IS_STR(cmd)) return PN_NIL;
  fflush(stdout);
  fp = popen(p5_cstr(P, cmd), "r");
  if (!fp) { p5_set_status(P, -1); return PN_NIL; }
  while ((n = fread(buf, 1, sizeof buf, fp)) > 0) { /* a malloc'ed buffer: the output may have NUL bytes */
    char *na = realloc(acc, len + n + 1);
    if (!na) { free(acc); potion_allocation_error(); }
    acc = na; memcpy(acc + len, buf, n); len += n;
  }
  p5_set_status(P, pclose(fp));
  out = p5_chars(P, acc ? acc : "", len); /* interned: p5 eq compares identities */
  free(acc);
  return out;
}

/* unlink LIST: the number of files removed (the parser pads the call to 6 arguments with nil) */
static PN p5_unlink(Potion *P, PN cl, PN self, PN a, PN b, PN c, PN d, PN e, PN f) {
  PN args[6] = { a, b, c, d, e, f };
  long i, n = 0;
  for (i = 0; i < 6; i++) {
    PN_SIZE j, m = PN_IS_TUPLE(args[i]) ? PN_TUPLE_LEN(args[i]) : 1; /* unlink @files / unlink map {..} LIST: a list argument */
    for (j = 0; j < m; j++) {
      PN x = PN_IS_TUPLE(args[i]) ? PN_TUPLE_AT(args[i], j) : args[i];
      PN v = x == PN_NIL || x == PN_P5NOARG ? PN_NIL : p5_tostr(P, x);
      if (PN_IS_STR(v) && unlink(p5_cstr(P, v)) == 0) n++;
    }
  }
  return PN_NUM(n);
}

/* kill SIGNAL, LIST: the number of processes signalled. SIGNAL is a number or a name (TERM, SIGTERM); a negative one
   ("-TERM", -15) signals process groups; 0 only checks that the process exists. The parser pads the call to 7 arguments
   with nil, a list argument (kill 0, @pids) is spread. Windows has no signals: only kill 0 of the own process counts. */
static int p5_signum(const char *s) {
  static const struct { const char *n; int v; } sigs[] = {
#ifndef _WIN32
    { "HUP", SIGHUP }, { "QUIT", SIGQUIT }, { "TRAP", SIGTRAP }, { "KILL", SIGKILL }, { "USR1", SIGUSR1 }, { "USR2", SIGUSR2 },
    { "PIPE", SIGPIPE }, { "ALRM", SIGALRM }, { "CHLD", SIGCHLD }, { "CONT", SIGCONT }, { "STOP", SIGSTOP }, { "TSTP", SIGTSTP },
    { "TTIN", SIGTTIN }, { "TTOU", SIGTTOU }, { "BUS", SIGBUS },
#endif
    { "INT", SIGINT }, { "ILL", SIGILL }, { "ABRT", SIGABRT }, { "FPE", SIGFPE }, { "SEGV", SIGSEGV }, { "TERM", SIGTERM },
    { 0, 0 } };
  int i;
  if (!strncmp(s, "SIG", 3)) s += 3;
  for (i = 0; sigs[i].n; i++) if (!strcmp(s, sigs[i].n)) return sigs[i].v;
  return -1;
}
static PN p5_kill(Potion *P, PN cl, PN self, PN sig, PN a, PN b, PN c, PN d, PN e, PN f) {
  PN args[6] = { a, b, c, d, e, f };
  long i, n = 0, signo, group = 0;
  if (PN_IS_INT(sig)) signo = PN_INT(sig);
  else {
    PN s = sig == PN_NIL || sig == PN_P5NOARG ? PN_NIL : p5_tostr(P, sig);
    char buf[32];
    const char *t;
    snprintf(buf, sizeof buf, "%s", PN_IS_STR(s) ? PN_STR_PTR(s) : "");
    t = buf;
    if (*t == '-') { group = 1; t++; }
    if (isdigit((unsigned char)*t)) signo = atol(t);
    else if ((signo = p5_signum(t)) < 0) {
      char msg[64];
      snprintf(msg, sizeof msg, "Unrecognized signal name \"%s\"", t);
      return potion_send(P->lobby, PN_STR("die"), potion_str(P, msg));
    }
  }
  if (signo < 0) { group = 1; signo = -signo; }
  for (i = 0; i < 6; i++) {
    PN_SIZE j, m = PN_IS_TUPLE(args[i]) ? PN_TUPLE_LEN(args[i]) : 1;
    for (j = 0; j < m; j++) {
      PN x = PN_IS_TUPLE(args[i]) ? PN_TUPLE_AT(args[i], j) : args[i];
      long pid;
      if (x == PN_NIL || x == PN_P5NOARG) continue;
      if (!PN_IS_INT(x) && !PN_IS_DBL(x)) { /* a string must be an integer: never turn a handle or "abc" into 0, the process group */
        PN s = p5_tostr(P, x);
        const char *t = PN_IS_STR(s) ? PN_STR_PTR(s) : "";
        char *end;
        while (isspace((unsigned char)*t)) t++;
        strtol(t, &end, 10);
        while (isspace((unsigned char)*end)) end++;
        if (end == t || *end || !(isdigit((unsigned char)*t) || ((*t == '-' || *t == '+') && isdigit((unsigned char)t[1]))))
          return potion_send(P->lobby, PN_STR("die"), PN_STR("Can't kill a non-numeric process ID"));
      }
      pid = p5_ival(P, x);
#ifndef _WIN32
      if (kill(group ? -pid : pid, (int)signo) == 0) n++;
      else potion_define_global(P, PN_STR("$!"), potion_str(P, strerror(errno)));
#else
      if (signo == 0 && pid == (long)getpid()) n++;
#endif
    }
  }
  return PN_NUM(n);
}
/* study: a no-op since perl 5.16 that returns true */
static PN p5_study(Potion *P, PN cl, PN self, PN x) { return PN_NUM(1); }

/* umask(MASK) sets the mask and returns the old one; umask() only reads it */
static PN p5_umask(Potion *P, PN cl, PN self, PN a) {
  mode_t old;
  if (PN_IS_INT(a)) return PN_NUM((long)umask((mode_t)PN_INT(a) & 0777));
  old = umask(0);
  umask(old);
  return PN_NUM((long)old);
}

/* `CMD` in list context: the output lines */
static PN p5_readpipelist(Potion *P, PN cl, PN self, PN cmd) {
  PN all = p5_readpipe(P, cl, self, cmd), out = PN_TUP0();
  const char *s, *nl;
  long len, pos = 0;
  if (!PN_IS_STR(all)) return out;
  s = PN_STR_PTR(all); len = PN_STR_LEN(all);
  while (pos < len) {
    nl = memchr(s + pos, '\n', len - pos);
    long n = nl ? nl - (s + pos) + 1 : len - pos;
    out = PN_PUSH(out, potion_str2(P, PN_STR_PTR(all) + pos, n)); /* all may have moved: re-read the pointer */
    pos += n;
    s = PN_STR_PTR(all);
  }
  return out;
}

/* a lobby table from key, value pairs */
static PN p5_pairs_table(Potion *P, const char *const *kv) {
  PN t = PN_TUP0();
  for (; kv[0]; kv += 2) { t = PN_PUSH(t, potion_str(P, kv[0])); t = PN_PUSH(t, potion_str(P, kv[1])); }
  return potion_send(t, PN_STR("table"));
}
/* %Config: the values the roast5 tests look at */
static void p5_config_init(Potion *P) {
  static const char *const kv[] = {
#ifdef _WIN32
    "osname", "MSWin32", "path_sep", ";", "archname", "MSWin32-x64", "d_link", "", "d_symlink", "", "d_readlink", "",
    "d_fchmod", "", "d_fchown", "",
#else
    "osname", "linux", "path_sep", ":", "archname", "x86_64-linux", "d_link", "define", "d_symlink", "define",
    "d_readlink", "define", "d_fchmod", "define", "d_fchown", "define", "i_pwd", "define",
#endif
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    "byteorder", "87654321",
#else
    "byteorder", "12345678",
#endif
    "useperlio", "define", "doublesize", "8", "useffi", "define", /* cperl: extern sub, ffi:: */ "intsize", "4", "longsize", "8", "ivsize", "8", "uvsize", "8", "shortsize", "2", "ptrsize", "8", "nvsize", "8",
    "cc", "cc", "ccflags", "-DPERL_DISABLE_PMC", "extensions", "Fcntl File/Glob IO ", /* the extensions p2 provides natively */
    "osvers", "", "myuname", "", "d_truncate", "define", "d_ftruncate", "define",
    "version", "5.42.0", "PERL_VERSION", "42", "PERL_REVISION", "5", "perl_patchlevel", "", "sig_name", "ZERO HUP INT QUIT ILL TRAP ABRT BUS FPE KILL USR1 SEGV USR2 PIPE ALRM TERM",
    0, 0 };
  potion_define_global(P, PN_STR("%Config"), p5_pairs_table(P, kv));
}
/* %ENV and %Config are built when a program mentions them (p5envinit, called by the parser): the startup of
 * every other program allocates the same whatever the size of its environment */
static PN p5_env_init(Potion *P, PN cl, PN self) {
  PN t = PN_TUP0();
  if (p5_env_ready) return PN_NIL;
  p5_env_ready = 1;
  p5_config_init(P);
  char **e;
  for (e = environ; e && *e; e++) {
    const char *eq = strchr(*e, '=');
    if (!eq || eq == *e) continue;
    { PN kv = p5_chars(P, *e, (size_t)(eq - *e)); t = PN_PUSH(t, kv); kv = p5_chars(P, eq + 1, strlen(eq + 1)); t = PN_PUSH(t, kv); }
  }
  potion_define_global(P, PN_STR("%ENV"), potion_send(t, PN_STR("table")));
  if (potion_bind(P, P->lobby, PN_STR("%SIG")) == PN_NIL) /* the signal and warn/die handlers, read by p5_sig_call */
    potion_define_global(P, PN_STR("%SIG"), potion_table_empty(P));
  return PN_NIL;
}

/* $!{ENAME}: true when $! is the message of that errno (the text is what $! holds here) */
static const struct { const char *n; int e; } p5_errno_tab[] = {
    {"EPERM", EPERM}, {"ENOENT", ENOENT}, {"ESRCH", ESRCH}, {"EINTR", EINTR}, {"EIO", EIO}, {"ENXIO", ENXIO}, {"E2BIG", E2BIG},
    {"ENOEXEC", ENOEXEC}, {"EBADF", EBADF}, {"ECHILD", ECHILD}, {"EAGAIN", EAGAIN}, {"ENOMEM", ENOMEM}, {"EACCES", EACCES},
    {"EFAULT", EFAULT}, {"EBUSY", EBUSY}, {"EEXIST", EEXIST}, {"EXDEV", EXDEV}, {"ENODEV", ENODEV}, {"ENOTDIR", ENOTDIR},
    {"EISDIR", EISDIR}, {"EINVAL", EINVAL}, {"ENFILE", ENFILE}, {"EMFILE", EMFILE}, {"ENOTTY", ENOTTY}, {"EFBIG", EFBIG},
    {"ENOSPC", ENOSPC}, {"ESPIPE", ESPIPE}, {"EROFS", EROFS}, {"EMLINK", EMLINK}, {"EPIPE", EPIPE}, {"EDOM", EDOM},
    {"ERANGE", ERANGE}, {"ENOTEMPTY", ENOTEMPTY}, {"ENAMETOOLONG", ENAMETOOLONG}, {"ELOOP", ELOOP}, {"ENOSYS", ENOSYS},
    {"EWOULDBLOCK", EWOULDBLOCK}, {"EINPROGRESS", EINPROGRESS}, {"ECONNREFUSED", ECONNREFUSED}, {"ETIMEDOUT", ETIMEDOUT},
    {"ENOTSOCK", ENOTSOCK}, {"EADDRINUSE", EADDRINUSE}, {"ECONNRESET", ECONNRESET}, {"EDEADLK", EDEADLK}, {"ENOLCK", ENOLCK},
    {"EILSEQ", EILSEQ}, {"EOVERFLOW", EOVERFLOW}, {"ENOTSUP", ENOTSUP}, {"EOPNOTSUPP", EOPNOTSUPP}, {"ETXTBSY", ETXTBSY}, {0, 0}
};
/* Errno::ENOENT: the number of an errno name, undef for an unknown one (lib Errno.pm of syn/syntax-p5.y) */
static PN p5_errnum(Potion *P, PN cl, PN self, PN name) {
  PN nm = p5_tostr(P, name);
  int i;
  if (!PN_IS_STR(nm)) return PN_NIL;
  for (i = 0; p5_errno_tab[i].n; i++) if (!strcmp(p5_errno_tab[i].n, PN_STR_PTR(nm))) return PN_NUM(p5_errno_tab[i].e);
  return PN_NIL;
}
static PN p5_errnoname(Potion *P, PN cl, PN self, PN name) {
#define tab p5_errno_tab
  PN cur = potion_send(P->lobby, PN_STR("$!")), nm = p5_tostr(P, name);
  int i;
  if (!PN_IS_STR(cur) || !PN_IS_STR(nm)) return PN_STR0;
  for (i = 0; tab[i].n; i++)
    if (!strcmp(tab[i].n, PN_STR_PTR(nm))) {
      const char *msg = strerror(tab[i].e);
      return PN_STR_LEN(cur) == strlen(msg) && !memcmp(PN_STR_PTR(cur), msg, PN_STR_LEN(cur)) ? PN_NUM(tab[i].e) : PN_STR0;
    }
  return PN_STR0;
#undef tab
}

void p5_eval_init(Potion *P) {
  potion_method(P->lobby, "alarm", p5_alarm, "n=o");
  P->syntax_error_hook = p5_syntax_error_hook;
  potion_method(P->lobby, "p5envinit", p5_env_init, 0);
  potion_method(P->lobby, "p5errnoname", p5_errnoname, "name=o");
  potion_method(P->lobby, "p5errnum", p5_errnum, "name=o");
  potion_define_global(P, PN_STR("%INC"), potion_send(PN_TUP0(), PN_STR("table")));
  potion_method(P->lobby, "readpipelist", p5_readpipelist, "cmd=o");
  potion_method(P->lobby, "unlink", p5_unlink, "a=o,b=o,c=o,d=o,e=o,f=o");
  potion_method(P->lobby, "kill", p5_kill, "sig=o,a=o,b=o,c=o,d=o,e=o,f=o");
  potion_method(P->lobby, "study", p5_study, "|x=o");
  potion_method(P->lobby, "p5evalstrh", p5_evalstrh, "idx=o|names=o,refs=o");
  potion_method(P->lobby, "umask", p5_umask, "a=o");
  potion_method(P->lobby, "system", p5_system, "cmd=o");
  potion_method(P->lobby, "readpipe", p5_readpipe, "cmd=o");
  potion_method(P->lobby, "fork", p5_fork, 0);
  potion_method(P->lobby, "wait", p5_wait, 0);
  potion_method(P->lobby, "waitpid", p5_waitpid, "pid=o,flags=o");
  potion_define_global(P, PN_STR("$?"), PN_NUM(0));
  potion_define_global(P, PN_STR("$$"), PN_NUM((long)getpid()));
  potion_method(P->lobby, "p5eval", p5_eval, "block=&");
  potion_method(P->lobby, "p5evalstr", p5_evalstr, "|names=o,refs=o");
  potion_method(P->lobby, "p5synfail", p5_synfail, "msg=o,line=o,file=o,eof=o");
  potion_method(P->lobby, "p5do", p5_do, "block=&");
  potion_method(P->lobby, "do", p5_dofile, "file=o");
  potion_method(P->lobby, "p5requirefile", p5_requirefile, "file=o");
  potion_method(P->lobby, "p5requirever", p5_requirever, "text=o,vstr=o");
  potion_method(P->lobby, "p5noversion", p5_noversion, "text=o,vstr=o");
  potion_method(P->lobby, "require", p5_require, "x=o");
  potion_method(P->lobby, "p5corerequire", p5_corerequire, "x=o");
  potion_method(P->lobby, "p5endstatus", p5_endstatus, "x=o");
  potion_method(P->lobby, "p5requiresoft", p5_requiresoft, "file=o,at=o|found=o");
  potion_method(P->lobby, "p5evalpkg", p5_evalpkg, "code=o,pkg=o");
  potion_method(P->lobby, "p5beginfail", p5_beginfail, "err=o,at=o");
  potion_method(P->lobby, "p5requirestatic", p5_requirestatic, "file=o");
  potion_method(P->lobby, "caller", p5_caller, "|n=o");
  potion_method(P->lobby, "p5evglobals", p5_evglobals, "names=o,refs=o");
  potion_method(P->lobby, "p5setlocf", p5_setlocf, "file=o,line=o,pkg=o,frame=o");
  potion_method(P->lobby, "p5callerenter", p5_callerenter, "name=o");
  potion_method(P->lobby, "die",  p5_die, "|msg=o");
  potion_method(P->lobby, "p5setloc", p5_setloc, "file=o,line=o");
  potion_method(P->lobby, "p5want", p5_want_set, "ctx=o");
  potion_method(P->lobby, "p5wantget", p5_want_get, 0);
  potion_method(P->lobby, "p5wantend", p5_want_end, "a=o,b=o");
  potion_method(P->lobby, "warn",  p5_warn, "|msg=o");
  potion_define_global(P, PN_STR("$@"), PN_STR(""));
}
