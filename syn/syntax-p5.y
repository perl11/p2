# -*- mode: antlr; tab-width:8 -*-
#
# syntax-p5.y
# perl5 tokens and grammar
#
# (c) 2009 _why
# (c) 2013-2014 by perl11.com
#

%{
#include <errno.h>
static int yy_uni(struct _GREG *G, int first);
static int p5_qgd_open(struct _GREG *G);
static int p5_globchars(const char *s);
static int p5_qgd_at(struct _GREG *G);
static int p5_rxad_open(struct _GREG *G);
static int p5_rxad_at(struct _GREG *G);
static int p5_indir_ok(struct _GREG *G, const char *nm);
static int p5_mop_mark(struct _GREG *G);
static int p5_mop_step(struct _GREG *G, int kind);
static int p5_mop_done(struct _GREG *G, int kind);
static int p5_lb_not_hashref(struct _GREG *G);
static int p5_bm_hit(struct _GREG *G, int id);
static int p5_bm_begin(struct _GREG *G, int id);
static int p5_bm_done(struct _GREG *G, int ok);
static void p5_bm_reset(struct _GREG *G);
static int p5_lb_bare_block_guard(struct _GREG *G);
static int p5_nw_push(struct _GREG *G);
static int p5_nw_pop(int ok);
static int p5_nw_word_ok(struct _GREG *G);
#include <ctype.h>
#ifndef P2
# define P2
#endif
#include "p2.h"
#include "internal.h"
#include "khash.h"
#include "table.h"
/* a syntax error inside eval "string" is caught (sets $@, p5synfail in lib/p5/p5eval.c) */
static int p5_synfail(Potion *P, int line, const char *msg, const char *file, int eof);
/* the error is in the last line of the source: perl says "at EOF" */
static int p5_at_eof(const char *s, long n) {
  long i = 0;
  while (i < n && s[i] != '\n') i++;
  for (; i < n; i++) if (s[i] != '\n' && s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != 0) return 0;
  return 1;
}
#define YY_ERROR(message) do { if (!p5_synfail(P, G->lineno, message, G->filename, p5_at_eof(G->buf + G->pos, G->limit - G->pos))) yyerror(G, message); } while (0)
#include "asm.h"
#include "ast.h"

#undef PN_AST
#undef PN_AST2
#undef PN_AST3
#undef PN_OP
static PN p5_uni_warn_at(Potion *P, const char *file, long line, const char *name, int len);
#define p5_uni_warn(P, n, l) p5_uni_warn_at(P, G->filename, G->lineno, n, l)
#define PN_AST(T, A)        potion_source(P, AST_##T, A, PN_NIL, PN_NIL, G->lineno, P->line)
#define PN_AST2(T, A, B)    potion_source(P, AST_##T, A, B, PN_NIL, G->lineno, P->line)
#define PN_AST3(T, A, B, C) potion_source(P, AST_##T, A, B, C, G->lineno, P->line)
#define PN_OP(T, A, B)      potion_source(P, T, A, B, PN_NIL, G->lineno, P->line)

#define YYSTYPE PN
#define YY_XTYPE Potion *
#define YY_XVAR P

#define YY_INPUT(buf, result, max) { \
  YY_XTYPE P = G->data; \
  if (P->yypos < PN_STR_LEN(P->input)) { \
    result = max; \
    if (P->yypos + max > PN_STR_LEN(P->input)) \
      result = (PN_STR_LEN(P->input) - P->yypos); \
    PN_MEMCPY_N(buf, PN_STR_PTR(P->input) + P->yypos, char, result); \
    if (result < max) ((char *)buf)[result] = 0; /* NUL only when it fits: yyrefill gives exactly max bytes */ \
    P->yypos += max; \
  } else { \
    result = 0; \
  } \
}

#define YY_NAME(N) p5_code_##N

#define YY_TNUM 3
#define YY_TDEC 13

#ifdef YY_DEBUG
# define YYDEBUG_PARSE   DEBUG_PARSE
# define YYDEBUG_VERBOSE DEBUG_PARSE_VERBOSE

// -Dp: GC in the parser in potion_send fails in moved PNSource objects.
// we may still hold refs in the parser to old objects, G->ss not on the stack
# define YY_SET1(G, text, count, thunk, P) \
  yyprintf((stderr, "%s %d %p:<%s>\n", thunk->name, count,(void*)yy,\
           PN_STR_PTR(potion_send(yy, PN_string, 0)))); \
  G->val[count]= yy;
#endif

#define DEF_PSRC	(P->source?P->source:PN_TUP0())
//const char *Nullch = '\0';
/* greg actions run deferred (yyDone) and allocate (PN_STRN per arg name). A push may
 * run a minor GC (tuple realloc) and move a young value: the GC updates marked owner
 * slots, including C stack slots (conservative scan), but not a register copy made
 * before the call (volatile SysV arg registers are invisible to the scan). So the
 * value is passed as a stack-local copy (compound literal) and re-read after the
 * realloc. The greg val stack is a GC root (P->parse_roots), so the object is live. */
static inline PN p5_src_push(Potion *P, YYSTYPE *v) {
  vPN(Tuple) t = PN_GET_TUPLE(DEF_PSRC);
  if (t->len >= t->alloc) {
    PN_SIZE grow = t->alloc * 2 + 3;
    PN_REALLOC(t, PN_TTUPLE, struct PNTuple, sizeof(PN) * grow);
    t->alloc = grow;
  }
  t->set[t->len] = *v;
  t->len++;
  P->source = (PN)t;
  PN_TOUCH(P->source);
  return P->source;
}
#define SRC_TPL1(x)     P->source = p5_src_push(P, &(YYSTYPE){(x)})
#define SRC_TPL2(x,y)   P->source = p5_src_push(P, &(YYSTYPE){(x)}), P->source = p5_src_push(P, &(YYSTYPE){(y)})
#define SRC_TPL3(x,y,z) P->source = p5_src_push(P, &(YYSTYPE){(x)}), P->source = p5_src_push(P, &(YYSTYPE){(y)}), P->source = p5_src_push(P, &(YYSTYPE){(z)})

static PN yylastline(struct _GREG *G, int pos);

typedef struct {
  long start;
  long end;
  long tag_start;
  long tag_len;
  long body_start;
  long body_len;
  int interpolate;
  int backtick;
  int indent; /* <<~TAG: the common leading whitespace of the body lines is removed, the terminator may be indented */
} P5Heredoc;

static long p5_line_end(const char *s, long len, long start, long *next) {
  long end = start;
  while (end < len && s[end] != '\n' && s[end] != '\r') end++;
  *next = end;
  if (*next < len && s[*next] == '\r') (*next)++;
  if (*next < len && s[*next] == '\n') (*next)++;
  return end;
}

/* Find a heredoc introducer on one source line. Quoted strings and comments
 * are skipped so eval strings containing heredocs are handled by the nested
 * p2_parse() call instead of by their outer parse. Requiring the delimiter to
 * immediately follow << also keeps ordinary spaced shift expressions such as
 * "WORD << 2" out of this lexical path. */
static int p5_ident_char(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}
static int p5_find_heredoc(const char *input, long from, long end, int *quote_state,
                           P5Heredoc *h) {
  const char *s = input;
  long i = from;
  int quote = *quote_state;
  while (i < end) {
    unsigned char c = (unsigned char)s[i];
    if (quote > 255) { /* inside q qq qw qx qr: close char, open char (bracket pairs nest) and depth */
      int close = quote & 0xff, open = (quote >> 8) & 0xff, depth = quote >> 16;
      if (c == '\\' && i + 1 < end) { i += 2; continue; }
      if (open != close && c == open) depth++;
      else if (c == close) { if (depth == 0) { quote = 0; i++; continue; } depth--; }
      quote = (depth << 16) | (open << 8) | close;
      i++;
      continue;
    }
    if (quote) {
      if (c == '\\' && i + 1 < end) i += 2; /* "\"" and '\'' */
      else {
        if (c == quote) quote = 0;
        i++;
      }
      continue;
    }
    if (c == '$' && i + 1 < end && (s[i + 1] == '"' || s[i + 1] == '\'')) { /* $" / $': variables, not string starts */
      i += 2;
      continue;
    }
    if (c == '\'' || c == '"') {
      quote = c;
      i++;
      continue;
    }
    if (c == 'q' && (i == from || !(p5_ident_char(s[i - 1]) || s[i - 1] == '$' || s[i - 1] == '@' || s[i - 1] == '%'
                                    || s[i - 1] == '&' || s[i - 1] == '>' || s[i - 1] == '{'))) {
      /* q(..) qq{..} qw<..> qx[..] qr/../: a `<<` inside (qw( <<a>> )) is no heredoc */
      long p = i + 1;
      if (p < end && (s[p] == 'q' || s[p] == 'w' || s[p] == 'x' || s[p] == 'r')) p++;
      if (p < end && !p5_ident_char(s[p])) {
        long d = p;
        while (d < end && (s[d] == ' ' || s[d] == '\t')) d++;
        if (d < end && s[d] != '=' && s[d] != ',' && s[d] != ';' && s[d] != ')' && !p5_ident_char(s[d])
            && s[d] != '\n' && s[d] != '#') {
          int open = (unsigned char)s[d];
          int close = open == '(' ? ')' : open == '[' ? ']' : open == '{' ? '}' : open == '<' ? '>' : open;
          quote = (open << 8) | close;
          i = d + 1;
          continue;
        }
      }
    }
    if (c == '#' && (i == from || s[i - 1] == ' ' || s[i - 1] == '\t')) {
      *quote_state = 0;
      return 0;
    }
    if (c == '/' && i + 1 < end) {
      /* a /.../ regex: a # or quote inside it is not a comment/string. A / is
       * a regex when preceded by an operator/paren/line start, or by a bare
       * m / qr / s / y / tr metachar directly (else it is a division a / b). */
      long r = i - 1;
      while (r >= from && (s[r] == ' ' || s[r] == '\t')) r--;
      int regex = 0;
      if (r < from) {
        regex = 1;  /* /pat/ at line start */
      } else {
        unsigned char c0 = (unsigned char)s[r];
        int ident = (c0 >= 'A' && c0 <= 'Z') || (c0 >= 'a' && c0 <= 'z') ||
                    (c0 >= '0' && c0 <= '9') || c0 == '_';
        if (!ident && c0 != '$' && c0 != '@' && c0 != '%' && c0 != ']' && c0 != ')') {
          regex = 1;  /* =, (, [ { , ; : ! & | ? ..: =~ /, ( /pat/, $x = /pat/ */
        } else if (ident) {
          long re = r;
          while (re > from && p5_ident_char(s[re - 1])) re--;
          long idlen = r - re + 1;
          const char *id = s + re;
          regex = (idlen == 1 && (id[0] == 'm' || id[0] == 's' || id[0] == 'y')) ||
                  (idlen == 2 && id[0] == 'q' && id[1] == 'r') ||
                  (idlen == 2 && id[0] == 't' && id[1] == 'r');
        }
      }
      if (regex) {
        long q = i + 1;
        int cls = 0;
        if (q < end && s[q] == '/') q++;
        else if (q < end && s[q] == ' ') q++;
        for (; q < end; q++) {
          if (s[q] == '\\' && q + 1 < end) { q++; continue; }
          if (s[q] == '[') cls = 1;
          else if (s[q] == ']') cls = 0;
          else if (s[q] == '/' && !cls) break;
        }
        if (q < end && s[q] == '/') {
          q++;
          while (q < end && ((s[q] >= 'a' && s[q] <= 'z') || (s[q] >= '0' && s[q] <= '9'))) q++;
          i = q;
          continue;
        }
      }
      i++;
      continue;
    }
    if (c != '<' || i + 2 >= end || s[i + 1] != '<') {
      i++;
      continue;
    }

    {
      long p = i + 2;
      int delimiter_quote = 0;
      h->interpolate = 1;
      h->backtick = 0;
      h->indent = 0;
      if (p < end && s[p] == '~') { h->indent = 1; p++; }  /* <<~TAG */
      if (p < end && s[p] == ' ') p++;  /* perl allows a space after << */
      if (s[p] == '\\') {
        h->interpolate = 0;
        p++;
      }
      if (p < end && (s[p] == '\'' || s[p] == '"' || s[p] == '`')) {
        delimiter_quote = (unsigned char)s[p++];
        h->interpolate = delimiter_quote == '"';
        h->backtick = delimiter_quote == '`';
      }
      h->tag_start = p;
      if (!delimiter_quote && p < end && s[p] == ';' && s[i + 2] == ';') { /* print <<;  the empty tag: the body ends at the first empty line */
        h->tag_len = 0;
        h->start = i;
        h->end = p;
        *quote_state = quote;
        return 1;
      }
      if (delimiter_quote) { /* <<"  --" / <<'END OF TEXT': everything up to the closing quote is the tag */
        while (p < end && s[p] != delimiter_quote) p++;
        if (p >= end || p == h->tag_start) {
          i += 2;
          continue;
        }
        h->tag_len = p - h->tag_start;
        p++;
      } else {
        if (p >= end || !((s[p] >= 'A' && s[p] <= 'Z') ||
                          (s[p] >= 'a' && s[p] <= 'z') || s[p] == '_')) {
          i += 2;
          continue;
        }
        while (p < end && ((s[p] >= 'A' && s[p] <= 'Z') ||
                           (s[p] >= 'a' && s[p] <= 'z') ||
                           (s[p] >= '0' && s[p] <= '9') || s[p] == '_')) p++;
        h->tag_len = p - h->tag_start;
      }
      h->start = i;
      h->end = p;
      *quote_state = quote;
      return 1;
    }
  }
  *quote_state = quote;
  return 0;
}

static int p5_find_heredoc_body(const char *input, long len, long *cursor,
                                P5Heredoc *h) {
  const char *s = input;
  long pos = *cursor;
  h->body_start = pos;
  while (pos <= len) {
    long next, end = p5_line_end(s, len, pos, &next);
    long tp = pos;
    if (h->indent) while (tp < end && (s[tp] == ' ' || s[tp] == '\t')) tp++;
    if (end - tp == h->tag_len &&
        memcmp(s + tp, s + h->tag_start, (size_t)h->tag_len) == 0) {
      h->body_len = pos - h->body_start;
      *cursor = next;
      return 1;
    }
    if (next == pos) break;
    pos = next;
  }
  return 0;
}

static PN p5_expand_heredocs(Potion *P, PN code);
static PNAsm *p5_write_heredoc(Potion *P, PNAsm * volatile out, const char *input,
                               const P5Heredoc *h) {
  long i;
  /* <<`END`: perl interpolates the body and runs it as a command: emit a `..`
     (readpipe) string, the bq rule's interpolation matches; ` and \ are escaped */
  const char quote = h->backtick ? '`' : (h->interpolate ? '"' : '\'');
  char *stripped = NULL;
  long body_start = h->body_start, body_len = h->body_len;
  if (h->indent) { /* <<~: remove the smallest indentation of the non-blank lines */
    long min = -1, pos = 0, o = 0;
    stripped = malloc((size_t)h->body_len + 1);
    if (stripped) {
      while (pos < h->body_len) {
        long ls = pos, ws = 0, le;
        while (pos < h->body_len && input[h->body_start + pos] != '\n') pos++;
        le = pos;
        while (ls + ws < le && (input[h->body_start + ls + ws] == ' ' || input[h->body_start + ls + ws] == '\t')) ws++;
        if (ls + ws < le && (min < 0 || ws < min)) min = ws;
        if (pos < h->body_len) pos++;
      }
      if (min < 0) min = 0;
      pos = 0;
      while (pos < h->body_len) {
        long ls = pos, ws = 0, le;
        while (pos < h->body_len && input[h->body_start + pos] != '\n') pos++;
        le = pos;
        if (pos < h->body_len) pos++; /* keep the newline */
        while (ws < min && ls + ws < le && (input[h->body_start + ls + ws] == ' ' || input[h->body_start + ls + ws] == '\t')) ws++;
        memcpy(stripped + o, input + h->body_start + ls + ws, (size_t)(pos - ls - ws));
        o += pos - ls - ws;
      }
      body_len = o;
      body_start = 0;
    }
  }
  const char *src = stripped ? stripped : input;
  char *nested = NULL;
  int inexpr = 0; /* inside @{[ .. ]} / ${\ .. }: code, its quotes stay */
  if (h->interpolate && !h->backtick) { /* @{[ <<E2 ]}: the heredoc of the expression is in the lines after it */
    const char *b = src + body_start, *at = NULL;
    long k;
    for (k = 0; k + 2 < body_len; k++) if (b[k] == '@' && b[k + 1] == '{' && b[k + 2] == '[') { at = b + k; break; }
    for (k = at ? (long)(at - b) : body_len; k + 1 < body_len; k++)
      if (b[k] == '<' && b[k + 1] == '<') {
        PN ex = p5_expand_heredocs(P, potion_str2(P, (char *)b, body_len));
        nested = malloc((size_t)PN_STR_LEN(ex) + 1);
        if (nested) { memcpy(nested, PN_STR_PTR(ex), (size_t)PN_STR_LEN(ex) + 1); src = nested; body_start = 0; body_len = PN_STR_LEN(ex); }
        break;
      }
  }
  out = potion_asm_write(P, out, (char *)&quote, 1);
  for (i = 0; i < body_len; i++) {
    char c = src[body_start + i];
    if (h->interpolate && !h->backtick) {
      if (c == '@' && i + 2 < body_len && src[body_start + i + 1] == '{' && src[body_start + i + 2] == '[' && (i == 0 || src[body_start + i - 1] != '\\')) inexpr++;
      else if (inexpr && c == ']' && i + 1 < body_len && src[body_start + i + 1] == '}') inexpr--;
    }
    if (h->backtick && c == '`')
      out = potion_asm_write(P, out, "\\", 1);
    else if (!h->interpolate && (c == '\'' || c == '\\'))
      out = potion_asm_write(P, out, "\\", 1);
    else if (h->interpolate && c == '"' && !inexpr) {
      long j = i;
      while (j > 0 && src[body_start + j - 1] == '\\') j--;
      if ((i - j) % 2 == 0)
        out = potion_asm_write(P, out, "\\", 1);
    }
    out = potion_asm_write(P, out, &c, 1);
  }
  free(nested);
  free(stripped);
  return potion_asm_write(P, out, (char *)&quote, 1);
}

/* ---- use constant ----
 * `use constant NAME => EXPR;` / `use constant { A => 1, B => 2 };` / `use constant LIST => (1, 2, 3);` are rewritten before the
 * parse (like the heredocs, the names must be known as subs with an empty prototype while the rest of the file is parsed:
 * `A + B` is a sum, not A(+B)). Each constant becomes `my $__cN = (EXPR); sub NAME() { $__cN }` (a list constant
 * `my @__cN` / `@__cN`) on the same line(s), so the value is evaluated once, in source order, and line numbers stay. */
static char p5_noargs[512][32];
static int p5_noargs_n;
static int p5_noargsub(const char *name, long len) {
  int i;
  /* the compile time words take no arguments: __LINE__ + 2 is a sum */
  if ((len == 8 && (!strncmp(name, "__LINE__", 8) || !strncmp(name, "__FILE__", 8)))
      || (len == 11 && !strncmp(name, "__PACKAGE__", 11)))
    return 1;
  for (i = 0; i < p5_noargs_n; i++)
    if (!strncmp(p5_noargs[i], name, len) && p5_noargs[i][len] == 0) return 1;
  return 0;
}
static void p5_note_noarg(const char *name, long len) {
  if (len > 0 && len < 32 && p5_noargs_n < 512 && !p5_noargsub(name, len)) {
    memcpy(p5_noargs[p5_noargs_n], name, len);
    p5_noargs[p5_noargs_n++][len] = 0;
  }
}
static char p5_listconsts[64][32];
static int p5_listconsts_n;
static int p5_is_listconst(const char *name, long len) { /* a list constant, also by its package qualified name */
  int i;
  const char *c;
  for (c = name + len; c > name && c[-1] != ':'; c--) ;
  len -= c - name; name = c;
  for (i = 0; i < p5_listconsts_n; i++) if (!strncmp(p5_listconsts[i], name, len) && p5_listconsts[i][len] == 0) return 1;
  return 0;
}
typedef struct { char *p; long len, cap; } P5Text;
static void p5_text_add(P5Text *t, const char *s, long n) {
  if (t->len + n + 1 > t->cap) {
    t->cap = (t->len + n + 1) * 2;
    t->p = realloc(t->p, (size_t)t->cap);
    if (!t->p) return;
  }
  memcpy(t->p + t->len, s, (size_t)n);
  t->len += n;
  t->p[t->len] = 0;
}
/* the end of the item or statement that starts at i: the index of the first , (or => when ARROW) or the closer at depth 0, or
 * END. Strings, nested brackets and # comments are skipped. */
static long p5_const_item_end(const char *s, long i, long end, int arrow) {
  int depth = 0;
  while (i < end) {
    char c = s[i];
    if (c == '\'' || c == '"' || c == '`') {
      i++;
      while (i < end && s[i] != c) { if (s[i] == '\\' && i + 1 < end) i++; i++; }
      i++;
      continue;
    }
    if (c == '#' && (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t' || s[i - 1] == '\n')) {
      while (i < end && s[i] != '\n') i++;
      continue;
    }
    if (c == '(' || c == '[' || c == '{') depth++;
    else if (c == ')' || c == ']' || c == '}') { if (depth == 0) return i; depth--; }
    else if (depth == 0 && (c == ',' || (c == ';' && !arrow))) return i;
    else if (depth == 0 && arrow && c == '=' && i + 1 < end && s[i + 1] == '>' && i > 0 && s[i - 1] != '<' && s[i - 1] != '=') return i;
    i++;
  }
  return end;
}
static int p5_const_name_ok(const char *s, long a, long b, long *na, long *nb) { /* NAME, 'NAME' or "NAME" */
  while (a < b && isspace((unsigned char)s[a])) a++;
  while (b > a && isspace((unsigned char)s[b - 1])) b--;
  if (b - a >= 2 && (s[a] == '\'' || s[a] == '"') && s[b - 1] == s[a]) { a++; b--; }
  if (b <= a || b - a >= 32 || !(isalpha((unsigned char)s[a]) || s[a] == '_')) return 0;
  { long k; for (k = a; k < b; k++) if (!(isalnum((unsigned char)s[k]) || s[k] == '_')) return 0; }
  *na = a; *nb = b;
  return 1;
}
static int p5_const_ctr;
static void p5_const_emit(P5Text *o, const char *s, const char *name, long nlen, long va, long vb, int list) {
  char hdr[96];
  int hn;
  while (va < vb && isspace((unsigned char)s[va])) va++;
  while (vb > va && isspace((unsigned char)s[vb - 1])) vb--;
  p5_const_ctr++;
  hn = snprintf(hdr, sizeof hdr, "my %c__c%d = (", list ? '@' : '$', p5_const_ctr);
  p5_text_add(o, hdr, hn);
  if (vb > va) p5_text_add(o, s + va, vb - va);
  p5_text_add(o, "); sub ", 7);
  p5_text_add(o, name, nlen);
  hn = snprintf(hdr, sizeof hdr, "() { %c__c%d } ", list ? '@' : '$', p5_const_ctr);
  p5_text_add(o, hdr, hn);
  p5_note_noarg(name, nlen);
  if (list && nlen < 32 && p5_listconsts_n < 64) { memcpy(p5_listconsts[p5_listconsts_n], name, nlen); p5_listconsts[p5_listconsts_n++][nlen] = 0; }
}
/* `sub NAME :lvalue { EXPR }` on one line: an lvalue use of NAME (`NAME() = v`, `NAME()--`, `++NAME`, `NAME += 2`)
   is the expression itself (a text rewrite before the parse, like use constant); a plain call stays a call */
static int p5_lv_idch(char c) { return isalnum((unsigned char)c) || c == '_'; }
static PN p5_expand_lvsubs(Potion *P, PN code) {
  long len = (long)PN_STR_LEN(code), i, n = 0;
  const char *in = PN_STR_PTR(code);
  char names[16][32], bodies[16][96];
  P5Text out = {0, 0, 0};
  int changed = 0;
  if (!strstr(in, "lvalue")) return code; /* (strings are NUL terminated) */
  for (i = 0; i + 4 < len && n < 16; i++) { /* the definitions */
    long b, f, q, c, e;
    if (strncmp(in + i, "sub", 3) || (i > 0 && p5_lv_idch(in[i - 1])) || (in[i + 3] != ' ' && in[i + 3] != '\t')) continue;
    b = i + 3; while (b < len && (in[b] == ' ' || in[b] == '\t')) b++;
    f = b; while (f < len && p5_lv_idch(in[f])) f++;
    if (f == b || f - b >= 32) continue;
    q = f; while (q < len && (in[q] == ' ' || in[q] == '\t')) q++;
    if (q >= len || in[q] != ':') continue;
    q++; while (q < len && (in[q] == ' ' || in[q] == '\t')) q++;
    if (strncmp(in + q, "lvalue", 6) || p5_lv_idch(in[q + 6])) continue;
    q += 6; while (q < len && (in[q] == ' ' || in[q] == '\t')) q++;
    if (q >= len || in[q] != '{') continue;
    c = q + 1; while (c < len && (in[c] == ' ' || in[c] == '\t')) c++;
    e = c; while (e < len && in[e] != '}' && in[e] != '\n' && in[e] != ';' && in[e] != '{') e++;
    if (e < len && in[e] == ';') { long t = e + 1; while (t < len && (in[t] == ' ' || in[t] == '\t')) t++; if (t < len && in[t] == '}') { long z = e; e = t; t = z; while (t > c && (in[t - 1] == ' ' || in[t - 1] == '\t')) t--; memcpy(bodies[n], in + c, (size_t)(t - c)); bodies[n][t - c] = 0; goto have; } }
    if (e >= len || in[e] != '}') continue;
    { long t = e; while (t > c && (in[t - 1] == ' ' || in[t - 1] == '\t')) t--;
      if (t == c || t - c >= 96) continue;
      memcpy(bodies[n], in + c, (size_t)(t - c)); bodies[n][t - c] = 0; }
  have:
    if (!bodies[n][0] || (bodies[n][0] != '$' && bodies[n][0] != '@' && bodies[n][0] != '%')) continue; /* a variable or element */
    memcpy(names[n], in + b, (size_t)(f - b)); names[n][f - b] = 0; n++;
  }
  if (!n) return code;
  for (i = 0; i < len; ) {
    int k, done = 0;
    if ((i == 0 || (!p5_lv_idch(in[i - 1]) && in[i - 1] != '$' && in[i - 1] != '@' && in[i - 1] != '%' && in[i - 1] != '&' && in[i - 1] != '>' && in[i - 1] != ':')))
      for (k = 0; k < n && !done; k++) {
        long nl = (long)strlen(names[k]), j, a, pre;
        if (strncmp(in + i, names[k], (size_t)nl) || (i + nl < len && p5_lv_idch(in[i + nl]))) continue;
        pre = i; while (pre > 0 && (in[pre - 1] == ' ' || in[pre - 1] == '\t')) pre--;
        if (pre >= 3 && !strncmp(in + pre - 3, "sub", 3)) continue; /* the definition */
        j = i + nl; while (j < len && (in[j] == ' ' || in[j] == '\t')) j++;
        if (j + 1 < len && in[j] == '(' && in[j + 1] == ')') { j += 2; } else if (j < len && in[j] == '(') continue; /* arguments: a call */
        a = j; while (a < len && (in[a] == ' ' || in[a] == '\t')) a++;
        if (!((a + 1 < len && ((in[a] == '+' && in[a + 1] == '+') || (in[a] == '-' && in[a + 1] == '-'))) ||
              (a < len && in[a] == '=' && in[a + 1] != '=' && in[a + 1] != '~' && in[a + 1] != '>') ||
              (a + 1 < len && strchr("+-*/.x|&", in[a]) && in[a + 1] == '=') ||
              (pre >= 2 && ((in[pre - 1] == '+' && in[pre - 2] == '+') || (in[pre - 1] == '-' && in[pre - 2] == '-'))))) continue;
        p5_text_add(&out, bodies[k], (long)strlen(bodies[k]));
        i = j; done = 1; changed = 1;
      }
    if (!done) { p5_text_add(&out, in + i, 1); i++; }
  }
  if (!changed) { free(out.p); return code; }
  { PN r = potion_str2(P, out.p, (size_t)out.len); free(out.p); return r; }
}
/* CORE::NAME is the builtin NAME (perl's way to bypass a sub of the name): a text rewrite before the parse. Kept:
   CORE::GLOBAL:: (the override names), CORE::__SUB__ / __END__ / __DATA__ (rules of their own), &CORE::name */
static PN p5_expand_core(Potion *P, PN code) {
  long len = (long)PN_STR_LEN(code), i;
  const char *in = PN_STR_PTR(code);
  P5Text out = {0, 0, 0};
  int changed = 0;
  if (!strstr(in, "CORE::")) return code; /* (strings are NUL terminated) */
  for (i = 0; i < len; ) {
    if (in[i] == 'C' && !strncmp(in + i, "CORE::", 6) && (i == 0 || (!p5_lv_idch(in[i - 1]) && in[i - 1] != ':' && in[i - 1] != '&' &&
        in[i - 1] != '$' && in[i - 1] != '@' && in[i - 1] != '%' && in[i - 1] != '*' &&
        in[i - 1] != '"' && in[i - 1] != '\'')) && /* "CORE::abs" (prototype's argument) is a string */
        (isalpha((unsigned char)in[i + 6]) || (in[i + 6] == '_' && in[i + 7] != '_')) && strncmp(in + i + 6, "GLOBAL::", 8) &&
        (strncmp(in + i + 6, "require", 7) || p5_lv_idch(in[i + 13]))) { /* CORE::require bypasses the override: rules of its own */
      i += 6; changed = 1;
      continue;
    }
    p5_text_add(&out, in + i, 1);
    i++;
  }
  if (!changed) { free(out.p); return code; }
  { PN r = potion_str2(P, out.p, (size_t)out.len); free(out.p); return r; }
}
static PN p5_expand_constants(Potion *P, PN code) {
  long len = (long)PN_STR_LEN(code), pos = 0;
  char *in = malloc((size_t)len + 1);
  P5Text out = {0, 0, 0};
  int in_pod = 0, changed = 0;
  if (!in) return code;
  memcpy(in, PN_STR_PTR(code), (size_t)len);
  in[len] = 0;
  while (pos < len) {
    long e = pos, k = pos;
    while (e < len && in[e] != '\n') e++;
    if (in[pos] == '=' && isalpha((unsigned char)in[pos + 1])) in_pod = strncmp(in + pos, "=cut", 4) != 0;
    else if (in_pod && e - pos >= 4 && !strncmp(in + pos, "=cut", 4)) in_pod = 0;
    if (!in_pod && (!strncmp(in + pos, "__END__", 7) || !strncmp(in + pos, "__DATA__", 8) ||
                    !strncmp(in + pos, "CORE::__END__", 13) || !strncmp(in + pos, "CORE::__DATA__", 14))) break;
    while (k < e && (in[k] == ' ' || in[k] == '\t')) k++;
    if (!in_pod && strncmp(in + k, "use constant", 12)) { /* a statement start inside the line: after ; { or } */
      long j;
      for (j = k; j + 12 < e; j++)
        if (!strncmp(in + j, "use constant", 12)) {
          long b = j - 1;
          while (b >= k && (in[b] == ' ' || in[b] == '\t')) b--;
          if (b >= k && (in[b] == ';' || in[b] == '{' || in[b] == '}')) { k = j; break; }
        }
    }
    if (!in_pod && e - k > 12 && !strncmp(in + k, "use constant", 12) && (in[k + 12] == ' ' || in[k + 12] == '\t' || in[k + 12] == '{')) {
      long b = k + 12, send, na, nb;
      long nl = 0, q;
      P5Text rep = {0, 0, 0};
      int ok = 1;
      while (b < len && (in[b] == ' ' || in[b] == '\t' || in[b] == '\n')) b++;
      if (in[b] == '{') { /* the hash form: pairs at depth 1 */
        long c = b + 1, close = c;
        int depth = 1;
        while (close < len && depth > 0) { /* the matching } */
          char ch = in[close];
          if (ch == '\'' || ch == '"') { close++; while (close < len && in[close] != ch) { if (in[close] == '\\') close++; close++; } }
          else if (ch == '{' || ch == '(' || ch == '[') depth++;
          else if (ch == '}' || ch == ')' || ch == ']') depth--;
          if (depth > 0) close++;
        }
        send = close + 1;
        while (send < len && (in[send] == ' ' || in[send] == '\t')) send++;
        if (close >= len || in[send] != ';') ok = 0;
        while (ok && c < close) {
          long ne, ve, vs2;
          for (;;) { /* blanks and # comments between the pairs */
            while (c < close && isspace((unsigned char)in[c])) c++;
            if (c < close && in[c] == '#') { while (c < close && in[c] != '\n') c++; continue; }
            break;
          }
          if (c >= close) break;
          ne = p5_const_item_end(in, c, close, 1);
          if (ne >= close || !p5_const_name_ok(in, c, ne, &na, &nb)) { while (c < close && isspace((unsigned char)in[c])) c++; if (c >= close) break; ok = 0; break; }
          vs2 = ne;
          if (in[vs2] == '=') vs2 += 2; else vs2++; /* => or , */
          ve = p5_const_item_end(in, vs2, close, 0);
          p5_const_emit(&rep, in, in + na, nb - na, vs2, ve, 0);
          c = ve < close ? ve + 1 : close;
        }
        send++; /* the ; */
      } else { /* NAME => EXPR[, ...]; */
        long ne = p5_const_item_end(in, b, len, 1);
        send = len;
        for (q = b; q < len; q++) { if (in[q] == ';') { send = q; break; } }
        if (ne >= send || !p5_const_name_ok(in, b, ne, &na, &nb)) ok = 0;
        else {
          long vs2 = in[ne] == '=' ? ne + 2 : ne + 1, ve = p5_const_item_end(in, vs2, send, 0);
          long va = vs2;
          int list;
          while (va < send && isspace((unsigned char)in[va])) va++;
          list = in[va] == '(' || ve < send || (in[va] == 'q' && in[va + 1] == 'w' && !isalnum((unsigned char)in[va + 2]) && in[va + 2] != '_'); /* a parenthesized value, a qw list or a top level comma: a list constant */
          { long vb = send; if (!list) vb = ve; p5_const_emit(&rep, in, in + na, nb - na, vs2, list ? send : vb, list); }
        }
        send++;
      }
      if (ok && rep.p) {
        for (q = k; q < send && q < len; q++) if (in[q] == '\n') nl++;
        p5_text_add(&out, in + pos, k - pos); /* the indentation */
        p5_text_add(&out, rep.p, rep.len);
        { long z; for (z = 0; z < nl; z++) p5_text_add(&out, "\n", 1); }
        changed = 1;
        free(rep.p);
        pos = send;
        continue;
      }
      free(rep.p);
    }
    p5_text_add(&out, in + pos, (e < len ? e + 1 : len) - pos);
    pos = e < len ? e + 1 : len;
  }
  if (pos < len) p5_text_add(&out, in + pos, len - pos);
  free(in);
  if (!changed || !out.p) { free(out.p); return code; }
  { PN r = PN_STRN(out.p, out.len); free(out.p); return r; }
}

/* `format NAME =` .. `.` (a pre-parse rewrite like the heredocs, line numbers kept): the declaration
 * becomes p5format('NAME', sub { .. }), a closure at the place of the format that formats every
 * picture line with p5formline(PICTURE, [ARGS]) (lib/p5/p5format.c) and returns the text. The
 * remaining text of a ^ field is stored back into its argument; a `~~` line repeats while its
 * fields have text. Heredoc bodies are skipped (an eval <<'EOF' of a format is expanded when it runs). */
static void p5_fmt_q(P5Text *o, const char *s, long n) { /* a single quoted perl string */
  long i;
  p5_text_add(o, "'", 1);
  for (i = 0; i < n; i++) {
    if (s[i] == 0) { p5_text_add(o, "' . \"\\0\" . '", 12); continue; } /* a NUL is no source text */
    if (s[i] == '\\' || s[i] == '\'') p5_text_add(o, "\\", 1);
    p5_text_add(o, s + i, 1);
  }
  p5_text_add(o, "'", 1);
}
/* the top level comma separated items of s[0..n): their start and end offsets */
static int p5_fmt_items(const char *s, long n, long *as, long *ae, int max) {
  int k = 0, depth = 0;
  long i, st = 0;
  for (i = 0; i <= n && k < max; i++) {
    char c = i < n ? s[i] : ',';
    if (i < n && (c == '\'' || c == '"')) { i++; while (i < n && s[i] != c) { if (s[i] == '\\') i++; i++; } continue; }
    if (c == '(' || c == '[' || c == '{') depth++;
    else if (c == ')' || c == ']' || c == '}') depth--;
    else if (c == ',' && depth == 0) {
      long a = st, e = i;
      while (a < e && isspace((unsigned char)s[a])) a++;
      while (e > a && isspace((unsigned char)s[e - 1])) e--;
      as[k] = a; ae[k] = e; k++;
      st = i + 1;
    }
  }
  return k;
}
/* are the quotes and brackets of s[0..n) closed (an argument line may continue on the next lines) */
static int p5_fmt_balanced(const char *s, long n) {
  int depth = 0;
  long i;
  for (i = 0; i < n; i++) {
    char c = s[i];
    if (c == '\\') { i++; continue; }
    if (c == '\'' || c == '"') { i++; while (i < n && s[i] != c) { if (s[i] == '\\') i++; i++; } if (i >= n) return 0; continue; }
    if (c == '(' || c == '[' || c == '{') depth++;
    else if (c == ')' || c == ']' || c == '}') depth--;
  }
  return depth <= 0;
}
static int p5_fmt_expand(const char *in, long len, P5Text *outp);
static void p5_fmt_line1(P5Text *o, const char *pic, long pn, const char *args, long an);
/* an argument line may end with a # comment: dropped (the arguments are joined onto one line) */
static void p5_fmt_line(P5Text *o, const char *pic, long pn, const char *args, long an) {
  char *a = malloc(an + 1);
  long i, n = 0;
  for (i = 0; i < an; i++) {
    char c = args[i];
    if (c == '\\' && i + 1 < an) { a[n++] = c; a[n++] = args[++i]; continue; }
    if (c == '\'' || c == '"') { char q = c; a[n++] = c; i++; while (i < an && args[i] != q) { if (args[i] == '\\' && i + 1 < an) a[n++] = args[i++]; a[n++] = args[i++]; } if (i < an) a[n++] = args[i]; continue; }
    if (c == '#' && (i == 0 || isspace((unsigned char)args[i - 1]))) { while (i < an && args[i] != '\n') i++; if (i < an) a[n++] = '\n'; continue; }
    a[n++] = c;
  }
  p5_fmt_line1(o, pic, pn, a, n);
  free(a);
}
static void p5_fmt_line1(P5Text *o, const char *pic, long pn, const char *args, long an) {
  long as[64], ae[64];
  int carets[64], nc = 0, nf = 0, k, rep = 0;
  long i, t = 0;
  while (t < an && isspace((unsigned char)args[t])) t++;
  if (an - t >= 6 && !strncmp(args + t, "return", 6) && (an - t == 6 || !isalnum((unsigned char)args[t + 6]))) {
    p5_text_add(o, " return 0;", 10); /* `return` as an argument ends the format: write fails */
    return;
  }
  for (i = 0; i < pn; i++) {
    if (pic[i] == '~' && i + 1 < pn && pic[i + 1] == '~') rep = 1;
    if (pic[i] == '@' || pic[i] == '^') { if (pic[i] == '^' && nc < 64) carets[nc++] = nf; nf++; }
  }
  { const char *h = rep ? " { my $__fn = 0; while (1) { my @__fr = p5formline(" : " { my @__fr = p5formline(";
    p5_text_add(o, h, (long)strlen(h)); }
  p5_fmt_q(o, pic, pn);
  { int semi = 0, depth = 0; /* statements in the arguments (`close FH; undef *F`): a do block, its last value */
    long j;
    for (j = 0; j < an; j++) {
      char ch = args[j];
      if (ch == '\\') { j++; continue; }
      if (ch == '\'' || ch == '"') { j++; while (j < an && args[j] != ch) { if (args[j] == '\\') j++; j++; } continue; }
      if (ch == '(' || ch == '[' || ch == '{') depth++;
      else if (ch == ')' || ch == ']' || ch == '}') depth--;
      else if (ch == ';' && depth == 0) semi = 1;
    }
    p5_text_add(o, semi ? ", [do { " : ", [", semi ? 8 : 3);
    if (an) {
      P5Text sub = {0, 0, 0};
      char *a = malloc(an + 1);
      memcpy(a, args, an); a[an] = 0;
      if (strstr(a, "format") && p5_fmt_expand(a, an, &sub) && sub.p) p5_text_add(o, sub.p, sub.len); /* a format declared in the arguments */
      else p5_text_add(o, args, an);
      free(sub.p); free(a);
    }
    p5_text_add(o, semi ? " }]" : "]", semi ? 3 : 1);
    if (nc > 1) { /* `$t, $t`: the second ^ field of the same variable continues with what the first one left */
      int n = p5_fmt_items(args, an, as, ae, 64), k2, dup = 0;
      char sm[300] = "";
      for (k = 0; k < nc && strlen(sm) < sizeof sm - 8; k++) {
        int same = -1;
        for (k2 = 0; k2 < k && carets[k] < n; k2++)
          if (carets[k2] < n && ae[carets[k]] - as[carets[k]] == ae[carets[k2]] - as[carets[k2]] &&
              !strncmp(args + as[carets[k]], args + as[carets[k2]], ae[carets[k]] - as[carets[k]]) && args[as[carets[k]]] == '$') { same = k2; break; }
        if (same >= 0) dup = 1;
        snprintf(sm + strlen(sm), sizeof sm - strlen(sm), "%s%d", k ? "," : "", same);
      }
      if (dup) { p5_text_add(o, ", '", 3); p5_text_add(o, sm, (long)strlen(sm)); p5_text_add(o, "'", 1); }
    }
    p5_text_add(o, "); ", 3); }
  if (rep) p5_text_add(o, "last if $__fr[0] eq ''; ", 24);
  p5_text_add(o, "$__fo .= $__fr[0]; ", 19);
  if (nc) {
    int n = p5_fmt_items(args, an, as, ae, 64);
    for (k = 0; k < nc; k++) {
      char idx[32];
      if (carets[k] >= n || args[as[carets[k]]] != '$') continue; /* only a variable takes the rest */
      p5_text_add(o, args + as[carets[k]], ae[carets[k]] - as[carets[k]]);
      snprintf(idx, sizeof idx, " = $__fr[%d]; ", k + 1);
      p5_text_add(o, idx, (long)strlen(idx));
    }
  }
  if (rep) p5_text_add(o, "last if ++$__fn > 500; }", 24);
  p5_text_add(o, " }", 2);
}
static int p5_fmt_expand(const char *in, long len, P5Text *outp);
static PN p5_expand_formats(Potion *P, PN code) {
  long len = (long)PN_STR_LEN(code);
  P5Text out = {0, 0, 0};
  char *in;
  int changed;
  PN r;
  if (!strstr(PN_STR_PTR(code), "format")) return code;
  in = malloc((size_t)len + 1);
  if (!in) return code;
  memcpy(in, PN_STR_PTR(code), (size_t)len);
  in[len] = 0;
  changed = p5_fmt_expand(in, len, &out);
  free(in);
  if (!changed || !out.p) { free(out.p); return code; }
  r = PN_STRN(out.p, out.len);
  free(out.p);
  return r;
}
#define out (*outp)
static int p5_fmt_expand(const char *in, long len, P5Text *outp) {
  long pos = 0;
  char hd[64] = "";
  int in_pod = 0, changed = 0, qs = 0;
  P5Text hoist = {0, 0, 0}; /* the declarations again at the start: a format exists before its line runs (perl compiles it) */
  while (pos < len) {
    long e = pos, k = pos, na, nb;
    while (e < len && in[e] != '\n') e++;
    if (hd[0]) { /* a heredoc body: up to its terminator line */
      long t = pos;
      while (t < e && (in[t] == ' ' || in[t] == '\t')) t++;
      if ((long)strlen(hd) == e - t - (e > t && in[e - 1] == '\r') && !strncmp(in + t, hd, strlen(hd))) hd[0] = 0;
      goto copy;
    }
    if (in[pos] == '=' && isalpha((unsigned char)in[pos + 1])) in_pod = strncmp(in + pos, "=cut", 4) != 0;
    if (in_pod) goto copy;
    if (!strncmp(in + pos, "__END__", 7) || !strncmp(in + pos, "__DATA__", 8)) break;
    { /* the quote state at the line start (a format inside a q|..| string is text), and the heredoc of the line */
      int qs0 = qs;
      long from = pos;
      P5Heredoc h;
      while (from < e && p5_find_heredoc(in, from, e, &qs, &h)) {
        if (h.tag_len > 0 && h.tag_len < (long)sizeof hd) { memcpy(hd, in + h.tag_start, h.tag_len); hd[h.tag_len] = 0; }
        from = h.end;
      }
      if (qs0) goto copy;
    }
    while (k < e && (in[k] == ' ' || in[k] == '\t')) k++;
    if (!strncmp(in + k, "format", 6) && (in[k + 6] == ' ' || in[k + 6] == '\t' || in[k + 6] == '=')) {
      long q = k + 6, b, end = -1, nl = 0;
      while (q < e && (in[q] == ' ' || in[q] == '\t')) q++;
      na = q;
      while (q < e && (isalnum((unsigned char)in[q]) || in[q] == '_' || in[q] == ':' || in[q] == '\'')) q++;
      nb = q;
      while (q < e && (in[q] == ' ' || in[q] == '\t')) q++;
      if (q < e && in[q] == '=') {
        q++;
        while (q < e && (in[q] == ' ' || in[q] == '\t' || in[q] == '\r')) q++;
      } else q = -1;
      if (q == e) { /* the body: lines up to a lone "." */
        int nest = 0; /* a format declared in the { } arguments of another one */
        b = e + 1;
        while (b < len) {
          long le = b, t, f = b;
          while (le < len && in[le] != '\n') le++;
          t = le;
          while (t > b && (in[t - 1] == ' ' || in[t - 1] == '\t' || in[t - 1] == '\r')) t--;
          while (f < t && (in[f] == ' ' || in[f] == '\t')) f++;
          if (t - f > 7 && !strncmp(in + f, "format", 6) && (in[f + 6] == ' ' || in[f + 6] == '\t') && in[t - 1] == '=') nest++;
          if (t - b == 1 && in[b] == '.') { if (nest == 0) { end = le; break; } nest--; }
          b = le + 1;
        }
        if (end < 0) { /* no "." line: the rest is the body, perl's compile error */
          p5_text_add(&out, "die \"Format not terminated\";\n", 29);
          free(hoist.p);
          return 1;
        }
      }
      if (end >= 0) {
        long l = e + 1, ostart = out.len;
        { /* `$v = $v;` for each plain scalar of the body: a variable first assigned after the format (a package
           * variable in perl) must exist before the closure is made, or the closure does not see it */
          long z = e + 1, cnt = 0;
          char seen[2048] = " ";
          while (z < end) {
            if (in[z] == '$' && (isalpha((unsigned char)in[z + 1]) || in[z + 1] == '_') && in[z - 1] != '\\' && in[z - 1] != '$') {
              long s = z + 1, t = s;
              while (t < end && (isalnum((unsigned char)in[t]) || in[t] == '_')) t++;
              if (t - s < 64 && in[t] != '[' && in[t] != '{' && in[t] != ':' && !(t - s == 1 && in[s] == '_') && cnt < 30) {
                char nm[70];
                snprintf(nm, sizeof nm, " %.*s ", (int)(t - s), in + s);
                if (!strstr(seen, nm) && strlen(seen) + strlen(nm) < sizeof seen) {
                  strcat(seen, nm + 1);
                  p5_text_add(&out, "$", 1); p5_text_add(&out, in + s, t - s);
                  p5_text_add(&out, " = $", 4); p5_text_add(&out, in + s, t - s); p5_text_add(&out, "; ", 2);
                  cnt++;
                }
              }
              z = t;
              continue;
            }
            z++;
          }
        }
        p5_text_add(&out, "p5format(", 9);
        if (nb > na) p5_fmt_q(&out, in + na, nb - na); else p5_text_add(&out, "'STDOUT'", 8);
        p5_text_add(&out, ", sub { my $__fo = '';", 22);
        while (l < len) {
          long le = l, pe;
          while (le < len && in[le] != '\n') le++;
          pe = le; if (pe > l && in[pe - 1] == '\r') pe--;
          if (le >= end && pe - l <= 2 && in[l] == '.') break;
          if (in[l] == '#') { l = le + 1; continue; } /* a comment line */
          { long z, fields = 0;
            for (z = l; z < pe; z++) if (in[z] == '@' || in[z] == '^') fields = 1;
            if (!fields) { p5_fmt_line(&out, in + l, pe - l, "", 0); l = le + 1; continue; }
          }
          { long a = le + 1, ae2 = a, t; /* the argument line, or a { } block of lines */
            while (ae2 < len && in[ae2] != '\n') ae2++;
            t = a; while (t < ae2 && isspace((unsigned char)in[t])) t++;
            if (t < ae2 && in[t] == '{') {
              int depth = 0;
              long c = t;
              for (; c < end; c++) {
                if (in[c] == '{') depth++;
                else if (in[c] == '}' && --depth == 0) break;
              }
              p5_fmt_line(&out, in + l, pe - l, in + t + 1, c - t - 1);
              while (ae2 < c) { ae2++; while (ae2 < len && in[ae2] != '\n') ae2++; }
            } else {
              while (!p5_fmt_balanced(in + a, ae2 - a) && ae2 + 1 < end) { ae2++; while (ae2 < len && in[ae2] != '\n') ae2++; }
              p5_fmt_line(&out, in + l, pe - l, in + a, ae2 - a);
            }
            l = ae2 + 1;
          }
        }
        p5_text_add(&out, " $__fo });", 10);
        { long z;
          for (z = ostart; z < out.len; z++) p5_text_add(&hoist, out.p[z] == '\n' ? " " : out.p + z, 1);
          p5_text_add(&hoist, " ", 1); }
        for (l = pos; l < end; l++) if (in[l] == '\n') nl++;
        for (l = ostart; l < out.len; l++) if (out.p[l] == '\n') nl--; /* newlines of a multi-line argument */
        { long z; for (z = 0; z < nl; z++) p5_text_add(&out, "\n", 1); }
        pos = end; /* the newline after the "." is copied with the next line */
        if (pos < len && in[pos] == '\n') { p5_text_add(&out, "\n", 1); pos++; }
        changed = 1;
        continue;
      }
    }
  copy:
    p5_text_add(&out, in + pos, (e < len ? e + 1 : len) - pos);
    pos = e < len ? e + 1 : len;
  }
  if (pos < len) p5_text_add(&out, in + pos, len - pos);
  if (hoist.len && out.p) { /* after a #! line, before everything else */
    P5Text fin = {0, 0, 0};
    long first = 0;
    if (out.len > 2 && out.p[0] == '#' && out.p[1] == '!') { while (first < out.len && out.p[first] != '\n') first++; if (first < out.len) first++; }
    p5_text_add(&fin, out.p, first);
    p5_text_add(&fin, hoist.p, hoist.len);
    p5_text_add(&fin, out.p + first, out.len - first);
    free(out.p);
    out = fin;
  }
  free(hoist.p);
  return changed;
}
#undef out
/* Perl heredoc bodies occur after the complete introducer line, which a PEG
 * expression rule cannot consume in-place. Rewrite each introducer to the
 * equivalent existing single/double-quoted form before parsing, consuming
 * queued bodies in left-to-right order. This deliberately reuses str1/str2,
 * including their interpolation behavior, rather than adding a second string
 * AST builder. */
static int p5_hd_depth, p5_hd_extra;
static PN p5_expand_heredocs1(Potion *P, PN code);
static PN p5_expand_heredocs(Potion *P, PN code) {
  PN r;
  p5_hd_depth++;
  r = p5_expand_heredocs1(P, code);
  p5_hd_depth--;
  return r;
}
static PN p5_expand_heredocs1(Potion *P, PN code) {
  long len = (long)PN_STR_LEN(code);
  /* GC may move or free the Perl string while the output asm buffer grows, so
   * scan a private copy of the source text. */
  char *input = malloc((size_t)len + 1);
  if (!input) return code;
  memcpy(input, PN_STR_PTR(code), (size_t)len);
  input[len] = 0;
  PNAsm * volatile out = NULL;
  long pos = 0;
  int quote_state = 0;

  while (pos < len) {
    long next, line_end = p5_line_end(input, len, pos, &next);
    long scan = pos, emit = pos, body_cursor = next;
    int on_line = 0;
    P5Heredoc h;

    while (p5_find_heredoc(input, scan, line_end, &quote_state, &h)) {
      if (!p5_find_heredoc_body(input, len, &body_cursor, &h)) {
        free(input);
        return code;
      }
      if (out)
        out = potion_asm_write(P, out, input + emit,
                               (size_t)(h.start - emit));
      else {
        out = potion_asm_new(P);
        out = potion_asm_write(P, out, input,
                               (size_t)h.start);
      }
      out = p5_write_heredoc(P, out, input, &h);
      emit = h.end;
      scan = h.end;
      on_line++;
    }
    if (out)
      out = potion_asm_write(P, out, input + emit,
                             (size_t)(next - emit));
    if (p5_hd_depth > 1) p5_hd_extra += on_line; /* a heredoc in a heredoc body: its line goes after the outer one */
    else if (on_line) { int k; /* the terminator line of each heredoc: the body lines are newlines of the literal */
      for (k = 0; k < on_line + p5_hd_extra && out; k++) out = potion_asm_write(P, out, "\n", 1);
      p5_hd_extra = 0; }
    pos = on_line ? body_cursor : next;
  }
  free(input);
  if (!out) return code;
  out = potion_asm_write(P, out, "", 1);
  out->len--;
  return (PN)out;
}

/* s<PAT>'REPL': a single quoted replacement is literal; escape it for the double quoted replacement
 * code (\\ and \' are the character, $ @ and a lone backslash are literal) */
static PN p5_sq_repl(Potion *P, const char *s, long len) {
  char *b = malloc(len * 2 + 1);
  long i, o = 0;
  PN r;
  if (!b) potion_allocation_error();
  for (i = 0; i < len; i++) {
    char c = s[i];
    if (c == '\\' && i + 1 < len && (s[i + 1] == '\\' || s[i + 1] == '\'')) { c = s[++i]; if (c == '\\') b[o++] = '\\'; b[o++] = c; continue; }
    if (c == '$' || c == '@' || c == '\\') b[o++] = '\\';
    b[o++] = c;
  }
  r = PN_STRN(b, o);
  free(b);
  return r;
}
/* split qw(...) capture text into a LIST of VALUE(string) AST nodes;
 * uses potion_source directly with an explicit lineno since the PN_AST
 * macro needs the complete GREG struct, unavailable in this prologue.
 * s[0] is the opening delimiter: `\\` and a backslashed delimiter lose the backslash. */
static PN p5_qw_words(Potion *P, long lineno, char *s, long len) {
  PN items = PN_TUP0();
  char od = *s++, cd = od == '(' ? ')' : od == '[' ? ']' : od == '{' ? '}' : od == '<' ? '>' : od;
  char *p = s, *e = s + len - 1;
  while (p < e) {
    while (p < e && (*p==' '||*p=='\t'||*p=='\r'||*p=='\n'||*p=='\f'||*p=='\v')) p++;
    if (p >= e) break;
    char *w = p;
    int esc = 0;
    while (p < e && !(*p==' '||*p=='\t'||*p=='\r'||*p=='\n'||*p=='\f'||*p=='\v')) {
      if (*p == '\\' && p + 1 < e && (p[1] == '\\' || p[1] == od || p[1] == cd)) { esc = 1; p++; }
      p++;
    }
    PN word;
    if (esc) {
      char *b = malloc(p - w), *d = b;
      for (char *q = w; q < p; q++) {
        if (*q == '\\' && q + 1 < p && (q[1] == '\\' || q[1] == od || q[1] == cd)) q++;
        *d++ = *q;
      }
      word = PN_STRN(b, (long)(d - b));
      free(b);
    } else word = PN_STRN(w, (long)(p - w));
    items = PN_PUSH(items, potion_source(P, AST_VALUE, word, PN_NIL, PN_NIL, lineno, PN_NIL));
  }
  return potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, PN_NIL);
}

static int p5_quasi_depth;
static int p5_lb_depth; /* inside a map/grep/sort/sub/do block: `{ $_, 1 }` may end without a semicolon */
static int p5_lb(int d) { p5_lb_depth += d; return 1; }
static int p5_lb_fail(void) { p5_lb_depth--; return 0; }
/* A bare `{` at the start of a statement is a block or an anonymous hash (perl guesses): `sub { { a => 1 } }` is the hash,
 * so inside it the depth is 0 and a list without a semicolon is no block body. */
static int p5_lb_saved[64], p5_lb_sp;
static int p5_lb_unzero(void) { if (p5_lb_sp > 0) p5_lb_depth = p5_lb_saved[--p5_lb_sp]; return 1; }
static int p5_lb_unzero_fail(void) { p5_lb_unzero(); return 0; }
static int p5_qd(int d) { if (d) { p5_quasi_depth += d; return 1; } return p5_quasi_depth == 0; } /* inside a quasi block a backtick is an unquote hole, not a command */
/* `cmd` / qx{cmd}: readpipe(STRING) */
static PN p5_readpipe_node(Potion *P, PN str) {
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("readpipe"),
           potion_source(P, AST_LIST, PN_TUP(str), PN_NIL, PN_NIL, 0, PN_NIL), PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
}
/* Start and finish a double-quote-like operator. The grammar rules for qq
 * share the same escape/interpolation actions as str2, but have several
 * possible delimiters. */
/* the text of the string so far is a piece (before an element key that is parsed with P->pbuf, a 'string') */
static void p5_dq_flush(Potion *P) {
  P->dqpieces = PN_PUSH(P->dqpieces, potion_source(P, AST_VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf), PN_NIL, PN_NIL, 0, PN_NIL));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
static void p5_dq_start(Potion *P) {
  P->pbuf = potion_asm_clear(P, P->pbuf);
  P->dqpieces = PN_TUP0();
}

static PN p5_cat2(Potion *P, long lineno, PN line, PN a, PN b);
static PN p5_listctx(Potion *P, PN item);
static PN p5_cond(Potion *P, long lineno, PN line, PN e);
static PN p5_block_cat(Potion *P, long lineno, PN line, PN b, PN c);
static PN p5_opmacro(Potion *P, long lineno, PN line, const char *op, PN a, PN b, PN fallback);
static PN p5_voidctx(Potion *P, PN stmt);
/* the pieces of a double quoted string are concatenated; \Q \U \L markers (a value "\1Q") wrap what
 * follows up to the \E (or the end) in quotemeta, uc or lc */
/* append the code point CODE as UTF-8 to the string literal being scanned */
static void p5_put_cp(Potion *P, unsigned long code) {
  char u[8];
  int n = 0;
  if (code < 0x80) u[n++] = (char)code;
  else if (code < 0x800) { u[n++] = (code >> 6) | 0xc0; u[n++] = (code & 0x3f) | 0x80; }
  else if (code < 0x10000) { u[n++] = (code >> 12) | 0xe0; u[n++] = ((code >> 6) & 0x3f) | 0x80; u[n++] = (code & 0x3f) | 0x80; }
  else if (code < 0x200000) { u[n++] = (code >> 18) | 0xf0; u[n++] = ((code >> 12) & 0x3f) | 0x80; u[n++] = ((code >> 6) & 0x3f) | 0x80; u[n++] = (code & 0x3f) | 0x80; }
  else { /* perl's extended UTF-8: 5 and 6 byte forms up to 0x7FFFFFFF, 0xFE + 6 bytes beyond */
    int len = code < 0x4000000 ? 5 : code < 0x80000000UL ? 6 : 7, k;
    u[0] = len == 5 ? 0xf8 : len == 6 ? 0xfc : 0xfe;
    if (len < 7) u[0] |= code >> (6 * (len - 1));
    for (k = 1; k < len; k++) u[k] = ((code >> (6 * (len - 1 - k))) & 0x3f) | 0x80;
    n = len;
  }
  P->pbuf = potion_asm_write(P, P->pbuf, u, n);
}
/* \N{NAME}: the code points of a Unicode character name or named sequence, from the names file of the system's perl
 * (unicore/Name.pl: "CODE[ CODE]\nNAME\n\n" records). Their number, 0 if the name (or the file) is not there. */
static int p5_charname(const char *nm, size_t n, long *cp, int max) {
  static char *tab;
  static size_t tn;
  static int tried;
  char key[256], *q;
  int k = 0;
  if (n == 0 || n > 200 || !isalpha((unsigned char)nm[0])) return 0;
  if (n > 22 && !memcmp(nm, "CJK UNIFIED IDEOGRAPH-", 22)) { cp[0] = strtol(nm + 22, NULL, 16); return 1; }
  if (!tried) {
    tried = 1;
#ifdef P2_PERL5_INC
    { const char *s = P2_PERL5_INC;
      while (*s && !tab) {
        const char *e = strchr(s, ':');
        size_t l = e ? (size_t)(e - s) : strlen(s);
        char path[1024];
        FILE *f;
        if (l && l < 900) {
          snprintf(path, sizeof path, "%.*s/unicore/Name.pl", (int)l, s);
          if ((f = fopen(path, "rb"))) {
            long sz;
            fseek(f, 0, SEEK_END); sz = ftell(f); rewind(f);
            if (sz > 0 && (tab = malloc(sz + 1))) { tn = fread(tab, 1, sz, f); tab[tn] = 0; }
            fclose(f);
          }
        }
        s += l; if (*s) s++;
      } }
#endif
  }
  if (!tab) return 0;
  key[0] = '\n'; memcpy(key + 1, nm, n); key[n + 1] = '\n'; key[n + 2] = '\n'; key[n + 3] = 0;
  if (!(q = strstr(tab, key))) return 0;
  while (q > tab && q[-1] != '\n') q--;
  while (k < max && isxdigit((unsigned char)*q)) { cp[k++] = strtol(q, &q, 16); while (*q == ' ') q++; }
  return k;
}
static int p5_charname_known(const char *t) { /* (a predicate has no yyleng) */
  long cp[16];
  return p5_charname(t, strlen(t), cp, 16) > 0;
}
static void p5_put_name(Potion *P, const char *nm, size_t n) {
  long cp[16];
  int i, k = p5_charname(nm, n, cp, 16);
  for (i = 0; i < k; i++) p5_put_cp(P, cp[i]);
}
/* \N{NAME} in a pattern: \x{..}, a sequence a group. A malloc'ed copy, NULL if there is none */
static char *p5_rx_names(const char *s, long len, long *outlen) {
  char *o;
  long i, n = 0;
  int any = 0, hit = 0;
  for (i = 0; i + 3 < len; i++) if (s[i] == '\\' && s[i + 1] == 'N' && s[i + 2] == '{' && isalpha((unsigned char)s[i + 3]) && s[i + 4] != '+') any = 1;
  if (!any || !(o = malloc(len * 16 + 1))) return NULL;
  for (i = 0; i < len; ) {
    if (s[i] == '\\' && i + 3 < len && s[i + 1] == 'N' && s[i + 2] == '{') {
      const char *e = memchr(s + i, '}', len - i);
      long cp[16];
      int k = e ? p5_charname(s + i + 3, e - (s + i + 3), cp, 16) : 0, j;
      if (k) {
        hit = 1;
        if (k > 1) n += sprintf(o + n, "(?:");
        for (j = 0; j < k; j++) n += sprintf(o + n, "\\x{%lx}", cp[j]);
        if (k > 1) o[n++] = ')';
        i = e - s + 1;
        continue;
      }
    }
    if (s[i] == '\\' && i + 1 < len) o[n++] = s[i++];
    o[n++] = s[i++];
  }
  if (!hit) { free(o); return NULL; } /* no known name: the pattern as it is */
  *outlen = n;
  return o;
}
/* \x{..} / \o{..}: single underscores between digits are ignored; the first character that is no
 * digit (a second underscore, a trailing one, 'x') ends the number */
static void p5_put_numbrace(Potion *P, const char *t, int n, int base) {
  unsigned long v = 0;
  int i;
  for (i = 0; i < n; i++) {
    int d;
    char c = t[i];
    if (c == '_') {
      if (i + 1 < n && t[i + 1] != '_' && isxdigit((unsigned char)t[i + 1])) continue;
      break;
    }
    d = isdigit((unsigned char)c) ? c - '0' : isxdigit((unsigned char)c) ? (c | 0x20) - 'a' + 10 : 99;
    if (d >= base) break;
    v = v * base + d;
  }
  p5_put_cp(P, v);
}
static int p5_dq_marker(PN v) {
  if (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_VALUE && PN_IS_STR(PN_S(v, 0)) && PN_STR_LEN(PN_S(v, 0)) == 2
      && PN_STR_PTR(PN_S(v, 0))[0] == 1) return PN_STR_PTR(PN_S(v, 0))[1];
  return 0;
}
static PN p5_dq_group(Potion *P, long lineno, PN out, PN_SIZE start, int kind, int one) {
  PN acc = PN_NIL, res = PN_TUP0();
  PN_SIZE i;
  for (i = 0; i < start; i++) res = PN_PUSH(res, PN_TUPLE_AT(out, i));
  for (i = start; i < PN_TUPLE_LEN(out); i++)
    acc = acc == PN_NIL ? PN_TUPLE_AT(out, i) : p5_cat2(P, lineno, P->line, acc, PN_TUPLE_AT(out, i));
  if (acc == PN_NIL) return res;
  acc = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(acc), potion_source(P, AST_MSG, PN_STR(kind == 'Q' ? "quotemeta" : kind == 'U' ? "uc" : kind == 'F' ? "p5fold" : "lc"),
                      PN_NIL, PN_NIL, lineno, P->line)), PN_NIL, PN_NIL, lineno, P->line);
  if (one) /* \u\L...: the first letter of the group's result */
    acc = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(acc), potion_source(P, AST_MSG, PN_STR(one == 'u' ? "ucfirst" : "lcfirst"), PN_NIL, PN_NIL, lineno, P->line)), PN_NIL, PN_NIL, lineno, P->line);
  return PN_PUSH(res, acc);
}
static PN p5_dq_finish(Potion *P, long lineno) {
  PN last = potion_source(P, AST_VALUE,
                          potion_bytes_string(P, PN_NIL, (PN)P->pbuf),
                          PN_NIL, PN_NIL, lineno, P->line);
  if (PN_TUPLE_LEN(P->dqpieces) == 0)
    return last;
  {
    PN items = PN_TUP0(), out = PN_TUP0(), acc;
    char kinds[16], gone[16];
    PN_SIZE starts[16];
    int sp = 0, i, c;
    for (i = 0; i < (int)PN_TUPLE_LEN(P->dqpieces); i++) items = PN_PUSH(items, PN_TUPLE_AT(P->dqpieces, i));
    items = PN_PUSH(items, last);
    int one = 0; /* a pending \u or \l: the next non empty piece */
    for (i = 0; i < (int)PN_TUPLE_LEN(items); i++) {
      PN it = PN_TUPLE_AT(items, i);
      c = p5_dq_marker(it);
      if (c == 'u' || c == 'l') { one = c; continue; }
      if (!c && one) {
        int empty = PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_VALUE && PN_IS_STR(PN_S(it, 0)) && PN_STR_LEN(PN_S(it, 0)) == 0;
        if (!empty) {
          it = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(it), potion_source(P, AST_MSG, PN_STR(one == 'u' ? "ucfirst" : "lcfirst"), PN_NIL, PN_NIL, lineno, P->line)), PN_NIL, PN_NIL, lineno, P->line);
          one = 0;
        }
      }
      if (c == 'E') {
        if (sp > 0) { sp--; out = p5_dq_group(P, lineno, out, starts[sp], kinds[sp], gone[sp]); }
      } else if (c) {
        if (c == 'U' || c == 'L' || c == 'F') { /* \L\u is \u\L (perl swaps them); empty pieces between them do not count */
          int j = i + 1, c2 = 0;
          while (j < (int)PN_TUPLE_LEN(items)) {
            PN nx = PN_TUPLE_AT(items, j);
            if (PN_IS_PTR(nx) && PN_VTYPE(nx) == PN_TSOURCE && PN_PART(nx) == AST_VALUE && PN_IS_STR(PN_S(nx, 0)) && PN_STR_LEN(PN_S(nx, 0)) == 0) { j++; continue; }
            c2 = p5_dq_marker(nx);
            break;
          }
          if (c2 == 'u' || c2 == 'l') { one = c2; i = j; }
        }
        if ((c == 'U' || c == 'L' || c == 'F') && sp > 0 && (kinds[sp - 1] == 'U' || kinds[sp - 1] == 'L' || kinds[sp - 1] == 'F')) { sp--; out = p5_dq_group(P, lineno, out, starts[sp], kinds[sp], gone[sp]); }
        if (sp < 16) { kinds[sp] = (char)c; gone[sp] = (char)one; one = 0; starts[sp] = PN_TUPLE_LEN(out); sp++; }
      } else out = PN_PUSH(out, it);
    }
    while (sp > 0) { sp--; out = p5_dq_group(P, lineno, out, starts[sp], kinds[sp], gone[sp]); }
    if (PN_TUPLE_LEN(out) == 0) return last;
    acc = PN_TUPLE_AT(out, 0);
    for (i = 1; i < (int)PN_TUPLE_LEN(out); i++)
      acc = p5_cat2(P, lineno, P->line, acc, PN_TUPLE_AT(out, i));
    return acc;
  }
}

/* 'while (..) {..}' style statement. A helper (not an inline action) because
 * stmt has a variable named 'a', which the greg macros would expand inside
 * the '->a[]' member accesses. */
static PN p5_special_stmt(Potion *P, long lineno, PN m, PN l, PN b) {
  PN_SRC(m)->a[1] = PN_SRC(l); PN_TOUCH(m);
  PN_SRC(m)->a[2] = PN_SRC(b); PN_TOUCH(m);
  return potion_source(P, AST_EXPR, PN_TUP(m), PN_NIL, PN_NIL, lineno, P->line);
}

static PN p5_list_elem(Potion *P, long lineno, PN line, PN r, long i);
/* a literal 'undef' target in (undef, $a) = LIST skips that element */
static PN p5_pat_undef;
static int p5_undef_target(Potion *P, PN v) {
  PN caps[PN_AST_CAPS];
  { /* the bare `undef` value: EXPR (VALUE nil) */
    PN t = v;
    while (PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_EXPR && PN_IS_TUPLE(PN_S(t, 0)) && PN_TUPLE_LEN(PN_S(t, 0)) == 1) t = PN_TUPLE_AT(PN_S(t, 0), 0);
    if (PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_VALUE && PN_S(t, 0) == PN_NIL) return 1;
  }
  if (!p5_pat_undef) {
    p5_pat_undef = potion_source(P, AST_MSG, PN_STR("undef"), PN_NIL, potion_ast_wild(P, -1), 0, PN_NIL);
    potion_gc_root(P, &p5_pat_undef);
  }
  return potion_ast_match(P, p5_pat_undef, v, caps, 0);
}
/* '($a, $b) = (LIST)': the whole rhs is evaluated into a temporary array
 * first, so '($x, $y) = ($y, $x)' swaps. A lone array rhs (@_, @a) keeps the
 * direct element access of p5_list_elem. */
/* 'my (LIST) = RHS' as an expression (a condition): the value is the number of
 * RHS elements, e.g. while (my ($k, $v) = each %h). RHS must be a list. The
 * generated code is @tmp = RHS; $a = @tmp[0]; ...; @tmp.length */
/* the sigil of a slurpy list assignment target (%h or @a, possibly wrapped in an EXPR), else 0 */
static PN p5_pat_slurpy;
static int p5_slurpy_sigil(Potion *P, PN v) {
  PN caps[PN_AST_CAPS];
  if (!p5_pat_slurpy) { /* MSG(?0), seen through EXPR[..] wrappers */
    p5_pat_slurpy = potion_source(P, AST_MSG, potion_ast_wild(P, 0), potion_ast_wild(P, 1), potion_ast_wild(P, -1), 0, PN_NIL);
    potion_gc_root(P, &p5_pat_slurpy);
  }
  if (potion_ast_match(P, p5_pat_slurpy, v, caps, PN_AST_PEEL) && caps[1] == PN_NIL /* $h{k} / $a[i]: an element, not the whole %h / @a */ &&
      PN_IS_STR(caps[0]) && PN_STR_LEN(caps[0]) > 1 &&
      (PN_STR_PTR(caps[0])[0] == '%' || PN_STR_PTR(caps[0])[0] == '@'))
    return PN_STR_PTR(caps[0])[0];
  return 0;
}
/* element I of the temporary list NB (the whole rest of it for a slurpy %h / @a target) */
static PN p5_tmp_elem(Potion *P, long lineno, PN line, const char *nb, int nn, long i, long nt, PN v) {
  PN idx = potion_source(P, AST_VALUE, PN_NUM(i), PN_NIL, PN_NIL, lineno, line);
  PN tmpm = potion_source(P, AST_MSG, PN_STRN((char *)nb, nn), PN_NIL, PN_NIL, lineno, line);
  PN val;
  int slurpy = i == nt - 1 && p5_slurpy_sigil(P, v);
  if (slurpy) {
    val = potion_source(P, AST_EXPR,
            PN_PUSH(PN_TUP(tmpm), potion_source(P, AST_MSG, PN_STR("p5rest"),
                      potion_source(P, AST_LIST, PN_TUP(idx), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
            PN_NIL, PN_NIL, lineno, line);
    if (p5_slurpy_sigil(P, v) == '%')
      val = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(val), potion_source(P, AST_MSG, PN_STR("table"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    return val;
  }
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STRN((char *)nb, nn),
           potion_source(P, AST_LIST, PN_TUP(idx), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* while (l:list assign e:eqs): a single scalar target (not a whole @a/%h) is a scalar
 * assignment, not a list one: the rhs stays in scalar context and the value of the
 * assignment is the loop condition (perl: `while (($k) = each %h)`,
 * `while (($a ? $b : $c) = glob('..'))`; the list form gives the always-true element
 * count and loops forever on an iterator rhs). Returns the target, or PN_NIL.
 * (Must not be inlined into the rule action: a greg symbol named `a` is a macro there,
 * which breaks every `->a` AST member access.) */
static PN p5_while_single_target(PN l) {
  PN itms = PN_S(l, 0), v, w;
  if (!PN_IS_TUPLE(itms) || PN_TUPLE_LEN(itms) != 1) return PN_NIL;
  v = PN_TUPLE_AT(itms, 0);
  w = v;
  while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1)
    w = PN_TUPLE_AT(PN_S(w, 0), 0);
  if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_MSG && PN_S(w, 1) == PN_NIL &&
      PN_IS_STR(PN_S(w, 0)) && PN_STR_LEN(PN_S(w, 0)) > 1 &&
      (PN_STR_PTR(PN_S(w, 0))[0] == '@' || PN_STR_PTR(PN_S(w, 0))[0] == '%'))
    return PN_NIL;
  return v;
}
static PN p5_aasign_count(Potion *P, long lineno, PN line, PN lhs, PN r) {
  static int ctr = 0;
  char nb[40];
  int nn = snprintf(nb, sizeof nb, "@__ac_%d", ctr++);
  PN items = PN_S(r, 0), s1 = PN_TUP0(), tmp, rhs;
#define P5_TMPMSG() potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line)
  tmp = P5_TMPMSG();
  rhs = (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1) ? p5_listctx(P, PN_TUPLE_AT(items, 0)) : r;
  rhs = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5listof"),   /* a scalar is one element, undef (a failed eval) none */
          potion_source(P, AST_LIST, PN_TUP(rhs), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  s1 = PN_PUSH(s1, potion_source(P, AST_ASSIGN, tmp, rhs, PN_NIL, lineno, line));
  PN_TUPLE_EACH(PN_S(lhs, 0), i, v, {
    if (p5_undef_target(P, v)) continue;
    s1 = PN_PUSH(s1, potion_source(P, AST_ASSIGN, v,
            p5_tmp_elem(P, lineno, line, nb, nn, i, (long)PN_TUPLE_LEN(PN_S(lhs, 0)), v), PN_NIL, lineno, line));
  });
  s1 = PN_PUSH(s1, potion_source(P, AST_EXPR,
         PN_PUSH(PN_TUP(P5_TMPMSG()), potion_source(P, AST_MSG, PN_STR("length"), PN_NIL, PN_NIL, lineno, line)),
         PN_NIL, PN_NIL, lineno, line));
#undef P5_TMPMSG
  return potion_source(P, AST_EXPR, s1, PN_NIL, PN_NIL, lineno, line);
}

/* is ITEM a call (f(...), split ..., a method chain) whose value is a list? Needs 2+
 * targets, or a known list returning builtin for a single one */
static PN p5_pat_lc_expr, p5_pat_lc_msg;
static int p5_list_call(Potion *P, PN item, long ntargets) {
  PN caps[PN_AST_CAPS], items;
  if (!p5_pat_lc_expr) { /* EXPR[..] and MSG(?0 name, ?1 args) */
    p5_pat_lc_expr = potion_source(P, AST_EXPR, potion_ast_wild(P, 0), PN_NIL, PN_NIL, 0, PN_NIL); potion_gc_root(P, &p5_pat_lc_expr);
    p5_pat_lc_msg = potion_source(P, AST_MSG, potion_ast_wild(P, 0), potion_ast_wild(P, 1), potion_ast_wild(P, -1), 0, PN_NIL);
    potion_gc_root(P, &p5_pat_lc_msg);
  }
  if (!potion_ast_match(P, p5_pat_lc_expr, item, caps, 0) || !PN_IS_TUPLE(caps[0])) return 0;
  items = caps[0];
  while (PN_TUPLE_LEN(items) == 1 && PN_IS_PTR(PN_TUPLE_AT(items, 0)) && PN_VTYPE(PN_TUPLE_AT(items, 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(items, 0)) == AST_EXPR &&
         PN_IS_TUPLE(PN_S(PN_TUPLE_AT(items, 0), 0)) && PN_TUPLE_LEN(PN_S(PN_TUPLE_AT(items, 0), 0)) >= 2)
    items = PN_S(PN_TUPLE_AT(items, 0), 0); /* EXPR[ EXPR[list, p5slice(..)] ]: the wrapper of a list item */
  if (PN_TUPLE_LEN(items) >= 2) {
    PN last = PN_TUPLE_AT(items, PN_TUPLE_LEN(items) - 1);
    if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) &&
        (!strcmp(PN_STR_PTR(PN_S(last, 0)), "p5matchl") || !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5matchall"))) return 1; /* m// in list context */
    if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0))) { /* my ($first) = sort/map/grep/reverse ... */
      static const char *lops[] = { "p5sort", "p5map", "p5mapr", "p5grep", "reverse", "p5lreverse", "keys", "values", "p5slice", "p5sliceof", "p5aref", "glob", 0 };
      int k;
      for (k = 0; lops[k]; k++) if (!strcmp(PN_STR_PTR(PN_S(last, 0)), lops[k])) return 1;
    }
    return ntargets >= 2;
  }
  if (!potion_ast_match(P, p5_pat_lc_msg, PN_TUPLE_AT(items, 0), caps, 0) || !PN_IS_STR(caps[0])) return 0;
  if (!strcmp(PN_STR_PTR(caps[0]), "split") || !strcmp(PN_STR_PTR(caps[0]), "p5each")) return 1;
  if (!strcmp(PN_STR_PTR(caps[0]), "p5eval") || !strcmp(PN_STR_PTR(caps[0]), "p5do")) return ntargets >= 2; /* ($a, $b) = eval { LIST } */
  return caps[1] != PN_NIL && ntargets >= 2;
}
/* the statement form of p5_aasign_count (its trailing element count is harmless) */
#define p5_aasign_count_stmt p5_aasign_count

static PN p5_fix_assign(Potion *P, long lineno, PN line, PN n);
/* tie: the names (with sigil) of the variables a `tie` was seen for; their scalar reads
 * become p5tfetch(..), their assignments p5tstore(..), whole array/hash assignments p5tassign(..).
 * Elements and methods of tied arrays/hashes dispatch to the Tie object at run time. */
static char p5_tied_names[64][64];
static int p5_tied_depth[64]; /* the block depth of a `tie my VAR` (it ends with the block), -1 for other variables */
static int p5_tied_n;
static int p5_my_fresh; /* the next variable p5_vn sees is the one a `my` declares */
static char p5_my_last[64]; /* that variable (sigil and name) */
static int p5_local_depth;
static void p5_tie_forget(int i) {
  memmove(p5_tied_names[i], p5_tied_names[i + 1], sizeof p5_tied_names[0] * (p5_tied_n - i - 1));
  memmove(&p5_tied_depth[i], &p5_tied_depth[i + 1], sizeof p5_tied_depth[0] * (p5_tied_n - i - 1));
  p5_tied_n--;
}
static int p5_local_in_block(PN name);
static void p5_tie_note(PN name) {
  int i;
  if (!PN_IS_STR(name) || PN_STR_LEN(name) >= 64) return;
  for (i = 0; i < p5_tied_n; i++) if (!strcmp(p5_tied_names[i], PN_STR_PTR(name))) return;
  if (p5_tied_n < 64) {
    p5_tied_depth[p5_tied_n] = !strcmp(p5_my_last, PN_STR_PTR(name)) || p5_local_in_block(name) ? p5_local_depth : -1;
    strcpy(p5_tied_names[p5_tied_n++], PN_STR_PTR(name));
  }
}
/* the end of a block: its `tie my` variables are out of scope */
static void p5_tie_blockend(void) {
  int i;
  for (i = p5_tied_n - 1; i >= 0; i--) if (p5_tied_depth[i] > p5_local_depth) p5_tie_forget(i);
}
/* the hints hash, %ENV, %Config, %INC, %SIG: lobby globals, elements go through at/put */
static int p5_lobby_hash(PN name) {
  return PN_IS_STR(name) && (!strcmp(PN_STR_PTR(name), "%^H") || !strcmp(PN_STR_PTR(name), "%ENV") || !strcmp(PN_STR_PTR(name), "%Config") ||
                             !strcmp(PN_STR_PTR(name), "%INC") || !strcmp(PN_STR_PTR(name), "%SIG"));
}
static int p5_tie_listed(PN name) {
  int i;
  if (!p5_tied_n || !PN_IS_STR(name)) return 0;
  for (i = 0; i < p5_tied_n; i++) if (!strcmp(p5_tied_names[i], PN_STR_PTR(name))) return 1;
  return 0;
}
static int p5_tied_name(PN name) { return p5_lobby_hash(name) || p5_tie_listed(name); }
/* f(args): a call of a lobby function */
static PN p5_fcall(Potion *P, long lineno, PN line, const char *fn, PN args) {
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR(fn),
           potion_source(P, AST_LIST, args, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_var_msg(PN n) { /* the bare variable MSG of n, looking through a p5tfetch read wrapper */
  PN w = n;
  while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1)
    w = PN_TUPLE_AT(PN_S(w, 0), 0);
  if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_MSG && PN_IS_STR(PN_S(w, 0))) {
    if (!strcmp(PN_STR_PTR(PN_S(w, 0)), "p5tfetch") && PN_IS_PTR(PN_S(w, 1)) && PN_IS_TUPLE(PN_S(PN_S(w, 1), 0)) && PN_TUPLE_LEN(PN_S(PN_S(w, 1), 0)) == 1)
      return p5_var_msg(PN_TUPLE_AT(PN_S(PN_S(w, 1), 0), 0));
    if (PN_S(w, 1) == PN_NIL) return w;
  }
  return PN_NIL;
}
static PN p5_unparen(Potion *P, PN e);
/* `($x = 5)`, `(my $y //= 4)`, `(f(), $z = 1)`: a bare ASSIGN item of a list literal is a named table entry to the
 * compiler (`(k = v)` builds a table, the variable is never assigned); wrap it in an EXPR so it is an assignment */
static PN p5_list_assigns(Potion *P, PN items) {
  PN_SIZE i;
  if (!PN_IS_TUPLE(items)) return items;
  for (i = 0; i < PN_TUPLE_LEN(items); i++) {
    PN it = PN_TUPLE_AT(items, i);
    PN lhs = PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_ASSIGN ? PN_S(it, 0) : PN_NIL;
    while (PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_EXPR && PN_IS_TUPLE(PN_S(lhs, 0)) && PN_TUPLE_LEN(PN_S(lhs, 0)) == 1)
      lhs = PN_TUPLE_AT(PN_S(lhs, 0), 0);
    /* a list target `(($a, $b) = LIST)` is a list assignment, handled where the item is used */
    if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_ASSIGN &&
        !(PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_LIST)) {
      PN w = potion_source(P, AST_EXPR, PN_TUP(it), PN_NIL, PN_NIL, ((struct PNSource *)it)->loc.lineno, P->line);
      PN_TUPLE_AT(items, i) = w; /* the value first: the allocation may move the tuple */
      PN_TOUCH(items);
    }
  }
  return items;
}
static PN p5_list_items(Potion *P, long lineno, PN line, PN items);
/* the arguments of a call of NAME: an assignment is one (f($x = 5)), except for a sub with a signature, whose
   calls take named arguments (p2) */
static int p5_is_sigsub(const char *name, long len);
static PN p5_call_assigns(Potion *P, PN name, PN items) {
  PN nm = PN_S(name, 0);
  if (PN_IS_STR(nm) && p5_is_sigsub(PN_STR_PTR(nm), PN_STR_LEN(nm))) return items;
  return p5_list_assigns(P, items);
}
/* tie VAR, CLASS, LIST: VAR = p5tie(sigil, CLASS, [LIST]); the value is the tie object (p5tobj) */
static int p5_is_subname(const char *name, long len);
static int p5_is_presub(const char *name, long len);
/* tie %h, Foo / bless {}, Foo::Bar: a bareword class that names no sub is the class name (perl), not a call */
static PN p5_bareword_class(Potion *P, long lineno, PN line, PN cls) {
  PN m = cls;
  while (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_EXPR && PN_IS_TUPLE(PN_S(m, 0)) && PN_TUPLE_LEN(PN_S(m, 0)) == 1)
    m = PN_TUPLE_AT(PN_S(m, 0), 0);
  if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) &&
      PN_STR_LEN(PN_S(m, 0)) > 0 && (isalpha((unsigned char)PN_STR_PTR(PN_S(m, 0))[0]) || PN_STR_PTR(PN_S(m, 0))[0] == '_') &&
      !p5_is_subname(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0))) && !p5_is_presub(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0))))
    return potion_source(P, AST_VALUE, PN_S(m, 0), PN_NIL, PN_NIL, lineno, line);
  return cls;
}
static int p5_tie_kind; /* set by the tvar rule: '%' / '@' for tie %$r / @$r, 0 for a named variable */
static PN p5_tie_ast(Potion *P, long lineno, PN line, PN var, PN cls, PN args) {
  PN name = PN_S(var, 0), kind, call, asg;
  cls = p5_bareword_class(P, lineno, line, cls);
  if (p5_tie_kind) /* tie %$r: $r gets the tie object; its reads are no tied scalar reads */
    kind = potion_source(P, AST_VALUE, potion_str(P, p5_tie_kind == '@' ? "@" : "%"), PN_NIL, PN_NIL, lineno, line);
  else {
    kind = potion_source(P, AST_VALUE, potion_str(P, PN_STR_PTR(name)[0] == '@' ? "@" : PN_STR_PTR(name)[0] == '%' ? "%" : "$"), PN_NIL, PN_NIL, lineno, line);
    p5_tie_note(name);
  }
  call = p5_fcall(P, lineno, line, "p5tie", PN_PUSH(PN_PUSH(PN_TUP(kind), p5_unparen(P, cls)),
           args == PN_NIL ? potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line) : p5_list_items(P, lineno, line, args)));
  asg = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, var, call, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return p5_fcall(P, lineno, line, "p5tobj", PN_TUP(asg));
}
/* untie VAR: UNTIE/DESTROY, then the variable gets the plain empty value back */
static PN p5_untie_ast(Potion *P, long lineno, PN line, PN var) {
  PN call = p5_fcall(P, lineno, line, "p5untie", PN_TUP(var));
  PN vm = p5_var_msg(var);
  if (vm != PN_NIL && PN_IS_STR(PN_S(vm, 0))) { /* source order: what follows `untie $x` reads and writes the plain variable again */
    int i;
    for (i = 0; i < p5_tied_n; i++)
      if (!strcmp(p5_tied_names[i], PN_STR_PTR(PN_S(vm, 0)))) { p5_tie_forget(i); break; }
  }
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, var, call, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* $a[i] / $h{k}: the element access of a variable; for a tied array or hash a message to the
 * Tie object (at / put), else the indexed variable the compiler turns into a tuple/table op */
static PN p5_tel(Potion *P, long lineno, PN line, PN name, PN idx) {
  if (!p5_tied_name(name)) return potion_source(P, AST_MSG, name, idx, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_MSG, name, PN_NIL, PN_NIL, lineno, line)),
           potion_source(P, AST_MSG, PN_STR("at"), idx, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* @tied = LIST / %tied = LIST: CLEAR and STORE through the Tie object, which stays in the variable */
static PN p5_tie_aggr(Potion *P, long lineno, PN line, PN a) {
  PN n = a;
  if (!p5_tied_n) return a;
  while (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 1)
    n = PN_TUPLE_AT(PN_S(n, 0), 0);
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) {
    PN l = PN_S(n, 0);
    if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MSG && PN_S(l, 1) == PN_NIL && PN_IS_STR(PN_S(l, 0)) &&
        PN_STR_LEN(PN_S(l, 0)) > 1 && (PN_STR_PTR(PN_S(l, 0))[0] == '@' || PN_STR_PTR(PN_S(l, 0))[0] == '%') && p5_tied_name(PN_S(l, 0))) {
      PN lhs = potion_source(P, AST_MSG, PN_S(l, 0), PN_NIL, PN_NIL, lineno, line);
      PN rhs = p5_fcall(P, lineno, line, "p5tassign", PN_PUSH(PN_TUP(lhs), PN_S(n, 1)));
      PN_SRC(n)->a[1] = PN_SRC(rhs); PN_TOUCH(n);
    }
  }
  return a;
}
/* select(FH): p5fhname("FH", *FH) remembers the name of the handle (the default format of `write` is the name of the
 * selected handle) and is the handle */
static PN p5_named_fh(Potion *P, long lineno, PN line, PN h) {
  if (!(PN_IS_PTR(h) && PN_VTYPE(h) == PN_TSOURCE && PN_PART(h) == AST_MSG && PN_IS_STR(PN_S(h, 0)) && PN_STR_LEN(PN_S(h, 0)) > 1 && PN_STR_PTR(PN_S(h, 0))[0] == '*'))
    return h;
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5fhname"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, PN_STRN(PN_STR_PTR(PN_S(h, 0)) + 1, PN_STR_LEN(PN_S(h, 0)) - 1), PN_NIL, PN_NIL, lineno, line)), h),
                         PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* write / write FH / write($fh): p5writefmt(NAME, HANDLE); a bareword handle names its format, nil is the selected one */
static PN p5_write_ast(Potion *P, long lineno, PN line, PN fh) {
  PN nm = potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
  if (fh == PN_NIL) fh = potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
  else if (PN_IS_PTR(fh) && PN_VTYPE(fh) == PN_TSOURCE && PN_PART(fh) == AST_MSG && PN_IS_STR(PN_S(fh, 0)) &&
           PN_STR_LEN(PN_S(fh, 0)) > 1 && PN_STR_PTR(PN_S(fh, 0))[0] == '*')
    nm = potion_source(P, AST_VALUE, PN_STRN(PN_STR_PTR(PN_S(fh, 0)) + 1, PN_STR_LEN(PN_S(fh, 0)) - 1), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5writefmt"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(nm), fh), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* formline PICTURE, LIST: p5formlinea(PICTURE, [LIST]) */
static PN p5_list_items(Potion *P, long lineno, PN line, PN s);
static PN p5_formline_ast(Potion *P, long lineno, PN line, PN pic, PN items) {
  PN l = items == PN_NIL ? potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line) : p5_list_items(P, lineno, line, items);
  PN arr = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(l), potion_source(P, AST_MSG, PN_STR("clone"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5formlinea"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(pic), arr), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* read(FH, $buf, LEN, OFF): $buf = FH.p5readbuf($buf, LEN, OFF), the value is the byte count */
static PN p5_read_ast(Potion *P, long lineno, PN line, PN fh, PN var, PN len, PN off) {
  PN bare = p5_var_msg(var), vm;
  if (bare == PN_NIL) bare = var;
  vm = potion_source(P, AST_MSG, PN_S(bare, 0), PN_NIL, PN_NIL, lineno, line);
  PN offv = off == PN_NIL ? potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line) : p5_unparen(P, off);
  PN call = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(fh), potion_source(P, AST_MSG, PN_STR("p5readbuf"),
              potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(vm), p5_unparen(P, len)), offv), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  PN asg = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, vm, call, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return p5_fcall(P, lineno, line, "p5readn", PN_TUP(asg));
}
/* a read of $name: p5tfetch($name) once the name has been tied */
static PN p5_sread(Potion *P, long lineno, PN line, PN name) {
  PN m = potion_source(P, AST_MSG, name, PN_NIL, PN_NIL, lineno, line);
  if (!p5_tied_name(name)) return m;
  return p5_fcall(P, lineno, line, "p5tfetch", PN_TUP(m));
}
static PN p5_copy_rhs(Potion *P, PN lhs, PN rhs);
static PN p5_readline_all(Potion *P, PN item);
static int p5_is_arrvar(PN n);
/* (COND ? $a : $b) = V: the ternary is an lvalue, V is assigned to the chosen branch */
static PN p5_ternary_assign(Potion *P, long lineno, PN line, PN item, PN v) {
  PN t = item, st, mif, mel, out = PN_TUP0();
  int k;
  while (PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_EXPR && PN_IS_TUPLE(PN_S(t, 0)) && PN_TUPLE_LEN(PN_S(t, 0)) == 1 &&
         PN_IS_PTR(PN_TUPLE_AT(PN_S(t, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(t, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(t, 0), 0)) == AST_EXPR) t = PN_TUPLE_AT(PN_S(t, 0), 0);
  if (!(PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_EXPR && PN_IS_TUPLE(PN_S(t, 0)) && PN_TUPLE_LEN(PN_S(t, 0)) == 2)) return PN_NIL;
  st = PN_S(t, 0);
  mif = PN_TUPLE_AT(st, 0); mel = PN_TUPLE_AT(st, 1);
  if (!(PN_IS_PTR(mif) && PN_VTYPE(mif) == PN_TSOURCE && PN_PART(mif) == AST_MSG && PN_S(mif, 0) == PN_if && PN_IS_PTR(mel) && PN_VTYPE(mel) == PN_TSOURCE && PN_PART(mel) == AST_MSG && PN_S(mel, 0) == PN_else)) return PN_NIL;
  for (k = 0; k < 2; k++) {
    PN m = k == 0 ? mif : mel, blk = PN_SRC(m)->a[2] ? (PN)PN_SRC(m)->a[2] : PN_NIL, ex, tgt, asg;
    if (!(PN_IS_PTR(blk) && PN_VTYPE(blk) == PN_TSOURCE && PN_PART(blk) == AST_BLOCK && PN_IS_TUPLE(PN_S(blk, 0)) && PN_TUPLE_LEN(PN_S(blk, 0)) == 1)) return PN_NIL;
    ex = PN_TUPLE_AT(PN_S(blk, 0), 0);
    tgt = PN_IS_PTR(ex) && PN_VTYPE(ex) == PN_TSOURCE && PN_PART(ex) == AST_EXPR && PN_IS_TUPLE(PN_S(ex, 0)) && PN_TUPLE_LEN(PN_S(ex, 0)) == 1 ? PN_TUPLE_AT(PN_S(ex, 0), 0) : ex;
    asg = potion_source(P, AST_EXPR, PN_TUP(p5_fix_assign(P, lineno, line, potion_source(P, AST_ASSIGN, tgt, v, PN_NIL, lineno, line))), PN_NIL, PN_NIL, lineno, line);
    out = PN_PUSH(out, potion_source(P, AST_MSG, PN_S(m, 0), PN_S(m, 1), potion_source(P, AST_BLOCK, PN_TUP(asg), PN_NIL, PN_NIL, lineno, line), lineno, line));
  }
  return potion_source(P, AST_EXPR, out, PN_NIL, PN_NIL, lineno, line);
}
/* the condition of `while (l:list assign e:eqs)`: a single scalar target (not a whole @a/%h) is a
 * scalar rhs whose value of the assignment is the condition (perl); a multi-target list assignment
 * uses the element count. A literal () rhs gets an explicit NIL condition value after the (still run)
 * assignment: perl leaves the target undef (false), and a raw () value is a truthy list element in
 * the while mechanism, so the loop would never terminate. (each %h / each @a exhaust to NIL, p5_each:
 * a raw () has the same problem at the end of the iteration.) Kept in C: greg rule actions do not
 * parse nested brace blocks. */
static PN p5_while_assign_cond(Potion *P, long lineno, PN line, PN l, PN e) {
  PN one = p5_while_single_target(l);
  PN rhs = p5_unparen(P, e);
  if (one == PN_NIL)
    return p5_aasign_count(P, lineno, line, l,
             potion_source(P, AST_LIST, PN_TUP(p5_listctx(P, e)), PN_NIL, PN_NIL, lineno, line));
  { /* () : an empty list literal (EXPR-wrapped or bare); the value of the assignment would be the
        empty list, truthy in the while mechanism (perl: the target is undef, false) */
    PN it = rhs;
    if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR
        && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) == 1)
      it = PN_TUPLE_AT(PN_S(it, 0), 0);
    if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_LIST
        && (PN_S(it, 0) == PN_NIL
            || (PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) == 0)))
      rhs = PN_NIL;
  }
  if (rhs == PN_NIL) {
    /* the rhs of the assignment is a VALUE(NIL), never a bare NIL (the compiler asmb's it) */
    PN nil = potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
    PN asg = p5_fix_assign(P, lineno, line,
             potion_source(P, AST_ASSIGN, one, nil, PN_NIL, lineno, line));
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(asg), nil),
             PN_NIL, PN_NIL, lineno, line);
  }
  PN cnd = p5_ternary_assign(P, lineno, line, one, rhs);
  if (cnd == PN_NIL)
    cnd = p5_fix_assign(P, lineno, line, potion_source(P, AST_ASSIGN, one, rhs, PN_NIL, lineno, line));
  return cnd;
}
/* one `target = value` of a list assignment: an element target ($h{k}, $a[i]) needs p5_fix_assign (the put message) as in `$h{k} = v` */
static void p5_viv_store(PN container);
static PN p5_aa_asg(Potion *P, long lineno, PN line, PN v, PN value) {
  PN a;
  /* a list item wraps the element read once more: EXPR[ EXPR[%ENV, at(k)] ] */
  while (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_EXPR && PN_IS_TUPLE(PN_S(v, 0)) && PN_TUPLE_LEN(PN_S(v, 0)) == 1) {
    PN in = PN_TUPLE_AT(PN_S(v, 0), 0);
    if (!(PN_IS_PTR(in) && PN_VTYPE(in) == PN_TSOURCE && PN_PART(in) == AST_EXPR && PN_IS_TUPLE(PN_S(in, 0)) && PN_TUPLE_LEN(PN_S(in, 0)) >= 2)) break;
    v = in;
  }
  { /* (my $d, *$x) = (undef, []): a glob target is a p5globset, not a store into a local named p5glob */
    PN g = v;
    if (PN_IS_PTR(g) && PN_VTYPE(g) == PN_TSOURCE && PN_PART(g) == AST_EXPR && PN_IS_TUPLE(PN_S(g, 0)) && PN_TUPLE_LEN(PN_S(g, 0)) == 1)
      g = PN_TUPLE_AT(PN_S(g, 0), 0);
    if (PN_IS_PTR(g) && PN_VTYPE(g) == PN_TSOURCE && PN_PART(g) == AST_MSG && PN_IS_STR(PN_S(g, 0)) && !strcmp(PN_STR_PTR(PN_S(g, 0)), "p5glob") &&
        PN_IS_PTR(PN_S(g, 1)) && PN_VTYPE(PN_S(g, 1)) == PN_TSOURCE && PN_IS_TUPLE(PN_S(PN_S(g, 1), 0)) && PN_TUPLE_LEN(PN_S(PN_S(g, 1), 0)) == 2) {
      PN args = PN_S(PN_S(g, 1), 0);
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5globset"),
               potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(PN_TUPLE_AT(args, 0)), PN_TUPLE_AT(args, 1)), value), PN_NIL, PN_NIL, lineno, line),
               PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    }
  }
  { PN e = v; /* ($a, $b[1]) = ..: @b exists from the start */
    while (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) == 1) e = PN_TUPLE_AT(PN_S(e, 0), 0);
    if (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_MSG && PN_S(e, 1) != PN_NIL) p5_viv_store(PN_S(e, 0)); }
  a = potion_source(P, AST_ASSIGN, v, value, PN_NIL, lineno, line);
  if (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE &&
      ((PN_PART(v) == AST_MSG && PN_S(v, 1) != PN_NIL) || (PN_PART(v) == AST_EXPR && PN_IS_TUPLE(PN_S(v, 0)) && PN_TUPLE_LEN(PN_S(v, 0)) >= 2) ||
       (p5_tied_n && PN_PART(v) == AST_EXPR && p5_var_msg(v) != PN_NIL && p5_var_msg(v) != v))) {   /* ($tied, $b) = ..: the p5tfetch read becomes a STORE */
    a = p5_fix_assign(P, lineno, line, a);
  }
  return a;
}
/* %h as a list (`@l = %h`, `($k, $v) = %h`): EXPR[ (), p5ext(%h) ], the key/value pairs; else NIL */
static PN p5_hash_pairs(Potion *P, PN item) {
  PN m = item;
  while (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_EXPR && PN_IS_TUPLE(PN_S(m, 0)) && PN_TUPLE_LEN(PN_S(m, 0)) == 1) m = PN_TUPLE_AT(PN_S(m, 0), 0);
  if (!(PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) &&
        PN_STR_LEN(PN_S(m, 0)) > 1 && PN_STR_PTR(PN_S(m, 0))[0] == '%'))
    return PN_NIL;
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, 0, PN_NIL)),
           potion_source(P, AST_MSG, PN_STR("p5ext"), potion_source(P, AST_LIST, PN_TUP(m), PN_NIL, PN_NIL, 0, PN_NIL), PN_NIL, 0, PN_NIL)),
           PN_NIL, PN_NIL, 0, PN_NIL);
}
static int p5_is_callish(PN e);
static int p5_is_range(PN u);
/* the `my $x` list items ((my $k, my $p) = .., f(my $x), ("c", my $x) ||= 1): the variable node, remembered by identity
   so that a list op-assignment can declare (reset) its target first */
static PN p5_my_terms;
static PN p5_my_term(Potion *P, PN s) {
  if (!p5_my_terms) { p5_my_terms = PN_TUP0(); potion_gc_root(P, &p5_my_terms); }
  { PN m = s; /* the node a list op-assignment sees after peeling the single item EXPR wrappers */
    while (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_EXPR && PN_IS_TUPLE(PN_S(m, 0)) && PN_TUPLE_LEN(PN_S(m, 0)) == 1)
      m = PN_TUPLE_AT(PN_S(m, 0), 0);
    p5_my_terms = PN_PUSH(p5_my_terms, m); }
  return s;
}
static int p5_is_my_term(PN s) {
  PN_SIZE i;
  if (p5_my_terms) for (i = 0; i < PN_TUPLE_LEN(p5_my_terms); i++) if (PN_TUPLE_AT(p5_my_terms, i) == s) return 1;
  return 0;
}
static int p5_isa_dyn;
/* the file level variables (no `my`) of a main program that has an eval STRING: created at its start and registered
 * with their references (p5evglobals), so that the string sees and assigns them (lib/p5/p5eval.c) */
static int p5_eval_used, p5_mainvars_n, p5_mainparse;
static int p5_main_done; /* the parse of the program has ended: later parses are run time ones (eval STRING, require, do FILE) */
static int p5_parse_depth;
static char p5_mainvars[512][64];
static void p5_sub_global(PN name);
static PN p5_flatten_multi(Potion *P, long lineno, PN line, PN list_ast);
/* is E (in single EXPRs) the call NAME(..)? */
static int p5_is_each(PN e) { /* EXPR[.., MSG p5each]: each %h / each @a */
  PN m;
  while (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) == 1 &&
         PN_IS_PTR(PN_TUPLE_AT(PN_S(e, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(e, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(e, 0), 0)) == AST_EXPR)
    e = PN_TUPLE_AT(PN_S(e, 0), 0);
  if (!(PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) >= 2)) return 0;
  m = PN_TUPLE_AT(PN_S(e, 0), PN_TUPLE_LEN(PN_S(e, 0)) - 1);
  return PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5each");
}
static int p5_is_named_call(PN e, const char *name) {
  while (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) == 1) e = PN_TUPLE_AT(PN_S(e, 0), 0);
  return PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_MSG && PN_IS_STR(PN_S(e, 0)) && !strcmp(PN_STR_PTR(PN_S(e, 0)), name) && PN_S(e, 1) != PN_NIL;
}
/* @a[KEYS] / @h{KEYS} is EXPR[LIST(KEYS), MSG p5slice(LIST(MSG @a))]: the variable MSG (no args), the keys in *KEYS */
static PN p5_slice_target(PN st, PN *keys) {
  PN kl, m, a;
  if (!PN_IS_TUPLE(st) || PN_TUPLE_LEN(st) != 2) return PN_NIL;
  kl = PN_TUPLE_AT(st, 0); m = PN_TUPLE_AT(st, 1);
  if (!(PN_IS_PTR(kl) && PN_VTYPE(kl) == PN_TSOURCE && PN_PART(kl) == AST_LIST && PN_IS_TUPLE(PN_S(kl, 0)))) return PN_NIL;
  if (!(PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5slice") &&
        PN_IS_PTR(PN_S(m, 1)) && PN_VTYPE(PN_S(m, 1)) == PN_TSOURCE && PN_PART(PN_S(m, 1)) == AST_LIST && PN_IS_TUPLE(PN_S(PN_S(m, 1), 0)) &&
        PN_TUPLE_LEN(PN_S(PN_S(m, 1), 0)) == 1)) return PN_NIL;
  a = PN_TUPLE_AT(PN_S(PN_S(m, 1), 0), 0);
  while (PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_EXPR && PN_IS_TUPLE(PN_S(a, 0)) && PN_TUPLE_LEN(PN_S(a, 0)) == 1)
    a = PN_TUPLE_AT(PN_S(a, 0), 0);
  if (!(PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_MSG && PN_S(a, 1) == PN_NIL && PN_IS_STR(PN_S(a, 0)) &&
        (PN_STR_PTR(PN_S(a, 0))[0] == '@' || PN_STR_PTR(PN_S(a, 0))[0] == '%'))) return PN_NIL;
  *keys = PN_S(kl, 0);
  return a;
}
/* a constant key of a slice: VALUE int/string (unwrapped from EXPR) */
static PN p5_const_key(PN k) {
  while (PN_IS_PTR(k) && PN_VTYPE(k) == PN_TSOURCE && PN_PART(k) == AST_EXPR && PN_IS_TUPLE(PN_S(k, 0)) && PN_TUPLE_LEN(PN_S(k, 0)) == 1)
    k = PN_TUPLE_AT(PN_S(k, 0), 0);
  if (PN_IS_PTR(k) && PN_VTYPE(k) == PN_TSOURCE && PN_PART(k) == AST_VALUE && (PN_IS_INT(PN_S(k, 0)) || PN_IS_STR(PN_S(k, 0)))) return PN_S(k, 0);
  return PN_P5NOARG;
}
/* ($a, @b[0..2], $c) = LIST: a slice target with constant keys is its elements, each one target */
static PN p5_aasign_slices(Potion *P, long lineno, PN line, PN lhs) {
  PN out = PN_TUP0();
  PN_SIZE i, k;
  int changed = 0;
  for (i = 0; i < PN_TUPLE_LEN(PN_S(lhs, 0)); i++) {
    PN t = PN_TUPLE_AT(PN_S(lhs, 0), i), u = t, b = PN_NIL, keys = PN_NIL, ks = PN_TUP0();
    int ok = 0;
    while (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 1)
      u = PN_TUPLE_AT(PN_S(u, 0), 0);
    if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 2) {
      b = p5_slice_target(PN_S(u, 0), &keys);
      if (b != PN_NIL) {
        ok = 1;
        for (k = 0; ok && k < PN_TUPLE_LEN(keys); k++) {
          PN kv = p5_const_key(PN_TUPLE_AT(keys, k)), rg = PN_TUPLE_AT(keys, k);
          if (kv != PN_P5NOARG) { ks = PN_PUSH(ks, kv); continue; }
          while (PN_IS_PTR(rg) && PN_VTYPE(rg) == PN_TSOURCE && PN_PART(rg) == AST_EXPR && PN_IS_TUPLE(PN_S(rg, 0)) && PN_TUPLE_LEN(PN_S(rg, 0)) == 1)
            rg = PN_TUPLE_AT(PN_S(rg, 0), 0);
          if (PN_IS_PTR(rg) && PN_VTYPE(rg) == PN_TSOURCE && PN_PART(rg) == AST_MSG && PN_IS_STR(PN_S(rg, 0)) && !strcmp(PN_STR_PTR(PN_S(rg, 0)), "p5range") &&
              PN_IS_PTR(PN_S(rg, 1)) && PN_IS_TUPLE(PN_S(PN_S(rg, 1), 0)) && PN_TUPLE_LEN(PN_S(PN_S(rg, 1), 0)) == 2) {
            PN lo = p5_const_key(PN_TUPLE_AT(PN_S(PN_S(rg, 1), 0), 0)), hi = p5_const_key(PN_TUPLE_AT(PN_S(PN_S(rg, 1), 0), 1));
            if (PN_IS_INT(lo) && PN_IS_INT(hi) && PN_INT(hi) - PN_INT(lo) < 256) { long x; for (x = PN_INT(lo); x <= PN_INT(hi); x++) ks = PN_PUSH(ks, PN_NUM(x)); continue; }
          }
          ok = 0;
        }
      }
    }
    if (!ok) { out = PN_PUSH(out, t); continue; }
    changed = 1;
    for (k = 0; k < PN_TUPLE_LEN(ks); k++)
      out = PN_PUSH(out, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_S(b, 0), potion_source(P, AST_LIST,
              PN_TUP(potion_source(P, AST_VALUE, PN_TUPLE_AT(ks, k), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
              PN_NIL, PN_NIL, lineno, line));
  }
  return changed ? potion_source(P, AST_LIST, out, PN_NIL, PN_NIL, lineno, line) : lhs;
}
static PN p5_aasign(Potion *P, long lineno, PN line, PN lhs, PN r);
/* scalar(LHS = RHS): the assignment through a temporary array, its value the number of RHS elements */
static PN p5_aasign_scalar(Potion *P, long lineno, PN line, PN lhs, PN r) {
  static int ctr = 0;
  char nb[40];
  int nn = snprintf(nb, sizeof nb, "@__sc_%d", ctr++);
  PN tl = potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  PN s1 = PN_TUP0(), a[1];
  long k;
  PN one = PN_IS_TUPLE(PN_S(r, 0)) && PN_TUPLE_LEN(PN_S(r, 0)) == 1 ? PN_TUPLE_AT(PN_S(r, 0), 0) : PN_NIL;
  while (PN_IS_PTR(one) && PN_VTYPE(one) == PN_TSOURCE && PN_PART(one) == AST_EXPR && PN_IS_TUPLE(PN_S(one, 0)) && PN_TUPLE_LEN(PN_S(one, 0)) == 1)
    one = PN_TUPLE_AT(PN_S(one, 0), 0);
  if (one != PN_NIL && !(PN_IS_PTR(one) && PN_VTYPE(one) == PN_TSOURCE && PN_PART(one) == AST_LIST) && !p5_is_range(one)) /* one item (a match, a call): its list */
    a[0] = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, PN_TUPLE_AT(PN_S(tl, 0), 0),
             potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5listof"),
               potion_source(P, AST_LIST, PN_TUP(p5_listctx(P, PN_TUPLE_AT(PN_S(r, 0), 0))), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
               PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  else a[0] = p5_aasign(P, lineno, line, tl, r);
  { /* EXPR[ASSIGN, ASSIGN, ..]: statements; in an expression only a first ASSIGN is one */
    PN e = a[0];
    if (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0))) {
      PN_TUPLE_EACH(PN_S(e, 0), i, v, {
        s1 = PN_PUSH(s1, PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_ASSIGN ? potion_source(P, AST_EXPR, PN_TUP(v), PN_NIL, PN_NIL, lineno, line) : v);
      });
    } else s1 = PN_PUSH(s1, e);
  }
  { /* the targets from the temporary: a slurpy @a / %h takes the rest, the targets after it are empty */
    long nt = PN_IS_TUPLE(PN_S(lhs, 0)) ? (long)PN_TUPLE_LEN(PN_S(lhs, 0)) : 0, slurpy = -1;
    for (k = 0; k < nt; k++) if (p5_slurpy_sigil(P, PN_TUPLE_AT(PN_S(lhs, 0), k))) { slurpy = k; break; }
    for (k = 0; k < nt; k++) {
      PN v = PN_TUPLE_AT(PN_S(lhs, 0), k), value;
      if (p5_undef_target(P, v)) continue;
      if (slurpy < 0 || k <= slurpy) value = p5_tmp_elem(P, lineno, line, nb, nn, k, slurpy < 0 ? nt : k + 1, v);
      else value = p5_slurpy_sigil(P, v) ? potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, lineno, line) : potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
      if (slurpy >= 0 && k > slurpy && p5_slurpy_sigil(P, v) == '%')
        value = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(value), potion_source(P, AST_MSG, PN_STR("table"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
      { PN as = p5_aa_asg(P, lineno, line, v, value);
        s1 = PN_PUSH(s1, PN_IS_PTR(as) && PN_VTYPE(as) == PN_TSOURCE && PN_PART(as) == AST_ASSIGN ? potion_source(P, AST_EXPR, PN_TUP(as), PN_NIL, PN_NIL, lineno, line) : as); }
    }
  }
  s1 = PN_PUSH(s1, potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line)),
         potion_source(P, AST_MSG, PN_STR("length"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_BLOCK, s1, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
static int p5_is_unpack(PN n) { /* unpack(..) */
  PN m;
  while (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 1) n = PN_TUPLE_AT(PN_S(n, 0), 0);
  if (!PN_IS_PTR(n) || PN_VTYPE(n) != PN_TSOURCE || PN_PART(n) != AST_EXPR || !PN_IS_TUPLE(PN_S(n, 0)) || PN_TUPLE_LEN(PN_S(n, 0)) < 2) return 0;
  m = PN_TUPLE_AT(PN_S(n, 0), PN_TUPLE_LEN(PN_S(n, 0)) - 1);
  return PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strncmp(PN_STR_PTR(PN_S(m, 0)), "p5unpack", 8);
}
static PN p5_aasign(Potion *P, long lineno, PN line, PN lhs, PN r) {
  static int ctr = 0;
  if (PN_IS_TUPLE(PN_S(lhs, 0)) && PN_TUPLE_LEN(PN_S(lhs, 0)) >= 1) lhs = p5_aasign_slices(P, lineno, line, lhs);
  if (PN_IS_TUPLE(PN_S(lhs, 0)) && PN_TUPLE_LEN(PN_S(lhs, 0)) == 1 && PN_IS_TUPLE(PN_S(r, 0)) && PN_TUPLE_LEN(PN_S(r, 0)) == 1) {
    PN ta = p5_ternary_assign(P, lineno, line, PN_TUPLE_AT(PN_S(lhs, 0), 0), PN_TUPLE_AT(PN_S(r, 0), 0));
    if (ta != PN_NIL) return ta;
  }
  if (!PN_IS_TUPLE(PN_S(lhs, 0)) || PN_TUPLE_LEN(PN_S(lhs, 0)) == 0) /* () = EXPR: only evaluate */
    return potion_source(P, AST_EXPR, PN_IS_TUPLE(PN_S(r, 0)) ? PN_S(r, 0) : PN_TUP0(), PN_NIL, PN_NIL, lineno, line);
  char nb[40];
  int nn = snprintf(nb, sizeof nb, "@__aa_%d", ctr++);
  PN items = PN_S(r, 0), s1 = PN_TUP0(), tmp;
  { PN_SIZE gi; /* ($x, $y) = .. in a sub: undeclared names are the package variables */
    for (gi = 0; gi < PN_TUPLE_LEN(PN_S(lhs, 0)); gi++) {
      PN t = PN_TUPLE_AT(PN_S(lhs, 0), gi);
      while (PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_EXPR && PN_IS_TUPLE(PN_S(t, 0)) && PN_TUPLE_LEN(PN_S(t, 0)) == 1)
        t = PN_TUPLE_AT(PN_S(t, 0), 0);
      if (PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_MSG && PN_S(t, 1) == PN_NIL) p5_sub_global(PN_S(t, 0));
    } }
  /* ($a, $b) = qw(x y): the qw word LIST is the rhs list itself */
  if (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1) {
    PN it = PN_TUPLE_AT(items, 0);
    if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) &&
        PN_TUPLE_LEN(PN_S(it, 0)) == 1) {
      PN inner = PN_TUPLE_AT(PN_S(it, 0), 0);
      if (PN_IS_PTR(inner) && PN_VTYPE(inner) == PN_TSOURCE && PN_PART(inner) == AST_LIST) { r = inner; items = PN_S(r, 0); }
    }
  }
  /* A slurpy list/hash target takes the remaining elements wherever it appears;
   * targets after it receive undef. This covers local (@ARGV, $/) = PATH. */
  {
    long nt = PN_TUPLE_LEN(PN_S(lhs, 0)), slurpy = -1, i;
    for (i = 0; i < nt; i++)
      if (p5_slurpy_sigil(P, PN_TUPLE_AT(PN_S(lhs, 0), i))) { slurpy = i; break; }
    if (slurpy >= 0) {
      PN src = (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1) ? PN_TUPLE_AT(items, 0) : r;
      { /* `= @$ref` / `= @{$ref}` reach here as the placeholder name MSG "@$ref" (p5_list_elem decodes it): the array REF points to */
        PN w = src;
        while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1) w = PN_TUPLE_AT(PN_S(w, 0), 0);
        if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_MSG && PN_S(w, 1) == PN_NIL && PN_IS_STR(PN_S(w, 0)) && PN_STR_LEN(PN_S(w, 0)) > 2 &&
            PN_STR_PTR(PN_S(w, 0))[0] == '@' && PN_STR_PTR(PN_S(w, 0))[1] == '$')
          src = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_MSG, potion_str(P, PN_STR_PTR(PN_S(w, 0)) + 1), PN_NIL, PN_NIL, lineno, line)),
                  potion_source(P, AST_MSG, PN_STR("p5aref"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
      }
      tmp = potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line);
      s1 = PN_PUSH(s1, potion_source(P, AST_ASSIGN, tmp, src, PN_NIL, lineno, line));
      for (i = 0; i < nt; i++) {
        PN v = PN_TUPLE_AT(PN_S(lhs, 0), i), value;
        if (p5_undef_target(P, v)) continue;
        if (i < slurpy)
          value = p5_tmp_elem(P, lineno, line, nb, nn, i, nt, v);
        else if (i == slurpy)
          value = p5_tmp_elem(P, lineno, line, nb, nn, i, i + 1, v);
        else { /* after the slurpy target: undef, an array or hash is empty (a later push or store must work) */
          int sg = p5_slurpy_sigil(P, v);
          value = sg == '@' ? potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)
                : sg == '%' ? potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, lineno, line)),
                                potion_source(P, AST_MSG, PN_STR("table"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)
                : potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
        }
        s1 = PN_PUSH(s1, p5_aa_asg(P, lineno, line, v, value));
      }
      return potion_source(P, AST_EXPR, s1, PN_NIL, PN_NIL, lineno, line);
    }
  }
  /* 'my ($a, $b) = f(...)' / split ...: one call item whose value is the list; scalar
   * values of a single variable keep the element-wise path below */
  if (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1 && p5_list_call(P, PN_TUPLE_AT(items, 0),
        PN_IS_TUPLE(PN_S(lhs, 0)) ? (long)PN_TUPLE_LEN(PN_S(lhs, 0)) : 0))
    return p5_aasign_count_stmt(P, lineno, line, lhs, r);
  { PN hp = PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1 ? p5_hash_pairs(P, PN_TUPLE_AT(items, 0)) : PN_NIL;
    if (hp != PN_NIL) { r = hp; goto pairs; } }   /* ($k, $v) = %h */
  if (!PN_IS_TUPLE(items) || PN_TUPLE_LEN(items) < 2) {
    PN_SIZE nt = PN_IS_TUPLE(PN_S(lhs, 0)) ? PN_TUPLE_LEN(PN_S(lhs, 0)) : 0;
    int firstel = nt == 1 && PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1 &&
                  (p5_is_callish(PN_TUPLE_AT(items, 0)) || p5_is_range(PN_TUPLE_AT(items, 0)) || p5_is_named_call(PN_TUPLE_AT(items, 0), "caller") ||
                   p5_is_each(PN_TUPLE_AT(items, 0)) || p5_is_unpack(PN_TUPLE_AT(items, 0)));   /* my ($x) = (5..9) / caller / each @a */
    PN_TUPLE_EACH(PN_S(lhs, 0), i, v, {
    if (p5_undef_target(P, v)) continue;
      PN el = p5_list_elem(P, lineno, line, r, i);
      if (firstel) el = p5_fcall(P, lineno, line, "p5firstel", PN_TUP(el)); /* the first element of a list result, the value itself otherwise (perl) */
      s1 = PN_PUSH(s1, p5_aa_asg(P, lineno, line, v, el));
    });
    return potion_source(P, AST_EXPR, s1, PN_NIL, PN_NIL, lineno, line);
  }
  if (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_LIST) r = p5_flatten_multi(P, lineno, line, r); /* ($x, $y) = ($a, @c) */
pairs:
  tmp = potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line);
  s1 = PN_PUSH(s1, potion_source(P, AST_ASSIGN, tmp, r, PN_NIL, lineno, line));
  PN_TUPLE_EACH(PN_S(lhs, 0), i, v, {
    if (p5_undef_target(P, v)) continue;
    PN el = potion_source(P, AST_MSG, PN_STRN(nb, nn),
              potion_source(P, AST_LIST,
                PN_TUP(potion_source(P, AST_VALUE, PN_NUM(i), PN_NIL, PN_NIL, lineno, line)),
                PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
    s1 = PN_PUSH(s1, p5_aa_asg(P, lineno, line, v,
            potion_source(P, AST_EXPR, PN_TUP(el), PN_NIL, PN_NIL, lineno, line)));
  });
  return potion_source(P, AST_EXPR, s1, PN_NIL, PN_NIL, lineno, line);
}

static PN p5_flatten1(Potion *P, PN list_ast);
static PN p5_listctx(Potion *P, PN item);
/* @$r / @{EXPR}: the list REF points to (the reference is the tuple itself) */
static PN p5_aref(Potion *P, long lineno, PN line, PN node) {
  return potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(node), potion_source(P, AST_MSG, PN_STR("p5aref"), PN_NIL, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
static PN p5_flatten_multi(Potion *P, long lineno, PN line, PN list_ast);
/* map/grep/sort BLOCK LIST: EXPR[LIST, MSG p5xxx(block)] -- the list is the
 * receiver (a lone array is used directly, not nested) */
/* `my ($a, $b) = LIST` as the list of map/grep/sort (p5_aasign_count: EXPR[@__ac_N = rhs, $a = .., $b = .., @__ac_N.length]):
 * the value is the declared variables after the assignment, not the count */
static PN p5_aasign_list(Potion *P, long lineno, PN line, PN e) {
  PN st, last, vars = PN_TUP0();
  PN_SIZE i;
  if (!(PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) >= 2)) return e;
  st = PN_S(e, 0);
  last = PN_TUPLE_AT(st, PN_TUPLE_LEN(st) - 1);
  if (!(PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_EXPR && PN_IS_TUPLE(PN_S(last, 0)) && PN_TUPLE_LEN(PN_S(last, 0)) == 2)) return e;
  { PN a = PN_TUPLE_AT(PN_S(last, 0), 0), b = PN_TUPLE_AT(PN_S(last, 0), 1);
    if (!(PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_MSG && PN_IS_STR(PN_S(a, 0)) && !strncmp(PN_STR_PTR(PN_S(a, 0)), "@__ac_", 6) &&
          PN_IS_PTR(b) && PN_VTYPE(b) == PN_TSOURCE && PN_PART(b) == AST_MSG && PN_IS_STR(PN_S(b, 0)) && !strcmp(PN_STR_PTR(PN_S(b, 0)), "length"))) return e; }
  for (i = 1; i + 1 < PN_TUPLE_LEN(st); i++) {
    PN as = PN_TUPLE_AT(st, i);
    if (PN_IS_PTR(as) && PN_VTYPE(as) == PN_TSOURCE && PN_PART(as) == AST_ASSIGN) vars = PN_PUSH(vars, PN_S(as, 0));
  }
  { PN out = PN_TUP0();
    for (i = 0; i + 1 < PN_TUPLE_LEN(st); i++) out = PN_PUSH(out, PN_TUPLE_AT(st, i));
    out = PN_PUSH(out, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST, vars, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
    return potion_source(P, AST_EXPR, out, PN_NIL, PN_NIL, lineno, line); }
}
static int p5_want_used;
static PN p5_want_call(Potion *P, long lineno, PN line, int ctx);
static PN p5_listop(Potion *P, long lineno, PN line, const char *op, PN block, PN items) {
  /* a single item (@a, (1,2,3), keys %h) already is the list; the natives wrap a
   * lone scalar themselves */
  PN lst;
  if (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1) { /* map {..} (@a, @b) / (keys %a, keys %b): the items of the parenthesized list */
    PN it = PN_TUPLE_AT(items, 0);
    while (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) == 1)
      it = PN_TUPLE_AT(PN_S(it, 0), 0);
    if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_LIST && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) > 1)
      items = PN_S(it, 0);
  }
  if (PN_IS_TUPLE(items)) { PN_SIZE li; for (li = 0; li < PN_TUPLE_LEN(items); li++) p5_listctx(P, PN_TUPLE_AT(items, li)); } /* the list of map/grep/sort is in list context */
  lst = (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1)
    ? p5_aasign_list(P, lineno, line, PN_TUPLE_AT(items, 0))
    : p5_flatten_multi(P, lineno, line, potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line));   /* sort 4, @p: the array items are spread */
  if (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1) { /* grep {..} 1 / map {..} $x: a one element list (a number has no p5map) */
    PN it = PN_TUPLE_AT(items, 0);
    while (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) == 1)
      it = PN_TUPLE_AT(PN_S(it, 0), 0);
    if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && (PN_PART(it) == AST_VALUE ||
        (PN_PART(it) == AST_MSG && PN_S(it, 1) == PN_NIL && PN_IS_STR(PN_S(it, 0)) && PN_STR_PTR(PN_S(it, 0))[0] == '$')))
      lst = potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line);
    else if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_MSG && PN_S(it, 1) != PN_NIL && PN_IS_STR(PN_S(it, 0)) &&
             (PN_STR_PTR(PN_S(it, 0))[0] == '@' || PN_STR_PTR(PN_S(it, 0))[0] == '%') && PN_PART(PN_S(it, 1)) == AST_LIST)
      lst = potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line); /* map {..} $a[0] / $h{k}: the element */
    else if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) >= 2) {
      PN lm = PN_TUPLE_AT(PN_S(it, 0), PN_TUPLE_LEN(PN_S(it, 0)) - 1); /* map {..} (LIST)[0] / $a[0] / $h{k}: one element */
      if (PN_IS_PTR(lm) && PN_VTYPE(lm) == PN_TSOURCE && PN_PART(lm) == AST_MSG && PN_IS_STR(PN_S(lm, 0)) && !strcmp(PN_STR_PTR(PN_S(lm, 0)), "at"))
        lst = potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line);
    }
  }
  if (p5_want_used && PN_IS_TUPLE(items)) { /* sort f(): the calls of the list are in list context (wantarray is 1) */
    PN_SIZE ci; int callish = 0;
    for (ci = 0; ci < PN_TUPLE_LEN(items) && !callish; ci++) callish = p5_is_callish(PN_TUPLE_AT(items, ci));
    if (callish)
      lst = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5wantend"),
              potion_source(P, AST_LIST, PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(p5_want_call(P, lineno, line, 1)), PN_NIL, PN_NIL, lineno, line)), lst),
                PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  }
  PN msg;
  if (block != PN_NIL && (!strcmp(op, "p5map") || !strcmp(op, "p5grep"))) {
    /* the block is a closure taking the element as $_: a `$_` the caller assigned (for, $_ = ..) is a local of the
     * enclosing proto that the natives cannot set, the parameter shadows it */
    PN proto;
    if (!strcmp(op, "p5map") && PN_IS_TUPLE(PN_S(block, 0)) && PN_TUPLE_LEN(PN_S(block, 0)) > 0) { /* map { [$_, 1] }: one reference per element */
      PN last = PN_TUPLE_AT(PN_S(block, 0), PN_TUPLE_LEN(PN_S(block, 0)) - 1), st;
      while (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_EXPR && PN_IS_TUPLE(PN_S(last, 0)) && PN_TUPLE_LEN(PN_S(last, 0)) == 1
             && PN_IS_PTR(PN_TUPLE_AT(PN_S(last, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(last, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(last, 0), 0)) == AST_EXPR)
        last = PN_TUPLE_AT(PN_S(last, 0), 0);
      st = PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_EXPR ? PN_S(last, 0) : PN_NIL;
      if (PN_IS_TUPLE(st) && PN_TUPLE_LEN(st) == 2) {
        PN m = PN_TUPLE_AT(st, 1), l0 = PN_TUPLE_AT(st, 0);
        if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "clone")
            && PN_IS_PTR(l0) && PN_VTYPE(l0) == PN_TSOURCE && (PN_PART(l0) == AST_LIST || PN_PART(l0) == AST_EXPR)) /* [..] (also [ map {..} L ], whose items are spread) */
          op = "p5mapr";
      }
    }
    proto = potion_source(P, AST_PROTO, potion_source(P, AST_LIST, PN_TUP(PN_STRN("$_", 2)), PN_NIL, PN_NIL, lineno, line), block, PN_NIL, lineno, line);
    msg = potion_source(P, AST_MSG, PN_STR(op), potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(proto), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(lst), msg), PN_NIL, PN_NIL, lineno, line);
  }
  msg = block != PN_NIL
    ? potion_source(P, AST_MSG, PN_STR(op), PN_NIL, block, lineno, line)
    : potion_source(P, AST_MSG, PN_STR(op),
        potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line)),
                      PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(lst), msg), PN_NIL, PN_NIL, lineno, line);
}

/* 'local $x = EXPR;' inside a block: the thunks run in source order, so a
 * local statement records the variable name; the enclosing block (bracketed
 * by block-mark / the block action) then saves the old value in a temporary
 * at its start and restores it after the last statement. Limits: 'return',
 * 'die' and loop 'last'/'next' skip the restore; only plain scalars. */
#define P5_LOCAL_MAX 64
static PN p5_local_names[P5_LOCAL_MAX];
static int p5_local_n, p5_local_marks[16], p5_local_depth, p5_local_ctr;
/* the current package ("" is main); `{ package Foo; ... }` ends with its block, a required
 * file starts in main */
static char p5_pkg[64];
static char p5_cursub[64]; /* the named sub being parsed: for next::method */
static char p5_pkg_stack[32][64];
static int p5_pkg_depth;
static void p5_pkg_save(void) {
  if (p5_pkg_depth < 32) strcpy(p5_pkg_stack[p5_pkg_depth], p5_pkg);
  p5_pkg_depth++;
}
static void p5_pkg_restore(void) {
  p5_pkg_depth--;
  if (p5_pkg_depth >= 0 && p5_pkg_depth < 32) strcpy(p5_pkg, p5_pkg_stack[p5_pkg_depth]);
}
static void p5_set_cursub(PN name) {
  const char *n = PN_STR_PTR(name), *c = strrchr(n, ':');
  if (c) n = c + 1;
  if (strlen(n) < 64) strcpy(p5_cursub, n);
}
/* method m :before: next::method in the body knows it is m:before (an error), m:around (the next around) */
static void p5_cursub_comb(PN attrs) {
  static const char *const kinds[] = { "before", "after", "around", NULL };
  char ab[256], k[16];
  int q;
  if (!PN_IS_STR(attrs)) return;
  snprintf(ab, sizeof ab, "\001%s\001", PN_STR_PTR(attrs));
  for (q = 0; kinds[q]; q++) {
    snprintf(k, sizeof k, "\001%s\001", kinds[q]);
    if (strstr(ab, k) && strlen(p5_cursub) + strlen(kinds[q]) + 2 < sizeof p5_cursub) { strcat(p5_cursub, ":"); strcat(p5_cursub, kinds[q]); return; }
  }
}
static void p5_set_pkg(PN name) {
  if (PN_STR_LEN(name) == 4 && !memcmp(PN_STR_PTR(name), "main", 4)) p5_pkg[0] = 0; /* main is the unqualified package */
  else if (PN_STR_LEN(name) < 64) { memcpy(p5_pkg, PN_STR_PTR(name), PN_STR_LEN(name)); p5_pkg[PN_STR_LEN(name)] = 0; }
}
/* `state $n = 0;`: a variable that lives as long as the program: the global $__st_N_n, which the name $n
 * is mapped to until the end of the enclosing block (p5_vn consults the map) */
static void p5_viv_add(const char *name);
static int p5_strcmp_ovl; /* a use overload of the program overloads cmp/eq/ne: eq ne cmp go through p5strop (lib/p5/p5oo.c) */
/* the lexicals declared inside the BEGIN block being parsed: no main globals (p5_bg_globname) */
static char p5_bg_my[64][64];
static int p5_bg_myn, p5_begin_depth;
static void p5_bg_mynote(const char *nm) { if (p5_begin_depth > 0 && p5_bg_myn < 64 && strlen(nm) < 64) strcpy(p5_bg_my[p5_bg_myn++], nm); }
static char p5_state_keys[32][48], p5_state_globals[32][64];
static int p5_state_n, p5_state_marks[16], p5_state_ctr;
/* %^H and $^H are scoped by the enclosing block / file at parse (action) time, see p5hhpush in lib/p5/p5number.c */
static void p5_hh_save(Potion *P, int clear) { potion_send(P->lobby, PN_STR("p5hhpush"), clear ? PN_TRUE : PN_FALSE); }
static void p5_hh_restore(Potion *P) { potion_send(P->lobby, PN_STR("p5hhpop")); }
/* is the list item a call (f(..), stat(..), $o->m(..)): in (CALL)[i] its list result is spread */
static int p5_is_call_item(PN e) {
  while (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) >= 1)
    e = PN_TUPLE_AT(PN_S(e, 0), PN_TUPLE_LEN(PN_S(e, 0)) - 1);
  return PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_MSG && PN_IS_STR(PN_S(e, 0)) && PN_S(e, 1) != PN_NIL &&
         strcmp(PN_STR_PTR(PN_S(e, 0)), "at") && strcmp(PN_STR_PTR(PN_S(e, 0)), "p5sliceof");
}
/* the `my` variables in scope at the current place of the parse (actions run in source order; a block end
   drops its own, p5_local_blockend): eval STRING passes them to the string (p5_evalstr_ast) */
#define P5_LEX_MAX 4096
static char p5_lex_names[P5_LEX_MAX][64];
static char p5_lex_alias[P5_LEX_MAX][72]; /* a `my $x` that shadows a $x of an enclosing block: its own name "$x\002N" */
static int p5_lex_depth[P5_LEX_MAX], p5_lex_n, p5_lex_aliasn;
static char p5_lex_pend[P5_LEX_MAX]; /* declared by the statement being parsed: `my $x = $x` reads the outer $x */
static const char *p5_lex_name(int i) { return p5_lex_alias[i][0] ? p5_lex_alias[i] : p5_lex_names[i]; }
/* the `my` variables of the statement being parsed (p5_vn): p5_decl_mark marks the first assignment of each as a
 * declaration (ASSIGN a[2] = 2), which core/compile.c makes a local of the function even when an enclosing
 * function has a variable of that name (`my $i = 1; sub f { my $i = 7 }` assigned the outer $i) */
static char p5_declp[16][64];
static int p5_declp_n;
struct p5_dmark { int done[16]; };
static void p5_decl_cb(Potion *P, PN t, void *ud) {
  struct p5_dmark *dm = ud;
  PN l;
  int i;
  if (PN_PART(t) != AST_ASSIGN || PN_S(t, 2) != PN_NIL) return;
  l = PN_S(t, 0);
  while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1)
    l = PN_TUPLE_AT(PN_S(l, 0), 0); /* my ($a, @b) = ..: the targets of the list assignment */
  if (!(PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MSG && PN_S(l, 1) == PN_NIL && PN_IS_STR(PN_S(l, 0)))) return;
  for (i = 0; i < p5_declp_n; i++)
    if (!dm->done[i] && !strcmp(p5_declp[i], PN_STR_PTR(PN_S(l, 0)))) {
      dm->done[i] = 1;
      PN_SRC(t)->a[2] = PN_SRC(PN_NUM(2));
      PN_TOUCH(t);
      break;
    }
}
static PN p5_decl_mark(Potion *P, PN s) {
  memset(p5_lex_pend, 0, (size_t)p5_lex_n); /* the statement's `my` variables are visible from the next one on */
  if (p5_declp_n) {
    struct p5_dmark dm;
    memset(&dm, 0, sizeof dm);
    potion_ast_walk(P, s, PN_AST_NOPROTO, p5_decl_cb, &dm);
    p5_declp_n = 0;
  }
  return s;
}
static PN p5_scalar_ref(Potion *P, long lineno, PN line, PN var);
/* eval STRING: a site with active compile time hints (%^H, $^H) passes the index of a snapshot, p5evalstrh compiles with it.
   Both pass the visible lexicals: their names ("$a @b") and a reference to each (\$a, the array, the hash), so that the
   string reads and assigns them (p5_evalstr_wrap, lib/p5/p5eval.c) */
static PN p5_evalstr_ast(Potion *P, long lineno, PN line, PN e) {
  PN idx = potion_send(P->lobby, PN_STR("p5hhsnap")), msg, refs = PN_TUP0(), args;
  char names[4096];
  int i, j, nn = 0, cnt = 0;
  names[0] = 0;
  { PN un = p5_unparen(P, e); /* eval @a: the code is the count (scalar context) */
    if (p5_is_arrvar(un)) e = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(un), potion_source(P, AST_MSG, PN_STR("length"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line); }
  for (i = p5_lex_n - 1; i >= 0 && cnt < 64; i--) { /* the innermost first: a later `my $x` shadows an earlier one */
    int dup = 0;
    for (j = p5_lex_n - 1; j > i && !dup; j--) if (!strcmp(p5_lex_names[j], p5_lex_names[i])) dup = 1;
    if (dup || nn + strlen(p5_lex_names[i]) + 2 >= sizeof names) continue;
    nn += snprintf(names + nn, sizeof names - nn, "%s%s", nn ? " " : "", p5_lex_names[i]);
    { PN var = potion_source(P, AST_MSG, potion_str(P, p5_lex_name(i)), PN_NIL, PN_NIL, lineno, line);
      refs = PN_PUSH(refs, p5_lex_names[i][0] == '$' ? p5_scalar_ref(P, lineno, line, var) : var); }
    cnt++;
  }
  args = PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, potion_str2(P, names, nn), PN_NIL, PN_NIL, lineno, line)),
                 potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST, refs, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
  if (PN_IS_INT(idx))
    msg = potion_source(P, AST_MSG, PN_STR("p5evalstrh"), potion_source(P, AST_LIST,
            PN_PUSH(PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, idx, PN_NIL, PN_NIL, lineno, line)), PN_TUPLE_AT(args, 0)), PN_TUPLE_AT(args, 1)),
            PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  else msg = potion_source(P, AST_MSG, PN_STR("p5evalstr"), potion_source(P, AST_LIST, args, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  /* the string is compiled in the package of this site: p5evalpkg(CODE, PKG) notes it */
  e = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5evalpkg"), potion_source(P, AST_LIST,
        PN_PUSH(PN_TUP(e), potion_source(P, AST_VALUE, potion_str(P, p5_pkg[0] ? p5_pkg : "main"), PN_NIL, PN_NIL, lineno, line)),
        PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUPIF(e), msg), PN_NIL, PN_NIL, lineno, line);
}
/* is NAME localized in the current block (`local *_; tie $_, ..`: the tie ends with the block) */
static int p5_local_in_block(PN name) {
  int i = p5_local_depth > 0 && p5_local_depth <= 16 ? p5_local_marks[p5_local_depth - 1] : 0;
  for (; i < p5_local_n; i++)
    if (PN_IS_STR(p5_local_names[i]) && PN_STR_LEN(p5_local_names[i]) == PN_STR_LEN(name) && !strcmp(PN_STR_PTR(p5_local_names[i]), PN_STR_PTR(name))) return 1;
  return 0;
}
static void p5_local_blockstart(Potion *P) {
  p5_pkg_save();
  p5_hh_save(P, 0);
  if (p5_local_depth < 16) { p5_local_marks[p5_local_depth] = p5_local_n; p5_state_marks[p5_local_depth] = p5_state_n; }
  p5_local_depth++;
}
static PN p5_local_note(Potion *P, PN name);
/* local *NAME = ..: the sub of the glob is saved at the block start and put back at its end ("*Pkg::name") */
static PN p5_qname(Potion *P, PN n);
static void p5_local_glob(Potion *P, PN n) {
  PN q = p5_qname(P, n);
  char buf[256];
  snprintf(buf, sizeof buf, "*%s", PN_STR_PTR(q));
  p5_local_note(P, potion_str(P, buf));
}
/* the glob slot calls of the save / restore: p5globslot(NAME, "", "CODE") / p5globrestore(NAME, "", saved) */
static PN p5_glob_saverestore(Potion *P, long lineno, PN line, PN name, PN tmp) {
  PN nm = potion_source(P, AST_VALUE, potion_str(P, PN_STR_PTR(name) + 1), PN_NIL, PN_NIL, lineno, line);
  PN pk = potion_source(P, AST_VALUE, PN_STR(""), PN_NIL, PN_NIL, lineno, line);
  PN third = tmp == PN_NIL ? potion_source(P, AST_VALUE, PN_STR("CODE"), PN_NIL, PN_NIL, lineno, line)
                           : potion_source(P, AST_MSG, tmp, PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR(tmp == PN_NIL ? "p5globslot" : "p5globrestore"),
           potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(nm), pk), third), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_local_note(Potion *P, PN name) {
  static int rooted;
  if (!rooted) { /* the names are GC pointers in a static array: keep them updated */
    int i;
    for (i = 0; i < P5_LOCAL_MAX; i++) potion_gc_root(P, &p5_local_names[i]);
    rooted = 1;
  }
  /* a global hash element (%ENV, %^H: EXPR[MSG %h, MSG at(k)]) is saved like the plain element MSG %h(k) */
  if (PN_IS_PTR(name) && PN_VTYPE(name) == PN_TSOURCE && PN_PART(name) == AST_EXPR && PN_IS_TUPLE(PN_S(name, 0)) && PN_TUPLE_LEN(PN_S(name, 0)) == 2) {
    PN b = PN_TUPLE_AT(PN_S(name, 0), 0), a = PN_TUPLE_AT(PN_S(name, 0), 1);
    if (PN_IS_PTR(b) && PN_VTYPE(b) == PN_TSOURCE && PN_PART(b) == AST_MSG && PN_S(b, 1) == PN_NIL && PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE &&
        PN_PART(a) == AST_MSG && PN_IS_STR(PN_S(a, 0)) && !strcmp(PN_STR_PTR(PN_S(a, 0)), "at"))
      name = potion_source(P, AST_MSG, PN_S(b, 0), PN_S(a, 1), PN_NIL, 0, PN_NIL);
  }
  /* a variable read rewritten for a tied name is EXPR[ ... ]: its tuple, not a name; the plain variable is its first item */
  if (PN_IS_TUPLE(name) && PN_TUPLE_LEN(name) >= 1) name = PN_TUPLE_AT(name, 0);
  if (PN_IS_PTR(name) && PN_VTYPE(name) == PN_TSOURCE && PN_PART(name) == AST_MSG && PN_S(name, 1) == PN_NIL && PN_IS_STR(PN_S(name, 0))) name = PN_S(name, 0);
  /* a name is a string; anything else must be an element MSG %h(key): p5_local_blockend reads its key. An unknown shape is not saved. */
  if (!PN_IS_STR(name) && !(PN_IS_PTR(name) && PN_VTYPE(name) == PN_TSOURCE && PN_PART(name) == AST_MSG && PN_IS_STR(PN_S(name, 0)) &&
        PN_IS_PTR(PN_S(name, 1)) && PN_VTYPE(PN_S(name, 1)) == PN_TSOURCE && PN_IS_TUPLE(PN_S(PN_S(name, 1), 0)) && PN_TUPLE_LEN(PN_S(PN_S(name, 1), 0)) >= 1))
    return name;
  if (p5_local_n < P5_LOCAL_MAX) p5_local_names[p5_local_n++] = name;
  return name;
}
static PN p5_vn(Potion *P, const char *sigil, PN name);
/* the variable assigned by the statement S of `local @a = ...`: unwrap EXPR[ASSIGN[MSG name, ..]] */
static PN p5_local_note_target(Potion *P, PN s) {
  while (PN_IS_PTR(s) && PN_PART(s) == AST_EXPR && PN_IS_TUPLE(PN_S(s, 0)) && PN_TUPLE_LEN(PN_S(s, 0)) == 1)
    s = PN_TUPLE_AT(PN_S(s, 0), 0);
  if (PN_IS_PTR(s) && PN_PART(s) == AST_ASSIGN) {
    PN t = PN_S(s, 0);
    while (PN_IS_PTR(t) && PN_PART(t) == AST_EXPR && PN_IS_TUPLE(PN_S(t, 0)) && PN_TUPLE_LEN(PN_S(t, 0)) == 1)
      t = PN_TUPLE_AT(PN_S(t, 0), 0);
    if (PN_IS_PTR(t) && PN_PART(t) == AST_MSG && PN_IS_STR(PN_S(t, 0))) return p5_local_note(P, PN_S(t, 0));
  }
  if (PN_IS_PTR(s) && PN_PART(s) == AST_MSG && PN_IS_STR(PN_S(s, 0)) && !strcmp(PN_STR_PTR(PN_S(s, 0)), "p5setisa") &&
      PN_IS_PTR(PN_S(s, 1)) && PN_IS_TUPLE(PN_S(PN_S(s, 1), 0)) && PN_TUPLE_LEN(PN_S(PN_S(s, 1), 0)) >= 1) { /* local @Pkg::ISA = LIST */
    PN pv = PN_TUPLE_AT(PN_S(PN_S(s, 1), 0), 0);
    if (PN_IS_PTR(pv) && PN_PART(pv) == AST_VALUE && PN_IS_STR(PN_S(pv, 0))) {
      char nm[200];
      snprintf(nm, sizeof nm, "@%s::ISA", PN_STR_PTR(PN_S(pv, 0)));
      return p5_local_note(P, potion_str(P, nm));
    }
  }
  return PN_NIL;
}
/* Record every variable target of `local ($a, @b, %c)`. */
static PN p5_slice_target(PN st, PN *keys);
static void p5_local_note_item(Potion *P, PN v) {
  while (PN_IS_PTR(v) && PN_PART(v) == AST_EXPR && PN_IS_TUPLE(PN_S(v, 0)) && PN_TUPLE_LEN(PN_S(v, 0)) == 1)
    v = PN_TUPLE_AT(PN_S(v, 0), 0);
  if (PN_IS_PTR(v) && PN_PART(v) == AST_MSG && PN_IS_STR(PN_S(v, 0)))
    p5_local_note(P, PN_S(v, 1) != PN_NIL ? v : PN_S(v, 0)); /* local($a[5]): the element MSG @a(5), not the array */
  else if (PN_IS_PTR(v) && PN_PART(v) == AST_EXPR && PN_IS_TUPLE(PN_S(v, 0)) && PN_TUPLE_LEN(PN_S(v, 0)) == 2) {
    PN keys = PN_NIL, b = p5_slice_target(PN_S(v, 0), &keys);
    if (b != PN_NIL) { /* local(@a[4, 6]), local(@h{qw(a b)}): every element */
      PN_SIZE k;
      for (k = 0; k < PN_TUPLE_LEN(keys); k++) {
        PN kk = PN_TUPLE_AT(keys, k);
        while (PN_IS_PTR(kk) && PN_VTYPE(kk) == PN_TSOURCE && PN_PART(kk) == AST_EXPR && PN_IS_TUPLE(PN_S(kk, 0)) && PN_TUPLE_LEN(PN_S(kk, 0)) == 1)
          kk = PN_TUPLE_AT(PN_S(kk, 0), 0);
        if (PN_IS_PTR(kk) && PN_VTYPE(kk) == PN_TSOURCE && PN_PART(kk) == AST_LIST && PN_IS_TUPLE(PN_S(kk, 0))) { /* qw(a b): a nested list */
          PN_SIZE j;
          for (j = 0; j < PN_TUPLE_LEN(PN_S(kk, 0)); j++)
            p5_local_note(P, potion_source(P, AST_MSG, PN_S(b, 0), potion_source(P, AST_LIST, PN_TUP(PN_TUPLE_AT(PN_S(kk, 0), j)), PN_NIL, PN_NIL, 0, PN_NIL), PN_NIL, 0, PN_NIL));
        } else
          p5_local_note(P, potion_source(P, AST_MSG, PN_S(b, 0), potion_source(P, AST_LIST, PN_TUP(kk), PN_NIL, PN_NIL, 0, PN_NIL), PN_NIL, 0, PN_NIL));
      }
    } else
      p5_local_note(P, v); /* local ($x, $SIG{k}) = ..: a global hash element, saved like `local $SIG{k}` */
  }
}
static void p5_local_note_list(Potion *P, PN list) {
  if (!PN_IS_PTR(list) || PN_PART(list) != AST_LIST || !PN_IS_TUPLE(PN_S(list, 0))) return;
  PN_TUPLE_EACH(PN_S(list, 0), i, v, { p5_local_note_item(P, v); });
}
/* state $n [= EXPR]; the first time through: the flag is set and the variable initialised */
static PN p5_state_decl(Potion *P, long lineno, PN line, const char *sigil, PN name, PN init) {
  char key[48], glob[64], flag[64];
  int id = p5_state_ctr++;
  PN gv, fv, set, body;
  snprintf(key, sizeof key, "%s%s", sigil, PN_STR_PTR(name));
  snprintf(glob, sizeof glob, "%s__st_%d_%s", sigil, id, PN_STR_PTR(name));
  snprintf(flag, sizeof flag, "$__si_%d", id);
  if (p5_state_n < 32) { strcpy(p5_state_keys[p5_state_n], key); strcpy(p5_state_globals[p5_state_n++], glob); }
  p5_viv_add(glob);
  p5_viv_add(flag);
  gv = potion_source(P, AST_MSG, potion_str(P, glob), PN_NIL, PN_NIL, lineno, line);
  fv = potion_source(P, AST_MSG, potion_str(P, flag), PN_NIL, PN_NIL, lineno, line);
  set = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, fv, potion_source(P, AST_VALUE, PN_NUM(1), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  if (init == PN_NIL)
    init = sigil[0] == '@' ? potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line)
         : sigil[0] == '%' ? potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line)),
                               potion_source(P, AST_MSG, PN_STR("table"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)
         : potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
  body = potion_source(P, AST_BLOCK, PN_PUSH(PN_TUP(set), potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, gv, init, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)),
                       PN_NIL, PN_NIL, lineno, line);
  /* the value is the variable also when it was set before: if (!$__si_N) { ..; $__st = INIT } else { $__st } */
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_MSG, PN_if,
           potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_NOT, fv, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), body, lineno, line)),
           potion_source(P, AST_MSG, PN_else, PN_NIL, potion_source(P, AST_BLOCK, PN_TUP(potion_source(P, AST_MSG, potion_str(P, glob), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), lineno, line)),
         PN_NIL, PN_NIL, lineno, line);
}
/* -E: p5neg(E) (perl's string negation: -"foo" is "-foo"); a number literal is 0 - E */
static PN p5_unparen(Potion *P, PN e);
static int p5_is_subname(const char *name, long len);
static int p5_is_presub(const char *name, long len);
static PN p5_neg_ast(Potion *P, long lineno, PN line, PN e) {
  PN u;
  e = p5_unparen(P, e);
  u = e;
  while (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 1) u = PN_TUPLE_AT(PN_S(u, 0), 0);
  if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_VALUE && (PN_IS_INT(PN_S(u, 0)) || PN_IS_DBL(PN_S(u, 0))))
    return potion_source(P, AST_MINUS, potion_source(P, AST_VALUE, PN_ZERO, PN_NIL, PN_NIL, lineno, line), e, PN_NIL, lineno, line);
  if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_MSG && PN_S(u, 1) == PN_NIL && PN_IS_STR(PN_S(u, 0)) &&
      (isalpha((unsigned char)PN_STR_PTR(PN_S(u, 0))[0]) || PN_STR_PTR(PN_S(u, 0))[0] == '_') &&
      !p5_is_subname(PN_STR_PTR(PN_S(u, 0)), PN_STR_LEN(PN_S(u, 0))) && !p5_is_presub(PN_STR_PTR(PN_S(u, 0)), PN_STR_LEN(PN_S(u, 0))))
    e = potion_source(P, AST_VALUE, PN_S(u, 0), PN_NIL, PN_NIL, lineno, line); /* -bareword is the string "-bareword" */
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5neg"),
           potion_source(P, AST_LIST, PN_TUP(e), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* `X or Y` / `X and Y` with the words: marked (a[2], no child of AND/OR) because they bind looser than an
   assignment, the rhs parse takes them: p5_wordop_asg turns ASSIGN(l, X or Y) into (l = X) or Y */
static PN p5_wordop(PN op) { PN_SRC(op)->a[2] = PN_SRC(PN_TRUE); return op; }
static int p5_is_wordop(PN e) {
  return PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && (PN_PART(e) == AST_OR || PN_PART(e) == AST_AND) && (PN)PN_SRC(e)->a[2] == PN_TRUE;
}
static PN p5_wordop_root(PN e) { /* the word operator at the top of E (through single EXPR wrappers), else nil */
  while (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) == 1)
    e = PN_TUPLE_AT(PN_S(e, 0), 0);
  return p5_is_wordop(e) ? e : PN_NIL;
}
/* the word operator chain of E whose left operand is the leftmost leaf: *PARENT gets the op holding it */
static PN p5_wordop_leaf(PN root, PN *parent) {
  PN n = root;
  for (;;) {
    PN l = PN_S(n, 0), w = p5_wordop_root(l);
    if (w == PN_NIL) { *parent = n; return l; }
    n = w;
  }
}
/* MK(LEFT) is the assignment of the leftmost operand; the word operators stay around it */
static PN p5_wordop_asg(Potion *P, PN rhs, PN (*mk)(Potion *, void *, PN), void *ud) {
  PN root = p5_wordop_root(rhs), parent, leaf, a;
  if (root == PN_NIL) return mk(P, ud, rhs);
  leaf = p5_wordop_leaf(root, &parent);
  a = mk(P, ud, leaf);
  PN_SRC(parent)->a[0] = PN_SRC(a); PN_TOUCH(parent);
  return root;
}
/* do BLOCK: a closure run by p5do; a block with a return (of the enclosing sub) is inline, if (1) BLOCK */
static int p5_subnest;
static PN p5_do_block(Potion *P, long lineno, PN line, PN b) {
  static PN pat;
  PN caps[PN_AST_CAPS];
  if (!pat) { pat = potion_source(P, AST_MSG, PN_return, potion_ast_wild(P, -1), potion_ast_wild(P, -1), 0, PN_NIL); potion_gc_root(P, &pat); }
  if (p5_subnest > 0 && potion_ast_find(P, pat, b, caps, PN_AST_NOPROTO))
    return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_if,
             potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, PN_TRUE, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), b, lineno, line)),
             PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5do"), PN_NIL, b, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* `for my $a (..)` / `for my $b`: the loop variable is renamed for the loop (p5_vn maps the name until p5_forlist
 * ends the loop, p5_for_my_end): perl's lexical ends with the loop, a later sort { $a <=> $b } reads the globals */
static PN p5_for_my(Potion *P, PN v) {
  char glob[48];
  const char *nm;
  if (!(PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_MSG && PN_IS_STR(PN_S(v, 0)))) return v;
  nm = PN_STR_PTR(PN_S(v, 0));
  if ((strcmp(nm, "$a") && strcmp(nm, "$b")) || p5_state_n >= 32) return v;
  snprintf(glob, sizeof glob, "$__for_%c_%d", nm[1], p5_state_ctr++);
  strcpy(p5_state_keys[p5_state_n], nm);
  strcpy(p5_state_globals[p5_state_n++], glob);
  PN_SRC(v)->a[0] = PN_SRC(potion_str(P, glob)); PN_TOUCH(v);
  return v;
}
static void p5_for_my_end(PN v) {
  if (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_MSG && PN_IS_STR(PN_S(v, 0)) && p5_state_n > 0 &&
      !strcmp(p5_state_globals[p5_state_n - 1], PN_STR_PTR(PN_S(v, 0))))
    p5_state_n--;
}
/* @{"name"} / %{"name"} with a constant name: the global @name / %name (local of a symbolic name) */
static PN p5_symvar(Potion *P, const char *sigil, PN v) {
  PN n = v;
  while (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 1)
    n = PN_TUPLE_AT(PN_S(n, 0), 0);
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 2) {
    PN m = PN_TUPLE_AT(PN_S(n, 0), 1);   /* @{EXPR}: EXPR[EXPR, p5aref] */
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5aref")) {
      n = PN_TUPLE_AT(PN_S(n, 0), 0);
      while (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 1)
        n = PN_TUPLE_AT(PN_S(n, 0), 0);
    }
  }
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && ((PN_PART(n) == AST_VALUE && PN_IS_STR(PN_S(n, 0))) ||   /* @{"aa"} */
      (PN_PART(n) == AST_MSG && PN_S(n, 1) == PN_NIL && PN_IS_STR(PN_S(n, 0)) && !strchr("$@%&*", PN_STR_PTR(PN_S(n, 0))[0])))) {   /* @{aa} */
    char buf[128];
    snprintf(buf, sizeof buf, "%s%s", sigil, PN_STR_PTR(PN_S(n, 0)));
    return potion_source(P, AST_MSG, potion_str(P, buf), PN_NIL, PN_NIL, 0, PN_NIL);
  }
  return v;
}
/* local @a / local %h without a value: an empty list or hash */
static PN p5_local_empty(Potion *P, long lineno, PN line, PN var) {
  PN init = PN_STR_PTR(PN_S(var, 0))[0] == '@'
    ? potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line)
    : potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line)),
        potion_source(P, AST_MSG, PN_STR("table"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_ASSIGN, var, init, PN_NIL, lineno, line);
}
static void p5_viv_scalar(PN name);
/* delete local ELEM: ELEM is MSG %h(LIST k) / MSG @a(LIST i) */
static int p5_dl_shape(PN l) {
  return PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MSG && PN_IS_STR(PN_S(l, 0)) && PN_S(l, 1) != PN_NIL &&
         (PN_STR_PTR(PN_S(l, 0))[0] == '%' || PN_STR_PTR(PN_S(l, 0))[0] == '@');
}
static PN p5_delete_local(Potion *P, PN l) {
  if (!p5_dl_shape(l)) return PN_TUP(l); /* a tied element: no delete */
  int h = PN_STR_PTR(PN_S(l, 0))[0] == '%';
  long ln = PN_SRC(l)->loc.lineno;
  return PN_PUSH(PN_TUP(potion_source(P, AST_MSG, PN_S(l, 0), PN_NIL, PN_NIL, ln, P->line)),
                 potion_source(P, AST_MSG, PN_STR(h ? "delete" : "p5delete"), PN_S(l, 1), PN_NIL, ln, P->line));
}
static PN p5_local_note_of(Potion *P, PN scalar_ast) { p5_viv_scalar(PN_S(scalar_ast, 0)); return p5_local_note(P, PN_S(scalar_ast, 0)); }
static PN p5_str_value(Potion *P, PN s);
/* local @a / local %h / local @{"name"} (saved, restored at the block end); local @$r / %{EXPR}: p5localref at run time
   (a reference dies "Can't localize through a reference", a name gets a fresh global, saved by P5::syms.p5lsave) */
static PN p5_cat2(Potion *P, long lineno, PN line, PN a, PN b);
static PN p5_ast_copy(Potion *P, PN n);
static PN p5_local_agg(Potion *P, long lineno, PN line, const char *sigil, PN lv) {
  PN v = p5_symvar(P, sigil, lv), op = v;
  if (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_MSG && PN_S(v, 1) == PN_NIL && PN_IS_STR(PN_S(v, 0)) &&
      PN_STR_PTR(PN_S(v, 0))[0] == sigil[0]) {
    p5_local_note_of(P, v);
    return p5_local_empty(P, lineno, line, v);
  }
  if (PN_IS_PTR(op) && PN_VTYPE(op) == PN_TSOURCE && PN_PART(op) == AST_EXPR && PN_IS_TUPLE(PN_S(op, 0)) && PN_TUPLE_LEN(PN_S(op, 0)) == 2) {
    PN m = PN_TUPLE_AT(PN_S(op, 0), 1);   /* @$r / @{EXPR}: EXPR[r, p5aref] */
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5aref"))
      op = PN_TUPLE_AT(PN_S(op, 0), 0);
  }
  p5_local_note(P, potion_source(P, AST_MSG, PN_STR("P5::syms"), potion_source(P, AST_LIST,
    PN_TUP(p5_cat2(P, lineno, line, p5_str_value(P, potion_str(P, sigil)), p5_ast_copy(P, op))), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line));
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5localref"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, sigil))), potion_source(P, AST_EXPR, PN_TUP(op), PN_NIL, PN_NIL, lineno, line)),
                         PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* is STMT 'return EXPR'? -> the LIST ast of its argument, else NIL */
static PN p5_return_arg(PN stmt) {
  PN it;
  if (PN_PART(stmt) != AST_EXPR || !PN_IS_TUPLE(PN_S(stmt, 0)) ||
      PN_TUPLE_LEN(PN_S(stmt, 0)) != 1) return PN_NIL;
  it = PN_TUPLE_AT(PN_S(stmt, 0), 0);
  if (PN_PART(it) == AST_MSG && PN_S(it, 0) == PN_return && PN_S(it, 1) != PN_NIL &&
      PN_PART(PN_S(it, 1)) == AST_LIST && PN_IS_TUPLE(PN_S(PN_S(it, 1), 0)) &&
      PN_TUPLE_LEN(PN_S(PN_S(it, 1), 0)) == 1)
    return PN_TUPLE_AT(PN_S(PN_S(it, 1), 0), 0);
  return PN_NIL;
}
/* $^H (perl's compile time hints) is the native p5hints(): a read is p5hints(-1),
 * an assignment p5hints(VALUE). 'use integer' (HINT_INTEGER, 0x1) is
 * '$^H |= 1', recorded as the pseudo local "$^H": the enclosing block saves it
 * at its start and restores it at its end. */
static int p5_is_hint(PN name) { return PN_IS_STR(name) && !strcmp(PN_STR_PTR(name), "$^H"); }
static PN p5_hints_call(Potion *P, long lineno, PN line, PN arg) {
  PN args = potion_source(P, AST_LIST, PN_TUP(arg), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR,
           PN_TUP(potion_source(P, AST_MSG, PN_STR("p5hints"), args, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
static PN p5_hints_read(Potion *P, long lineno, PN line) {
  return p5_hints_call(P, lineno, line,
           potion_source(P, AST_VALUE, PN_NUM(-1), PN_NIL, PN_NIL, lineno, line));
}
/* is NODE the read of $^H (p5hints(-1))? */
static PN p5_pat_hints;
static int p5_is_hints_read(Potion *P, PN n) {
  PN caps[PN_AST_CAPS];
  if (!p5_pat_hints) { /* MSG(p5hints, args), the expr rules may wrap it in further single-item EXPRs */
    p5_pat_hints = potion_source(P, AST_MSG, PN_STR("p5hints"), potion_ast_some(P, -1), potion_ast_wild(P, -1), 0, PN_NIL);
    potion_gc_root(P, &p5_pat_hints);
  }
  return PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR &&
         potion_ast_match(P, p5_pat_hints, n, caps, PN_AST_PEEL);
}
/* $$r / ${$r}: EXPR[ $r, MSG p5deref ]; \$x: p5mkref(sub { $x }) (see lib/p5/p5ref.c) */
static PN p5_deref(Potion *P, long lineno, PN line, PN refvar) {
  return potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(refvar), potion_source(P, AST_MSG, PN_STR("p5deref"), PN_NIL, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
static PN p5_scalar_ref(Potion *P, long lineno, PN line, PN var);
/* the array/hash reference itself is the container: ${EXPR}[0] is EXPR->[0] */
static PN p5_deref_ref(Potion *P, PN e) { return p5_unparen(P, e); }
/* E->(ARGS) / &{E}(ARGS) for any expression E: E.p5callv((ARGS)) (lib/p5/p5table.c) */
static int p5_arrayish(Potion *P, PN item);
static int p5_is_listlit(Potion *P, PN item);
/* the argument list of a code call: (x, @rest) flattened, a lone (@a) is the array itself */
static PN p5_call_args(Potion *P, long lineno, PN line, PN l) {
  if (!(PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST && PN_IS_TUPLE(PN_S(l, 0)))) return l;
  if (PN_TUPLE_LEN(PN_S(l, 0)) == 1 && p5_arrayish(P, PN_TUPLE_AT(PN_S(l, 0), 0)) && !p5_is_listlit(P, PN_TUPLE_AT(PN_S(l, 0), 0)))
    return PN_TUPLE_AT(PN_S(l, 0), 0);
  return p5_flatten_multi(P, lineno, line, l);
}
static PN p5_callv_node(Potion *P, long lineno, PN line, PN e, PN l) {
  l = p5_call_args(P, lineno, line, l); /* $code->($x, @rest) */
  return potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(e), potion_source(P, AST_MSG, PN_STR("p5callv"),
             potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(l), PN_NIL, PN_NIL, lineno, line)),
                           PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
/* the reference of a $$r node (unwrapping single item EXPRs), else NIL */
static PN p5_deref_target(PN n) {
  PN st, m;
  for (;;) {
    if (!PN_IS_PTR(n) || PN_VTYPE(n) != PN_TSOURCE || PN_PART(n) != AST_EXPR) return PN_NIL;
    st = PN_S(n, 0);
    if (!PN_IS_TUPLE(st)) return PN_NIL;
    if (PN_TUPLE_LEN(st) == 1) {
      m = PN_TUPLE_AT(st, 0);
      if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_EXPR) { n = m; continue; }
      return PN_NIL;
    }
    if (PN_TUPLE_LEN(st) != 2) return PN_NIL;
    m = PN_TUPLE_AT(st, 1);
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) &&
        !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5deref"))
      return PN_TUPLE_AT(st, 0);
    return PN_NIL;
  }
}
/* '$^H = EXPR' => p5hints(EXPR); anything else unchanged */
/* $n = split ...: split in scalar context returns the number of fields */
static PN p5_split_scalar(Potion *P, long lineno, PN line, PN l, PN e) {
  PN n = e, m;
  if (!(PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) != AST_EXPR && PN_IS_STR(PN_S(l, 0)) &&
        PN_STR_PTR(PN_S(l, 0))[0] == '$')) return e;
  if (!(PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) &&
        PN_TUPLE_LEN(PN_S(n, 0)) == 1)) return e;
  m = PN_TUPLE_AT(PN_S(n, 0), 0);
  if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) &&
      !strcmp(PN_STR_PTR(PN_S(m, 0)), "split"))
    return potion_source(P, AST_EXPR,
             PN_PUSH(PN_TUP(e), potion_source(P, AST_MSG, PN_STR("length"), PN_NIL, PN_NIL, lineno, line)),
             PN_NIL, PN_NIL, lineno, line);
  return e;
}
/* named subs defined so far: a bareword with such a name is a call without arguments (perl:
 * `foo;` and `$x = foo;` after `sub foo {...}`), else a plain name */
static char p5_subnames[1024][96]; /* also the qualified XSUB names of a module booted at parse time (p5_xs_preload) */
static int p5_subnames_n;
static int p5_is_subname(const char *name, long len) {
  int i;
  for (i = 0; i < p5_subnames_n; i++)
    if (!strncmp(p5_subnames[i], name, len) && p5_subnames[i][len] == 0) return 1;
  return 0;
}
static void p5_note_subc(const char *name, long len) {
  if (len > 0 && len < 96 && p5_subnames_n < 1024 && !p5_is_subname(name, len)) {
    memcpy(p5_subnames[p5_subnames_n], name, len);
    p5_subnames[p5_subnames_n++][len] = 0;
  }
}
static char p5_presubs[128][32];
static int p5_presubs_n;
static void p5_note_presub(const char *name, long len) {
  if (len > 0 && len < 32 && p5_presubs_n < 128) { memcpy(p5_presubs[p5_presubs_n], name, len); p5_presubs[p5_presubs_n++][len] = 0; }
}
static int p5_is_presub(const char *name, long len) {
  int i;
  for (i = 0; i < p5_presubs_n; i++) if (!strncmp(p5_presubs[i], name, len) && p5_presubs[i][len] == 0) return 1;
  return 0;
}
static int p5_sub_defs; /* named subs defined so far (in source order) */
static void p5_note_sub(PN name) { p5_sub_defs++; p5_note_subc(PN_STR_PTR(name), PN_STR_LEN(name)); }
/* a line-wise pre-scan of the source for `package NAME` and `sub NAME`, so that a sub of a
 * package can be called (f(), f) before its definition: the names are known when parsing the call */
/* subs with a (&...) prototype: `name BLOCK LIST` calls name(sub BLOCK, LIST) (noted by the pre-scan) */
static char p5_blocksubs[64][32];
static int p5_blocksubs_n;
static int p5_blocksub(const char *name, long len) {
  int i;
  for (i = 0; i < p5_blocksubs_n; i++)
    if (!strncmp(p5_blocksubs[i], name, len) && p5_blocksubs[i][len] == 0) return 1;
  return 0;
}
/* subs with a prototype that has $ slots (`sub is ($$@)`): their arguments in those slots are in
 * scalar context (p5_proto_ctx). Noted by the pre-scan; a signature (`sub f ($x)`) has names */
static char p5_proto_names[128][48];
static char p5_protos[128][16];
static int p5_protos_n;
static const char *p5_proto_of(const char *name, long len) {
  int i;
  for (i = 0; i < p5_protos_n; i++)
    if (!strncmp(p5_proto_names[i], name, len) && p5_proto_names[i][len] == 0) return p5_protos[i][0] ? p5_protos[i] : NULL;
  return NULL;
}
/* subs with a signature (`sub min ($x, $y)`): their calls take named arguments, min($y = 12, $x = 89) (p2) */
static char p5_sigsub_names[128][48];
static int p5_sig_n;
static int p5_is_sigsub(const char *name, long len) {
  int i;
  for (i = 0; i < p5_sig_n; i++)
    if (!strncmp(p5_sigsub_names[i], name, len) && p5_sigsub_names[i][len] == 0) return 1;
  return 0;
}
static void p5_note_proto(const char *pkg, const char *name, long len, const char *pr, long plen) {
  char q[48], o[16];
  long j, k = 0;
  int dollar = 0;
  for (j = 0; j < plen; j++) {
    if (pr[j] == ' ' || pr[j] == '\t') continue;
    if (isalpha((unsigned char)pr[j]) && p5_sig_n < 128 && len < 47) { /* a signature */
      snprintf(p5_sigsub_names[p5_sig_n++], 48, "%.*s", (int)len, name);
      return;
    }
    if (!strchr("$@%&*;\\[]+_", pr[j]) || k >= (long)sizeof o - 1) return; /* a signature or too long */
    if (pr[j] == '$' || pr[j] == '*') dollar = 1; /* (the slots that act: $ scalar context, * a bareword's name) */
    o[k++] = pr[j];
  }
  o[k] = 0;
  if (!dollar || p5_protos_n >= 128) return;
  if (pkg[0] && !memchr(name, ':', len)) snprintf(q, sizeof q, "%s::%.*s", pkg, (int)len, name);
  else snprintf(q, sizeof q, "%.*s", (int)len, name);
  if (p5_proto_of(q, (long)strlen(q))) return;
  strcpy(p5_proto_names[p5_protos_n], q);
  strcpy(p5_protos[p5_protos_n++], o);
}
static void p5_prescan_use_xs(Potion *P, const char *mod);
/* @_ aliasing (p5argwb, lib/p5/p5table.c): the subs that write an element of @_ ($_[0] = v, $_[1] .= v,
   $_[0] =~ s///), and the subs that pass $_[N] to one of them, found by a text scan of each source (braces are counted
   naively: a brace in a string can end a body early, which only makes the list shorter) */
static const char *p5_memfind(const char *h, long hl, const char *n, long nl) { /* memmem, which mingw lacks */
  long i;
  for (i = 0; i + nl <= hl; i++) if (h[i] == n[0] && !memcmp(h + i, n, nl)) return h + i;
  return NULL;
}
static char p5_alias_names[256][64];
static int p5_alias_n;
static int p5_is_alias(const char *nm, long len) {
  int i;
  const char *c = nm, *q;
  for (q = nm; q + 1 < nm + len; q++) if (q[0] == ':' && q[1] == ':') c = q + 2; /* Pkg::name: the name */
  len -= c - nm;
  for (i = 0; i < p5_alias_n; i++) if ((long)strlen(p5_alias_names[i]) == len && !memcmp(p5_alias_names[i], c, len)) return 1;
  return 0;
}
static int p5_alias_store(const char *b, const char *e) { /* $_[N] followed by an assignment operator, @_[..] = .., a foreach over @_ */
  const char *p;
  for (p = b; p + 2 <= e; p++) { /* e is the closing brace of the body */
    if (p[0] == '@' && p[1] == '_' && p[2] == '[') { /* @_[0, 1] = ..: a slice assignment */
      const char *q = p + 3;
      while (q < e && *q != ']' && *q != ';') q++;
      if (q < e && *q == ']') {
        q++;
        while (q < e && (*q == ' ' || *q == '\t')) q++;
        if (q + 1 < e && q[0] == '=' && q[1] != '=' && q[1] != '~' && q[1] != '>') return 1;
      }
    }
    if ((p + 3 <= e && p[0] == '(' && p[1] == '@' && p[2] == '_' && p[3] == ')') || (p[0] == '@' && p[1] == '_' && (p[2] == ';' || p[2] == ' ' || p[2] == '}' || p[2] == ')'))) {
      const char *q = p - 1; /* for (@_) / foreach my $x (@_) / EXPR for @_; */
      while (q >= b && (*q == ' ' || *q == '\t')) q--;
      if (q >= b && p[0] == '(' && (isalnum((unsigned char)*q) || *q == '_')) { /* the loop variable: my $x / $x */
        const char *w = q;
        while (w >= b && (isalnum((unsigned char)*w) || *w == '_')) w--;
        if (w >= b && *w == '$') {
          q = w - 1;
          while (q >= b && (*q == ' ' || *q == '\t')) q--;
          if (q - 1 >= b && q[-1] == 'm' && q[0] == 'y') { q -= 2; while (q >= b && (*q == ' ' || *q == '\t')) q--; }
        }
      }
      if (q - 2 >= b && !memcmp(q - 2, "for", 3) && (q - 3 < b || !(isalnum((unsigned char)q[-3]) || q[-3] == '_'))) return 1;
      if (q - 6 >= b && !memcmp(q - 6, "foreach", 7)) return 1;
    }
  }
  for (p = b; p + 3 < e; p++) {
    const char *q;
    if (p[0] != '$' || p[1] != '_' || p[2] != '[') continue;
    q = p + 3;
    while (q < e && isdigit((unsigned char)*q)) q++;
    if (q == p + 3 || q >= e || *q != ']') continue;
    q++;
    while (q < e && (*q == ' ' || *q == '\t')) q++;
    if (q < e && *q == '=' && (q + 1 >= e || (q[1] != '=' && q[1] != '>' && q[1] != '~'))) return 1;
    if (q + 1 < e && q[1] == '=' && strchr(".+-*/|&^%x", *q)) return 1;
    if (q + 2 < e && q[2] == '=' && ((q[0] == '|' && q[1] == '|') || (q[0] == '&' && q[1] == '&') || (q[0] == '/' && q[1] == '/') || (q[0] == '*' && q[1] == '*'))) return 1;
    if (q + 1 < e && q[0] == '=' && q[1] == '~') {
      q += 2;
      while (q < e && (*q == ' ' || *q == '\t')) q++;
      if (q < e && (*q == 's' || *q == 'y' || (*q == 't' && q + 1 < e && q[1] == 'r'))) return 1;
    }
  }
  return 0;
}
static int p5_alias_passes(const char *b, const char *e) { /* a call of an aliasing sub with an argument $_[N] */
  const char *p;
  if (!p5_memfind(b, e - b, "$_[", 3)) return 0;
  for (p = b; p < e; p++) {
    const char *w = p;
    if (!(isalpha((unsigned char)*p) || *p == '_') || (p > b && (isalnum((unsigned char)p[-1]) || p[-1] == '_' || p[-1] == '$' || p[-1] == '@' || p[-1] == '%' || p[-1] == '&'))) continue;
    while (p < e && (isalnum((unsigned char)*p) || *p == '_' || *p == ':')) p++;
    if (p5_is_alias(w, p - w)) {
      const char *q = p, *se = p;
      while (se < e && *se != ';' && *se != '}') se++;
      while (q < se && (*q == ' ' || *q == '\t' || *q == '(')) q++;
      if (p5_memfind(q, se - q, "$_[", 3)) return 1;
    }
    p--;
  }
  return 0;
}
static void p5_alias_scan(const char *src, long n) {
  const char *e = src + n;
  int changed = 1;
  while (changed) {
    const char *p = src;
    changed = 0;
    while (p + 4 < e && (p = p5_memfind(p, e - p, "sub", 3))) {
      const char *nb, *ne, *b, *q;
      int depth;
      if ((p > src && (isalnum((unsigned char)p[-1]) || p[-1] == '_' || p[-1] == '$' || p[-1] == '&')) || !(p[3] == ' ' || p[3] == '\t')) { p += 3; continue; }
      nb = p + 3;
      while (nb < e && (*nb == ' ' || *nb == '\t')) nb++;
      ne = nb;
      while (ne < e && (isalnum((unsigned char)*ne) || *ne == '_' || *ne == ':')) ne++;
      p = ne;
      if (ne == nb || ne - nb >= 64) continue;
      b = ne;
      while (b < e && *b != '{' && *b != ';' && *b != '\n') b++; /* the prototype, attributes */
      if (b >= e || *b != '{') continue;
      for (q = b, depth = 0; q < e; q++) {
        if (*q == '{') depth++;
        else if (*q == '}' && --depth == 0) break;
      }
      if (q >= e || p5_is_alias(nb, ne - nb) || p5_alias_n >= 256) continue;
      if (p5_alias_store(b, q) || p5_alias_passes(b, q)) {
        const char *c = nb, *x;
        for (x = nb; x + 1 < ne; x++) if (x[0] == ':' && x[1] == ':') c = x + 2;
        memcpy(p5_alias_names[p5_alias_n], c, ne - c);
        p5_alias_names[p5_alias_n++][ne - c] = 0;
        changed = 1;
      }
    }
  }
}
static int p5_prescan_busy;
static void p5_note_imports(const char *t, long n);
static void p5_prescan_subs(Potion *P, const char *src, long n) {
  char pkg[64];
  char opkg[64];
  long i = 0, depth = 0, pkgdepth = -1;
  int inpod = 0;
  pkg[0] = 0;
  p5_alias_scan(src, n);
  while (i < n) {
    long e = i, k, c, le;
    int pk = 0;
    while (e < n && src[e] != '\n') e++;
    le = e;
    /* POD and comments are no code: "# .. a package and returns" set the package to `and` (Carp.pm) */
    if (src[i] == '=' && e > i + 1 && isalpha((unsigned char)src[i + 1])) inpod = !(e - i >= 4 && !strncmp(src + i, "=cut", 4));
    if (inpod || (src[i] == '=' && e - i >= 4 && !strncmp(src + i, "=cut", 4))) { i = le + 1; continue; }
    for (c = i; c < e; c++) if (src[c] == '#' && (c == i || src[c - 1] == ' ' || src[c - 1] == '\t')) { e = c; break; }
    k = i;
    while (k < e && (src[k] == ' ' || src[k] == '\t')) k++;
    if (e - k > 6 && !p5_prescan_busy && !strncmp(src + k, "use", 3) && (src[k + 3] == ' ' || src[k + 3] == '\t')) { /* use Module: an XS module is booted now, so its prototypes are known while the program is parsed */
      long b = k + 4, f;
      char mn[96];
      while (b < e && (src[b] == ' ' || src[b] == '\t')) b++;
      f = b;
      while (f < e && (isalnum((unsigned char)src[f]) || src[f] == '_' || src[f] == ':')) f++;
      if (f > b && f - b < (long)sizeof mn && isupper((unsigned char)src[b])) {
        memcpy(mn, src + b, f - b); mn[f - b] = 0; p5_prescan_use_xs(P, mn);
        { long sc = f; /* use Time::HiRes qw(time sleep);: the imported subs override the builtins while parsing */
          while (sc < e && src[sc] != ';') sc++;
          p5_note_imports(src + f, sc - f); }
      }
    }
    if (e - k >= 7 && !strncmp(src + k, "package", 7) && (k + 7 == e || src[k + 7] == ' ' || src[k + 7] == '\t')) pk = 8;
    else if (e - k > 4 && !strncmp(src + k, "sub", 3) && (src[k + 3] == ' ' || src[k + 3] == '\t')) pk = 4;
    if (pk) {
      long b = k + pk, f;
      while (b < e && (src[b] == ' ' || src[b] == '\t')) b++;
      if (pk == 8 && b >= e && le + 1 < n) { /* package # hide from PAUSE \n  Name; (Tie/RefHash.pm): the name on the next line */
        b = le + 1; e = b;
        while (e < n && src[e] != '\n') e++;
        le = e;
        while (b < e && (src[b] == ' ' || src[b] == '\t')) b++;
      }
      f = b;
      while (f < e && (isalnum((unsigned char)src[f]) || src[f] == '_' || src[f] == ':')) f++;
      if (pk == 4 && f > b && f - b < 40) { /* sub NAME; (a forward declaration): the bareword NAME is a call from here on */
        long q = f;
        while (q < e && (src[q] == ' ' || src[q] == '\t')) q++;
        if (q < e && src[q] == ';') {
          if (!pkg[0] || memchr(src + b, ':', f - b)) p5_note_subc(src + b, f - b);
          else { char qn[96]; int l = snprintf(qn, sizeof qn, "%s::%.*s", pkg, (int)(f - b), src + b); p5_note_subc(qn, l); }
        }
      }
      if (pk == 4 && f > b && f - b < 32 && p5_blocksubs_n < 64) { /* sub NAME (&...) */
        long q = f;
        while (q < e && (src[q] == ' ' || src[q] == '\t')) q++;
        if (q + 1 < e && src[q] == '(' && src[q + 1] == ')' && !strchr(".:", src[b])) p5_note_noarg(src + b, f - b); /* sub NAME() { .. }: takes no arguments */
        if (q + 1 < e && src[q] == '(') { /* sub NAME ($$@) */
          long r = q + 1;
          while (r < e && src[r] != ')') r++;
          if (r < e) p5_note_proto(pkg, src + b, f - b, src + q + 1, r - q - 1);
        }
        if (q + 1 < e && src[q] == '(' && src[q + 1] == '&' && !p5_blocksub(src + b, f - b)) {
          memcpy(p5_blocksubs[p5_blocksubs_n], src + b, f - b);
          p5_blocksubs[p5_blocksubs_n++][f - b] = 0;
        }
      }
      if (f > b && f - b < 40) {
        if (pk == 8) {
          long q = f;
          while (q < e && (src[q] == ' ' || src[q] == '\t' || isdigit((unsigned char)src[q]) || src[q] == '.' || src[q] == 'v')) q++;
          /* `{ package DB; .. }` (Carp.pm) and `package X { .. }` hold to the end of their block */
          if (pkgdepth < 0 && (depth > 0 || (q < e && src[q] == '{'))) { strcpy(opkg, pkg); pkgdepth = q < e && src[q] == '{' ? depth + 1 : depth; }
          if (f - b == 4 && !strncmp(src + b, "main", 4)) pkg[0] = 0;
          else { memcpy(pkg, src + b, f - b); pkg[f - b] = 0; }
        } else if (f - b > 6 && !strncmp(src + b, "main::", 6) && !memchr(src + b + 6, ':', f - b - 6)) {
          p5_note_presub(src + b + 6, f - b - 6); /* sub main::f (also inside another package) is f */
        } else if (!pkg[0]) {
          p5_note_presub(src + b, f - b); /* a main sub may be called f(@_) before its definition: the arguments are spread */
        } else if (pkg[0] && !memchr(src + b, ':', f - b)) {
          char q[96];
          int l = snprintf(q, sizeof q, "%s::%.*s", pkg, (int)(f - b), src + b);
          p5_note_subc(q, l);
        }
      }
    }
    { /* `package A; .. package main; ..` on one line: the last package statement of the line holds after it */
      long q;
      for (q = e - 8; q > k; q--)
        if (!strncmp(src + q, "package", 7) && (src[q + 7] == ' ' || src[q + 7] == '\t') &&
            (src[q - 1] == ';' || src[q - 1] == ' ' || src[q - 1] == '\t' || src[q - 1] == '}')) {
          long b = q + 8, f;
          while (b < e && (src[b] == ' ' || src[b] == '\t')) b++;
          f = b;
          while (f < e && (isalnum((unsigned char)src[f]) || src[f] == '_' || src[f] == ':')) f++;
          if (f > b && f - b < 40 && f < e && (src[f] == ';' || src[f] == ' ')) {
            long d = 0, z;
            for (z = k; z < q; z++) d += src[z] == '{' ? 1 : src[z] == '}' ? -1 : 0;
            if (d > 0) break; /* `{ package A; .. }`: the block's package */
            if (f - b == 4 && !strncmp(src + b, "main", 4)) pkg[0] = 0;
            else { memcpy(pkg, src + b, f - b); pkg[f - b] = 0; }
          }
          break;
        }
    }
    { /* the brace depth after the line (quoted strings and escaped braces do not count) */
      long z;
      char qc = 0;
      for (z = k; z < e; z++) {
        if (src[z] == '\\') { z++; continue; }
        if (qc) { if (src[z] == qc) qc = 0; continue; }
        if ((src[z] == '"' || src[z] == '\'') && (z == k || src[z - 1] != '$')) qc = src[z];
        else if (src[z] == '{') depth++;
        else if (src[z] == '}') depth--;
      }
      if (pkgdepth >= 0 && depth < pkgdepth) { strcpy(pkg, opkg); pkgdepth = -1; }
    }
    i = le + 1;
  }
}
static PN p5_qname(Potion *P, PN n);
static int p5_macro_call(Potion *P, long lineno, PN line, PN m, PN args);
/* the bareword c (a one MSG tuple): a call of a known sub */
static PN p5_pad_args(Potion *P, PN name, PN items);
static const char *p5_cur_filename; /* the file being parsed (G->filename), for __FILE__ */
static long p5_cursub_line = 0x7fffffff; /* __SUB__ is a keyword from this line on (p5_cursub_feature) */
/* __PACKAGE__, __LINE__, __FILE__ (the MSG m): their value, else nil. The actions run in source
 * order: lineno is the line of the word */
static PN p5_compile_word(Potion *P, long lineno, PN line, PN m) {
  const char *w;
  if (!PN_IS_STR(PN_S(m, 0))) return PN_NIL;
  w = PN_STR_PTR(PN_S(m, 0));
  if (!strcmp(w, "CORE::__SUB__") || (!strcmp(w, "__SUB__") && lineno >= p5_cursub_line))
    return potion_source(P, AST_MSG, PN_STR("p5cursub"), PN_NIL, PN_NIL, lineno, line);
  if (!strcmp(w, "__PACKAGE__"))
    return potion_source(P, AST_VALUE, potion_str(P, p5_pkg[0] ? p5_pkg : "main"), PN_NIL, PN_NIL, lineno, line);
  if (!strcmp(w, "__LINE__"))
    return potion_source(P, AST_VALUE, PN_NUM(lineno), PN_NIL, PN_NIL, lineno, line);
  if (!strcmp(w, "__FILE__"))
    return potion_source(P, AST_VALUE, potion_str(P, p5_cur_filename ? p5_cur_filename : "-"), PN_NIL, PN_NIL, lineno, line);
  return PN_NIL;
}
static PN p5_bare_call(Potion *P, long lineno, PN line, PN c) {
  PN m = PN_TUPLE_AT(c, 0);
  if (PN_S(m, 1) == PN_NIL && p5_macro_call(P, lineno, line, m, PN_NIL))
    return potion_source(P, AST_EXPR, c, PN_NIL, PN_NIL, lineno, line);
  { PN cw = p5_compile_word(P, lineno, line, m); if (cw != PN_NIL) return cw; }
  if (p5_pkg[0] && PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) && !strstr(PN_STR_PTR(PN_S(m, 0)), "::")) {
    PN qn = p5_qname(P, PN_S(m, 0));
    if (p5_is_subname(PN_STR_PTR(qn), PN_STR_LEN(qn))) { PN_SRC(m)->a[0] = PN_SRC(qn); PN_TOUCH(m); }
  }
  if (PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "unlink")) { /* unlink; works on $_: all nil arguments */
    PN_SRC(m)->a[1] = PN_SRC(potion_source(P, AST_LIST, p5_pad_args(P, m, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("$_"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line))), PN_NIL, PN_NIL, lineno, line)); PN_TOUCH(m);
  }
  if (PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "chdir")) { /* chdir; is chdir() */
    PN_SRC(m)->a[1] = PN_SRC(potion_source(P, AST_LIST, p5_pad_args(P, m, PN_NIL), PN_NIL, PN_NIL, lineno, line)); PN_TOUCH(m);
  }
  if (PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) && p5_is_subname(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0)))) {
    PN_SRC(m)->a[1] = PN_SRC(potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line)); PN_TOUCH(m);
  }
  return potion_source(P, AST_EXPR, c, PN_NIL, PN_NIL, lineno, line);
}
/* package NAME { ... }: the block registers the package first */
/* `package NAME VERSION` sets $NAME::VERSION to the version (perl semantics) */
/* package NAME VERSION: VERSION must be a strict version (p5verscan of lib/p5/p5version.c), else perl's syntax error */
static PN p5_pkg_vercheck(Potion *P, PN v) {
  PN e = potion_send(P->lobby, PN_STR("p5verscan"), v, PN_TRUE);
  if (PN_IS_STR(e) && PN_STR_LEN(e)) {
    char eb[160];
    snprintf(eb, sizeof eb, "%s", PN_STR_PTR(e)); /* (a copy: GC strings move) */
    potion_syntax_error(P, PN_SRC(potion_source(P, AST_MSG, PN_STR("package"), PN_NIL, PN_NIL, 0, PN_NIL)), "%s", eb);
  }
  return v;
}
/* package NAME VERSION: $NAME::VERSION is a version object when the version module is loaded (perl's always: "1" eq
   $VERSION is a version comparison, its string is the declared text), else the declared text */
static PN p5_pkg_version(Potion *P, long lineno, PN line, PN name, PN ver) {
  char buf[192], vb[96];
  int len = snprintf(buf, sizeof buf, "$%s::VERSION", PN_STR_PTR(name));
  PN lhsname = potion_str2(P, buf, len), code, rhs, asg, out = PN_TUP0();
  PN lhs = potion_source(P, AST_MSG, lhsname, PN_NIL, PN_NIL, lineno, line);
  snprintf(vb, sizeof vb, "%s", PN_IS_STR(ver) ? PN_STR_PTR(ver) : "0");
  potion_define_global(P, lhsname, potion_str(P, vb)); /* perl sets it when it compiles the declaration: code above it sees it */
  snprintf(buf, sizeof buf, "defined(&version::new) ? version->new('%s') : '%s'", vb, vb);
  code = p2_parse(P, potion_str(P, buf), "-");
  rhs = code && PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)) && PN_TUPLE_LEN(PN_S(code, 0))
    ? PN_TUPLE_AT(PN_S(code, 0), PN_TUPLE_LEN(PN_S(code, 0)) - 1) /* (the last statement: p5setloc may come first) */
    : potion_source(P, AST_VALUE, ver, PN_NIL, PN_NIL, lineno, line);
  asg = potion_source(P, AST_ASSIGN, lhs, rhs, PN_NIL, lineno, line);
  out = PN_PUSH(out, asg);
  return potion_source(P, AST_EXPR, out, PN_NIL, PN_NIL, lineno, line);
}
static PN p5_pkg_block(Potion *P, long lineno, PN line, PN name, PN block, PN ver) {
  PN stmts = PN_S(block, 0), ns, reg;
  PN_SIZE i;
  reg = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5pkg"),
          potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, name, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
          PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  ns = PN_TUP(reg);
  if (ver != PN_NIL) ns = PN_PUSH(ns, p5_pkg_version(P, lineno, line, name, ver));
  if (PN_IS_TUPLE(stmts)) for (i = 0; i < PN_TUPLE_LEN(stmts); i++) ns = PN_PUSH(ns, PN_TUPLE_AT(stmts, i));
  PN_SRC(block)->a[0] = PN_SRC(ns); PN_TOUCH(block);
  return block;
}
/* package variables: `our $x` in package Foo makes later $x, @x.. of that package Foo::x */
static char p5_ours[256][64];
static int p5_ours_n, p5_in_our;
static int p5_env_used; /* the program mentions %ENV/%Config: its code starts with p5envinit(), also when it runs compiled */
static void p5_env_touch(Potion *P) {
  if (!p5_env_used) { p5_env_used = 1; potion_send(P->lobby, PN_STR("p5envinit")); }
}
/* ---- the variables of the p2 -d loop ----
 * `$P2::repl` set: the parse of an eval string (<eval>) in the main package maps every variable that the input does
 * not declare with `my` to the lobby global `$REPL::name` (`@REPL::name`, `%REPL::name`). The compiler stores such
 * names with OP_GLOBAL (core/compile.c), so they live from input to input, subs and closures see the same variable and
 * `local` works. A `my` at the top level of the input declares the session variable, a `my` in a block, a foreach `my`
 * and a sub's `my` are real lexicals. */
static int p5_repl;
static int p5_in_my; /* 1: a name follows `my`, 2: `my (`: the names up to the = or ;, 3: `for my`: always a lexical */
static char p5_rdecl[4096][64];
static int p5_rdecl_n;
/* eval STRING sees the lexicals of its site: lib/p5/p5eval.c (p5_evalstr) binds each site variable that the string
 * mentions to the lobby global $REPL::x (@REPL::a, %REPL::h: the site's container itself) while the string runs and
 * stores the scalars back after it, and sets $P2::evlex to their names ("$x @a"); the parse of the string maps those
 * names, unless the string declares them itself, like the p2 -d loop does. */
static const char *p5_evlex;
static int p5_word_set(const char *set, const char *key, int kl) { /* KEY is one of the blank separated words of SET */
  const char *p = set;
  while ((p = strstr(p, key))) {
    if ((p == set || p[-1] == ' ') && (p[kl] == ' ' || !p[kl])) return 1;
    p += kl;
  }
  return 0;
}
/* the class of a typed signature parameter: a class name, or perltypes' native words int, uint, num, str and bool
 * for the core classes Int, Num, Str, Bool (sub f(int $a) gave "Invalid signature type") */
/* the type names of the parameters of a signature (p5_sig_class keeps only a class): multi dispatch */
static PN p5_sigtype_last, p5_sigtypes, p5_sigtype_tab;
static void p5_sigtypes_begin(Potion *P) {
  if (!p5_sigtype_tab) { p5_sigtype_tab = potion_table_empty(P); potion_gc_root(P, &p5_sigtype_tab); potion_gc_root(P, &p5_sigtypes);
                         potion_gc_root(P, &p5_sigtype_last); }
  p5_sigtypes = PN_TUP0();
}
static void p5_sigtype_note(Potion *P, int typed) {
  if (p5_sigtypes) p5_sigtypes = PN_PUSH(p5_sigtypes, typed && PN_IS_STR(p5_sigtype_last) ? p5_sigtype_last : PN_STR(""));
}
static void p5_sigtypes_end(Potion *P, PN sig) { if (p5_sigtypes) potion_table_put(P, PN_NIL, p5_sigtype_tab, sig, p5_sigtypes); }
static PN p5_sig_types(Potion *P, PN sig) { return p5_sigtype_tab ? potion_table_at(P, PN_NIL, p5_sigtype_tab, sig) : PN_NIL; }
static int p5_ccls_known(const char *n);
static PN p5_sig_class(Potion *P, PN name) {
  static const char *const nat[][2] = { {"int","Int"}, {"uint","Int"}, {"num","Num"}, {"str","Str"}, {"bool","Bool"} };
  PN c = potion_class_find(P, name);
  size_t i;
  if (c != PN_NIL || !PN_IS_STR(name)) return c;
  if (p5_ccls_known(PN_STR_PTR(name)) || isupper((unsigned char)PN_STR_PTR(name)[0])) /* a class (also one declared later), Mu, UInt, Any .. */
    return potion_class_find(P, PN_STR("Num")) != PN_NIL ? potion_class_find(P, PN_STR("Num")) : potion_class_find(P, PN_STR("Int"));
    /* (the VM checks no parameter types; multi dispatch uses the names, p5_sigtype_note) */
  for (i = 0; i < sizeof nat / sizeof nat[0]; i++)
    if (!strcmp(PN_STR_PTR(name), nat[i][0])) return potion_class_find(P, PN_STR(nat[i][1]));
  return PN_NIL;
}
static void p5_decl_note(PN sigil, PN name) { /* a signature parameter is a lexical like a `my` */
  if ((p5_repl || p5_evlex) && p5_rdecl_n < 4096 && PN_IS_STR(sigil) && PN_IS_STR(name))
    snprintf(p5_rdecl[p5_rdecl_n++], sizeof p5_rdecl[0], "%s%s", PN_STR_PTR(sigil), PN_STR_PTR(name));
}
static void p5_see(const char *name, long len);
static int p5_is_session(PN name) {
  return PN_IS_STR(name) && PN_STR_LEN(name) > 7 && !strncmp(PN_STR_PTR(name) + 1, "REPL::", 6);
}
/* the names that stay what they are: the topic, the sort variables, the standard handles and tables, argv */
static int p5_repl_special(const char *sigil, const char *nm) {
  static const char *skip[] = { "_", "ENV", "ARGV", "INC", "SIG", "STDIN", "STDOUT", "STDERR", "ARGVOUT", "Config", "0", NULL };
  int i;
  if (!(isalpha((unsigned char)nm[0]) || nm[0] == '_')) return 1; /* $1, $&, the punctuation variables */
  if (nm[0] == '_' && nm[1] == '_') return 1; /* the parser's own temporaries ($__dor1, @__for_arr_2, ..) */
  for (i = 0; skip[i]; i++) if (!strcmp(nm, skip[i])) return 1;
  return sigil[0] == '$' && nm[1] == '\0' && (nm[0] == 'a' || nm[0] == 'b');
}
/* is E a session variable read: MSG $REPL::x, maybe wrapped in a one element EXPR */
static int p5_sess_var(PN e) {
  while (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) == 1)
    e = PN_TUPLE_AT(PN_S(e, 0), 0);
  return PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_MSG && PN_S(e, 1) == PN_NIL && p5_is_session(PN_S(e, 0));
}
/* the `my` variables declared in the subs being parsed (p5_subnest levels): a named sub inside a sub that uses one
 * of the enclosing sub's variables stays where it is (p5_subnest_out) */
static int p5_subnest, p5_lexsub_next, p5_lexsub_lv[64];
static char p5_sublex[256][64];
static int p5_sublex_lv[256], p5_sublex_n;
static void p5_sublex_add(const char *sigil, const char *nm) {
  if (p5_sublex_n < 256) { snprintf(p5_sublex[p5_sublex_n], sizeof p5_sublex[0], "%s%s", sigil, nm); p5_sublex_lv[p5_sublex_n++] = p5_subnest; }
}
static PN p5_our_decl(Potion *P, PN l);
static PN p5_vn(Potion *P, const char *sigil, PN name) {
  char buf[160];
  const char *nm;
  int len, in_my = p5_in_my;
  if (p5_in_my == 1) p5_in_my = 0; /* `my $x`: only this name is declared (\$y in `open(my $h, "<", \$y)` is no `my`) */
  /* the lobby tables are built on first use; they allocate, so the name pointer is taken after it */
  if (sigil[0] == '%' && !strcmp(PN_STR_PTR(name), "Config::Config")) name = PN_STR("Config"); /* Config.pm's %Config::Config */
  if (sigil[0] == '%' && (!strcmp(PN_STR_PTR(name), "ENV") || !strcmp(PN_STR_PTR(name), "Config") || !strcmp(PN_STR_PTR(name), "SIG"))) p5_env_touch(P);
  nm = PN_STR_PTR(name);
  p5_my_last[0] = 0;
  if (p5_my_fresh || in_my == 2) { /* `my %h` / `my ($a, $b)` declares a new variable: an earlier `tie my %h` of another block no longer applies */
    int i;
    p5_my_fresh = 0;
    snprintf(p5_my_last, sizeof p5_my_last, "%s%s", sigil, nm);
    for (i = 0; i < p5_tied_n; i++)
      if (!strcmp(p5_tied_names[i], p5_my_last)) { p5_tie_forget(i); break; }
  }
  {
    int i;
    char key[64];
    snprintf(key, sizeof key, "%s%s", sigil, nm);
    for (i = p5_state_n - 1; i >= 0; i--)
      if (!strcmp(p5_state_keys[i], key)) return potion_str(P, p5_state_globals[i]);
  }
  if (in_my && p5_subnest > 0 && (sigil[0] == '$' || sigil[0] == '@' || sigil[0] == '%') && strlen(nm) < 60) p5_sublex_add(sigil, nm);
  if (in_my && !p5_repl && (sigil[0] == '$' || sigil[0] == '@' || sigil[0] == '%') && !strstr(nm, "::") && strncmp(nm, "__", 2) &&
      strlen(nm) < 60 && p5_lex_n < P5_LEX_MAX) { /* a lexical: eval STRING at a later place in its scope sees it (p5_evalstr_ast) */
    int li, k = p5_lex_n, dep = p5_local_depth + (in_my == 3); /* for my $x: a variable of the loop body's scope */
    snprintf(p5_lex_names[p5_lex_n], sizeof p5_lex_names[0], "%s%s", sigil, nm);
    for (li = p5_lex_n - 1; li >= 0 && p5_lex_depth[li] == dep && strcmp(p5_lex_names[li], p5_lex_names[p5_lex_n]); li--) ;
    if (li < 0 || p5_lex_depth[li] != dep) { /* a second `my $x` in the same scope: one entry */
      int j;
      p5_lex_alias[k][0] = 0;
      for (j = p5_lex_n - 1; j >= 0; j--) /* an enclosing block has its own $x: this one is another variable */
        if (p5_lex_depth[j] < dep && !strcmp(p5_lex_names[j], p5_lex_names[k])) {
          snprintf(p5_lex_alias[k], sizeof p5_lex_alias[0], "%s\002%d", p5_lex_names[k], ++p5_lex_aliasn);
          break;
        }
      if (!p5_lex_alias[k][0] && sigil[0] == '$' && (nm[0] == 'a' || nm[0] == 'b') && !nm[1]) /* my $a / my $b: a variable of its
           scope only, after it $a and $b are the sort variables again (a sub local named $a would be captured by a sort block) */
        snprintf(p5_lex_alias[k], sizeof p5_lex_alias[0], "%s\002%d", p5_lex_names[k], ++p5_lex_aliasn);
      p5_lex_pend[k] = in_my != 3; /* for my $x: visible in the body at once */
      p5_lex_depth[p5_lex_n++] = dep;
      p5_bg_mynote(p5_lex_names[k]);
    } else k = li;
    if (in_my != 3 && p5_declp_n < 16) snprintf(p5_declp[p5_declp_n++], sizeof p5_declp[0], "%s", p5_lex_name(k));
    if (p5_lex_alias[k][0]) { if (p5_subnest > 0) p5_sublex_add("", p5_lex_alias[k]); return potion_str(P, p5_lex_alias[k]); } /* the declared variable itself */
  }
  if (p5_evlex && !p5_repl && (sigil[0] == '$' || sigil[0] == '@' || sigil[0] == '%') && strlen(nm) < 60 &&
      !strstr(nm + (!strncmp(nm, "main::", 6) && nm[6] ? 6 : nm[0] == ':' && nm[1] == ':' && nm[2] ? 2 : 0), "::")) {
    char key[64];
    const char *en = nm;
    int i, decl = 0, kl;
    if (!strncmp(en, "main::", 6) && en[6]) en += 6; /* $main::x / $::x: the main program's $x */
    else if (en[0] == ':' && en[1] == ':' && en[2]) en += 2;
    kl = snprintf(key, sizeof key, "%s%s", sigil, en);
    if (in_my) { if (p5_rdecl_n < 4096) strcpy(p5_rdecl[p5_rdecl_n++], key); decl = 1; } /* the string's own lexical */
    for (i = 0; i < p5_rdecl_n && !decl; i++) if (!strcmp(p5_rdecl[i], key)) decl = 1;
    if (!decl && p5_word_set(p5_evlex, key, kl)) {
      char full[170];
      int fl = snprintf(full, sizeof full, "%sREPL::%s", sigil, en);
      if (sigil[0] != '$') p5_see(full, fl);
      return potion_str2(P, full, fl); /* nm is not used after this allocation */
    }
  }
  if (p5_repl && !p5_pkg[0] && !strstr(nm, "::") && !p5_repl_special(sigil, nm)) {
    char key[64];
    int i, decl = 0, kl = snprintf(key, sizeof key, "%s%s", sigil, nm);
    if (kl < 64) {
      if (in_my) { /* the name after `my`: a lexical in a block, the session variable at the top level of the input */
        if (in_my == 3 || p5_local_depth > 1) { /* depth 1 is the input itself (repl-mark) */
          if (p5_rdecl_n < 4096) strcpy(p5_rdecl[p5_rdecl_n++], key);
          decl = 1;
        }
        if (p5_in_my != 2) p5_in_my = 0;
      }
      for (i = 0; i < p5_rdecl_n && !decl; i++) if (!strcmp(p5_rdecl[i], key)) decl = 1;
      if (!decl) {
        char full[170];
        int fl = snprintf(full, sizeof full, "%sREPL::%s", sigil, nm);
        PN k;
        p5_in_our = 0;
        k = potion_str2(P, full, fl); /* nm is not used after this allocation */
        if (sigil[0] != '$') { /* an array or hash exists from its first mention */
          if (potion_bind(P, P->lobby, k) == PN_NIL)
            potion_define_global(P, k, sigil[0] == '@' ? PN_TUP0() : potion_table_empty(P));
          p5_see(full, fl);
        }
        return k;
      }
    }
  }
  if (p5_lex_aliasn && !strstr(nm, "::") && strlen(nm) < 60) { /* the innermost `my` of the name: maybe a shadowing one */
    char key[64];
    int i;
    snprintf(key, sizeof key, "%s%s", sigil, nm);
    for (i = p5_lex_n - 1; i >= 0; i--)
      if (!p5_lex_pend[i] && !strcmp(p5_lex_names[i], key)) {
        if (p5_lex_alias[i][0]) return potion_str(P, p5_lex_alias[i]);
        break;
      }
  }
  if (p5_pkg[0] && !strstr(nm, "::") && strlen(nm) < 60) {
    char key[160];
    int i, kl = snprintf(key, sizeof key, "%s%s::%s", sigil, p5_pkg, nm);
    if (kl < 64) {
      for (i = 0; i < p5_ours_n; i++) if (!strcmp(p5_ours[i], key)) break;
      if (i == p5_ours_n && p5_in_our && p5_ours_n < 256) { strcpy(p5_ours[p5_ours_n++], key); p5_in_our = 0; }
      else if (i == p5_ours_n) i = -1;
      if (i >= 0) return potion_str2(P, key, kl);
    }
  }
  if (sigil[0] == '$') { /* set by a match with backtracking verbs (core/regex.c rx_set_mark) */
    const char *q = !strncmp(nm, "main::", 6) ? nm + 6 : !strncmp(nm, "::", 2) ? nm + 2 : p5_pkg[0] ? "" : nm;
    if (!strcmp(q, "REGMARK")) return PN_STR("$main::REGMARK");
    if (!strcmp(q, "REGERROR")) return PN_STR("$main::REGERROR");
  }
  if (sigil[0] == '$' && ((!p5_pkg[0] && !strcmp(nm, "AUTOLOAD")) || !strcmp(nm, "main::AUTOLOAD") || !strcmp(nm, "::AUTOLOAD")))
    return PN_STR("$main::AUTOLOAD"); /* set by the AUTOLOAD stubs of libp5, as $Pkg::AUTOLOAD is in a package */
  int qmain = 0;
  if (!strncmp(nm, "main::", 6) && nm[6]) { nm += 6; qmain = 1; } /* $main::x is the global $x */
  else if (nm[0] == ':' && nm[1] == ':' && nm[2]) { nm += 2; qmain = 1; }
  len = snprintf(buf, sizeof buf, "%s%s", sigil, nm);
  if (qmain && p5_subnest > 0 && !in_my && !p5_repl && !strstr(buf, "::") && len < 32 && (isalpha((unsigned char)buf[1]) || buf[1] == '_'))
    p5_our_decl(P, potion_source(P, AST_MSG, potion_str2(P, buf, len), PN_NIL, PN_NIL, 0, PN_NIL)); /* $::x in a sub: the global, it exists from the start */
  if (p5_eval_used && p5_mainparse && !in_my && !p5_repl && p5_subnest == 0 && p5_parse_depth == 1 && len < 64 && p5_mainvars_n < 512 &&
      (sigil[0] == '$' || sigil[0] == '@' || sigil[0] == '%') && !strstr(buf, "::") && !p5_repl_special(sigil, buf + 1) &&
      strcmp(buf, "$a") && strcmp(buf, "$b")) {
    int i;
    for (i = 0; i < p5_lex_n; i++) if (!p5_lex_pend[i] && !strcmp(p5_lex_names[i], buf)) break;
    if (i == p5_lex_n) {
      for (i = 0; i < p5_mainvars_n; i++) if (!strcmp(p5_mainvars[i], buf)) break;
      if (i == p5_mainvars_n) strcpy(p5_mainvars[p5_mainvars_n++], buf);
    }
  }
  return potion_str2(P, buf, len);
}
/* NAME qualified with the current package (a name with :: stays) */
static PN p5_qname(Potion *P, PN n) {
  if (!p5_pkg[0] || strstr(PN_STR_PTR(n), "::")) return n;
  {
    char buf[160];
    int len = snprintf(buf, sizeof buf, "%s::%s", p5_pkg, PN_STR_PTR(n));
    return potion_str2(P, buf, len); /* interned: the runtime tables are keyed by identity */
  }
}
static PN p5_str_value(Potion *P, PN s) { return potion_source(P, AST_VALUE, s, PN_NIL, PN_NIL, 0, PN_NIL); }
/* sub NAME {..} in a package or sub Pkg::NAME: the closure is also registered under its
 * qualified name (p5defsub) for method resolution */
/* sub NAME {..} inside another sub: perl defines it when the file is compiled, not when the outer sub runs. The
 * definition is moved in front of the outermost enclosing sub (its lexicals are then not visible: perl's "will not
 * stay shared" variables, undef until the outer sub ran). p5_subnest counts the subs being parsed (mid-rule action). */
static PN p5_hoist, p5_hoist_groups; /* the pending definitions; the statements made of them and the outer sub */
static void p5_subnest_in(void) { p5_subnest++; if (p5_subnest < 64) p5_lexsub_lv[p5_subnest] = p5_lexsub_next; p5_lexsub_next = 0; }
/* the kids of an AST node the GC traces (potion_ast_sizes): a walker must not read the other slots, a pointer left
   there is not moved by a collection and leads into freed or reused memory (a cycle: p5_scan recursed until the stack
   overflowed, `use Test::More` with a 20 KB environment) */
extern const int potion_ast_sizes[];
#define P5_KIDS(n) ((long)potion_ast_sizes[PN_PART(n)])
static void p5_scan(PN n, PN name, int *mention, int *assigned);
static void p5_viv_once(const char *name);
/* a parse inside the actions of another one (BEGIN, use, eval STRING run in a sub body) starts outside any sub */
static int p5_subnest_stk[16][2], p5_subnest_sp;
static PN p5_hoist_saved[16];
static void p5_subnest_save(Potion *P) {
  if (p5_subnest_sp < 16) {
    static int rooted;
    if (!rooted) { int r; for (r = 0; r < 16; r++) potion_gc_root(P, &p5_hoist_saved[r]); rooted = 1; }
    p5_subnest_stk[p5_subnest_sp][0] = p5_subnest; p5_subnest_stk[p5_subnest_sp][1] = p5_sublex_n;
    p5_hoist_saved[p5_subnest_sp] = p5_hoist;
    p5_hoist = 0;
  }
  p5_subnest_sp++;
  p5_subnest = 0;
}
static void p5_subnest_restore(Potion *P) {
  if (p5_subnest_sp <= 0) return;
  if (--p5_subnest_sp < 16) {
    p5_subnest = p5_subnest_stk[p5_subnest_sp][0]; p5_sublex_n = p5_subnest_stk[p5_subnest_sp][1];
    p5_hoist = p5_hoist_saved[p5_subnest_sp];
    p5_hoist_saved[p5_subnest_sp] = 0;
  }
}
static PN p5_lexsub_defs; /* the definitions of my sub / state sub / our sub: never lifted out of their block */
static PN p5_subnest_out(Potion *P, long lineno, PN line, PN def, int named) {
  PN seq;
  int lv = p5_subnest, i, outer = 0;
  if (lv < 64 && p5_lexsub_lv[lv]) {
    if (!p5_lexsub_defs) { p5_lexsub_defs = PN_TUP0(); potion_gc_root(P, &p5_lexsub_defs); }
    p5_lexsub_defs = PN_PUSH(p5_lexsub_defs, def);
  }
  if (named && lv < 64 && p5_lexsub_lv[lv]) named = 0; /* my sub / state sub: not moved */
  if (named && lv > 1)
    for (i = 0; i < p5_sublex_n; i++) if (p5_sublex_lv[i] < lv) { /* a variable of an enclosing sub */
      int m = 0, a = 0;
      p5_scan(def, PN_STR(p5_sublex[i]), &m, &a);
      if (m) {
        outer = 1;
        if (p5_sublex[i][0] != '$') p5_viv_once(p5_sublex[i]); /* the copy defined at the start sees an empty one */
      }
    }
  while (p5_sublex_n > 0 && p5_sublex_lv[p5_sublex_n - 1] >= lv) p5_sublex_n--; /* this sub's own variables */
  if (p5_subnest > 0) p5_subnest--;
  if (named && p5_subnest > 0) {
    { static int rooted; if (!rooted) { potion_gc_root(P, &p5_hoist); rooted = 1; } }
    if (!p5_hoist) p5_hoist = PN_TUP0();
    if (!outer) { p5_hoist = PN_PUSH(p5_hoist, def); return PN_TUP0(); }
    p5_hoist = PN_PUSH(p5_hoist, p5_ast_copy(P, def)); /* defined at the start, and again with the variables of the outer sub when it runs */
    return def;
  }
  if (p5_subnest > 0 || !p5_hoist || PN_TUPLE_LEN(p5_hoist) == 0) return def;
  seq = potion_source(P, AST_EXPR, PN_PUSH(p5_hoist, def), PN_NIL, PN_NIL, lineno, line);
  p5_hoist = PN_TUP0();
  if (!p5_hoist_groups) { p5_hoist_groups = PN_TUP0(); potion_gc_root(P, &p5_hoist_groups); }
  p5_hoist_groups = PN_PUSH(p5_hoist_groups, seq);
  return seq;
}
/* a top level statement made by p5_subnest_out is its sub definitions: p5_predeclare sees each of them */
static PN p5_hoist_splice(Potion *P, PN stmts) {
  PN out;
  long i, j, any = 0;
  if (!p5_hoist_groups || !PN_IS_TUPLE(stmts)) return stmts;
  for (i = 0; i < (long)PN_TUPLE_LEN(stmts) && !any; i++)
    for (j = 0; j < (long)PN_TUPLE_LEN(p5_hoist_groups); j++) if (PN_TUPLE_AT(p5_hoist_groups, j) == PN_TUPLE_AT(stmts, i)) { any = 1; break; }
  if (!any) return stmts;
  out = PN_TUP0();
  for (i = 0; i < (long)PN_TUPLE_LEN(stmts); i++) {
    PN st = PN_TUPLE_AT(stmts, i);
    for (j = 0; j < (long)PN_TUPLE_LEN(p5_hoist_groups); j++) if (PN_TUPLE_AT(p5_hoist_groups, j) == st) break;
    if (j < (long)PN_TUPLE_LEN(p5_hoist_groups)) {
      PN_SIZE k;
      for (k = 0; k < PN_TUPLE_LEN(PN_S(st, 0)); k++) out = PN_PUSH(out, PN_TUPLE_AT(PN_S(st, 0), k));
    } else out = PN_PUSH(out, st);
  }
  return out;
}
/* sub NAME (PROTO): the prototype text of the sub in the table %P5::PROTO (prototype(\&f), lib/p5/p5oo.c) */
static PN p5_qname(Potion *P, PN n);
static char p5_pending_proto[64]; /* the prototype of the sub being defined, for p5_sub_def (p5defsub's 3rd argument) */
static int p5_has_pending_proto;
static void p5_proto_record(Potion *P, PN name, PN pr) {
  int k = 0;
  long i;
  p5_has_pending_proto = PN_IS_STR(pr);
  if (!p5_has_pending_proto) return;
  for (i = 0; i < PN_STR_LEN(pr) && k < 63; i++) if (PN_STR_PTR(pr)[i] != ' ' && PN_STR_PTR(pr)[i] != '\t') p5_pending_proto[k++] = PN_STR_PTR(pr)[i];
  p5_pending_proto[k] = 0;
}
static PN p5_sub_def(Potion *P, long lineno, PN line, PN name, PN proto) {
  PN qn = p5_qname(P, name);
  PN rhs = potion_source(P, AST_EXPR, PN_TUP(proto), PN_NIL, PN_NIL, lineno, line);
  PN lhs;
  if (PN_STR_LEN(qn) > 6 && !strncmp(PN_STR_PTR(qn), "main::", 6) && !strstr(PN_STR_PTR(qn) + 6, "::"))
    qn = PN_STR(PN_STR_PTR(qn) + 6); /* sub main::f is f: main-package subs are registered unqualified */
  p5_note_sub(qn);
  lhs = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, qn, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  { PN args;
    int main = !strstr(PN_STR_PTR(qn), "::"); /* a sub of main: also registered as main::NAME for symbolic calls (&{"name"}(..)) */
    args = PN_PUSH(PN_TUP(p5_str_value(P, main ? PN_STRCAT("main::", PN_STR_PTR(qn)) : qn)), rhs);
    if (p5_has_pending_proto) { args = PN_PUSH(args, p5_str_value(P, potion_str(P, p5_pending_proto))); p5_has_pending_proto = 0; } /* prototype(\&f) */
    if (!main) lhs = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, qn, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    rhs = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5defsub"),
            potion_source(P, AST_LIST, args, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    return potion_source(P, AST_ASSIGN, lhs, rhs, PN_NIL, lineno, line); }
}
/* exists &name / defined &name: the CODE slot of the glob is not undef */
static PN p5_sub_exists(Potion *P, long lineno, PN line, PN name) {
  PN slot = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5globslot"),
              potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(p5_str_value(P, name)), p5_str_value(P, PN_STR(""))), p5_str_value(P, PN_STR("CODE"))), PN_NIL, PN_NIL, lineno, line),
              PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_NEQ, slot, potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
}
/* *NAME = VALUE: p5globset(name, pkg, value); NAME is an ast (a string value or a computed name) */
static PN p5_globset_ast(Potion *P, long lineno, PN line, PN name, PN pkg, PN value) {
  return potion_source(P, AST_MSG, PN_STR("p5globset"),
           potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(name), p5_str_value(P, pkg)), value), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line);
}
/* the glob object of NAME */
static PN p5_glob_ast(Potion *P, long lineno, PN line, PN name, PN pkg) {
  /* some callers already hand a VALUE-wrapped name; a second wrap leaves a
   * PN_TSOURCE constant that --compile/.plc serialization turns into NIL. */
  if (!PN_IS_PTR(name) || PN_VTYPE(name) != PN_TSOURCE) name = p5_str_value(P, name);
  if (!PN_IS_PTR(pkg) || PN_VTYPE(pkg) != PN_TSOURCE) pkg = p5_str_value(P, pkg);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5glob"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(name), pkg), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* a call of the sub NAME written in a package: the package's own sub if there is one.
 * A call of XSLoader::load / DynaLoader::bootstrap loads XSUBs: natives with 12 optional parameters
 * that count their arguments up to the sentinel, so the call sites must pad with it (p5_note_args) */
static void p5_note_args(Potion *P);
/* NAME(..) of a name that no sub has, in a package with a `sub AUTOLOAD` (seen by the pre-scan or defined
   before): NAME becomes the AUTOLOAD stub (p5autodef in lib/p5/p5oo.c), which calls AUTOLOAD at run time
   with $AUTOLOAD set, or the sub if one got defined meanwhile. A builtin or a lobby method keeps its name. */
static void p5_xs_note(Potion *P, PN names);
static void p5_autoload_call(Potion *P, PN m) {
  const char *nm;
  long nl;
  char q[160];
  if (PN_S(m, 1) != PN_NIL || !PN_IS_STR(PN_S(m, 0))) return;
  nm = PN_STR_PTR(PN_S(m, 0)); nl = PN_STR_LEN(PN_S(m, 0));
  if (nl == 0 || nl > 96 || strstr(nm, "::") || !strcmp(nm, "AUTOLOAD")) return;
  if (p5_pkg[0]) {
    int ql = snprintf(q, sizeof q, "%s::AUTOLOAD", p5_pkg);
    if (!p5_is_subname(q, ql)) return;
    ql = snprintf(q, sizeof q, "%s::%s", p5_pkg, nm);
    if (p5_is_subname(q, ql)) return;
  } else if ((!p5_is_presub("AUTOLOAD", 8) && !p5_is_subname("AUTOLOAD", 8)) || p5_is_presub(nm, nl) || p5_is_subname(nm, nl))
    return;
  if (potion_bind(P, P->lobby, PN_S(m, 0)) != PN_NIL) return;
  {
    PN pkg = potion_str(P, p5_pkg), name = PN_S(m, 0);
    potion_send(P->lobby, PN_STR("p5autodef"), pkg, name);
    p5_note_args(P); /* the stub counts its arguments up to the sentinel */
    if (p5_pkg[0]) { /* the call looks up the stub's global Pkg::NAME */
      PN qn = PN_STRCAT(p5_pkg, "::");
      qn = PN_STRCAT(PN_STR_PTR(qn), PN_STR_PTR(PN_S(m, 0)));
      PN_SRC(m)->a[0] = PN_SRC(qn); PN_TOUCH(m);
    }
    p5_xs_note(P, PN_TUP(PN_S(m, 0))); /* a sub that is a native lobby global, as an XSUB: f(@a) spreads @a through p5subref */
  }
}
/* perl's named builtin functions: a bare call is the builtin even where the package has a sub of the name (Cwd::chdir
   calling CORE::chdir); only an import overrides it */
static int p5_is_builtin_func(const char *n) {
  static const char *const f[] = { "abs", "accept", "alarm", "atan2", "bind", "binmode", "bless", "caller", "chdir",
    "chmod", "chomp", "chop", "chown", "chr", "chroot", "close", "closedir", "connect", "cos", "crypt", "defined",
    "delete", "die", "each", "eof", "exec", "exists", "exit", "exp", "fcntl", "fileno", "flock", "fork", "getc",
    "glob", "gmtime", "hex", "index", "int", "ioctl", "join", "keys", "kill", "lc", "lcfirst", "length", "link",
    "listen", "localtime", "log", "lstat", "mkdir", "oct", "open", "opendir", "ord", "pack", "pipe", "pop", "pos",
    "print", "printf", "prototype", "push", "quotemeta", "rand", "read", "readdir", "readline", "readlink", "readpipe",
    "recv", "ref", "rename", "reverse", "rewinddir", "rindex", "rmdir", "say", "scalar", "seek", "select", "shift",
    "sin", "sleep", "socket", "splice", "split", "sprintf", "sqrt", "srand", "stat", "substr", "symlink", "sysopen",
    "sysread", "sysseek", "system", "syswrite", "tell", "time", "times", "truncate", "uc", "ucfirst", "umask",
    "unlink", "unpack", "unshift", "utime", "values", "vec", "wait", "waitpid", "wantarray", "warn", NULL };
  int i;
  for (i = 0; f[i]; i++) if (!strcmp(f[i], n)) return 1;
  return 0;
}
static int p5_cmeth_qualified(const char *qn, char *out, size_t on);
static int p5_coderef_name; /* \&Class::method is the method, no call of it */
static PN p5_qualify_call(Potion *P, PN m) {
  if (!p5_coderef_name && PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) && strstr(PN_STR_PTR(PN_S(m, 0)), "::")) { /* Class::method(..) of a cperl class */
    char inv[160];
    if (p5_cmeth_qualified(PN_STR_PTR(PN_S(m, 0)), inv, sizeof inv)) { PN nn = potion_str(P, inv); PN_SRC(m)->a[0] = PN_SRC(nn); PN_TOUCH(m); return m; }
  }
  if (PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0))
      && (!strncmp(PN_STR_PTR(PN_S(m, 0)), "XSLoader::", 10) || !strncmp(PN_STR_PTR(PN_S(m, 0)), "DynaLoader::", 12)))
    p5_note_args(P);
  if (p5_pkg[0] && PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) && !strstr(PN_STR_PTR(PN_S(m, 0)), "::") &&
      !p5_is_builtin_func(PN_STR_PTR(PN_S(m, 0)))) {
    PN qn = p5_qname(P, PN_S(m, 0));
    if (p5_is_subname(PN_STR_PTR(qn), PN_STR_LEN(qn))) { PN_SRC(m)->a[0] = PN_SRC(qn); PN_TOUCH(m); }
  }
  return m;
}
/* $o->name(ARGS) steps of a method chain: EXPR[RECV, p5meth("name", (ARGS)), ...]; a bareword
 * Class receiver is the class name; SUPER::name resolves in the parents of the current package */
static PN p5_flatten_multi(Potion *P, long lineno, PN line, PN list_ast);
static int p5_arrayish(Potion *P, PN item);
/* the argument list ARGS (a LIST, or nil) of a method call, the arrays in it spread */
static PN p5_meth_args(Potion *P, PN args) {
  PN l = args != PN_NIL ? args : potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, 0, PN_NIL);
  if (args != PN_NIL && PN_PART(args) == AST_LIST && PN_IS_TUPLE(PN_S(args, 0))) { /* ->m(@a, qw(x y)): the arrays are spread, as for a sub call */
    PN items = PN_S(args, 0);
    if (PN_TUPLE_LEN(items) == 1 && p5_arrayish(P, PN_TUPLE_AT(items, 0)))
      l = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(PN_TUPLE_AT(items, 0)), potion_source(P, AST_MSG, PN_STR("clone"), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
    else if (PN_TUPLE_LEN(items) > 1) {
      PN f = p5_flatten_multi(P, 0, PN_NIL, args);
      if (f != args) l = f;
    }
  }
  return l;
}
static PN p5_meth_msg(Potion *P, PN st) {
  PN l = p5_meth_args(P, PN_S(st, 1));
  PN name = PN_STR_LEN(PN_S(st, 0)) == 5 && !strcmp(PN_STR_PTR(PN_S(st, 0)), "p5dyn")
    ? potion_source(P, AST_EXPR, PN_TUP(PN_S(st, 2)), PN_NIL, PN_NIL, 0, PN_NIL) : p5_str_value(P, PN_S(st, 0));
  return potion_source(P, AST_MSG, PN_STR("p5meth"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(name),
                           potion_source(P, AST_EXPR, PN_TUP(l), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL),
           PN_NIL, 0, PN_NIL);
}
/* $o->name = EXPR (an lvalue accessor of a cperl class): $o->name(EXPR), the value is the last argument */
static PN p5_meth_lvalue(Potion *P, long lineno, PN line, PN chain, PN value) {
  PN last, args, l, items = PN_TUP0();
  long i;
  if (!PN_IS_TUPLE(chain) || !PN_TUPLE_LEN(chain)) return PN_NIL;
  last = PN_TUPLE_AT(chain, PN_TUPLE_LEN(chain) - 1);
  if (!(PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) &&
        !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5meth"))) return PN_NIL;
  args = PN_S(PN_S(last, 1), 0); /* (name, EXPR(LIST)) */
  l = PN_TUPLE_AT(PN_S(PN_TUPLE_AT(args, 1), 0), 0);
  if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST && PN_IS_TUPLE(PN_S(l, 0)))
    for (i = 0; i < (long)PN_TUPLE_LEN(PN_S(l, 0)); i++) items = PN_PUSH(items, PN_TUPLE_AT(PN_S(l, 0), i));
  else if (!(PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST)) return PN_NIL;
  while (PN_IS_PTR(value) && PN_VTYPE(value) == PN_TSOURCE && PN_PART(value) == AST_EXPR && PN_IS_TUPLE(PN_S(value, 0)) && PN_TUPLE_LEN(PN_S(value, 0)) == 1)
    value = PN_TUPLE_AT(PN_S(value, 0), 0);
  if (PN_IS_PTR(value) && PN_VTYPE(value) == PN_TSOURCE && PN_PART(value) == AST_LIST && PN_IS_TUPLE(PN_S(value, 0)))
    for (i = 0; i < (long)PN_TUPLE_LEN(PN_S(value, 0)); i++) items = PN_PUSH(items, PN_TUPLE_AT(PN_S(value, 0), i)); /* = (0, 1): the list */
  else items = PN_PUSH(items, value);
  l = potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line);
  { PN f = PN_TUPLE_LEN(items) > 1 ? p5_flatten_multi(P, lineno, line, l) : l;
    PN e = potion_source(P, AST_EXPR, PN_TUP(f), PN_NIL, PN_NIL, lineno, line);
    PN_TUPLE_AT(args, 1) = e; PN_TOUCH(args); }
  return potion_source(P, AST_EXPR, chain, PN_NIL, PN_NIL, lineno, line);
}
static int p5_lvmeth_ok(Potion *P, PN v) { /* the parse is a method chain ending in a plain ->name */
  PN last;
  if (!PN_IS_TUPLE(v) || !PN_TUPLE_LEN(v)) return 0;
  last = PN_TUPLE_AT(v, PN_TUPLE_LEN(v) - 1);
  return PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) && !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5meth");
}
static PN p5_meth_recv(Potion *P, PN v) {
  if (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_MSG && PN_S(v, 1) == PN_NIL && PN_IS_STR(PN_S(v, 0))) {
    const char *nm = PN_STR_PTR(PN_S(v, 0));
    if (strstr(nm, "__SUB__")) { /* __SUB__->(..): the current sub */
      PN cw = p5_compile_word(P, PN_SRC(v)->loc.lineno, PN_SRC(v)->line, v);
      if (cw != PN_NIL) return cw;
    }
    if ((isalpha((unsigned char)nm[0]) || nm[0] == '_' || (nm[0] & 0x80) || strstr(nm, "::")) && !p5_is_subname(nm, PN_STR_LEN(PN_S(v, 0))) &&
        !p5_is_presub(nm, PN_STR_LEN(PN_S(v, 0))) && strcmp(nm, "self"))
      return p5_str_value(P, PN_S(v, 0)); /* Class->method, main->import: a bareword that is no sub (self: the p2 lobby) */
  }
  return v;
}
static PN p5_meth_step(Potion *P, PN chain, PN st) {
  char nmb[128]; /* a copy: the collector moves strings, a raw PN_STR_PTR dangles after the allocations below */
  const char *nm = nmb;
  snprintf(nmb, sizeof nmb, "%.*s", (int)PN_STR_LEN(PN_S(st, 0)), PN_STR_PTR(PN_S(st, 0)));
  if (!strcmp(nm, "p5callstep")) /* ->(args): the previous value is code */
    return PN_PUSH(chain, potion_source(P, AST_MSG, PN_STR("p5callv"),
             potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(p5_call_args(P, 0, PN_NIL, PN_S(st, 1))), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL),
             PN_NIL, 0, PN_NIL));
  if (!strcmp(nm, "next::method") || !strcmp(nm, "next::can") || !strcmp(nm, "maybe::next::method") || !strncmp(nm, "NEXT::", 6)) {
    PN recv = potion_source(P, AST_EXPR, chain, PN_NIL, PN_NIL, 0, PN_NIL);
    PN args = p5_meth_args(P, PN_S(st, 1));
    const char *kind = !strcmp(nm, "next::can") ? "can" : nm[0] == 'm' ? "maybe" : "method";
    const char *subn = !strncmp(nm, "NEXT::", 6) ? nm + 6 : p5_cursub; /* $self->NEXT::name: the named method, not the current sub */
    PN al = PN_TUP(p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main")));
    PN call;
    al = PN_PUSH(al, p5_str_value(P, potion_str(P, subn)));
    al = PN_PUSH(al, p5_str_value(P, potion_str(P, kind)));
    al = PN_PUSH(al, recv);
    al = PN_PUSH(al, potion_source(P, AST_EXPR, PN_TUP(args), PN_NIL, PN_NIL, 0, PN_NIL));
    call = potion_source(P, AST_MSG, PN_STR("p5next"), potion_source(P, AST_LIST, al, PN_NIL, PN_NIL, 0, PN_NIL), PN_NIL, 0, PN_NIL);
    return PN_TUP(call);
  }
  if (!strncmp(nm, "SUPER::", 7) || strstr(nm, "::SUPER::")) { /* ->Pkg::SUPER::m: the parents of Pkg, not of the current package */
    const char *sp = strstr(nm, "SUPER::");
    char pkgb[128];
    PN recv = potion_source(P, AST_EXPR, chain, PN_NIL, PN_NIL, 0, PN_NIL);
    PN args = p5_meth_args(P, PN_S(st, 1));
    if (sp == nm) snprintf(pkgb, sizeof pkgb, "%s", p5_pkg[0] ? p5_pkg : "main");
    else snprintf(pkgb, sizeof pkgb, "%.*s", (int)(sp - nm - 2), nm);
    PN call = potion_source(P, AST_MSG, PN_STR("p5super"),
      potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, pkgb))), recv),
                      p5_str_value(P, potion_str(P, sp + 7))),
                      potion_source(P, AST_EXPR, PN_TUP(args), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL),
      PN_NIL, 0, PN_NIL);
    return PN_TUP(call);
  }
  if (!strcmp(nm, "p5aref") || !strcmp(nm, "p5href") || !strcmp(nm, "p5lastidx") || !strcmp(nm, "p5sliceof"))
    return PN_PUSH(chain, st); /* postfix dereference: a plain message, not a method of the object */
  return PN_PUSH(chain, p5_meth_msg(P, st));
}
static PN p5_indirect(Potion *P, long lineno, PN line, PN name, PN recv, PN args) {
  PN st = potion_source(P, AST_MSG, name, args, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(recv), p5_meth_msg(P, st)), PN_NIL, PN_NIL, lineno, line);
}
/* is E an element read: a hash/array element MSG or an elemchain (EXPR ending in at(KEY))? */
static PN p5_pat_elem_msg, p5_pat_elem_chain;
static int p5_is_elem(Potion *P, PN e) {
  PN caps[PN_AST_CAPS];
  if (!p5_pat_elem_msg) { /* MSG(@x | %x, args)  and  EXPR[ .. , MSG("at", args) ] */
    p5_pat_elem_msg = potion_source(P, AST_MSG, potion_ast_alt(P, PN_PUSH(PN_PUSH(PN_TUP0(),
      PN_STR("@*")), PN_STR("%*"))), potion_ast_some(P, -1), potion_ast_wild(P, -1), 0, PN_NIL);
    potion_gc_root(P, &p5_pat_elem_msg);
    p5_pat_elem_chain = potion_source(P, AST_EXPR, PN_PUSH(PN_PUSH(PN_TUP0(), potion_ast_lead(P, -1)),
      potion_source(P, AST_MSG, PN_STR("at"), potion_ast_wild(P, -1), potion_ast_wild(P, -1), 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
    potion_gc_root(P, &p5_pat_elem_chain);
  }
  if (potion_ast_match(P, p5_pat_elem_msg, e, caps, 0)) return 1;
  return PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0)) &&
         PN_TUPLE_LEN(PN_S(e, 0)) >= 2 && potion_ast_match(P, p5_pat_elem_chain, e, caps, 0);
}
/* E = VALUE for an element chain read (EXPR [base, at(k)]): the last at(k) becomes
 * p5put(k, VALUE) (like put, but the expression yields the stored value). */
static PN p5_elem_store1(Potion *P, long lineno, PN line, PN e, PN value) {
  PN items = PN_S(e, 0), out = PN_TUP0(), last, key;
  PN_SIZE i, n = PN_TUPLE_LEN(items);
  for (i = 0; i + 1 < n; i++) out = PN_PUSH(out, PN_TUPLE_AT(items, i));
  last = PN_TUPLE_AT(items, n - 1);
  key = PN_S(PN_S(last, 1), 0); /* the key tuple: copied, it belongs to the read chain */
  { PN kc = PN_TUP0();
    if (PN_IS_TUPLE(key)) for (i = 0; i < PN_TUPLE_LEN(key); i++) kc = PN_PUSH(kc, PN_TUPLE_AT(key, i));
    else kc = PN_TUP(key);
    out = PN_PUSH(out, potion_source(P, AST_MSG, PN_STR("p5put"),
            potion_source(P, AST_LIST, PN_PUSH(kc, value), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)); }
  return potion_source(P, AST_EXPR, out, PN_NIL, PN_NIL, lineno, line);
}
/* the at(k) steps made for a `[ i ]` subscript: the chain keeps the kind of every step for autovivification
 * (hash and array reads are the same `at` message). A rooted tuple of nodes, searched by identity. */
static PN p5_arrsteps;
static void p5_note_arrstep(Potion *P, PN msg) {
  if (!p5_arrsteps) { p5_arrsteps = PN_TUP0(); potion_gc_root(P, &p5_arrsteps); }
  p5_arrsteps = PN_PUSH(p5_arrsteps, msg);
}
static int p5_is_arrstep(PN msg) {
  PN_SIZE i;
  if (p5_arrsteps) for (i = 0; i < PN_TUPLE_LEN(p5_arrsteps); i++) if (PN_TUPLE_AT(p5_arrsteps, i) == msg) return 1;
  return 0;
}
static PN p5_anonhash(Potion *P, long lineno, PN line, PN items);
static PN p5_defor(Potion *P, long lineno, PN line, PN a, PN b);
/* the container a missing intermediate step springs to: {} or [] */
static PN p5_newcont(Potion *P, long lineno, PN line, int arr) {
  if (!arr) return p5_anonhash(P, lineno, line, PN_NIL);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line)),
           potion_source(P, AST_MSG, PN_STR("clone"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* E = VALUE on a chain EXPR[base, at(k1) .. at(kn)]: `$r->{a}{b} = v` first makes every missing container on the way
 * (`$r //= {}; $r->{a} //= {}`, an array for a `[..]` step), then stores. Only a variable or an element can be assigned
 * to: a call or a constructor as the base is left alone. */
static PN p5_elem_store(Potion *P, long lineno, PN line, PN e, PN value) {
  PN items = PN_S(e, 0), stmts = PN_TUP0();
  PN_SIZE n = PN_TUPLE_LEN(items), j, q;
  for (j = 0; j + 1 < n; j++) { /* items[0..j] is the container that step j+1 reads from */
    PN st = PN_TUPLE_AT(items, j + 1), asg;
    int arr;
    if (!(PN_IS_PTR(st) && PN_VTYPE(st) == PN_TSOURCE && PN_PART(st) == AST_MSG && PN_IS_STR(PN_S(st, 0)) && !strcmp(PN_STR_PTR(PN_S(st, 0)), "at"))) break;
    arr = p5_is_arrstep(st);
    if (j == 0) {
      PN base = PN_TUPLE_AT(items, 0);
      while (PN_IS_PTR(base) && PN_VTYPE(base) == PN_TSOURCE && PN_PART(base) == AST_EXPR && PN_IS_TUPLE(PN_S(base, 0)) && PN_TUPLE_LEN(PN_S(base, 0)) == 1)
        base = PN_TUPLE_AT(PN_S(base, 0), 0);
      if (!(PN_IS_PTR(base) && PN_VTYPE(base) == PN_TSOURCE && PN_PART(base) == AST_MSG && PN_IS_STR(PN_S(base, 0)) && PN_STR_LEN(PN_S(base, 0)) > 1)) continue;
      { char c0 = PN_STR_PTR(PN_S(base, 0))[0];
        if (!((c0 == '$' && PN_S(base, 1) == PN_NIL) || ((c0 == '%' || c0 == '@') && PN_S(base, 1) != PN_NIL))) continue; }
      if (p5_tied_name(PN_S(base, 0))) continue;
      asg = potion_source(P, AST_ASSIGN, base, p5_defor(P, lineno, line, base, p5_newcont(P, lineno, line, arr)), PN_NIL, lineno, line);
      stmts = PN_PUSH(stmts, p5_fix_assign(P, lineno, line, asg));
    } else {
      PN pre = PN_TUP0(), pe;
      for (q = 0; q <= j; q++) pre = PN_PUSH(pre, PN_TUPLE_AT(items, q));
      pe = potion_source(P, AST_EXPR, pre, PN_NIL, PN_NIL, lineno, line);
      stmts = PN_PUSH(stmts, p5_elem_store1(P, lineno, line, pe, p5_defor(P, lineno, line, pe, p5_newcont(P, lineno, line, arr))));
    }
  }
  if (PN_TUPLE_LEN(stmts) == 0) return p5_elem_store1(P, lineno, line, e, value);
  return potion_source(P, AST_EXPR, PN_PUSH(stmts, p5_elem_store1(P, lineno, line, e, value)), PN_NIL, PN_NIL, lineno, line);
}
/* E++ / E-- / ++E / --E on an element: E = E +/- 1 (a postfix yields the old value) */
static int p5_einc_n;
static PN p5_elem_incdec(Potion *P, long lineno, PN line, PN e, int delta, int prefix) {
  PN one = potion_source(P, AST_VALUE, PN_NUM(1), PN_NIL, PN_NIL, lineno, line);
  if (delta > 0) { /* $h{k}++ / ++$a[0]: the p5inc magic ("az" -> "ba"); postfix: the old value (undef is 0) from a temporary */
    PN inc, st;
    if (prefix) {
      inc = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(e), potion_source(P, AST_MSG, PN_STR("p5inc"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
      st = PN_PART(e) == AST_MSG ? potion_source(P, AST_ASSIGN, e, inc, PN_NIL, lineno, line) : p5_elem_store(P, lineno, line, e, inc);
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_BLOCK, PN_PUSH(PN_TUP(st), e), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    } else {
      char nm[32];
      PN tmp, asg;
      snprintf(nm, sizeof nm, "$__einc%d", ++p5_einc_n);
      tmp = potion_source(P, AST_MSG, PN_STRN(nm, strlen(nm)), PN_NIL, PN_NIL, lineno, line);
      asg = potion_source(P, AST_ASSIGN, tmp, e, PN_NIL, lineno, line);
      inc = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_MSG, PN_STRN(nm, strlen(nm)), PN_NIL, PN_NIL, lineno, line)),
              potion_source(P, AST_MSG, PN_STR("p5inc"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
      st = PN_PART(e) == AST_MSG ? potion_source(P, AST_ASSIGN, e, inc, PN_NIL, lineno, line) : p5_elem_store(P, lineno, line, e, inc);
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_BLOCK, PN_PUSH(PN_PUSH(PN_TUP(asg), st),
               p5_defor(P, lineno, line, potion_source(P, AST_MSG, PN_STRN(nm, strlen(nm)), PN_NIL, PN_NIL, lineno, line),
                        potion_source(P, AST_VALUE, PN_ZERO, PN_NIL, PN_NIL, lineno, line))), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    }
  }
  PN val = potion_source(P, delta > 0 ? AST_PLUS : AST_MINUS, e, one, PN_NIL, lineno, line);
  PN st = PN_PART(e) == AST_MSG ? potion_source(P, AST_ASSIGN, e, val, PN_NIL, lineno, line) : p5_elem_store(P, lineno, line, e, val);
  /* the store has no useful value: (st && 0) || value, the value read after the store */
  {
    PN zero = potion_source(P, AST_VALUE, PN_ZERO, PN_NIL, PN_NIL, lineno, line);
    PN value = prefix ? e : potion_source(P, delta > 0 ? AST_MINUS : AST_PLUS, e, one, PN_NIL, lineno, line);
    return potion_source(P, AST_OR, potion_source(P, AST_AND, st, zero, PN_NIL, lineno, line), value, PN_NIL, lineno, line);
  }
}
/* ++my $x->{foo}: $x = undef, then the element increment (the store vivifies the hash) */
static PN p5_my_incdec(Potion *P, long lineno, PN line, PN e, int delta) {
  PN bv = e;
  while (PN_IS_PTR(bv) && PN_VTYPE(bv) == PN_TSOURCE && PN_PART(bv) == AST_EXPR && PN_IS_TUPLE(PN_S(bv, 0)) && PN_TUPLE_LEN(PN_S(bv, 0)) >= 1)
    bv = PN_TUPLE_AT(PN_S(bv, 0), 0);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, PN_S(bv, 0), PN_NIL, PN_NIL, lineno, line),
           potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
           p5_elem_incdec(P, lineno, line, e, delta, 1)), PN_NIL, PN_NIL, lineno, line);
}
/* (A, B, $x) ||= v / &&= v: the comma operator, the last item is the target */
static PN p5_list_opassign(Potion *P, long lineno, PN line, PN l, int op, PN s) {
  PN items = PN_S(l, 0), out = PN_TUP0(), last;
  PN_SIZE i, n;
  if (!PN_IS_TUPLE(items) || (n = PN_TUPLE_LEN(items)) == 0) return potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
  for (i = 0; i + 1 < n; i++) out = PN_PUSH(out, PN_TUPLE_AT(items, i));
  last = PN_TUPLE_AT(items, n - 1);
  while (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_EXPR && PN_IS_TUPLE(PN_S(last, 0)) && PN_TUPLE_LEN(PN_S(last, 0)) == 1)
    last = PN_TUPLE_AT(PN_S(last, 0), 0);
  if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) && !strcmp(PN_STR_PTR(PN_S(last, 0)), "my") &&
      PN_IS_PTR(PN_S(last, 1)) && PN_IS_TUPLE(PN_S(PN_S(last, 1), 0)) && PN_TUPLE_LEN(PN_S(PN_S(last, 1), 0)) == 1) { /* (.., my $x): parsed as a call of my */
    last = PN_TUPLE_AT(PN_S(PN_S(last, 1), 0), 0);
    while (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_EXPR && PN_IS_TUPLE(PN_S(last, 0)) && PN_TUPLE_LEN(PN_S(last, 0)) == 1)
      last = PN_TUPLE_AT(PN_S(last, 0), 0);
    last = potion_source(P, AST_ASSIGN, last, potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  } else if (p5_is_my_term(last)) /* (.., my $x) ||= v: a fresh variable */
    last = potion_source(P, AST_ASSIGN, last, potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_ASSIGN) { /* my $x: declared first */
    out = PN_PUSH(out, potion_source(P, AST_EXPR, PN_TUP(last), PN_NIL, PN_NIL, lineno, line));
    last = PN_S(last, 0);
  }
  out = PN_PUSH(out, potion_source(P, AST_EXPR, PN_TUP(p5_fix_assign(P, lineno, line, potion_source(P, AST_ASSIGN, last,
          potion_source(P, op, last, p5_unparen(P, s), PN_NIL, lineno, line), PN_NIL, lineno, line))), PN_NIL, PN_NIL, lineno, line));
  return potion_source(P, AST_EXPR, out, PN_NIL, PN_NIL, lineno, line);
}
/* use overload KEY => CODE, ...: the operator table of the current package */
static void p5_ovl_cmp_cb(Potion *P, PN t, void *ud) { /* a key 'cmp' / 'eq' / 'ne' */
  const char *k;
  if (PN_PART(t) != AST_VALUE || !PN_IS_STR(PN_S(t, 0))) return;
  k = PN_STR_PTR(PN_S(t, 0));
  if (!strcmp(k, "cmp") || !strcmp(k, "eq") || !strcmp(k, "ne")) *(int *)ud = 1;
}
static PN p5_use_overload(Potion *P, long lineno, PN line, PN items) {
  PN lst = potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line);
  { int f = 0; potion_ast_walk(P, lst, PN_AST_NOPROTO, p5_ovl_cmp_cb, &f); if (f) p5_strcmp_ovl = 1; } /* string comparisons through p5strop from now on */
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5overload"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))),
                           potion_source(P, AST_EXPR, PN_TUP(lst), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* use mro 'c3': the current package resolves methods in C3 order */
static PN p5_use_mro(Potion *P, long lineno, PN line, PN items) {
  PN kind = PN_TUPLE_LEN(items) ? PN_TUPLE_AT(items, 0) : p5_str_value(P, PN_STR("dfs"));
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5mro"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))), kind), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* use parent LIST / use base LIST: push the classes onto the current package's @ISA */
static PN p5_use_parent(Potion *P, long lineno, PN line, PN items) {
  PN lst = potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5isapush"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))),
                           potion_source(P, AST_EXPR, PN_TUP(lst), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* @ISA / @Pkg::ISA as an assignment target: the package's parents */
static PN p5_isa_pkg(Potion *P, PN name) {
  const char *n = PN_STR_PTR(name);
  long len = PN_STR_LEN(name);
  if (len == 4 && !strcmp(n, "@ISA")) return potion_str(P, p5_pkg[0] ? p5_pkg : "main");
  if (len > 6 && !strcmp(n + len - 5, "::ISA")) return potion_str2(P, (char *)n + 1, len - 6);
  return PN_NIL;
}
static PN p5_isa_assign(Potion *P, long lineno, PN line, PN lhs, PN rhs, PN fallback) {
  PN pkg;
  if (!(PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_MSG && PN_S(lhs, 1) == PN_NIL && PN_IS_STR(PN_S(lhs, 0))))
    return fallback;
  pkg = p5_isa_pkg(P, PN_S(lhs, 0));
  if (pkg == PN_NIL) return fallback;
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5setisa"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(p5_str_value(P, pkg)), potion_source(P, AST_EXPR, PN_TUP(rhs), PN_NIL, PN_NIL, lineno, line)),
                         PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* container variables (%h, @a) the parser has seen so far (declared, assigned as a whole, or
 * read). `$h{k} = v` / `$a[i] = v` on an unseen one is the first mention of a package variable:
 * the container is created first (perl autovivifies), else a nil local is written to. */
static char p5_seen_names[256][32];
static int p5_seen_n;
static int p5_seen(const char *name, long len) {
  int i;
  for (i = 0; i < p5_seen_n; i++)
    if (!strncmp(p5_seen_names[i], name, len) && p5_seen_names[i][len] == 0) return 1;
  return 0;
}
static void p5_see(const char *name, long len) {
  if (len < 32 && p5_seen_n < 256 && !p5_seen(name, len)) {
    memcpy(p5_seen_names[p5_seen_n], name, len);
    p5_seen_names[p5_seen_n++][len] = 0;
  }
}
static char p5_viv[64][32];
static int p5_viv_n, p5_viv_base[16], p5_viv_depth;
static void p5_viv_add(const char *name) { if (p5_viv_n < 64 && strlen(name) < 32) strcpy(p5_viv[p5_viv_n++], name); }
static void p5_viv_once(const char *name) {
  int vi;
  if (p5_viv_depth <= 0) return;
  for (vi = 0; vi < p5_viv_n; vi++) if (!strcmp(p5_viv[vi], name)) return;
  p5_viv_add(name);
}
/* a file level `my @a;` / `my %h;` (no initializer, outside any block) is created when the program starts, like
 * the element-assignment vivification: a sub defined above it, called before it, then finds the container (perl keeps
 * what was stored there before the declaration ran). Returns 1 when the statement became a no-op. */
static int p5_top_decl(Potion *P, PN l) {
  PN nm = PN_S(l, 0);
  if (p5_local_depth != 0 || !PN_IS_STR(nm) || PN_STR_LEN(nm) >= 32 || p5_viv_depth <= 0 || p5_is_session(nm)) return 0;
  p5_viv_add(PN_STR_PTR(nm));
  p5_see(PN_STR_PTR(nm), PN_STR_LEN(nm));
  return 1;
}
/* a bare `our @a;` / `our %h;` (no initializer) is a pure declaration: the container is created by the
 * prologue (@a = () / %h = {}, before any runtime tie), never read or stored, so it has no observable
 * effect on a tied variable (perl). A bare `our $x;` (scalar) is a plain no-op. */
static PN p5_our_decl(Potion *P, PN l) {
  PN nm = PN_S(l, 0);
  if (PN_IS_STR(nm) && PN_STR_LEN(nm) < 32 && !p5_is_session(nm)) {
    const char *s = PN_STR_PTR(nm);
    if ((s[0] == '@' || s[0] == '%') && !strstr(s, "::")) { p5_viv_add(s); p5_see(s, PN_STR_LEN(nm)); }
    else if (s[0] == '$' && !strstr(s, "::") && PN_STR_LEN(nm) >= 2 && strcmp(s, "$a") && strcmp(s, "$b") && !p5_seen(s, PN_STR_LEN(nm)) &&
             ((s[1] >= 'a' && s[1] <= 'z') || (s[1] >= 'A' && s[1] <= 'Z') || s[1] == '_')) { /* `our $x;` in a sub: the global, not a fresh local per call */
      p5_viv_add(s); p5_see(s, PN_STR_LEN(nm));
    }
  }
  return PN_TUP0();
}
static PN p5_our_list(Potion *P, PN l) {
  PN_SIZE oi;
  if (!(PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_IS_TUPLE(PN_S(l, 0)))) return PN_TUP0();
  for (oi = 0; oi < PN_TUPLE_LEN(PN_S(l, 0)); oi++) {
    PN it = PN_TUPLE_AT(PN_S(l, 0), oi);
    while (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) == 1)
      it = PN_TUPLE_AT(PN_S(it, 0), 0);
    if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_MSG && PN_S(it, 1) == PN_NIL) p5_our_decl(P, it);
  }
  return PN_TUP0();
}
/* a bare global scalar (`$x = 1;` at the top level of a file, `local $x`) is created when the program starts, like the
 * aggregates: a sub defined above it, and called later, then reads the same variable */
static int p5_viv_subs[16]; /* p5_sub_defs at the start of each file being parsed */
static void p5_viv_scalar(PN name) {
  const char *nm;
  if (!PN_IS_STR(name) || p5_viv_depth <= 0 || p5_viv_depth > 16 || p5_sub_defs == p5_viv_subs[p5_viv_depth - 1]) return; /* only when a sub of this file is already defined */
  nm = PN_STR_PTR(name);
  if (nm[0] != '$' || PN_STR_LEN(name) < 3 || PN_STR_LEN(name) >= 32 || strstr(nm, "::")) return;
  if (!((nm[1] >= 'a' && nm[1] <= 'z') || (nm[1] >= 'A' && nm[1] <= 'Z') || (nm[1] == '_' && nm[2] != 0))) return; /* $_ and the punctuation variables are lobby globals */
  if (!strcmp(nm, "$a") || !strcmp(nm, "$b") || p5_seen(nm, PN_STR_LEN(name))) return;
  p5_see(nm, PN_STR_LEN(name));
  p5_viv_add(nm);
}
/* `$x = ..` inside a sub or block of an undeclared $x (no `my`): the package variable, which a later top level
 * read of $x must see. It exists from the program start (a local of the file's program that the sub captures). */
static void p5_sub_global(PN name) {
  const char *nm;
  long len;
  int i;
  if (p5_local_depth == 0 || !PN_IS_STR(name) || p5_viv_depth <= 0 || p5_repl || p5_evlex) return;
  nm = PN_STR_PTR(name); len = PN_STR_LEN(name);
  if ((nm[0] != '$' && nm[0] != '@' && nm[0] != '%') || len < 2 || len >= 32 || strstr(nm, "::") || strchr(nm, '\002')) return;
  if (!((nm[1] >= 'a' && nm[1] <= 'z') || (nm[1] >= 'A' && nm[1] <= 'Z') || (nm[1] == '_' && nm[2] != 0))) return;
  if (!strcmp(nm, "$a") || !strcmp(nm, "$b") || !strncmp(nm + 1, "__", 2) || p5_repl_special(nm[0] == '$' ? "$" : "@", nm + 1)) return; /* the sort globals, the parser's temporaries, @ARGV .. */
  for (i = 0; i < p5_lex_n; i++) if (!strcmp(p5_lex_names[i], nm)) return; /* a `my` variable */
  if (nm[0] == '$') { if (p5_seen(nm, len)) return; p5_see(nm, len); }
  else for (i = 0; i < p5_viv_n; i++) if (!strcmp(p5_viv[i], nm)) return; /* p5_see notes every mention of an aggregate */
  p5_viv_add(nm);
}
static void p5_top_scalar(PN e) {
  PN lhs;
  if (!(PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_ASSIGN)) return;
  lhs = PN_S(e, 0);
  if (!(PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_MSG && PN_S(lhs, 1) == PN_NIL)) return;
  if (p5_local_depth != 0) p5_sub_global(PN_S(lhs, 0));
  else p5_viv_scalar(PN_S(lhs, 0));
}
static void p5_viv_begin(Potion *P, const char *fn) {
  p5_subnest_save(P);
  p5_pkg_save(); p5_hh_save(P, 1);
  if (!(fn && fn[0] == '<' && strcmp(fn, "<eval>") && strcmp(fn, "<stdin>"))) p5_pkg[0] = 0; /* a file starts in main; the code of
                                                    (?{ }), "@{[ ]}" and s///e is in the package of its place */
  if (fn && !strcmp(fn, "<eval>")) { /* eval STRING: the package of the eval (p5evalpkg at its site) */
    PN ep = potion_bind(P, P->lobby, PN_STR("$P5::EVALPKG")) != PN_NIL ? potion_send(P->lobby, PN_STR("$P5::EVALPKG")) : PN_NIL;
    if (PN_IS_STR(ep) && PN_STR_LEN(ep) < (long)sizeof p5_pkg && strcmp(PN_STR_PTR(ep), "main")) snprintf(p5_pkg, sizeof p5_pkg, "%s", PN_STR_PTR(ep));
  }
  if (p5_viv_depth < 16) { p5_viv_subs[p5_viv_depth] = p5_sub_defs; p5_viv_base[p5_viv_depth++] = p5_viv_n; } }
/* `%h = {}` / `@a = ()` statements for the containers first mentioned by an element assignment
 * in this parse, in front of the program */
static int p5_parse_depth;
static int p5_evalparse; /* the parse of an eval STRING (file name "<eval>") */
static int p5_valparse; /* the parse of an eval STRING or a run-time do FILE: its last statement is the value */
static int p5_caller_used; /* the source mentions caller: statements record (pkg, file, line, frame), subs push a frame */
static int p5_want_used;
static PN p5_want_call(Potion *P, long lineno, PN line, int ctx);
static PN p5_bg_globs; /* (p5_begin_run) */
static PN p5_viv_prologue(Potion *P, PN stmts) {
  PN pre = PN_TUP0(), mv_refs = PN_TUP0();
  int mainvars = p5_eval_used && p5_mainparse && p5_mainvars_n > 0 && p5_parse_depth == 1 && !p5_repl && p5_viv_depth == 1;
  p5_subnest_restore(P);
  p5_pkg_restore(); p5_hh_restore(P);
  if (mainvars) { int m; for (m = 0; m < p5_mainvars_n; m++) p5_viv_once(p5_mainvars[m]); } /* they exist from the start */
  int i, base = p5_viv_depth > 0 ? p5_viv_base[--p5_viv_depth] : 0;
  long n = PN_IS_TUPLE(stmts) ? (long)PN_TUPLE_LEN(stmts) : 0;
  for (i = base; i < p5_viv_n; i++) {
    PN name = PN_STR(p5_viv[i]);
    PN lhs = potion_source(P, AST_MSG, name, PN_NIL, PN_NIL, 1, P->line);
    PN init = p5_viv[i][0] == '$' ? potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, 1, P->line) : p5_viv[i][0] == '%'
      ? potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, 1, P->line)),
                        potion_source(P, AST_MSG, PN_STR("table"), PN_NIL, PN_NIL, 1, P->line)), PN_NIL, PN_NIL, 1, P->line)
      : potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, 1, P->line)), PN_NIL, PN_NIL, 1, P->line);
    pre = PN_PUSH(pre, potion_source(P, AST_ASSIGN, lhs, init, PN_NIL, 1, P->line));
  }
  p5_viv_n = base;
  if (p5_bg_globs != PN_NIL && PN_TUPLE_LEN(p5_bg_globs)) { /* BEGIN { $::n = 4 }: the value from the start */
    PN_SIZE g;
    PN rest = PN_TUP0();
    for (g = 0; g < PN_TUPLE_LEN(p5_bg_globs); g++) {
      PN e = PN_TUPLE_AT(p5_bg_globs, g), nm = PN_TUPLE_AT(e, 0);
      if (PN_TUPLE_AT(e, 2) != PN_NUM(p5_parse_depth)) { rest = PN_PUSH(rest, e); continue; } /* of an enclosing parse */
      pre = PN_PUSH(pre, potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, nm, PN_NIL, PN_NIL, 1, P->line), PN_TUPLE_AT(e, 1), PN_NIL, 1, P->line));
    }
    p5_bg_globs = rest;
  }
  if (mainvars) { /* p5evglobals("$x @a ..", (\$x, @a, ..)): eval STRING binds them (lib/p5/p5eval.c) */
    char *names = malloc((size_t)p5_mainvars_n * 65 + 1);
    size_t nl = 0;
    int m;
    if (!names) potion_allocation_error();
    for (m = 0; m < p5_mainvars_n; m++) {
      PN var = potion_source(P, AST_MSG, PN_STR(p5_mainvars[m]), PN_NIL, PN_NIL, 1, P->line);
      nl += sprintf(names + nl, "%s%s", nl ? " " : "", p5_mainvars[m]);
      mv_refs = PN_PUSH(mv_refs, p5_mainvars[m][0] == '$' ? p5_scalar_ref(P, 1, P->line, var) : var);
    }
    pre = PN_PUSH(pre, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5evglobals"),
            potion_source(P, AST_LIST, PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, potion_str2(P, names, nl), PN_NIL, PN_NIL, 1, P->line)),
              potion_source(P, AST_LIST, mv_refs, PN_NIL, PN_NIL, 1, P->line)), PN_NIL, PN_NIL, 1, P->line), PN_NIL, 1, P->line)), PN_NIL, PN_NIL, 1, P->line));
    free(names);
    p5_mainvars_n = 0;
  }
  if (p5_isa_dyn)
    pre = PN_PUSH(pre, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5isalive"),
            potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, 1, P->line), PN_NIL, 1, P->line)), PN_NIL, PN_NIL, 1, P->line));
  if (p5_env_used && p5_parse_depth <= 1) /* %ENV and %Config exist when the (maybe compiled) program starts; not in a nested parse
                                             ("@{[ .. ]}", s///e): its value is its first statement */
    pre = PN_PUSH(pre, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5envinit"),
            potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, 1, P->line), PN_NIL, 1, P->line)), PN_NIL, PN_NIL, 1, P->line));
  if (p5_caller_used && p5_evalparse) { /* caller inside an eval string: its frame "(eval)" (p5_with_loc uses $__cfev) */
    PN fs = potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, PN_STR("$__cfev"), PN_NIL, PN_NIL, 1, P->line),
              potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5callerenter"),
                potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, PN_STR("(eval)"), PN_NIL, PN_NIL, 1, P->line)), PN_NIL, PN_NIL, 1, P->line),
                PN_NIL, 1, P->line)), PN_NIL, PN_NIL, 1, P->line), PN_NIL, 1, P->line);
    PN np = PN_TUP(fs); PN_SIZE k;
    for (k = 0; k < PN_TUPLE_LEN(pre); k++) np = PN_PUSH(np, PN_TUPLE_AT(pre, k));
    pre = np;
  }
  if (p5_want_used && p5_evalparse) { /* wantarray at the top of an eval string: the context of the eval */
    PN caps[PN_AST_CAPS];
    PN pat = potion_source(P, AST_MSG, PN_STR("$__wa"), potion_ast_wild(P, -1), PN_NIL, 0, PN_NIL);
    if (potion_ast_find(P, pat, potion_source(P, AST_BLOCK, stmts, PN_NIL, PN_NIL, 1, P->line), caps, PN_AST_NOPROTO)) {
      PN ws = potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, PN_STR("$__wa"), PN_NIL, PN_NIL, 1, P->line),
                potion_source(P, AST_EXPR, PN_TUP(p5_want_call(P, 1, P->line, -1)), PN_NIL, PN_NIL, 1, P->line), PN_NIL, 1, P->line);
      PN np = PN_TUP(ws); PN_SIZE k;
      for (k = 0; k < PN_TUPLE_LEN(pre); k++) np = PN_PUSH(np, PN_TUPLE_AT(pre, k));
      pre = np;
    }
  }
  if (PN_TUPLE_LEN(pre) == 0) return stmts;
  for (i = 0; i < n; i++) pre = PN_PUSH(pre, PN_TUPLE_AT(stmts, i));
  return pre;
}
static int p5_want_used; /* the source mentions wantarray */
static int p5_isa_dyn; /* the source localizes, truncates or pushes onto an @ISA: method lookup reads the global @Pkg::ISA (p5isalive) */
static int p5_pos_used; /* the source mentions pos(): a statement `$x =~ m//g;` walks, else it is a plain match
                           (the pos table cannot see that the variable was assigned the same text again) */
/* is E a call whose context the caller decides: f(..), $o->m(..), $c->(..)? */
/* `()` as written: an empty list (EXPR of an empty LIST, parens unwrapped) */
static int p5_is_nolist(PN e) {
  while (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) == 1)
    e = PN_TUPLE_AT(PN_S(e, 0), 0);
  return PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_LIST &&
         (PN_S(e, 0) == PN_NIL || (PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) == 0));
}
static int p5_is_callish(PN e) {
  while (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR) {
    PN in = PN_S(e, 0);
    if (PN_IS_TUPLE(in) && PN_TUPLE_LEN(in) >= 1) e = PN_TUPLE_AT(in, PN_TUPLE_LEN(in) - 1);
    else if (PN_IS_PTR(in) && PN_VTYPE(in) == PN_TSOURCE) e = in;
    else break;
  }
  if (!(PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_MSG && PN_IS_STR(PN_S(e, 0)))) return 0;
  if (PN_S(e, 0) == PN_else) { /* the last part of a ternary: `c ? x : ()` has a p5listret'ed empty list, spliced by p5ext */
    PN b = PN_S(e, 2), x;
    if (!(PN_IS_PTR(b) && PN_VTYPE(b) == PN_TSOURCE && PN_PART(b) == AST_BLOCK && PN_IS_TUPLE(PN_S(b, 0)) && PN_TUPLE_LEN(PN_S(b, 0)) == 1)) return 0;
    x = PN_TUPLE_AT(PN_S(b, 0), 0);
    while (PN_IS_PTR(x) && PN_VTYPE(x) == PN_TSOURCE && PN_PART(x) == AST_EXPR && PN_IS_TUPLE(PN_S(x, 0)) && PN_TUPLE_LEN(PN_S(x, 0)) >= 1)
      x = PN_TUPLE_AT(PN_S(x, 0), PN_TUPLE_LEN(PN_S(x, 0)) - 1);
    return PN_IS_PTR(x) && PN_VTYPE(x) == PN_TSOURCE && PN_PART(x) == AST_MSG && PN_IS_STR(PN_S(x, 0)) && !strcmp(PN_STR_PTR(PN_S(x, 0)), "p5listret");
  }
  if (PN_STR_PTR(PN_S(e, 0))[0] == '$') /* $code->(..): the variable called */
    return PN_IS_PTR(PN_S(e, 1)) && PN_VTYPE(PN_S(e, 1)) == PN_TSOURCE && PN_PART(PN_S(e, 1)) == AST_LIST;
  return !strcmp(PN_STR_PTR(PN_S(e, 0)), "p5meth") || !strcmp(PN_STR_PTR(PN_S(e, 0)), "p5callv") || !strcmp(PN_STR_PTR(PN_S(e, 0)), "p5next") || !strcmp(PN_STR_PTR(PN_S(e, 0)), "p5super") ||
         !strcmp(PN_STR_PTR(PN_S(e, 0)), "p5evalstr") || !strcmp(PN_STR_PTR(PN_S(e, 0)), "p5evalstrh") ||   /* eval STRING, do FILE: their wantarray */
         (!strcmp(PN_STR_PTR(PN_S(e, 0)), "do") && PN_S(e, 1) != PN_NIL) ||
         p5_is_subname(PN_STR_PTR(PN_S(e, 0)), PN_STR_LEN(PN_S(e, 0))) || p5_is_presub(PN_STR_PTR(PN_S(e, 0)), PN_STR_LEN(PN_S(e, 0)));
}
/* \EXPR of a value that is no variable: a string/number constant, a sub call, do { } or a string builtin.
 * Such a reference points to a copy (perl: \"x" / \f() are SCALAR or REF refs to a temporary) */
static int p5_is_rvalue(PN e) {
  static const char *const fns[] = { "p5do", "uc", "lc", "ucfirst", "lcfirst", "join", "p5sprintf", "sprintf", "p5substr", "substr", "p5join", "p5concat", "select",
                                     "p5subref", "p5alen", "length", 0 };   /* \\&f: a REF to the code; \\scalar @a */
  PN n = e;
  int i;
  while (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 1)
    n = PN_TUPLE_AT(PN_S(n, 0), 0);
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_VALUE) return PN_IS_STR(PN_S(n, 0)) || PN_IS_NUM(PN_S(n, 0)) || PN_S(n, 0) == PN_NIL; /* \undef */
  if (p5_is_callish(e)) return 1;
  while (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) >= 1)
    n = PN_TUPLE_AT(PN_S(n, 0), PN_TUPLE_LEN(PN_S(n, 0)) - 1);
  if (!(PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_MSG && PN_IS_STR(PN_S(n, 0)))) return 0;
  for (i = 0; fns[i]; i++) if (!strcmp(PN_STR_PTR(PN_S(n, 0)), fns[i])) return 1;
  return 0;
}
/* `$x = f(...)`: f runs in scalar context. wantarray reads the context from the global that p5want sets
 * (the call site; a call not wrapped is a list call), the callee takes it at entry (p5wantget) */
static PN p5_want_call(Potion *P, long lineno, PN line, int ctx) {
  return potion_source(P, AST_MSG, PN_STR(ctx < 0 ? "p5wantget" : "p5want"),
           potion_source(P, AST_LIST, ctx < 0 ? PN_TUP0() : PN_TUP(potion_source(P, AST_VALUE, PN_NUM(ctx), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line);
}
static int p5_is_ternary(PN e);
static PN p5_want_wrap(Potion *P, long lineno, PN line, PN rhs) {
  /* p5wantend(p5want(0), RHS): the arguments run left to right, p5wantend resets the context and returns RHS */
  PN set = potion_source(P, AST_EXPR, PN_TUP(p5_want_call(P, lineno, line, 0)), PN_NIL, PN_NIL, lineno, line);
  PN call = potion_source(P, AST_MSG, PN_STR("p5wantend"),
              potion_source(P, AST_LIST, PN_PUSH(PN_TUP(set), rhs), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(call), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_unparen(Potion *P, PN e);
static int p5_arrayish(Potion *P, PN item);
/* scalar(EXPR): the number of elements of a list or hash, a sub call runs in scalar context, else the value */
static int p5_is_range(PN u);
static PN p5_flipflop(Potion *P, long lineno, PN line, PN u);
static PN p5_scalar_of(Potion *P, long lineno, PN line, PN e) {
  PN u = p5_unparen(P, e), nm = PN_NIL;
  { /* scalar reverse(): $_ reversed */
    PN w = u;
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1) w = PN_TUPLE_AT(PN_S(w, 0), 0);
    if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_MSG && PN_IS_STR(PN_S(w, 0)) && !strcmp(PN_STR_PTR(PN_S(w, 0)), "reverse")
        && PN_IS_PTR(PN_S(w, 1)) && PN_VTYPE(PN_S(w, 1)) == PN_TSOURCE && PN_PART(PN_S(w, 1)) == AST_LIST && PN_S(PN_S(w, 1), 0) == PN_NIL)
      return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_MSG, PN_STR("$_"), PN_NIL, PN_NIL, lineno, line)),
               potion_source(P, AST_MSG, PN_STR("p5sreverse"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  }
  { /* scalar reverse LIST: the concatenation reversed (before the list ops: reverse is one) */
    PN w = u, st, last;
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1
           && PN_IS_PTR(PN_TUPLE_AT(PN_S(w, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(w, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(w, 0), 0)) == AST_EXPR)
      w = PN_TUPLE_AT(PN_S(w, 0), 0);
    st = PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR ? PN_S(w, 0) : PN_NIL;
    if (PN_IS_TUPLE(st) && PN_TUPLE_LEN(st) >= 2) {
      last = PN_TUPLE_AT(st, PN_TUPLE_LEN(st) - 1);
      if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) && PN_S(last, 1) == PN_NIL
          && (!strcmp(PN_STR_PTR(PN_S(last, 0)), "reverse") || !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5lreverse"))) {
        PN_SRC(last)->a[0] = PN_SRC(PN_STR("p5sreverse")); PN_TOUCH(last);
        return w;
      }
    }
  }
  {
    PN l = u;
    while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1) l = PN_TUPLE_AT(PN_S(l, 0), 0);
    if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) >= 1) {
      /* scalar(42, &f): the comma operator, the last item; scalar((not 1)) the item, not a count. The other items
         are evaluated first (`(eval { .. }, $@ =~ /x/)`): a block of them, its value the last one */
      PN its = PN_S(l, 0), lastv = p5_scalar_of(P, lineno, line, PN_TUPLE_AT(its, PN_TUPLE_LEN(its) - 1)), sts = PN_TUP0();
      PN_SIZE ci;
      for (ci = 0; ci + 1 < PN_TUPLE_LEN(its); ci++) {
        PN it = PN_TUPLE_AT(its, ci);
        if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_VALUE) continue; /* a constant: nothing to run */
        sts = PN_PUSH(sts, PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR ? it : potion_source(P, AST_EXPR, PN_TUP(it), PN_NIL, PN_NIL, lineno, line));
      }
      if (!PN_TUPLE_LEN(sts)) return lastv;
      sts = PN_PUSH(sts, lastv);
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_BLOCK, sts, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    }
  }
  {
    PN w = u;
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1) w = PN_TUPLE_AT(PN_S(w, 0), 0);
    if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_MSG && PN_IS_STR(PN_S(w, 0)) && PN_S(w, 1) == PN_NIL) nm = PN_S(w, 0);
  }
  if (p5_is_range(u)) return p5_flipflop(P, lineno, line, u); /* scalar(a..b): the flip-flop */
  { /* unpack / glob: the natives are the scalar forms already (the first value, the next match); a list
       context renames them (p5_listctx), so they are no list to count here. A slice in scalar context is
       its last element, not a count: (qw(a b c))[2] */
    PN w = u, st, last;
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1
           && PN_IS_PTR(PN_TUPLE_AT(PN_S(w, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(w, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(w, 0), 0)) == AST_EXPR)
      w = PN_TUPLE_AT(PN_S(w, 0), 0);
    st = PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR ? PN_S(w, 0) : PN_NIL;
    last = PN_IS_TUPLE(st) && PN_TUPLE_LEN(st) ? PN_TUPLE_AT(st, PN_TUPLE_LEN(st) - 1) : PN_NIL;
    if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0))
        && (!strcmp(PN_STR_PTR(PN_S(last, 0)), "p5slice") || !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5sliceof")))
      return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUPIF(u), PN_NIL, PN_NIL, lineno, line)),
               potion_source(P, AST_MSG, PN_STR("p5lastel"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0))
        && !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5unpack")) { PN_SRC(last)->a[0] = PN_SRC(PN_STR("p5unpacks")); PN_TOUCH(last); /* (no list context around renames it) */
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_BLOCK, PN_TUPIF(u), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line); }
    if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0))
        && (!strcmp(PN_STR_PTR(PN_S(last, 0)), "p5unpacks") || !strcmp(PN_STR_PTR(PN_S(last, 0)), "glob")))
      return potion_source(P, AST_EXPR, PN_TUPIF(u), PN_NIL, PN_NIL, lineno, line);
  }
  /* u, not e: (@a) is the array, (5) / (not 1) no one element list to count */
  if (p5_arrayish(P, u) || (nm != PN_NIL && PN_STR_LEN(nm) > 0 && PN_STR_PTR(nm)[0] == '%'))
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUPIF(u), potion_source(P, AST_MSG, PN_STR(nm != PN_NIL && PN_STR_LEN(nm) > 0 && PN_STR_PTR(nm)[0] == '@' ? "p5alen" : "length"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  { /* scalar(localtime(T)): the string form, which a list context (print, call arguments) must not turn into the list */
    PN w = u;
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1) w = PN_TUPLE_AT(PN_S(w, 0), 0);
    if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_MSG && PN_IS_STR(PN_S(w, 0)) &&
        (!strcmp(PN_STR_PTR(PN_S(w, 0)), "localtime") || !strcmp(PN_STR_PTR(PN_S(w, 0)), "gmtime"))) {
      PN_SRC(w)->a[0] = PN_SRC(PN_STRCAT(!strcmp(PN_STR_PTR(PN_S(w, 0)), "gmtime") ? "p5gmtime" : "p5localtime", "s")); PN_TOUCH(w);
    }
  }
  if (p5_is_callish(u)) return p5_want_wrap(P, lineno, line, u); /* scalar(f()): wantarray, the count of a list result */
  if (p5_readline_all(P, u) != PN_NIL) /* scalar(<FH>): one record; the block hides the readline from an outer list context (p5_listctx) */
    return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_BLOCK, PN_TUPIF(u), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUPIF(u), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_want_void(Potion *P, long lineno, PN line, PN e) {
  PN set, call;
  if (!p5_want_used || !p5_is_callish(e)) return e;
  set = potion_source(P, AST_EXPR, PN_TUP(p5_want_call(P, lineno, line, 2)), PN_NIL, PN_NIL, lineno, line);
  call = potion_source(P, AST_MSG, PN_STR("p5wantend"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(set), e), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(call), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_aref_assign(Potion *P, long lineno, PN line, PN n);
static PN p5_fix_assign(Potion *P, long lineno, PN line, PN n) {
  { PN a = p5_aref_assign(P, lineno, line, n); if (a != n) return a; } /* @$r = LIST */
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) { /* ($x = $y) |= $z: $x = (($x = $y) | $z) */
    PN l = PN_S(n, 0);
    while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && (PN_PART(l) == AST_EXPR || PN_PART(l) == AST_LIST) && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1) l = PN_TUPLE_AT(PN_S(l, 0), 0);
    if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_ASSIGN) { PN_SRC(n)->a[0] = PN_SRC(PN_S(l, 0)); PN_TOUCH(n); }
  }
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) { /* $#{$r} = N, $#a = N inside an expression: resize */
    PN l = PN_S(n, 0), ex;
    while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1) l = PN_TUPLE_AT(PN_S(l, 0), 0);
    ex = PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MINUS ? (PN)PN_SRC(l)->a[0] : PN_NIL;
    if (PN_IS_PTR(ex) && PN_VTYPE(ex) == PN_TSOURCE && PN_PART(ex) == AST_EXPR && PN_IS_TUPLE(PN_S(ex, 0)) && PN_TUPLE_LEN(PN_S(ex, 0)) >= 2) {
      PN items = PN_S(ex, 0), last = PN_TUPLE_AT(items, PN_TUPLE_LEN(items) - 1);
      if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) && !strcmp(PN_STR_PTR(PN_S(last, 0)), "length")) {
        PN pre = PN_TUP0(); PN_SIZE i;
        for (i = 0; i + 1 < PN_TUPLE_LEN(items); i++) pre = PN_PUSH(pre, PN_TUPLE_AT(items, i));
        return potion_source(P, AST_EXPR, PN_PUSH(pre, potion_source(P, AST_MSG, PN_STR("p5setlast"),
                 potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_PLUS, p5_unparen(P, PN_S(n, 1)), potion_source(P, AST_VALUE, PN_NUM(1), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
                               PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
      }
    }
  }
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) { /* $tied[i] = v, $tied{k} = v, $ENV{k} = v: put */
    PN l = PN_S(n, 0);
    while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1) {
      PN in = PN_TUPLE_AT(PN_S(l, 0), 0);   /* ($ENV{k} = v): the element read is wrapped once more */
      if (!(PN_IS_PTR(in) && PN_VTYPE(in) == PN_TSOURCE && PN_PART(in) == AST_EXPR)) break;
      l = in;
    }
    if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 2) {
      PN base = PN_TUPLE_AT(PN_S(l, 0), 0), at = PN_TUPLE_AT(PN_S(l, 0), 1);
      if (PN_IS_PTR(base) && PN_VTYPE(base) == PN_TSOURCE && PN_PART(base) == AST_MSG && PN_IS_STR(PN_S(base, 0)) && p5_tied_name(PN_S(base, 0)) &&
          PN_PART(at) == AST_MSG && PN_IS_STR(PN_S(at, 0)) && !strcmp(PN_STR_PTR(PN_S(at, 0)), "at") && PN_IS_PTR(PN_S(at, 1))) {
        PN key = PN_S(PN_S(at, 1), 0);
        PN args = PN_PUSH(PN_IS_TUPLE(key) ? key : PN_TUP(key), PN_S(n, 1));
        /* %ENV, %SIG, ..: p5put returns the stored value ($x = $ENV{k} = v); a Tie object forwards put to STORE */
        return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(base), potion_source(P, AST_MSG, PN_STR(p5_tie_listed(PN_S(base, 0)) ? "put" : "p5put"),
                 potion_source(P, AST_LIST, args, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
      }
    }
  }
  if (p5_tied_n && PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) { /* $tied = v: STORE */
    PN vm = p5_var_msg(PN_S(n, 0));
    if (vm != PN_NIL && PN_STR_PTR(PN_S(vm, 0))[0] == '$' && p5_tied_name(PN_S(vm, 0))) {
      PN lhs = potion_source(P, AST_MSG, PN_S(vm, 0), PN_NIL, PN_NIL, lineno, line);
      PN rhs = p5_fcall(P, lineno, line, "p5tstore", PN_PUSH(PN_TUP(lhs), PN_S(n, 1)));
      PN_SRC(n)->a[0] = PN_SRC(lhs); PN_SRC(n)->a[1] = PN_SRC(rhs); PN_TOUCH(n);
      return n;
    }
  }
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) { /* @b = @a copies */
    PN c = p5_copy_rhs(P, PN_S(n, 0), PN_S(n, 1));
    if (p5_is_arrvar(PN_S(n, 0)) && p5_readline_all(P, PN_S(n, 1)) != PN_NIL) c = p5_readline_all(P, PN_S(n, 1)); /* @a = <FH> */
    else if (p5_is_arrvar(PN_S(n, 0)) && p5_is_each(PN_S(n, 1))) /* @a = each %h: at the end the empty list, not undef */
      c = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5listof"),
            potion_source(P, AST_LIST, PN_TUP(PN_S(n, 1)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    if (c != PN_S(n, 1)) { PN_SRC(n)->a[1] = PN_SRC(c); PN_TOUCH(n); }
  }
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) { /* $x = splice(..): the last removed element */
    PN lhs = PN_S(n, 0), rhs = PN_S(n, 1), last = rhs;
    while (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_EXPR && PN_IS_TUPLE(PN_S(last, 0)) && PN_TUPLE_LEN(PN_S(last, 0)) >= 1)
      last = PN_TUPLE_AT(PN_S(last, 0), PN_TUPLE_LEN(PN_S(last, 0)) - 1);
    if (PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_MSG && PN_S(lhs, 1) == PN_NIL && PN_IS_STR(PN_S(lhs, 0)) &&
        PN_STR_LEN(PN_S(lhs, 0)) > 1 && PN_STR_PTR(PN_S(lhs, 0))[0] == '$' &&
        PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) && !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5splice") &&
        PN_IS_PTR(rhs) && PN_PART(rhs) == AST_EXPR) {
      PN items = PN_IS_TUPLE(PN_S(rhs, 0)) ? PN_S(rhs, 0) : PN_TUP(PN_S(rhs, 0));
      PN_SRC(n)->a[1] = PN_SRC(potion_source(P, AST_EXPR, PN_PUSH(items, potion_source(P, AST_MSG, PN_STR("p5lastel"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)); PN_TOUCH(n);
    }
  }
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) { /* @a = f(): a scalar result is a one element list */
    PN lhs = PN_S(n, 0), r = PN_S(n, 1);
    int konst; /* @a = "x" / @a = qw(x): a constant is a one element list too */
    while (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_EXPR && PN_IS_TUPLE(PN_S(r, 0)) && PN_TUPLE_LEN(PN_S(r, 0)) == 1)
      r = PN_TUPLE_AT(PN_S(r, 0), 0);
    if (p5_is_arrvar(lhs) && PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE) { /* @a = $x / $h{k} / $r->[0]: a list of the one value, also when it is an array reference */
      PN m = r;
      if (PN_PART(r) == AST_EXPR && PN_IS_TUPLE(PN_S(r, 0)) && PN_TUPLE_LEN(PN_S(r, 0)) >= 2) {
        m = PN_TUPLE_AT(PN_S(r, 0), PN_TUPLE_LEN(PN_S(r, 0)) - 1);
        if (!(PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "at"))) m = PN_NIL;
      } else if (!(PN_PART(r) == AST_MSG && PN_IS_STR(PN_S(r, 0)) && PN_STR_LEN(PN_S(r, 0)) > 1 &&
                   ((PN_STR_PTR(PN_S(r, 0))[0] == '$' && PN_S(r, 1) == PN_NIL) || (strchr("@%", PN_STR_PTR(PN_S(r, 0))[0]) && PN_S(r, 1) != PN_NIL)))) m = PN_NIL;
      if (m != PN_NIL) {
        PN_SRC(n)->a[1] = PN_SRC(potion_source(P, AST_LIST, PN_TUP(PN_S(n, 1)), PN_NIL, PN_NIL, lineno, line)); PN_TOUCH(n);
        return n;
      }
    }
    if (p5_is_arrvar(lhs) && PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_ASSIGN) { /* @a = $x = E: the scalar's value */
      PN sl = p5_var_msg(PN_S(r, 0));
      if (sl != PN_NIL && PN_STR_PTR(PN_S(sl, 0))[0] == '$') {
        PN_SRC(n)->a[1] = PN_SRC(potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(r), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)); PN_TOUCH(n);
        return n;
      }
    }
    konst = PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_VALUE && PN_S(r, 0) != PN_NIL && !PN_IS_TUPLE(PN_S(r, 0));
    if (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && ((PN_PART(r) >= AST_CMP && PN_PART(r) <= AST_POW) || PN_PART(r) == AST_NOT || PN_PART(r) == AST_BLOCK)) konst = 1; /* @a = 1+2+3: a scalar operator */
    if (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && (PN_PART(r) == AST_OR || PN_PART(r) == AST_AND)) { /* @a = $x || 5: either operand's value, a list stays one (p5aslist) */
      PN ro = PN_S(r, 1);
      while (PN_IS_PTR(ro) && PN_VTYPE(ro) == PN_TSOURCE && PN_PART(ro) == AST_EXPR && PN_IS_TUPLE(PN_S(ro, 0)) && PN_TUPLE_LEN(PN_S(ro, 0)) == 1) ro = PN_TUPLE_AT(PN_S(ro, 0), 0);
      if (PN_IS_PTR(ro) && PN_VTYPE(ro) == PN_TSOURCE && PN_PART(ro) == AST_LIST && PN_IS_TUPLE(PN_S(ro, 0)) && PN_TUPLE_LEN(PN_S(ro, 0)) > 1 &&
          PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_MSG && PN_S(lhs, 1) == PN_NIL && PN_IS_STR(PN_S(lhs, 0)) &&
          PN_STR_PTR(PN_S(lhs, 0))[0] == '@') { /* @c = 0 || (7, 8): the list, as a tuple value ($s = 0 || (7, 8) is 8) */
        PN_SRC(r)->a[1] = PN_SRC(potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(ro), potion_source(P, AST_MSG, PN_STR("clone"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
        PN_TOUCH(r);
      }
      konst = 1;
    }
    if (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_MSG && PN_IS_STR(PN_S(r, 0))) { /* @a = 1 == 1: a comparison native */
      static const char *const cmps[] = { "p5numeq", "p5numne", "p5match", 0 };
      int ci;
      for (ci = 0; cmps[ci]; ci++) if (!strcmp(PN_STR_PTR(PN_S(r, 0)), cmps[ci])) konst = 1;
    }
    if (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_EXPR && PN_IS_TUPLE(PN_S(r, 0)) && PN_TUPLE_LEN(PN_S(r, 0)) >= 2) {
      PN lm = PN_TUPLE_AT(PN_S(r, 0), PN_TUPLE_LEN(PN_S(r, 0)) - 1); /* @a = $r->{k} / (LIST)[0]->{k}: an element is one value */
      if (PN_IS_PTR(lm) && PN_VTYPE(lm) == PN_TSOURCE && PN_PART(lm) == AST_MSG && PN_IS_STR(PN_S(lm, 0)) && !strcmp(PN_STR_PTR(PN_S(lm, 0)), "at")) konst = 1;
    }
    { /* @a = s///r / uc($x) / join(..): a string function's value is one element */
      static const char *const sfns[] = { "p5subst", "p5substf", "uc", "lc", "ucfirst", "lcfirst", "join", "p5join", "p5concat", "sprintf", "p5sprintf", "substr", "p5substr", "p5unpacks", "p5pack", 0 };
      PN lm = r;
      int k;
      if (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_EXPR && PN_IS_TUPLE(PN_S(r, 0)) && PN_TUPLE_LEN(PN_S(r, 0)) >= 1)
        lm = PN_TUPLE_AT(PN_S(r, 0), PN_TUPLE_LEN(PN_S(r, 0)) - 1);
      if (PN_IS_PTR(lm) && PN_VTYPE(lm) == PN_TSOURCE && PN_PART(lm) == AST_MSG && PN_IS_STR(PN_S(lm, 0)))
        for (k = 0; sfns[k]; k++) if (!strcmp(PN_STR_PTR(PN_S(lm, 0)), sfns[k])) { konst = 1; break; }
    }
    if (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_EXPR && PN_IS_TUPLE(PN_S(r, 0)) && PN_TUPLE_LEN(PN_S(r, 0)) == 2) {
      PN i0 = PN_TUPLE_AT(PN_S(r, 0), 0), i1 = PN_TUPLE_AT(PN_S(r, 0), 1);   /* @a = COND ? X : $s: a scalar branch is one element */
      if (PN_IS_PTR(i0) && PN_VTYPE(i0) == PN_TSOURCE && PN_PART(i0) == AST_MSG && PN_S(i0, 0) == PN_if &&
          PN_IS_PTR(i1) && PN_VTYPE(i1) == PN_TSOURCE && PN_PART(i1) == AST_MSG && PN_S(i1, 0) == PN_else) konst = 1;
    }
    if (PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_MSG && PN_S(lhs, 1) == PN_NIL && PN_IS_STR(PN_S(lhs, 0)) &&
        PN_STR_LEN(PN_S(lhs, 0)) > 1 && PN_STR_PTR(PN_S(lhs, 0))[0] == '@' && (konst || p5_is_callish(PN_S(n, 1)))) {
      PN call = potion_source(P, AST_MSG, PN_STR("p5aslist"),
                  potion_source(P, AST_LIST, PN_TUP(PN_S(n, 1)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
      PN_SRC(n)->a[1] = PN_SRC(potion_source(P, AST_EXPR, PN_TUP(call), PN_NIL, PN_NIL, lineno, line)); PN_TOUCH(n);
    }
    else if (PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_MSG && PN_S(lhs, 1) == PN_NIL && PN_IS_STR(PN_S(lhs, 0)) &&
             PN_STR_LEN(PN_S(lhs, 0)) > 1 && PN_STR_PTR(PN_S(lhs, 0))[0] == '@') {   /* @l = %h: the pairs */
      PN hp = p5_hash_pairs(P, r);
      if (hp != PN_NIL) { PN_SRC(n)->a[1] = PN_SRC(hp); PN_TOUCH(n); }
    }
  }
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) {
    /* (() = EXPR): empty-list lvalue counts the elements (perl idiom) */
    PN l = PN_S(n, 0);
    while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1)
      l = PN_TUPLE_AT(PN_S(l, 0), 0);
    if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST &&
        (PN_S(l, 0) == PN_NIL || (PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 0))) {
      PN args = potion_source(P, AST_LIST, PN_TUP(PN_S(n, 1)), PN_NIL, PN_NIL, lineno, line);
      return potion_source(P, AST_EXPR,
               PN_TUP(potion_source(P, AST_MSG, PN_STR("p5listlen"), args, PN_NIL, lineno, line)),
               PN_NIL, PN_NIL, lineno, line);
    }
  }
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) {
    PN lhs = PN_S(n, 0);
    if (PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_MSG && PN_S(lhs, 1) == PN_NIL && PN_IS_STR(PN_S(lhs, 0)) &&
        PN_STR_LEN(PN_S(lhs, 0)) > 1 && PN_STR_PTR(PN_S(lhs, 0))[0] == '$' && (p5_is_callish(PN_S(n, 1)) || (p5_want_used && p5_is_ternary(PN_S(n, 1))))) {
      PN_SRC(n)->a[1] = PN_SRC(p5_want_wrap(P, lineno, line, PN_S(n, 1))); PN_TOUCH(n);   /* $x = c ? f() : g(): the calls are in scalar context */
    }
  }
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN && p5_is_elem(P, PN_S(n, 0)) && PN_PART(PN_S(n, 0)) == AST_EXPR)
    return p5_elem_store(P, lineno, line, PN_S(n, 0), PN_S(n, 1)); /* $r->{k} op= v */
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN)
    n = p5_isa_assign(P, lineno, line, PN_S(n, 0), PN_S(n, 1), n);
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) {
    PN lhs = PN_S(n, 0);
    while (PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_EXPR && PN_IS_TUPLE(PN_S(lhs, 0)) && PN_TUPLE_LEN(PN_S(lhs, 0)) == 1)
      lhs = PN_TUPLE_AT(PN_S(lhs, 0), 0); /* $a[1] op= v: the element read is wrapped */
    if (PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_MSG && PN_S(lhs, 1) != PN_NIL &&
        PN_IS_STR(PN_S(lhs, 0)) && PN_STR_LEN(PN_S(lhs, 0)) > 1 &&
        (PN_STR_PTR(PN_S(lhs, 0))[0] == '%' || PN_STR_PTR(PN_S(lhs, 0))[0] == '@') &&
        !(PN_STR_LEN(PN_S(lhs, 0)) == 2 && PN_STR_PTR(PN_S(lhs, 0))[1] == '_') && /* $_[0] = v: @_ is the sub's own */
        !p5_seen(PN_STR_PTR(PN_S(lhs, 0)), PN_STR_LEN(PN_S(lhs, 0)))) {
      PN name = PN_S(lhs, 0);
      p5_see(PN_STR_PTR(name), PN_STR_LEN(name));
      if (p5_viv_n < 64 && PN_STR_LEN(name) < 32) { /* created at the start of the program */
        memcpy(p5_viv[p5_viv_n], PN_STR_PTR(name), PN_STR_LEN(name));
        p5_viv[p5_viv_n++][PN_STR_LEN(name)] = 0;
      }
    }
  }
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN) {
    PN r = p5_deref_target(PN_S(n, 0));
    if (r != PN_NIL) { /* $$r = EXPR => $r.p5assign(EXPR) */
      PN args = potion_source(P, AST_LIST, PN_TUP(PN_S(n, 1)), PN_NIL, PN_NIL, lineno, line);
      return potion_source(P, AST_EXPR,
               PN_PUSH(PN_TUP(r), potion_source(P, AST_MSG, PN_STR("p5assign"), args, PN_NIL, lineno, line)),
               PN_NIL, PN_NIL, lineno, line);
    }
  }
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN &&
      p5_is_hints_read(P, PN_S(n, 0)))
    return p5_hints_call(P, lineno, line, PN_S(n, 1));
  return n;
}
static PN p5_local_restores(Potion *P, long lineno, PN line, PN out, PN names, PN tmps, int n) {
  int i;
  for (i = 0; i < n; i++)
    if (!PN_IS_STR(PN_TUPLE_AT(names, i))) { /* an element: CONTAINER.p5lrestore(key, saved) */
      PN el = PN_TUPLE_AT(names, i), key = PN_TUPLE_AT(PN_S(PN_S(el, 1), 0), 0);
      PN args = potion_source(P, AST_LIST, PN_PUSH(PN_TUP(key),
                  potion_source(P, AST_MSG, PN_TUPLE_AT(tmps, i), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
      out = PN_PUSH(out, potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_MSG, PN_S(el, 0), PN_NIL, PN_NIL, lineno, line)),
              potion_source(P, AST_MSG, PN_STR("p5lrestore"), args, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
    } else
    if (PN_STR_PTR(PN_TUPLE_AT(names, i))[0] == '*') { /* local *NAME: the saved sub goes back (registry, and the variable a `sub NAME` / `*NAME = sub` assigns) */
      out = PN_PUSH(out, p5_glob_saverestore(P, lineno, line, PN_TUPLE_AT(names, i), PN_TUPLE_AT(tmps, i)));
      out = PN_PUSH(out, potion_source(P, AST_ASSIGN,
              potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, potion_str(P, PN_STR_PTR(PN_TUPLE_AT(names, i)) + 1), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
              potion_source(P, AST_MSG, PN_TUPLE_AT(tmps, i), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line));
    }
    else if (p5_is_hint(PN_TUPLE_AT(names, i)))
      out = PN_PUSH(out, p5_hints_call(P, lineno, line,
              potion_source(P, AST_MSG, PN_TUPLE_AT(tmps, i), PN_NIL, PN_NIL, lineno, line)));
    else {
      PN lhs = potion_source(P, AST_MSG, PN_TUPLE_AT(names, i), PN_NIL, PN_NIL, lineno, line);
      PN rhs = potion_source(P, AST_MSG, PN_TUPLE_AT(tmps, i), PN_NIL, PN_NIL, lineno, line);
      out = PN_PUSH(out, p5_isa_assign(P, lineno, line, lhs, rhs, potion_source(P, AST_ASSIGN, lhs, rhs, PN_NIL, lineno, line))); /* @Pkg::ISA: the class registry too */
    }
  return out;
}
/* a statement that has a value (an expression, operators included), not a block/proto/lick */
static int p5_is_value_ast(PN st) {
  int part;
  if (!PN_IS_PTR(st) || PN_VTYPE(st) != PN_TSOURCE) return 0;
  part = PN_PART(st);
  return part != AST_BLOCK && part != AST_PROTO && part != AST_LICK && part != AST_DEBUG && part != AST_CODE;
}
static char p5_nat_names[256][48], p5_nat_types[256]; /* cperl native lexicals, see p5_native_decl */
static int p5_nat_n, p5_nat_depth[256];
static char p5_shp_names[64][48]; /* shaped arrays my @a[N]: name, size, block depth */
static long p5_shp_size[64];
static int p5_shp_n, p5_shp_depth[64];
static PN p5_local_blockend(Potion *P, long lineno, PN line, PN stmts) {
  int mark, i, nloc;
  long n, j;
  PN out, tmps = PN_TUP0(), names = PN_TUP0(), lv, lvm;
  char nb[40];
  int nn;
  p5_local_depth--;
  while (p5_nat_n > 0 && p5_nat_depth[p5_nat_n - 1] > p5_local_depth) p5_nat_n--;
  while (p5_shp_n > 0 && p5_shp_depth[p5_shp_n - 1] > p5_local_depth) p5_shp_n--;
  while (p5_lex_n > 0 && p5_lex_depth[p5_lex_n - 1] > p5_local_depth) p5_lex_n--; /* the block's `my` variables go out of scope */
  p5_pkg_restore(); p5_hh_restore(P); p5_tie_blockend();
  if (p5_local_depth >= 0 && p5_local_depth < 16) p5_state_n = p5_state_marks[p5_local_depth];
  mark = (p5_local_depth >= 0 && p5_local_depth < 16) ? p5_local_marks[p5_local_depth] : p5_local_n;
  nloc = p5_local_n - mark;
  p5_local_n = mark;
  if (nloc <= 0 || !PN_IS_TUPLE(stmts)) return stmts;
  out = PN_TUP0();
  for (i = 0; i < nloc; i++) {
    PN name = p5_local_names[mark + i], tmp;
    nn = snprintf(nb, sizeof nb, "$__loc_%d", p5_local_ctr++);
    tmp = PN_STRN(nb, nn);
    names = PN_PUSH(names, name);
    tmps = PN_PUSH(tmps, tmp);
    if (PN_IS_STR(name) && PN_STR_PTR(name)[0] == '*') { /* local *NAME: tmp = the glob's sub */
      out = PN_PUSH(out, potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, tmp, PN_NIL, PN_NIL, lineno, line),
              p5_glob_saverestore(P, lineno, line, name, PN_NIL), PN_NIL, lineno, line));
      continue;
    }
    if (!PN_IS_STR(name)) { /* an element: tmp = CONTAINER.p5lsave(key) */
      PN key = PN_TUPLE_AT(PN_S(PN_S(name, 1), 0), 0);
      out = PN_PUSH(out, potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, tmp, PN_NIL, PN_NIL, lineno, line),
              potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_MSG, PN_S(name, 0), PN_NIL, PN_NIL, lineno, line)),
                potion_source(P, AST_MSG, PN_STR("p5lsave"),
                  potion_source(P, AST_LIST, PN_TUP(key), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
              PN_NIL, lineno, line));
      continue;
    }
    out = PN_PUSH(out, potion_source(P, AST_ASSIGN,
            potion_source(P, AST_MSG, tmp, PN_NIL, PN_NIL, lineno, line),
            p5_is_hint(name)
              ? p5_hints_read(P, lineno, line)
              : (PN_STR_PTR(name)[0] == '@' || PN_STR_PTR(name)[0] == '%')
                /* a list or hash is assigned in place: save a copy */
                ? potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_MSG, name, PN_NIL, PN_NIL, lineno, line)),
                    potion_source(P, AST_MSG, PN_STR("clone"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)
                : potion_source(P, AST_MSG, name, PN_NIL, PN_NIL, lineno, line),
            PN_NIL, lineno, line));
  }
  /* the block's value / 'return' value is computed BEFORE the restore */
  nn = snprintf(nb, sizeof nb, "$__lv_%d", p5_local_ctr++);
  lv = PN_STRN(nb, nn);
  lvm = potion_source(P, AST_MSG, lv, PN_NIL, PN_NIL, lineno, line);
  n = PN_TUPLE_LEN(stmts);
  for (j = 0; j < n; j++) {
    PN st = PN_TUPLE_AT(stmts, j), ra = p5_return_arg(st);
    if (ra != PN_NIL) {
      out = PN_PUSH(out, potion_source(P, AST_ASSIGN, lvm, ra, PN_NIL, lineno, line));
      out = p5_local_restores(P, lineno, line, out, names, tmps, nloc);
      out = PN_PUSH(out, potion_source(P, AST_EXPR, PN_TUP(
              potion_source(P, AST_MSG, PN_return,
                potion_source(P, AST_LIST, PN_TUP(lvm), PN_NIL, PN_NIL, lineno, line),
                PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
    } else if (j == n - 1 && p5_is_value_ast(st)) {
      out = PN_PUSH(out, potion_source(P, AST_ASSIGN, lvm, st, PN_NIL, lineno, line));
    } else {
      out = PN_PUSH(out, st);
    }
  }
  out = p5_local_restores(P, lineno, line, out, names, tmps, nloc);
  if (n > 0 && p5_is_value_ast(PN_TUPLE_AT(stmts, n - 1)) && p5_return_arg(PN_TUPLE_AT(stmts, n - 1)) == PN_NIL)
    out = PN_PUSH(out, potion_source(P, AST_EXPR, PN_TUP(lvm), PN_NIL, PN_NIL, lineno, line));
  return out;
}

/* Perl defines named subs at compile time, so a call may precede the 'sub'.
 * Top-level statements are reordered as
 *   1. 'name = undef' for every top-level assigned variable and sub name, so
 *      the names are locals of the main proto before any sub body is compiled
 *      (bodies then capture them by reference and see later assignments),
 *   2. all named sub definitions, in source order,
 *   3. the remaining statements.
 * Only BEGIN blocks (and use/require) run at parse time; everything else runs
 * in this order at run time. */
static PN p5_assign_name(PN st) {
  PN lhs, it;
  if (!PN_IS_PTR(st) || PN_PART(st) != AST_ASSIGN) return PN_NIL;
  lhs = PN_S(st, 0);
  if (!PN_IS_PTR(lhs)) return PN_NIL;
  if (PN_PART(lhs) == AST_EXPR && PN_IS_TUPLE(PN_S(lhs, 0)) && PN_TUPLE_LEN(PN_S(lhs, 0)) == 1)
    lhs = PN_TUPLE_AT(PN_S(lhs, 0), 0);
  if (!PN_IS_PTR(lhs) || PN_PART(lhs) != AST_MSG || PN_S(lhs, 1) != PN_NIL) return PN_NIL;
  it = PN_S(lhs, 0);
  return PN_IS_STR(it) ? it : PN_NIL;
}
static PN p5_pat_subdef;
static int p5_is_subdef(Potion *P, PN st) {
  PN caps[PN_AST_CAPS];
  if (!p5_pat_subdef) { /* ASSIGN(?, EXPR[ sub {..} | p5defsub(..) ]): a sub of a package is Foo::name = p5defsub("Foo::name", sub {..}) */
    p5_pat_subdef = potion_source(P, AST_ASSIGN, potion_ast_wild(P, -1), potion_source(P, AST_EXPR, PN_TUP(
      potion_ast_alt(P, PN_PUSH(PN_PUSH(PN_TUP0(),
        potion_source(P, AST_PROTO, potion_ast_wild(P, -1), potion_ast_wild(P, -1), potion_ast_wild(P, -1), 0, PN_NIL)),
        potion_source(P, AST_MSG, PN_STR("p5defsub"), potion_ast_wild(P, -1), potion_ast_wild(P, -1), 0, PN_NIL)))),
      PN_NIL, PN_NIL, 0, PN_NIL), PN_NIL, 0, PN_NIL);
    potion_gc_root(P, &p5_pat_subdef);
  }
  if (!potion_ast_match(P, p5_pat_subdef, st, caps, 0)) return 0;
  { PN nm = p5_assign_name(st); /* `$cb = sub {..}` is a run time assignment, no sub definition to hoist */
    return nm != PN_NIL && PN_IS_STR(nm) && PN_STR_LEN(nm) > 0 && !strchr("$@%&", PN_STR_PTR(nm)[0]); }
}
/* does the AST contain a message NAME (mention) / an assignment to NAME? */
static void p5_scan(PN n, PN name, int *mention, int *assigned) {
  long i;
  if (n == PN_NIL || !PN_IS_PTR(n)) return;
  if (PN_IS_TUPLE(n)) {
    for (i = 0; i < (long)PN_TUPLE_LEN(n); i++) p5_scan(PN_TUPLE_AT(n, i), name, mention, assigned);
    return;
  }
  if (potion_ptr_type(n) != PN_TSOURCE) return;
  if (PN_PART(n) == AST_MSG && PN_S(n, 0) == name) *mention = 1;
  if (PN_PART(n) == AST_MSG && PN_IS_STR(PN_S(n, 0)) && !strcmp(PN_STR_PTR(PN_S(n, 0)), "p5subref") &&   /* \&name: p5subref(pkg, "name") */
      PN_IS_PTR(PN_S(n, 1)) && PN_IS_TUPLE(PN_S(PN_S(n, 1), 0)) && PN_TUPLE_LEN(PN_S(PN_S(n, 1), 0)) == 2) {
    PN v = PN_TUPLE_AT(PN_S(PN_S(n, 1), 0), 1);
    if (PN_IS_PTR(v) && potion_ptr_type(v) == PN_TSOURCE && PN_PART(v) == AST_VALUE && PN_S(v, 0) == name) *mention = 1;
  }
  if (PN_PART(n) == AST_ASSIGN && p5_assign_name(n) == name) *assigned = 1;
  for (i = 0; i < P5_KIDS(n); i++) p5_scan(PN_S(n, i), name, mention, assigned);
}
/* is a sub called (mentioned without being assigned) by an EARLIER statement? */
static int p5_has_forward_ref(Potion *P, PN stmts) {
  long i, j;
  for (i = 0; i < (long)PN_TUPLE_LEN(stmts); i++) {
    PN st = PN_TUPLE_AT(stmts, i);
    if (!p5_is_subdef(P, st)) continue;
    for (j = 0; j < i; j++) {
      int m = 0, a = 0;
      p5_scan(PN_TUPLE_AT(stmts, j), p5_assign_name(st), &m, &a);
      if (m && !a) return 1;
    }
  }
  return 0;
}
/* names assigned by the statements of a block, recursing into nested blocks */
static int p5_block_names(PN blk, PN *names, int nn, int max) {
  PN sts = PN_S(blk, 0);
  long k;
  if (!PN_IS_TUPLE(sts)) return nn;
  for (k = 0; k < (long)PN_TUPLE_LEN(sts) && nn < max; k++) {
    PN it = PN_TUPLE_AT(sts, k), nm;
    if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_BLOCK)
      nn = p5_block_names(it, names, nn, max);
    else if ((nm = p5_assign_name(it)) != PN_NIL)
      names[nn++] = nm;
  }
  return nn;
}
static int p5_parse_depth;
/* does a closure (PROTO) inside N mention NAME? */
static int p5_proto_mentions(PN n, PN name) {
  long i;
  if (n == PN_NIL || !PN_IS_PTR(n)) return 0;
  if (PN_IS_TUPLE(n)) {
    for (i = 0; i < (long)PN_TUPLE_LEN(n); i++) if (p5_proto_mentions(PN_TUPLE_AT(n, i), name)) return 1;
    return 0;
  }
  if (potion_ptr_type(n) != PN_TSOURCE) return 0;
  if (PN_PART(n) == AST_PROTO) { int m = 0, a = 0; p5_scan(n, name, &m, &a); return m; }
  for (i = 0; i < P5_KIDS(n); i++) if (p5_proto_mentions(PN_S(n, i), name)) return 1;
  return 0;
}
/* `my $f = sub { $x }; $x = 5;`: a package variable is one variable, but the first assignment of a top level
   name makes a fresh local, which the closure made before does not see. Such a name is set to undef at the
   program start, so the closure captures the variable the later assignment writes. */
static PN p5_closure_globals(Potion *P, PN stmts) {
  PN pre = PN_TUP0(), seen = PN_TUP0();
  long i, j, k;
  for (i = 1; i < (long)PN_TUPLE_LEN(stmts); i++) {
    PN st = PN_TUPLE_AT(stmts, i), nm;
    const char *c;
    while (PN_IS_PTR(st) && PN_VTYPE(st) == PN_TSOURCE && PN_PART(st) == AST_EXPR && PN_IS_TUPLE(PN_S(st, 0)) && PN_TUPLE_LEN(PN_S(st, 0)) == 1)
      st = PN_TUPLE_AT(PN_S(st, 0), 0);
    if (!PN_IS_PTR(st) || PN_VTYPE(st) != PN_TSOURCE || PN_PART(st) != AST_ASSIGN || (PN)PN_SRC(st)->a[2] == PN_NUM(2)) continue;
    if ((nm = p5_assign_name(st)) == PN_NIL || PN_STR_LEN(nm) < 2) continue;
    c = PN_STR_PTR(nm);
    if (c[0] != '$' || !(isalpha((unsigned char)c[1]) || c[1] == '_') || strstr(c, "::") || !strcmp(c, "$_")) continue;
    for (k = 0; k < (long)PN_TUPLE_LEN(seen); k++) if (PN_TUPLE_AT(seen, k) == nm) break;
    if (k < (long)PN_TUPLE_LEN(seen)) continue;
    for (j = 0; j < i; j++) if (p5_proto_mentions(PN_TUPLE_AT(stmts, j), nm)) break;
    if (j == i) continue;
    seen = PN_PUSH(seen, nm);
    pre = PN_PUSH(pre, potion_source(P, AST_ASSIGN,
            potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, nm, PN_NIL, PN_NIL, 1, P->line)), PN_NIL, PN_NIL, 1, P->line),
            potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, 1, P->line), PN_NIL, 1, P->line));
  }
  if (PN_TUPLE_LEN(pre) == 0) return stmts;
  for (i = 0; i < (long)PN_TUPLE_LEN(stmts); i++) pre = PN_PUSH(pre, PN_TUPLE_AT(stmts, i));
  return pre;
}
/* `f(); { package foo; sub main::f {..} }`: perl defines a named sub at compile time, also inside a bare block. A sub of
   a top level bare block that uses none of the block's variables is moved in front of the block, so p5_predeclare can
   hoist it; one that closes over a block lexical (`{ my $n; sub count { $n++ } }`) stays. */
/* the variable names ($x @a %h) a statement mentions (outside nested subs too: a closure there shares them) */
static void p5_var_names(PN n, PN *names, int *nn, int max) {
  long i;
  if (n == PN_NIL || !PN_IS_PTR(n) || *nn >= max) return;
  if (PN_IS_TUPLE(n)) { for (i = 0; i < (long)PN_TUPLE_LEN(n); i++) p5_var_names(PN_TUPLE_AT(n, i), names, nn, max); return; }
  if (potion_ptr_type(n) != PN_TSOURCE) return;
  if (PN_PART(n) == AST_MSG && PN_IS_STR(PN_S(n, 0)) && strchr("$@%", PN_STR_PTR(PN_S(n, 0))[0]) && PN_STR_LEN(PN_S(n, 0)) > 1) {
    int k;
    for (k = 0; k < *nn; k++) if (names[k] == PN_S(n, 0)) break;
    if (k == *nn) names[(*nn)++] = PN_S(n, 0);
  }
  for (i = 0; i < P5_KIDS(n); i++) p5_var_names(PN_S(n, i), names, nn, max);
}
static int p5_is_lexsub_def(PN it) {
  PN_SIZE k;
  while (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) >= 1) {
    for (k = 0; p5_lexsub_defs && k < PN_TUPLE_LEN(p5_lexsub_defs); k++) if (PN_TUPLE_AT(p5_lexsub_defs, k) == it) return 1;
    it = PN_TUPLE_AT(PN_S(it, 0), PN_TUPLE_LEN(PN_S(it, 0)) - 1);
  }
  for (k = 0; p5_lexsub_defs && k < PN_TUPLE_LEN(p5_lexsub_defs); k++) if (PN_TUPLE_AT(p5_lexsub_defs, k) == it) return 1;
  return 0;
}
static int p5_is_lexsub_name(PN name) { /* `my sub s2; sub s2 {..}`: the definition of a predeclared lexical sub */
  PN_SIZE k;
  for (k = 0; p5_lexsub_defs && k < PN_TUPLE_LEN(p5_lexsub_defs); k++) {
    PN d = PN_TUPLE_AT(p5_lexsub_defs, k);
    while (PN_IS_PTR(d) && PN_VTYPE(d) == PN_TSOURCE && PN_PART(d) == AST_EXPR && PN_IS_TUPLE(PN_S(d, 0)) && PN_TUPLE_LEN(PN_S(d, 0)) >= 1)
      d = PN_TUPLE_AT(PN_S(d, 0), PN_TUPLE_LEN(PN_S(d, 0)) - 1);
    if (p5_assign_name(d) == name) return 1;
  }
  return 0;
}
/* is NAME mentioned (called) by the statements STS[0..upto) or by the statements of the enclosing levels in PRIOR */
static int p5_mentioned_before(PN prior, PN sts, long upto, PN name) {
  long i;
  int m = 0, a = 0;
  for (i = 0; i < upto && !m; i++) p5_scan(PN_TUPLE_AT(sts, i), name, &m, &a);
  for (i = 0; prior != PN_NIL && i < (long)PN_TUPLE_LEN(prior) && !m; i++) p5_scan(PN_TUPLE_AT(prior, i), name, &m, &a);
  return m;
}
/* a sub of a package (`Pkg::name`, not main's): a method, which a method call or tie reaches without naming it */
static int p5_is_pkg_subname(PN name) {
  return PN_IS_STR(name) && strstr(PN_STR_PTR(name), "::") && strncmp(PN_STR_PTR(name), "main::", 6);
}
static PN p5_lift_block_subs(Potion *P, PN stmts, PN prior) {
  PN out = PN_NIL;
  long i, j, k;
  for (i = 0; i < (long)PN_TUPLE_LEN(stmts); i++) {
    PN st = PN_TUPLE_AT(stmts, i), sts, keep, lift, names[256];
    int nn = 0;
    if (!(PN_IS_PTR(st) && PN_VTYPE(st) == PN_TSOURCE && PN_PART(st) == AST_BLOCK && PN_IS_TUPLE(PN_S(st, 0)))) {
      if (out != PN_NIL) out = PN_PUSH(out, st);
      continue;
    }
    { PN pr = PN_TUP0(); /* the statements before this block, here and on the enclosing levels */
      for (k = 0; k < i; k++) pr = PN_PUSH(pr, PN_TUPLE_AT(stmts, k));
      for (k = 0; prior != PN_NIL && k < (long)PN_TUPLE_LEN(prior); k++) pr = PN_PUSH(pr, PN_TUPLE_AT(prior, k));
      sts = p5_lift_block_subs(P, PN_S(st, 0), pr); } /* { .. { sub f {..} } }: the inner blocks first */
    if (sts != PN_S(st, 0)) { PN_SRC(st)->a[0] = PN_SRC(sts); PN_TOUCH(st); }
    for (j = 0; j < (long)PN_TUPLE_LEN(sts); j++) { /* the variables the other statements of the block mention */
      PN it = PN_TUPLE_AT(sts, j);
      if (!p5_is_subdef(P, it)) p5_var_names(it, names, &nn, 256);
    }
    if (nn >= 256) { if (out != PN_NIL) out = PN_PUSH(out, st); continue; } /* too many to tell */
    keep = PN_TUP0(); lift = PN_TUP0();
    for (j = 0; j < (long)PN_TUPLE_LEN(sts); j++) {
      PN it = PN_TUPLE_AT(sts, j);
      int uses = 0;
      if (p5_is_subdef(P, it)) for (k = 0; k < nn && !uses; k++) uses = p5_proto_mentions(it, names[k]);
      /* only a sub called before its block is defined (what perl's compile time definition changes), or a method */
      if (p5_is_subdef(P, it) && !uses && !p5_is_lexsub_def(it) && !p5_is_lexsub_name(p5_assign_name(it)) && (p5_mentioned_before(prior, stmts, i, p5_assign_name(it)) || p5_is_pkg_subname(p5_assign_name(it)))) lift = PN_PUSH(lift, it);
      else keep = PN_PUSH(keep, it);
    }
    if (!PN_TUPLE_LEN(lift)) { if (out != PN_NIL) out = PN_PUSH(out, st); continue; }
    if (out == PN_NIL) { out = PN_TUP0(); for (k = 0; k < i; k++) out = PN_PUSH(out, PN_TUPLE_AT(stmts, k)); }
    for (k = 0; k < (long)PN_TUPLE_LEN(lift); k++) out = PN_PUSH(out, PN_TUPLE_AT(lift, k));
    PN_SRC(st)->a[0] = PN_SRC(keep); PN_TOUCH(st);
    out = PN_PUSH(out, st);
  }
  if (out == PN_NIL) out = stmts;
  if (prior != PN_NIL && PN_IS_TUPLE(out)) { /* inside a block: a sub called by an earlier statement of the block goes to its front */
    PN names[256], front = PN_TUP0(), back = PN_TUP0();
    int nn = 0, moved = 0;
    for (j = 0; j < (long)PN_TUPLE_LEN(out); j++) if (!p5_is_subdef(P, PN_TUPLE_AT(out, j))) p5_var_names(PN_TUPLE_AT(out, j), names, &nn, 256);
    if (nn >= 256) return out;
    for (j = 0; j < (long)PN_TUPLE_LEN(out); j++) {
      PN it = PN_TUPLE_AT(out, j);
      int uses = 0;
      if (p5_is_subdef(P, it)) for (k = 0; k < nn && !uses; k++) uses = p5_proto_mentions(it, names[k]);
      if (p5_is_subdef(P, it) && !uses && !p5_is_lexsub_def(it) && !p5_is_lexsub_name(p5_assign_name(it)) &&
          (p5_mentioned_before(PN_NIL, out, j, p5_assign_name(it)) || p5_is_pkg_subname(p5_assign_name(it)))) { front = PN_PUSH(front, it); moved = 1; }
      else back = PN_PUSH(back, it);
    }
    if (moved) { for (j = 0; j < (long)PN_TUPLE_LEN(back); j++) front = PN_PUSH(front, PN_TUPLE_AT(back, j)); out = front; }
  }
  return out;
}
static PN p5_predeclare(Potion *P, PN stmts) {
  PN pre = PN_TUP0(), subs = PN_TUP0(), rest = PN_TUP0(), seen = PN_TUP0();
  long i, j, k;
  stmts = p5_hoist_splice(P, stmts);
  if (p5_parse_depth <= 1 && PN_IS_TUPLE(stmts)) stmts = p5_lift_block_subs(P, stmts, PN_NIL);
  if (p5_parse_depth <= 1 && PN_IS_TUPLE(stmts)) stmts = p5_closure_globals(P, stmts);
  /* not for a required file: its subs are spliced into a BEGIN block, and
   * hoisting there breaks compiled (.tc) programs (not root-caused) */
  if (p5_parse_depth > 1 || !PN_IS_TUPLE(stmts)) return stmts;
  int fwd = p5_has_forward_ref(P, stmts), vn = 0;
  PN vnames[256];
  /* without a forward mention too: a sub may be called by name (a tie class, a method, an eval STRING) before its definition;
     then not a sub that uses a variable the file assigns (a fresh `my $x` later would not be its $x) */
  if (!fwd) {
    for (i = 0; i < (long)PN_TUPLE_LEN(stmts) && vn < 256; i++) { /* the variables the file assigns (its lexicals and package variables) */
      PN st = PN_TUPLE_AT(stmts, i), nm;
      if (p5_is_subdef(P, st)) continue;
      if (PN_IS_PTR(st) && PN_VTYPE(st) == PN_TSOURCE && PN_PART(st) == AST_BLOCK) vn = p5_block_names(st, vnames, vn, 256);
      else if (PN_IS_PTR(st) && PN_VTYPE(st) == PN_TSOURCE && PN_PART(st) == AST_EXPR && PN_IS_TUPLE(PN_S(st, 0))) {
        for (k = 0; k < (long)PN_TUPLE_LEN(PN_S(st, 0)) && vn < 256; k++) if ((nm = p5_assign_name(PN_TUPLE_AT(PN_S(st, 0), k))) != PN_NIL) vnames[vn++] = nm;
      } else if ((nm = p5_assign_name(st)) != PN_NIL) vnames[vn++] = nm;
    }
    if (vn >= 256) return stmts;
    { /* only the subs move to the front: no predeclared names (they would make @a / %h nil). A sub that calls a sub
         which stays (it uses a variable) stays too: until no more stay */
      PN front = PN_TUP0(), back = PN_TUP0();
      char stay[4096];
      long n = PN_TUPLE_LEN(stmts), changed = 1;
      if (n > 4096) return stmts;
      for (i = 0; i < n; i++) {
        PN st = PN_TUPLE_AT(stmts, i);
        int uses = 0;
        if (p5_is_subdef(P, st)) for (k = 0; k < vn && !uses; k++) uses = p5_proto_mentions(st, vnames[k]);
        stay[i] = !p5_is_subdef(P, st) || uses;
      }
      while (changed) {
        changed = 0;
        for (i = 0; i < n; i++) {
          if (stay[i]) continue;
          for (j = 0; j < n && !stay[i]; j++)
            if (j != i && stay[j] && p5_is_subdef(P, PN_TUPLE_AT(stmts, j)) && p5_proto_mentions(PN_TUPLE_AT(stmts, i), p5_assign_name(PN_TUPLE_AT(stmts, j))))
              { stay[i] = 1; changed = 1; }
        }
      }
      for (i = 0; i < n; i++) { PN st = PN_TUPLE_AT(stmts, i); if (!stay[i]) front = PN_PUSH(front, st); else back = PN_PUSH(back, st); }
      for (i = 0; i < (long)PN_TUPLE_LEN(back); i++) front = PN_PUSH(front, PN_TUPLE_AT(back, i));
      return front;
    }
  }
  for (i = 0; i < (long)PN_TUPLE_LEN(stmts); i++) {
    PN st = PN_TUPLE_AT(stmts, i), names[64];
    int nn = 0, uses = 0;
    if (!fwd && p5_is_subdef(P, st)) for (k = 0; k < vn && !uses; k++) uses = p5_proto_mentions(st, vnames[k]);
    if (p5_is_subdef(P, st) && !uses) { subs = PN_PUSH(subs, st); }
    else rest = PN_PUSH(rest, st);
    if (PN_IS_PTR(st) && PN_PART(st) == AST_EXPR && PN_IS_TUPLE(PN_S(st, 0))) { /* my ($a,$b) = ... */
      for (k = 0; k < (long)PN_TUPLE_LEN(PN_S(st, 0)) && nn < 64; k++) {
        PN nm = p5_assign_name(PN_TUPLE_AT(PN_S(st, 0), k));
        if (nm != PN_NIL) names[nn++] = nm;
      }
    } else if (PN_IS_PTR(st) && PN_VTYPE(st) == PN_TSOURCE && PN_PART(st) == AST_BLOCK) {
      /* BEGIN { require 'file' }: the file's subs/variables are assigned in (nested) blocks */
      nn = p5_block_names(st, names, nn, 64);
    } else {
      PN nm = p5_assign_name(st);
      if (nm != PN_NIL) names[nn++] = nm;
    }
    for (k = 0; k < nn; k++) {
      for (j = 0; j < (long)PN_TUPLE_LEN(seen); j++)
        if (PN_TUPLE_AT(seen, j) == names[k]) break;
      if (j < (long)PN_TUPLE_LEN(seen)) continue;
      seen = PN_PUSH(seen, names[k]);
      { /* the lobby globals of core/compile.c ($/ $, ..., $^W, *FH, $Pkg::VERSION) are no locals: a nil there
           would wipe their value ($/ = "\n" made every <FH> slurp) */
        const char *nm = PN_STR_PTR(names[k]);
        long nl = PN_STR_LEN(names[k]);
        if ((nl == 2 && nm[0] == '$' && ispunct((unsigned char)nm[1]) && nm[1] != '_') ||
            (nl == 3 && nm[0] == '$' && nm[1] == '^' && nm[2] != 'H') ||
            (nl > 10 && nm[0] == '$' && !strcmp(nm + nl - 9, "::VERSION")) || (nl > 1 && nm[0] == '*'))
          continue;
        if (!strcmp(nm, "@INC") || !strcmp(nm, "%INC") || !strcmp(nm, "%ENV") || !strcmp(nm, "%SIG") || !strcmp(nm, "@ARGV"))
          continue; /* `{ local @INC = .. }`: a lobby global, no local of the main program */
      }
      pre = PN_PUSH(pre, potion_source(P, AST_ASSIGN,
              potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, names[k], PN_NIL, PN_NIL, 1, P->line)), PN_NIL, PN_NIL, 1, P->line),
              potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, 1, P->line), PN_NIL, 1, P->line));
    }
  }
  if (PN_TUPLE_LEN(subs) == 0) return stmts;       /* nothing to hoist */
  for (i = 0; i < (long)PN_TUPLE_LEN(subs); i++) pre = PN_PUSH(pre, PN_TUPLE_AT(subs, i));
  for (i = 0; i < (long)PN_TUPLE_LEN(rest); i++) pre = PN_PUSH(pre, PN_TUPLE_AT(rest, i));
  return pre;
}

/* Natives with optional parameters read garbage for omitted ones, so calls to
 * these builtins are padded with undef up to their full arity. */
static PN p5_unparen(Potion *P, PN e);
static int p5_arrayish(Potion *P, PN item);
/* f((a == b), c): a parenthesized single value is the value (a list, (@a), is spread later). The
 * argument list may itself arrive as one parenthesized list item. */
static PN p5_pat_listlit;
static int p5_is_listlit(Potion *P, PN it) {
  PN caps[PN_AST_CAPS], list;
  if (!p5_pat_listlit) { /* LIST, or EXPR[LIST] */
    list = potion_source(P, AST_LIST, potion_ast_wild(P, -1), potion_ast_wild(P, -1), potion_ast_wild(P, -1), 0, PN_NIL);
    p5_pat_listlit = potion_ast_alt(P, PN_PUSH(PN_PUSH(PN_TUP0(), list),
      potion_source(P, AST_EXPR, PN_TUP(list), PN_NIL, PN_NIL, 0, PN_NIL)));
    potion_gc_root(P, &p5_pat_listlit);
  }
  return potion_ast_match(P, p5_pat_listlit, it, caps, 0);
}
/* the next slot of a prototype: '$' a scalar (also '_'), '@' the list rest ('@', '%'), 'x' another one
 * (\X, \[..], &, *, +), 0 the end */
static int p5_proto_slot(const char **pp) {
  const char *p = *pp;
  int c;
  while (*p == ';') p++;
  if (!*p) { *pp = p; return 0; }
  if (*p == '\\') {
    p++;
    if (*p == '[') { while (*p && *p != ']') p++; if (*p) p++; }
    else if (*p) p++;
    *pp = p;
    return 'x';
  }
  c = *p++;
  *pp = p;
  return c == '@' || c == '%' ? '@' : c == '$' || c == '_' ? '$' : c == '*' ? '*' : 'x';
}
static PN p5_proto_walk(Potion *P, long lineno, PN line, PN items, const char **pp, int *rest) {
  PN out = PN_TUP0();
  PN_SIZE k;
  for (k = 0; k < PN_TUPLE_LEN(items); k++) {
    PN it = PN_TUPLE_AT(items, k);
    int slot;
    if (*rest) { out = PN_PUSH(out, it); continue; }
    slot = p5_proto_slot(pp); /* each item is one slot: is((1, 2), 3) is the comma operator, is(2, 3) */
    if (slot == '@' || slot == 0) { *rest = 1; out = PN_PUSH(out, it); continue; }
    if (slot == '*') { /* a bareword is its name (a sub of that name too, without parentheses): f(FOO) of sub f (*) */
      PN w = it;
      while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1) w = PN_TUPLE_AT(PN_S(w, 0), 0);
      if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_MSG && PN_S(w, 1) == PN_NIL && PN_IS_STR(PN_S(w, 0)) &&
          (isalpha((unsigned char)PN_STR_PTR(PN_S(w, 0))[0]) || PN_STR_PTR(PN_S(w, 0))[0] == '_')) {
        out = PN_PUSH(out, potion_source(P, AST_VALUE, PN_S(w, 0), PN_NIL, PN_NIL, lineno, line));
        continue;
      }
    }
    out = PN_PUSH(out, slot == '$' ? p5_scalar_of(P, lineno, line, it) : it);
  }
  return out;
}
/* f(ARGS) of a sub with a prototype: the arguments of its $ slots are in scalar context
 * (perl's t/test.pl: `sub is ($$@)`, is(@a, 3) compares the count) */
static PN p5_proto_ctx(Potion *P, long lineno, PN line, PN m, PN items) {
  const char *pr;
  int rest = 0;
  if (!PN_IS_TUPLE(items) || !PN_IS_STR(PN_S(m, 0))) return items;
  if (!(pr = p5_proto_of(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0))))) return items;
  return p5_proto_walk(P, lineno, line, items, &pr, &rest);
}
/* the comma lists that end a block ({ ..; a, b }): a sub body's value (p5_listret_last) */
static PN p5_commas;
/* pairs (EXPR, its items): the items give the last item for the scalar value (p5_listret_k) */
static PN p5_comma_note2(Potion *P, PN e, PN items) {
  if (!p5_commas) { p5_commas = PN_TUP0(); potion_gc_root(P, &p5_commas); }
  p5_commas = PN_PUSH(PN_PUSH(p5_commas, e), items);
  return e;
}
static PN p5_comma_items(PN e) {
  PN_SIZE i;
  if (!p5_commas) return PN_NIL;
  for (i = PN_TUPLE_LEN(p5_commas); i >= 2; i -= 2) if (PN_TUPLE_AT(p5_commas, i - 2) == e) return PN_TUPLE_AT(p5_commas, i - 1);
  return PN_NIL;
}
static int p5_is_comma(PN e) { return p5_comma_items(e) != PN_NIL; }
/* &f(..) ignores the prototype: the MSG nodes of those calls */
static PN p5_ampcalls;
static PN p5_amp_note(Potion *P, PN m) {
  if (!p5_ampcalls) { p5_ampcalls = PN_TUP0(); potion_gc_root(P, &p5_ampcalls); }
  p5_ampcalls = PN_PUSH(p5_ampcalls, m);
  return m;
}
static int p5_is_ampcall(PN m) {
  PN_SIZE i;
  if (!p5_ampcalls) return 0;
  for (i = PN_TUPLE_LEN(p5_ampcalls); i > 0; i--) if (PN_TUPLE_AT(p5_ampcalls, i - 1) == m) return 1;
  return 0;
}
static PN p5_extern_callcheck(Potion *P, long lineno, PN line, PN m, PN items);
/* f(1) for `sub f ()` / f(1, 2, 3) for `sub f ($$)`: perl's compile error "Too many arguments for main::f" (here when
   the call runs); arrays among the arguments are not counted */
static PN p5_toomany(Potion *P, long lineno, PN line, PN m, PN items) {
  const char *nm, *pr;
  long nl, max = 0, i;
  char msg[200];
  if (!PN_IS_TUPLE(items) || !PN_IS_STR(PN_S(m, 0))) return PN_NIL;
  { PN ec = p5_extern_callcheck(P, lineno, line, m, items);
    if (ec != PN_NIL) return ec; }
  nm = PN_STR_PTR(PN_S(m, 0)); nl = PN_STR_LEN(PN_S(m, 0));
  if ((pr = p5_proto_of(nm, nl))) {
    for (; *pr; pr++) {
      if (*pr == '@' || *pr == '%') return PN_NIL;
      if (*pr == ';' || *pr == ' ') continue;
      if (*pr == '\\') { pr++; if (*pr == '[') while (*pr && *pr != ']') pr++; }
      max++;
    }
  } else if (!(p5_noargsub(nm, nl) && !(nl == 8 && (!strncmp(nm, "__LINE__", 8) || !strncmp(nm, "__FILE__", 8))))) return PN_NIL;
  for (i = 0; i < (long)PN_TUPLE_LEN(items); i++) if (p5_arrayish(P, PN_TUPLE_AT(items, i))) return PN_NIL;
  if ((long)PN_TUPLE_LEN(items) <= max || p5_is_ampcall(m)) return PN_NIL;
  snprintf(msg, sizeof msg, "Too many arguments for %s%.*s", memchr(nm, ':', nl) ? "" : "main::", (int)nl, nm);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("die"),
           potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, potion_str(P, msg), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_unparen_args(Potion *P, PN items) {
  PN un = PN_TUP0();
  PN_SIZE k, m;
  if (!PN_IS_TUPLE(items)) return items;
  for (k = 0; k < PN_TUPLE_LEN(items); k++) {
    PN it = PN_TUPLE_AT(items, k), lst = it;
    if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) == 1)
      lst = PN_TUPLE_AT(PN_S(it, 0), 0);
    if (PN_IS_PTR(lst) && PN_VTYPE(lst) == PN_TSOURCE && PN_PART(lst) == AST_LIST && PN_S(lst, 0) == PN_NIL) continue; /* () */
    if (PN_IS_PTR(lst) && PN_VTYPE(lst) == PN_TSOURCE && PN_PART(lst) == AST_LIST && PN_IS_TUPLE(PN_S(lst, 0))) {
      /* a literal list (a, b) / (x) / (): its items are the arguments themselves, in list context: f(<FH>) */
      PN inner;
      for (m = 0; m < PN_TUPLE_LEN(PN_S(lst, 0)); m++) p5_listctx(P, PN_TUPLE_AT(PN_S(lst, 0), m));
      inner = p5_unparen_args(P, PN_S(lst, 0));
      if (PN_TUPLE_LEN(PN_S(lst, 0)) == 1 && p5_arrayish(P, PN_TUPLE_AT(PN_S(lst, 0), 0)) && !p5_is_listlit(P, PN_TUPLE_AT(PN_S(lst, 0), 0))) { un = PN_PUSH(un, PN_TUPLE_AT(PN_S(lst, 0), 0)); continue; }
      for (m = 0; m < PN_TUPLE_LEN(inner); m++) un = PN_PUSH(un, PN_TUPLE_AT(inner, m));
      continue;
    }
    un = PN_PUSH(un, p5_listctx(P, it)); /* an argument is in list context: a //g match yields all matches */
  }
  return un;
}
static PN p5_flatten_multi(Potion *P, long lineno, PN line, PN list_ast);
static int p5_is_xsname(const char *name, long len);
/* f(@a, 1) for a sub of ours: the array items are spread, so the call is f.p5callv(flat list) */
static PN p5_alias_wrap(Potion *P, long lineno, PN line, PN items, PN call);
/* the subs a `use Module LIST` imports (the words of LIST): p5import defines them at run time as lobby methods, so a
   spread call (p5callv) needs the sub itself (p5subref), a bare message send of the name would call it without arguments */
static char p5_imported[256][48];
static int p5_imported_n;
static int p5_is_imported(const char *name, long len) {
  int i;
  for (i = 0; i < p5_imported_n; i++) if ((long)strlen(p5_imported[i]) == len && !memcmp(p5_imported[i], name, len)) return 1;
  return 0;
}
/* an overridable builtin (time, sleep, ..) that `use Module qw(NAME)` imported (Time::HiRes): the sub, not the builtin.
   G->begin/G->end are the bounds of the last <..> capture (a predicate sees no yyleng) */
#define p5_imported_kw(G) p5_is_imported((G)->buf + (G)->begin, (G)->end - (G)->begin)
static void p5_note_imports(const char *t, long n) {
  long i = 0;
  while (i < n) {
    long b;
    if (!(isalpha((unsigned char)t[i]) || t[i] == '_') || (i > 0 && (t[i - 1] == ':' || t[i - 1] == '$' || t[i - 1] == '@' || t[i - 1] == '%' || isalnum((unsigned char)t[i - 1])))) { i++; continue; }
    b = i;
    while (i < n && (isalnum((unsigned char)t[i]) || t[i] == '_')) i++;
    if (i - b < 48 && p5_imported_n < 256 && !(i - b == 2 && !memcmp(t + b, "qw", 2)) && !p5_is_imported(t + b, i - b)) {
      memcpy(p5_imported[p5_imported_n], t + b, i - b);
      p5_imported[p5_imported_n++][i - b] = 0;
    }
  }
}
static PN p5_spread_call(Potion *P, long lineno, PN line, PN m, PN items) {
  PN_SIZE k;
  int any = 0;
  PN recv, orig = items;
  if (!PN_IS_TUPLE(items) || !PN_IS_STR(PN_S(m, 0)) || PN_S(m, 1) != PN_NIL) return PN_NIL;
  if (!p5_is_subname(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0))) && !p5_is_presub(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0))) &&
      !p5_is_imported(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0)))) return PN_NIL;
  for (k = 0; k < PN_TUPLE_LEN(items); k++) {
    if (p5_arrayish(P, PN_TUPLE_AT(items, k)) && !p5_is_listlit(P, PN_TUPLE_AT(items, k))) any = 1;
    else if (!any && p5_is_callish(PN_TUPLE_AT(items, k))) any = 2; /* g(f()): f's list result is spread too */
  }
  if (!any && PN_TUPLE_LEN(items) <= 12) return PN_NIL; /* more than P5_NARGS arguments: p5callv packs the rest */
  if (any == 2 && PN_TUPLE_LEN(items) == 1) /* g(f()): the list of f's value, a list result spliced (p5ext) */
    items = PN_TUP(potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, lineno, line)),
              potion_source(P, AST_MSG, PN_STR("p5ext"), potion_source(P, AST_LIST,
                PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
              PN_NIL, PN_NIL, lineno, line));
  recv = p5_is_xsname(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0))) || p5_is_imported(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0))) ||
         strstr(PN_STR_PTR(PN_S(m, 0)), "::") /* an XSUB, an imported or a package sub (Test::More::plan(@plan)): a lobby global, its message would call it */
    ? potion_source(P, AST_MSG, PN_STR("p5subref"), potion_source(P, AST_LIST, PN_PUSH(PN_TUP(p5_str_value(P, PN_STR(""))), p5_str_value(P, PN_S(m, 0))), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)
    : potion_source(P, AST_MSG, PN_S(m, 0), PN_NIL, PN_NIL, lineno, line);
  {
    PN call = PN_PUSH(PN_TUP(recv),
           potion_source(P, AST_MSG, PN_STR("p5callv"),
             potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(PN_TUPLE_LEN(items) == 1 ? PN_TUPLE_AT(items, 0) : p5_flatten_multi(P, lineno, line,
               potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line))), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
             PN_NIL, lineno, line));
    if (p5_alias_n && p5_is_alias(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0)))) { /* f($x, @a) of a sub that writes @_: the arguments written back */
      PN wb = p5_alias_wrap(P, lineno, line, orig, potion_source(P, AST_EXPR, call, PN_NIL, PN_NIL, lineno, line));
      if (wb != PN_NIL) return PN_TUP(wb);
    }
    return call;
  }
}
/* NAME ARG of a sub with the prototype ($), (;$) or (_): a named unary operator, one argument (perl's
 * `is _and "waf", '# '` passes "waf" to _and and three arguments to is) */
static int p5_unarysub(const char *name, long len) {
  const char *pr = p5_proto_of(name, len);
  if (len == 9 && !strncmp(name, "prototype", 9)) return 1; /* the builtin: `prototype \&f, undef` is two items */
  return pr && (!strcmp(pr, "$") || !strcmp(pr, ";$") || !strcmp(pr, "_"));
}
static PN p5_unary_call(Potion *P, long lineno, PN line, PN c, PN e) {
  PN fm = PN_TUPLE_AT(c, 0), la = p5_proto_ctx(P, lineno, line, fm, PN_TUP(e)), sc;
  sc = p5_spread_call(P, lineno, line, fm, p5_unparen_args(P, la));
  if (sc != PN_NIL) return potion_source(P, AST_EXPR, sc, PN_NIL, PN_NIL, lineno, line);
  PN_SRC(fm)->a[1] = PN_SRC(potion_source(P, AST_LIST, p5_pad_args(P, fm, la), PN_NIL, PN_NIL, lineno, line)); PN_TOUCH(fm);
  return potion_source(P, AST_EXPR, c, PN_NIL, PN_NIL, lineno, line);
}
static PN p5_empty_call(Potion *P, long lineno, PN line, PN m) {
  PN tm = p5_toomany(P, lineno, line, m, PN_TUP0());
  if (tm != PN_NIL) return tm;
  if (!p5_macro_call(P, lineno, line, m, PN_NIL)) { PN_SRC(m)->a[1] = PN_SRC(potion_source(P, AST_LIST, p5_pad_args(P, m, PN_NIL), PN_NIL, PN_NIL, lineno, line)); PN_TOUCH(m); }
  return m;
}
static PN p5_pad_args(Potion *P, PN name, PN items) {
  static const struct { const char *n; int max; } pads[] = {
    {"substr", 3}, {"unlink", 6}, {"kill", 7}, {"umask", 1}, {"mkdir", 2}, {"chmod", 7}, {"chown", 8}, {"utime", 8}, {"index", 3}, {"rindex", 3}, {"sprintf", 7}, {"split", 3}, {"localtime", 1}, {"gmtime", 1}, {"mro::get_linear_isa", 2}, {0, 0}
  };
  int i;
  PN nm = PN_S(name, 0);
  if (PN_IS_STR(nm) && PN_STR_LEN(nm) == 5 && !memcmp(PN_STR_PTR(nm), "chdir", 5) && (!PN_IS_TUPLE(items) || !PN_TUPLE_LEN(items)))
    return PN_TUP(potion_source(P, AST_MSG, PN_STR("p5homedir"), PN_NIL, PN_NIL, 0, PN_NIL)); /* chdir(): $ENV{HOME} or $ENV{LOGDIR} */
  if (!PN_IS_STR(nm) || !PN_IS_TUPLE(items)) return items;
  items = p5_unparen_args(P, items);
  if (((PN_STR_LEN(nm) == 3 && !memcmp(PN_STR_PTR(nm), "die", 3)) || (PN_STR_LEN(nm) == 4 && !memcmp(PN_STR_PTR(nm), "warn", 4))) &&
      (PN_TUPLE_LEN(items) > 1 || (PN_TUPLE_LEN(items) == 1 && p5_arrayish(P, PN_TUPLE_AT(items, 0))))) {
    /* die LIST / warn LIST / die @_: the items are joined into the one message */
    PN lst = potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, 0, PN_NIL);
    return PN_TUP(potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(PN_TUPLE_LEN(items) == 1 ? PN_TUPLE_AT(items, 0) : p5_flatten_multi(P, 0, PN_NIL, lst)),
             potion_source(P, AST_MSG, PN_STR("p5joins"), potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, PN_STR(""), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL), PN_NIL, 0, PN_NIL)),
             PN_NIL, PN_NIL, 0, PN_NIL));
  }
  if (PN_STR_LEN(nm) == 7 && !memcmp(PN_STR_PTR(nm), "sprintf", 7) && PN_TUPLE_LEN(items) >= 1) {
    /* sprintf FMT, LIST: the arguments after the format are one tuple, spread by the native (it knows their number:
       a missing argument warns, an array reference argument is no list) */
    long k;
    if (PN_TUPLE_LEN(items) == 1) items = PN_PUSH(PN_TUP(PN_TUPLE_AT(items, 0)), potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, 0, PN_NIL));
    else {
      PN rest = PN_TUP0();
      int arr1;
      for (k = 1; k < (long)PN_TUPLE_LEN(items); k++) rest = PN_PUSH(rest, PN_TUPLE_AT(items, k));
      arr1 = PN_TUPLE_LEN(rest) == 1 && p5_arrayish(P, PN_TUPLE_AT(rest, 0)) && !p5_is_listlit(P, PN_TUPLE_AT(rest, 0)); /* sprintf FMT, @a */
      items = PN_PUSH(PN_TUP(PN_TUPLE_AT(items, 0)), potion_source(P, AST_EXPR, PN_TUP(arr1 ? PN_TUPLE_AT(rest, 0) : p5_flatten_multi(P, 0, PN_NIL, potion_source(P, AST_LIST, rest, PN_NIL, PN_NIL, 0, PN_NIL))), PN_NIL, PN_NIL, 0, PN_NIL));
    }
  }
  if (((PN_STR_LEN(nm) == 4 && !memcmp(PN_STR_PTR(nm), "stat", 4)) || (PN_STR_LEN(nm) == 5 && !memcmp(PN_STR_PTR(nm), "lstat", 5))) && PN_TUPLE_LEN(items) == 1) {
    /* stat(FH): a bareword is the file handle *FH (a string "FH" stays a file name) */
    PN it = PN_TUPLE_AT(items, 0);
    while (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) == 1) it = PN_TUPLE_AT(PN_S(it, 0), 0);
    if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_MSG && PN_S(it, 1) == PN_NIL && PN_IS_STR(PN_S(it, 0)) &&
        PN_STR_LEN(PN_S(it, 0)) > 0 && isupper((unsigned char)PN_STR_PTR(PN_S(it, 0))[0]) && !p5_is_subname(PN_STR_PTR(PN_S(it, 0)), PN_STR_LEN(PN_S(it, 0))))
      items = PN_TUP(potion_source(P, AST_MSG, PN_STRCAT("*", PN_STR_PTR(PN_S(it, 0))), PN_NIL, PN_NIL, 0, PN_NIL));
    else if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_MSG && PN_S(it, 1) == PN_NIL && PN_IS_STR(PN_S(it, 0)) &&
             PN_STR_LEN(PN_S(it, 0)) == 1 && PN_STR_PTR(PN_S(it, 0))[0] == '_')
      items = PN_TUP(p5_str_value(P, PN_STR("_"))); /* stat _: the file of the last stat */
  }
  if (PN_STR_LEN(nm) == 5 && !memcmp(PN_STR_PTR(nm), "bless", 5) && PN_TUPLE_LEN(items) == 2) { /* bless REF, Foo: the class name */
    PN c = p5_bareword_class(P, 0, PN_NIL, PN_TUPLE_AT(items, 1));
    if (c != PN_TUPLE_AT(items, 1)) items = PN_PUSH(PN_TUP(PN_TUPLE_AT(items, 0)), c);
  }
  if (PN_STR_LEN(nm) == 5 && !memcmp(PN_STR_PTR(nm), "bless", 5) && PN_TUPLE_LEN(items) == 1 && !p5_arrayish(P, PN_TUPLE_AT(items, 0)))
    /* bless REF: the package of the code (where it is compiled, not where it runs) */
    items = PN_PUSH(items, potion_source(P, AST_VALUE, potion_str(P, p5_pkg[0] ? p5_pkg : "main"), PN_NIL, PN_NIL, 0, PN_NIL));
  for (i = 0; pads[i].n; i++)
    if (strlen(pads[i].n) == PN_STR_LEN(nm) && !memcmp(pads[i].n, PN_STR_PTR(nm), PN_STR_LEN(nm))) {
      while ((int)PN_TUPLE_LEN(items) < pads[i].max)
        items = PN_PUSH(items, potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, 0, PN_NIL));
      break;
    }
  return items;
}

/* 'STMT while COND;' => while (COND) { STMT } (checked before each run, even
 * for do-blocks, unlike Perl). */
/* is E a readline: EXPR[.., MSG p5readline | p5argvread] (<FH>, <$fh>, <>) */
static int p5_is_readline(PN e) {
  PN in, last;
  if (!(PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_EXPR && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) >= 1)) return 0;
  in = PN_S(e, 0);
  last = PN_TUPLE_AT(in, PN_TUPLE_LEN(in) - 1);
  return PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) &&
         (!strcmp(PN_STR_PTR(PN_S(last, 0)), "p5readline") || !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5argvread"));
}
static PN p5_cond(Potion *P, long lineno, PN line, PN e);
static PN p5_while_mod(Potion *P, long lineno, PN line, PN cond, PN stmt) {
  PN condlist, ca = cond;
  while (PN_IS_PTR(ca) && PN_VTYPE(ca) == PN_TSOURCE && PN_PART(ca) == AST_EXPR && PN_IS_TUPLE(PN_S(ca, 0)) && PN_TUPLE_LEN(PN_S(ca, 0)) == 1)
    ca = PN_TUPLE_AT(PN_S(ca, 0), 0);
  if (p5_is_readline(cond)) /* STMT while <FH>: while (defined($_ = <FH>)) */
    cond = potion_source(P, AST_NEQ, potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, PN_STR("$_"), PN_NIL, PN_NIL, lineno, line), cond, PN_NIL, lineno, line),
                         potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  else if (PN_IS_PTR(ca) && PN_VTYPE(ca) == PN_TSOURCE && PN_PART(ca) == AST_ASSIGN && PN_IS_PTR(PN_S(ca, 0)) && PN_VTYPE(PN_S(ca, 0)) == PN_TSOURCE &&
           PN_PART(PN_S(ca, 0)) == AST_MSG) /* STMT while $f = glob(..): as while (COND) */
    cond = p5_cond(P, lineno, line, ca);
  condlist = potion_source(P, AST_LIST, PN_TUP(cond), PN_NIL, PN_NIL, lineno, line);
  PN body = potion_source(P, AST_BLOCK, PN_TUP(stmt), PN_NIL, PN_NIL, lineno, line);
  PN whilemsg = potion_source(P, AST_MSG, PN_while, condlist, body, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(whilemsg), PN_NIL, PN_NIL, lineno, line);
}

/* 'do BLOCK while COND;' => do BLOCK; while (COND) BLOCK  (body runs once first) */
static PN p5_do_while(Potion *P, long lineno, PN line, PN body, PN cond) {
  PN once = potion_source(P, AST_EXPR,
      PN_TUP(potion_source(P, AST_MSG, PN_STR("p5do"), PN_NIL, body, lineno, line)),
      PN_NIL, PN_NIL, lineno, line);
  PN condlist = potion_source(P, AST_LIST, PN_TUP(cond), PN_NIL, PN_NIL, lineno, line);
  PN whilemsg = potion_source(P, AST_MSG, PN_while, condlist, body, lineno, line);
  PN loop = potion_source(P, AST_EXPR, PN_TUP(whilemsg), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_BLOCK, PN_PUSH(PN_TUP(once), loop), PN_NIL, PN_NIL, lineno, line);
}

/* the test.pl calls that leave a SKIP: block: skip(..) and skip_without_dynamic_extension(..) */
static int p5_is_skip(const char *s) { return !strcmp(s, "skip") || !strcmp(s, "skip_without_dynamic_extension"); }
/* C-style 'for (INIT; COND; STEP) BLOCK' => { INIT; while (COND) { BLOCK; STEP } }.
 * Known limit: 'next' jumps to the loop test and skips STEP. */
/* a bare block is a loop that runs once for last / next: with one of them inside it becomes
 * `$once = 1; while ($once) { $once = 0; BODY }` */
static void p5_loopctl_seen(Potion *P, PN node, void *ud) {
  if (PN_PART(node) == AST_MSG && PN_IS_STR(PN_S(node, 0)) && (PN_S(node, 0) == PN_break || PN_S(node, 0) == PN_continue || PN_S(node, 0) == PN_redo)) *(int *)ud = 1;
  /* a skip(..) call may leave a SKIP: block (p5_skip_walk adds the `last SKIP`), so the block needs the loop */
  if (PN_PART(node) == AST_MSG && PN_IS_STR(PN_S(node, 0)) && PN_S(node, 1) != PN_NIL && p5_is_skip(PN_STR_PTR(PN_S(node, 0)))) *(int *)ud = 1;
}
static PN p5_bare_block(Potion *P, long lineno, PN line, PN b) {
  static int ctr = 0;
  int seen = 0;
  char nb[40];
  int nn;
  PN once, one, zero, assign0, whilemsg;
  potion_ast_walk(P, b, PN_AST_NOPROTO, p5_loopctl_seen, &seen);
  if (!seen) return b;
  nn = snprintf(nb, sizeof nb, "$__bb_%d", ctr++);
  once = potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line);
  one = potion_source(P, AST_VALUE, PN_NUM(1), PN_NIL, PN_NIL, lineno, line);
  zero = potion_source(P, AST_VALUE, PN_ZERO, PN_NIL, PN_NIL, lineno, line);
  assign0 = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, once, zero, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  b = p5_block_cat(P, lineno, line, potion_source(P, AST_BLOCK, PN_TUP(assign0), PN_NIL, PN_NIL, lineno, line), b);
  whilemsg = potion_source(P, AST_MSG, PN_while, potion_source(P, AST_LIST, PN_TUP(once), PN_NIL, PN_NIL, lineno, line), b, lineno, line);
  return potion_source(P, AST_BLOCK, PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, once, one, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)),
                                            potion_source(P, AST_EXPR, PN_TUP(whilemsg), PN_NIL, PN_NIL, lineno, line)),
                       PN_NIL, PN_NIL, lineno, line);
}
/* the statements of block B followed by those of block C, as one block */
static PN p5_block_cat(Potion *P, long lineno, PN line, PN b, PN c) {
  PN st = PN_TUP0();
  if (PN_IS_TUPLE(PN_S(b, 0))) PN_TUPLE_EACH(PN_S(b, 0), i, v, { st = PN_PUSH(st, v); });
  if (PN_IS_TUPLE(PN_S(c, 0))) PN_TUPLE_EACH(PN_S(c, 0), i, v, { st = PN_PUSH(st, v); });
  return potion_source(P, AST_BLOCK, st, PN_NIL, PN_NIL, lineno, line);
}
static PN p5_cfor(Potion *P, long lineno, PN line, PN init, PN cond, PN step, PN body);
/* while (COND) BODY continue CONT: CONT runs at the loop test (it also runs after `next`) */
static PN p5_while_cont(Potion *P, long lineno, PN line, PN cl, PN body, PN cont, int until) {
  PN cond = PN_IS_TUPLE(PN_S(cl, 0)) && PN_TUPLE_LEN(PN_S(cl, 0)) ? PN_TUPLE_AT(PN_S(cl, 0), 0) : PN_NIL;
  PN step = cont; /* inline: a `return` in the continue block leaves the sub */
  cond = p5_cond(P, lineno, line, cond);
  if (until) cond = potion_source(P, AST_NOT, cond, PN_NIL, PN_NIL, lineno, line);
  return p5_cfor(P, lineno, line, PN_NIL, cond, step, body);
}
/* { BODY } continue { CB }: `$once = 1; while ($once) { $once = 0; BODY } continue { CB }` */
static PN p5_bare_cont(Potion *P, long lineno, PN line, PN b, PN cb) {
  static int ctr = 0;
  char nb[40];
  int nn = snprintf(nb, sizeof nb, "$__bc_%d", ctr++);
  PN once = potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line);
  PN one = potion_source(P, AST_VALUE, PN_NUM(1), PN_NIL, PN_NIL, lineno, line);
  PN zero = potion_source(P, AST_VALUE, PN_ZERO, PN_NIL, PN_NIL, lineno, line);
  PN assign1 = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, once, one, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  PN assign0 = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, once, zero, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  PN cl = potion_source(P, AST_LIST, PN_TUP(once), PN_NIL, PN_NIL, lineno, line);
  PN body = p5_block_cat(P, lineno, line, potion_source(P, AST_BLOCK, PN_TUP(assign0), PN_NIL, PN_NIL, lineno, line), b);
  PN loop = p5_while_cont(P, lineno, line, cl, body, cb, 0);
  return potion_source(P, AST_BLOCK, PN_PUSH(PN_TUP(assign1), loop), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_cfor(Potion *P, long lineno, PN line, PN init, PN cond, PN step, PN body) {
  static int ctr = 0;
  PN stmts = PN_TUP0(), newstmts = PN_TUP0();
  if (cond == PN_NIL)
    cond = potion_source(P, AST_VALUE, PN_NUM(1), PN_NIL, PN_NIL, lineno, line);
  if (PN_IS_TUPLE(PN_S(body, 0)))
    PN_TUPLE_EACH(PN_S(body, 0), i, v, { newstmts = PN_PUSH(newstmts, v); });
#define P5_V(part, a1) potion_source(P, part, a1, PN_NIL, PN_NIL, lineno, line)
  if (step != PN_NIL) {
    /* 'next' jumps to the loop test, so the step runs at the test, not at the end of the body:
     * while ((first ? first = 0 : step) || 1 and cond) */
    char nb[40];
    int nn = snprintf(nb, sizeof nb, "$__cf_%d", ctr++);
    PN first = potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line);
    PN one = P5_V(AST_VALUE, PN_NUM(1));
    PN setfirst = P5_V(AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, first, P5_V(AST_VALUE, PN_ZERO), PN_NIL, lineno, line)));
    PN choose = P5_V(AST_EXPR, PN_PUSH(PN_TUP(
                  potion_source(P, AST_MSG, PN_if, first, P5_V(AST_BLOCK, PN_TUP(setfirst)), lineno, line)),
                  potion_source(P, AST_MSG, PN_else, PN_NIL, P5_V(AST_BLOCK, PN_TUP(step)), lineno, line)));
    PN stepped = potion_source(P, AST_OR, choose, one, PN_NIL, lineno, line);
    if (init != PN_NIL) stmts = PN_PUSH(stmts, init);
    stmts = PN_PUSH(stmts, P5_V(AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, first, one, PN_NIL, lineno, line))));
    cond = potion_source(P, AST_AND, stepped, cond, PN_NIL, lineno, line);
    init = PN_NIL;
  }
#undef P5_V
  {
    PN newbody = potion_source(P, AST_BLOCK, newstmts, PN_NIL, PN_NIL, lineno, line);
    PN condlist = potion_source(P, AST_LIST, PN_TUP(cond), PN_NIL, PN_NIL, lineno, line);
    PN whilemsg = potion_source(P, AST_MSG, PN_while, condlist, newbody, lineno, line);
    if (init != PN_NIL) stmts = PN_PUSH(stmts, init);
    stmts = PN_PUSH(stmts, potion_source(P, AST_EXPR, PN_TUP(whilemsg), PN_NIL, PN_NIL, lineno, line));
  }
  return potion_source(P, AST_BLOCK, stmts, PN_NIL, PN_NIL, lineno, line);
}

/* a // b : a if it is defined, else b. A constant or a plain scalar is used twice; anything else (shift, a call, a
 * readline, ...) is evaluated once into a hidden temporary: `shift // 7` must not shift twice. */
static int p5_dor_n;
static PN p5_defor(Potion *P, long lineno, PN line, PN a, PN b) {
  PN nil, cond, thn, els, mif, mel, tmp = PN_NIL, first = a;
  int simple;
  { /* (EXPR) // b, (@a) // b, (1, 2) // b: a list literal is in scalar context (a tuple is always defined) */
    PN l = a;
    while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1) l = PN_TUPLE_AT(PN_S(l, 0), 0);
    if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) >= 1)
      a = p5_scalar_of(P, lineno, line, a);
  }
  if (p5_is_callish(a)) a = p5_want_wrap(P, lineno, line, a); /* f() // 1: scalar context, an empty list result is undef */
  if (PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_VALUE) /* `undef // 2`: a bare constant compares wrongly */
    a = potion_source(P, AST_EXPR, PN_TUP(a), PN_NIL, PN_NIL, lineno, line);
  simple = PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE &&
           (PN_PART(a) == AST_EXPR || (PN_PART(a) == AST_MSG && PN_IS_STR(PN_S(a, 0)) && PN_STR_PTR(PN_S(a, 0))[0] == '$' && PN_S(a, 1) == PN_NIL));
  if (PN_PART(a) == AST_EXPR && PN_IS_TUPLE(PN_S(a, 0)) && PN_TUPLE_LEN(PN_S(a, 0)) == 1) { /* EXPR[ VALUE ] from the constant case */
    PN in = PN_TUPLE_AT(PN_S(a, 0), 0);
    simple = PN_IS_PTR(in) && PN_VTYPE(in) == PN_TSOURCE && PN_PART(in) == AST_VALUE;
  } else if (PN_PART(a) == AST_EXPR) simple = 0;
  first = a;
  if (!simple) {
    char nm[32];
    snprintf(nm, sizeof nm, "$__dor%d", ++p5_dor_n);
    tmp = potion_source(P, AST_MSG, PN_STRN(nm, strlen(nm)), PN_NIL, PN_NIL, lineno, line);
    first = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, tmp, a, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  }
  nil = potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
  cond = potion_source(P, AST_NEQ, first, nil, PN_NIL, lineno, line);
  thn = potion_source(P, AST_BLOCK, PN_TUP(potion_source(P, AST_EXPR,
          PN_TUPIF(tmp != PN_NIL ? tmp : a), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  els = potion_source(P, AST_BLOCK, PN_TUP(potion_source(P, AST_EXPR,
          PN_TUPIF(b), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  mif = potion_source(P, AST_MSG, PN_if, cond, thn, lineno, line);
  mel = potion_source(P, AST_MSG, PN_else, PN_NIL, els, lineno, line);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(mif), mel), PN_NIL, PN_NIL, lineno, line);
}

/* the line from which __SUB__ is a keyword: after `use feature 'current_sub'` or `use v5.16` (not scoped);
 * CORE::__SUB__ always is one */
static long p5_cursub_feature(const char *src) {
  const char *p;
  long ln = 1;
  for (p = src; *p; p++) {
    if (*p == '\n') ln++;
    else if (*p == 'c' && !strncmp(p, "current_sub", 11)) return ln;
    else if (*p == 'u' && !strncmp(p, "use v5.", 7) && atoi(p + 7) >= 15) return ln;
    else if (*p == 'u' && !strncmp(p, "use 5.0", 7) && atoi(p + 6) >= 15) return ln;
  }
  return 0x7fffffff;
}
/* replace the __SUB__ placeholders (the message p5cursub) of a sub body by NAME(ARGS); the anonymous subs
 * inside were built before (greg runs the actions inner first), so their placeholders are gone already */
static int p5_cursub_fill(Potion *P, PN node, PN ph, PN name, PN args) {
  long i; int n = 0;
  if (!PN_IS_PTR(node)) return 0;
  if (PN_IS_TUPLE(node)) {
    for (i = 0; i < (long)PN_TUPLE_LEN(node); i++) n += p5_cursub_fill(P, PN_TUPLE_AT(node, i), ph, name, args);
  } else if (PN_VTYPE(node) == PN_TSOURCE) {
    if (PN_PART(node) == AST_MSG && PN_S(node, 0) == ph) {
      PN_SRC(node)->a[0] = (struct PNSource *)name; PN_TOUCH(node);
      PN_SRC(node)->a[1] = args == PN_NIL ? NULL : PN_SRC(args); PN_TOUCH(node);
      return 1;
    }
    for (i = 0; i < P5_KIDS(node); i++) n += p5_cursub_fill(P, PN_S(node, i), ph, name, args);
  }
  return n;
}
/* sub NAME {..}: __SUB__ is p5subcode(PKG, NAME) */
static PN p5_cursub_named(Potion *P, long lineno, PN line, PN body) {
  PN args = potion_source(P, AST_LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))),
              p5_str_value(P, potion_str(P, p5_cursub))), PN_NIL, PN_NIL, lineno, line);
  p5_cursub_fill(P, body, PN_STR("p5cursub"), PN_STR("p5subcode"), args);
  return body;
}
/* sub {..} using __SUB__: do { $__curN = undef; $__curN = sub {..} } (the first assignment makes a fresh
 * variable per evaluation, the closure captures it) */
static int p5_cursub_n;
static PN p5_cursub_anon(Potion *P, long lineno, PN line, PN proto) {
  char nm[32];
  PN var, blk;
  snprintf(nm, sizeof nm, "$__cur%d", ++p5_cursub_n);
  var = PN_STRN(nm, strlen(nm));
  if (!p5_cursub_fill(P, proto, PN_STR("p5cursub"), var, PN_NIL)) return proto;
  blk = potion_source(P, AST_BLOCK, PN_PUSH(PN_TUP(
          potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, var, PN_NIL, PN_NIL, lineno, line),
            potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)),
          potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, var, PN_NIL, PN_NIL, lineno, line),
            proto, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5do"), PN_NIL, blk, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}

/* the v-string v5.10.1 / 5.10.1: the characters with these code points (UTF-8) */
static PN p5_vstring(Potion *P, const char *s, long len) {
  char out[512];
  long o = 0;
  const char *e = s + len;
  if (*s == 'v') s++;
  while (s < e && o < (long)sizeof out - 5) {
    unsigned long c = 0;
    for (; s < e && ((*s >= '0' && *s <= '9') || *s == '_'); s++) if (*s != '_') c = c * 10 + (unsigned long)(*s - '0');
    if (c < 0x80) out[o++] = (char)c;
    else if (c < 0x800) { out[o++] = (char)(0xc0 | (c >> 6)); out[o++] = (char)(0x80 | (c & 0x3f)); }
    else if (c < 0x10000) { out[o++] = (char)(0xe0 | (c >> 12)); out[o++] = (char)(0x80 | ((c >> 6) & 0x3f)); out[o++] = (char)(0x80 | (c & 0x3f)); }
    else { out[o++] = (char)(0xf0 | ((c >> 18) & 7)); out[o++] = (char)(0x80 | ((c >> 12) & 0x3f)); out[o++] = (char)(0x80 | ((c >> 6) & 0x3f)); out[o++] = (char)(0x80 | (c & 0x3f)); }
    if (s < e && *s == '.') s++; else break;
  }
  return potion_str2(P, out, o);
}
PN p2_parse(Potion *, PN, char *);

/* 'require "file";' is expanded at parse time: the file is parsed and its
 * statements are spliced in as a block. (p2 has no run-time require yet, so
 * the file is found relative to the cwd, then in the -I directories.) */
static int p5_require_seen;
static PN p5_use_module(Potion *P, long lineno, PN line, PN name, const char *lt, long ll, int import);
static PN p5_require(Potion *P, long lineno, PN line, const char *name, long len) {
  char buf[512], *path, *src;
  FILE *fp;
  long sz;
  PN code, stmts;
  if (len <= 0 || len >= (long)sizeof(buf)) return PN_TUP0();
  memcpy(buf, name, len);
  buf[len] = 0;
  if (len > 3 && !strcmp(buf + len - 3, ".pm") && buf[0] != '/' && buf[0] != '.' && !strchr(buf, '\\')) {
    /* require "Foo/Bar.pm" is require Foo::Bar: p2's native pragmas and own modules first (Carp.pm requires overloading.pm) */
    char mod[512], *d = mod;
    const char *s;
    for (s = buf; s < buf + len - 3; s++) { if (*s == '/') { *d++ = ':'; *d++ = ':'; } else *d++ = *s; }
    *d = 0;
    return p5_use_module(P, lineno, line, potion_str(P, mod), "", 0, 0);
  }
  path = potion_find_require(P, buf);
  if (!path) /* not there yet (written by the program) or missing: required at run time, which dies like perl */
    return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5requirestatic"),
             potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, potion_str(P, buf), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
             PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  fp = fopen(path, "rb");
  if (!fp) { free(path); return PN_TUP0(); }
  fseek(fp, 0, SEEK_END); sz = ftell(fp); fseek(fp, 0, SEEK_SET);
  src = malloc(sz + 1);
  if (!src || fread(src, 1, sz, fp) != (size_t)sz) {
    fclose(fp); free(src); free(path); return PN_TUP0();
  }
  fclose(fp);
  code = p2_parse(P, potion_str2(P, src, sz), path);
  free(src); free(path);
  stmts = (code && PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE)
    ? PN_S(code, 0) : PN_NIL;
  p5_require_seen++;
  return potion_source(P, AST_BLOCK, stmts, PN_NIL, PN_NIL, lineno, line);
}

/* A BEGIN block that requires a file is not evaluated at parse time (the
 * definitions would be lost in the throwaway eval scope): it stays in the
 * program and runs in order. begin-mark / the BEGIN action bracket the block
 * and compare the number of requires seen (the thunks run in source order). */
static int p5_begin_marks[16];
static void p5_begin_start(void) {
  if (p5_begin_depth == 0) p5_bg_myn = 0;
  if (p5_begin_depth < 16) p5_begin_marks[p5_begin_depth] = p5_require_seen;
  p5_begin_depth++;
}
static int p5_begin_end(void) {
  p5_begin_depth--;
  return p5_begin_depth >= 0 && p5_begin_depth < 16 &&
         p5_require_seen != p5_begin_marks[p5_begin_depth];
}
/* `my $x; BEGIN { $x = .. }`: the block runs at parse time as its own program, without the locals of the file. The
 * visible lexicals it mentions become the globals $REPL::__bg_x (core/compile.c stores $REPL:: names with OP_GLOBAL)
 * and the BEGIN's place in the program gets `$x = p5begcopy($x, $REPL::__bg_x)` for each: the BEGIN value, unless
 * the variable has a value already (perl: a `my $x = 5` before the block runs later, at run time, and wins). */
struct p5_bgst { int n; char names[64][64]; char glob[64]; int na; char assigned[64][64]; };
static void p5_bg_asg_cb(Potion *P, PN t, void *ud) { /* the variables a BEGIN block assigns (only those become main globals) */
  struct p5_bgst *bg = ud;
  PN l;
  if (PN_PART(t) != AST_ASSIGN && PN_PART(t) != AST_INC) return;
  l = PN_S(t, 0);
  while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1) l = PN_TUPLE_AT(PN_S(l, 0), 0);
  if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MSG && PN_IS_STR(PN_S(l, 0)) && PN_STR_LEN(PN_S(l, 0)) < 64 && bg->na < 64)
    strcpy(bg->assigned[bg->na++], PN_STR_PTR(PN_S(l, 0)));
}
/* the package variables of main a BEGIN block set (`BEGIN { $::n = 4 }`, perl's globals): the values go to the start of
 * the program (p5_viv_prologue), where a use before the block in the source sees them too */
static PN p5_bg_globs; /* tuple of (name, value ast) */
static int p5_bg_globname(const char *nm) {
  const char *q = nm + 1;
  int lower = 0;
  int i;
  if (!(nm[0] == '$' || nm[0] == '@' || nm[0] == '%') || p5_pkg[0]) return 0;
  for (i = 0; i < p5_bg_myn; i++) if (!strcmp(p5_bg_my[i], nm)) return 0; /* a my of the block itself */
  if (!isalpha((unsigned char)*q)) return 0; /* (also the parser's own $__a0 .. $__cf) */
  if (!strcmp(nm, "$_") || !strcmp(nm, "$a") || !strcmp(nm, "$b")) return 0;
  for (; *q; q++) { if (!(isalnum((unsigned char)*q) || *q == '_')) return 0; if (islower((unsigned char)*q)) lower = 1; }
  return lower; /* ALLCAPS names are perl's special variables (@INC, %ENV, @ARGV, $VERSION ..): lobby globals already */
}
static void p5_bg_cb(Potion *P, PN t, void *ud) {
  struct p5_bgst *bg = ud;
  const char *nm;
  char full[80];
  int i, j;
  if (PN_PART(t) != AST_MSG || !PN_IS_STR(PN_S(t, 0))) return;
  nm = PN_STR_PTR(PN_S(t, 0));
  if (!(nm[0] == '$' || nm[0] == '@' || nm[0] == '%')) return;
  for (i = p5_lex_n - 1; i >= 0 && strcmp(p5_lex_name(i), nm); i--) ;
  if (i < 0) {
    int a;
    if (!p5_bg_globname(nm)) return;
    for (a = 0; a < bg->na && strcmp(bg->assigned[a], nm); a++) ;
    if (a == bg->na) return; /* only read (a -s switch variable, ..): the global itself */
  }
  for (j = 0; j < bg->n && strcmp(bg->names[j], nm); j++) ;
  if (j == bg->n) { if (bg->n >= 64 || strlen(nm) >= 64) return; bg->glob[bg->n] = i < 0; strcpy(bg->names[bg->n++], nm); }
  snprintf(full, sizeof full, "%cREPL::__bg_%s", nm[0], nm + 1);
  PN_SRC(t)->a[0] = PN_SRC(potion_str(P, full)); /* nm is not used after this allocation */
  PN_TOUCH(t);
}
static void p5_top_args(Potion *P, PN t);
/* the line of the last token before the parse position (the white space after it may span lines) */
#define p5_end_line(G) p5_end_line1((G)->buf, (G)->pos, (G)->lineno)
static long p5_end_line1(const char *buf, int pos, long lineno) {
  while (pos > 0 && (buf[pos - 1] == ' ' || buf[pos - 1] == '\t' || buf[pos - 1] == '\n' || buf[pos - 1] == '\r')) {
    if (buf[pos - 1] == '\n') lineno--;
    pos--;
  }
  return lineno;
}
/* a BEGIN block that requires a file stays in the program (p5_begin_end); a later BEGIN block that calls a sub such a
 * file defines (skip_all_without_config of test.pl) does too, at parse time the sub does not exist yet */
static int p5_bg_deferred;
static void p5_bg_unk_cb(Potion *P, PN t, void *ud) {
  const char *nm;
  if (PN_PART(t) != AST_MSG || !PN_IS_STR(PN_S(t, 0)) || PN_S(t, 1) == PN_NIL) return;
  nm = PN_STR_PTR(PN_S(t, 0));
  if (!isalpha((unsigned char)nm[0]) && nm[0] != '_') return;
  if (!p5_is_subname(nm, PN_STR_LEN(PN_S(t, 0)))) return; /* a builtin, a method name */
  if (potion_bind(P, P->lobby, PN_S(t, 0)) != PN_NIL) return; /* defined already */
  *(int *)ud = 1; /* a sub the program defines, not yet at parse time */
}
static int p5_bg_unknown_call(Potion *P, PN b) {
  int unk = 0;
  potion_ast_walk(P, b, PN_AST_NOPROTO, p5_bg_unk_cb, &unk);
  return unk;
}
/* BEGIN { tie $v, 'PKG' } inside package PKG (Math/BigInt.pm): TIESCALAR is a sub of the file, defined only when the program
 * runs: the block stays in the program, whose subs are hoisted in front of it */
static void p5_bg_tie_cb(Potion *P, PN t, void *ud) {
  PN a;
  PN_SIZE i;
  if (!p5_pkg[0] || PN_PART(t) != AST_MSG || !PN_IS_STR(PN_S(t, 0)) || !strstr(PN_STR_PTR(PN_S(t, 0)), "tie")) return;
  a = PN_S(t, 1);
  a = PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_LIST ? PN_S(a, 0) : PN_NIL;
  for (i = 0; PN_IS_TUPLE(a) && i < PN_TUPLE_LEN(a); i++) {
    PN v = PN_TUPLE_AT(a, i);
    while (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_EXPR && PN_IS_TUPLE(PN_S(v, 0)) && PN_TUPLE_LEN(PN_S(v, 0)) == 1) v = PN_TUPLE_AT(PN_S(v, 0), 0);
    if (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_VALUE && PN_IS_STR(PN_S(v, 0)) && !strcmp(PN_STR_PTR(PN_S(v, 0)), p5_pkg)) *(int *)ud = 1;
  }
}
static int p5_bg_own_tie(Potion *P, PN b) {
  int own = 0;
  potion_ast_walk(P, b, PN_AST_NOPROTO, p5_bg_tie_cb, &own);
  return own;
}
/* run BEGIN block B at parse time; the statements for its place in the program */
static int p5_soft_parse, p5_soft_failed; /* (see p5_use_module) */
static int p5_bind_kind; /* the kind of the right side of a =~ of powerb: 1 s///, 2 tr///, 3 m// */
static char *p5_module_fail; /* the error of a BEGIN block of the module being loaded (malloc'ed) */
static PN p5_eval_frame(Potion *P, long lineno, PN line, PN b);
static PN p5_begin_run(Potion *P, long lineno, PN line, PN b) {
  struct p5_bgst bg;
  PN out = PN_TUP0();
  int i;
  bg.n = 0; bg.na = 0;
  p5_top_args(P, b); /* a bare shift in BEGIN is @ARGV */
  potion_ast_walk(P, b, 0, p5_bg_asg_cb, &bg);
  potion_ast_walk(P, b, 0, p5_bg_cb, &bg);
  for (i = 0; i < bg.n; i++) {
    char full[80];
    snprintf(full, sizeof full, "%cREPL::__bg_%s", bg.names[i][0], bg.names[i] + 1);
    potion_define_global(P, potion_str(P, full), bg.names[i][0] == '$' ? PN_NIL : bg.names[i][0] == '@' ? PN_TUP0() : potion_table_empty(P));
  }
  { /* an uncaught die in the block adds "BEGIN failed--compilation aborted at FILE line N." (lib/p5/p5eval.c p5_die) */
    PN prev = potion_send(P->lobby, PN_STR("$P5::BEGIN_AT"));
    char at[300];
    snprintf(at, sizeof at, "%s line %ld", p5_cur_filename ? p5_cur_filename : "-", lineno);
    potion_define_global(P, PN_STR("$P5::BEGIN_AT"), potion_str(P, at));
    if (p5_soft_parse && p5_soft_parse == p5_parse_depth && !p5_module_fail) {
      /* a BEGIN block of a module being loaded (Math/BigInt.pm ties a variable to a sub of the file): its error fails the
         require of the module (p5_use_module), which an eval around the require catches, not the program */
      PN err;
      p2_eval(P, potion_source(P, AST_BLOCK, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5eval"), PN_NIL,
               p5_eval_frame(P, lineno, line, b), lineno, line)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
      err = potion_send(P->lobby, PN_STR("$@"));
      if (PN_IS_STR(err) && PN_STR_LEN(err)) {
        char *m = malloc(PN_STR_LEN(err) + strlen(at) + 64);
        if (!m) potion_allocation_error();
        sprintf(m, "%sBEGIN failed--compilation aborted at %s.\n", PN_STR_PTR(err), at);
        p5_module_fail = m;
      }
    } else if (p5_main_done || p5_evalparse) {
      /* a BEGIN block of an eval STRING, require or do FILE at run time: its error goes on with perl's
         "BEGIN failed--compilation aborted at .." (p5beginfail), the eval around it catches that */
      PN err;
      p2_eval(P, potion_source(P, AST_BLOCK, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5eval"), PN_NIL,
               p5_eval_frame(P, lineno, line, b), lineno, line)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
      err = potion_send(P->lobby, PN_STR("$@"));
      if (PN_TEST(err) && !(PN_IS_STR(err) && !PN_STR_LEN(err))) {
        potion_define_global(P, PN_STR("$P5::BEGIN_AT"), prev);
        potion_send(P->lobby, PN_STR("p5beginfail"), err, potion_str(P, at));
      }
    } else
    p2_eval(P, b);
    potion_define_global(P, PN_STR("$P5::BEGIN_AT"), prev);
  }
  for (i = 0; i < bg.n; i++) {
    char full[80];
    PN k, v, src;
    snprintf(full, sizeof full, "%cREPL::__bg_%s", bg.names[i][0], bg.names[i] + 1);
    k = potion_str(P, full);
    v = potion_send(P->lobby, k);
    /* a scalar value is a constant of the program, so a compiled program (.b, -c) has it too */
    src = bg.names[i][0] == '$' && (v == PN_NIL || PN_IS_INT(v) || PN_IS_STR(v) || PN_IS_DBL(v))
      ? potion_source(P, AST_VALUE, v, PN_NIL, PN_NIL, lineno, line) : potion_source(P, AST_MSG, k, PN_NIL, PN_NIL, lineno, line);
    if (bg.glob[i]) { /* a global: set at the start of the program */
      if (p5_bg_globs == PN_NIL) { potion_gc_root(P, &p5_bg_globs); p5_bg_globs = PN_TUP0(); }
      p5_bg_globs = PN_PUSH(p5_bg_globs, PN_PUSH(PN_PUSH(PN_TUP(potion_str(P, bg.names[i])), src), PN_NUM(p5_parse_depth))); /* the parse it belongs to */
      continue;
    }
    out = PN_PUSH(out, potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, potion_str(P, bg.names[i]), PN_NIL, PN_NIL, lineno, line),
            potion_source(P, AST_MSG, PN_STR("p5begcopy"), potion_source(P, AST_LIST,
              PN_PUSH(PN_TUP(potion_source(P, AST_MSG, potion_str(P, bg.names[i]), PN_NIL, PN_NIL, lineno, line)), src),
              PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line), PN_NIL, lineno, line));
  }
  return out;
}
/* cperl macros (t/comp/macro.t). `macro NAME [:attr] [(sig)] {..}` is run at parse time: the body is
 * compiled and evaluated when the declaration action runs (greg actions run in source order, so
 * before the actions of later calls), the closure is kept in the GC rooted p5_macro_tab and the
 * declaration leaves no code. An operator macro (`macro '+' :infix`) is named ATTR:OP.
 * quasi {..} evaluates to the tuple (BLOCK-ast, unquote-value..); a call site of a macro is
 * replaced IN PLACE (p5_become) by the returned ast, the `unquote` holes of the quasi ast are
 * overwritten in place with the values: no copy of the ast is made, so every expansion works on a fresh copy of the quasi ast (p5_ast_copy). Macro args are passed as their ast. */
static PN p5_sub_proto(Potion *P, long lineno, PN line, PN body);
/* name BLOCK LIST: the call name(sub BLOCK, LIST) */
static PN p5_block_call(Potion *P, long lineno, PN line, PN c, PN b, PN l) {
  PN fm = PN_TUPLE_AT(c, 0), args = PN_TUP(p5_sub_proto(P, lineno, line, b)), sc;
  PN_SIZE i;
  for (i = 0; l != PN_NIL && i < PN_TUPLE_LEN(l); i++) args = PN_PUSH(args, PN_TUPLE_AT(l, i));
  sc = p5_spread_call(P, lineno, line, fm, p5_unparen_args(P, args));
  if (sc != PN_NIL) return potion_source(P, AST_EXPR, sc, PN_NIL, PN_NIL, lineno, line);
  PN_SRC(fm)->a[1] = PN_SRC(potion_source(P, AST_LIST, p5_pad_args(P, fm, args), PN_NIL, PN_NIL, lineno, line)); PN_TOUCH(fm);
  return potion_source(P, AST_EXPR, c, PN_NIL, PN_NIL, lineno, line);
}
static char p5_macros[64][32];
static int p5_macros_n;
static PN p5_macro_tab;
static int p5_macro_idx(const char *name) {
  int i;
  for (i = 0; i < p5_macros_n; i++) if (!strcmp(p5_macros[i], name)) return i;
  return -1;
}
static int p5_is_src(PN n) { return PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE; }
static PN p5_pat_unq;
static int p5_is_unq(Potion *P, PN n) {
  PN caps[PN_AST_CAPS];
  if (!p5_pat_unq) {
    p5_pat_unq = potion_source(P, AST_MSG, PN_STR("p5unquote"), potion_ast_wild(P, -1), potion_ast_wild(P, -1), 0, PN_NIL);
    potion_gc_root(P, &p5_pat_unq);
  }
  return potion_ast_match(P, p5_pat_unq, n, caps, 0);
}
/* overwrite node dst with the contents of node src */
static void p5_become(Potion *P, PN dst, PN src) {
  int k;
  PN_PART(dst) = PN_PART(src);
  for (k = 0; k < 3; k++) PN_SRC(dst)->a[k] = PN_SRC(PN_S(src, k));
  PN_TOUCH(dst);
}
static PN p5_macro_ast(Potion *P, long lineno, PN line, PN v);
/* the unquote holes of the ast N in pre-order: with VALS == NIL their blocks are pushed to *out,
 * else hole i becomes VALS[i]. Constants (VALUE: also nested quasis) and hole blocks are not entered. */
static int p5_quasi_walk(Potion *P, long lineno, PN line, PN n, PN *out, PN vals, int *pos) {
  int cnt = 0, k;
  PN_SIZE i;
  if (PN_IS_TUPLE(n)) {
    for (i = 0; i < PN_TUPLE_LEN(n); i++) cnt += p5_quasi_walk(P, lineno, line, PN_TUPLE_AT(n, i), out, vals, pos);
    return cnt;
  }
  if (!p5_is_src(n) || PN_PART(n) == AST_VALUE) return 0;
  if (p5_is_unq(P, n)) {
    if (vals == PN_NIL) *out = PN_PUSH(*out, PN_S(n, 2));
    else if (*pos < (int)PN_TUPLE_LEN(vals)) p5_become(P, n, p5_macro_ast(P, lineno, line, PN_TUPLE_AT(vals, (*pos)++)));
    return 1;
  }
  for (k = 0; k < P5_KIDS(n); k++) cnt += p5_quasi_walk(P, lineno, line, PN_S(n, k), out, vals, pos);
  return cnt;
}
/* quasi BLOCK => LIST(VALUE(BLOCK), (sub { unquote block })->() ..) */
static PN p5_quasi(Potion *P, long lineno, PN line, PN block) {
  PN holes = PN_TUP0(), items;
  PN_SIZE i;
  int pos = 0;
  p5_quasi_walk(P, lineno, line, block, &holes, PN_NIL, &pos);
  items = PN_TUP(potion_source(P, AST_VALUE, block, PN_NIL, PN_NIL, lineno, line));
  for (i = 0; i < PN_TUPLE_LEN(holes); i++)
    items = PN_PUSH(items, p5_callv_node(P, lineno, line, p5_sub_proto(P, lineno, line, PN_TUPLE_AT(holes, i)),
                      potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line)));
  return potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line);
}
/* a fresh copy of the tree N (nodes and tuples; VALUE nodes and strings are shared): every expansion of a
 * quasi splices its unquote values into its own copy */
static PN p5_ast_copy(Potion *P, PN n) {
  PN_SIZE i;
  if (PN_IS_TUPLE(n)) {
    PN t = PN_TUP0();
    for (i = 0; i < PN_TUPLE_LEN(n); i++) t = PN_PUSH(t, p5_ast_copy(P, PN_TUPLE_AT(n, i)));
    return t;
  }
  if (p5_is_src(n) && PN_PART(n) != AST_VALUE) {
    PN c = potion_source(P, PN_PART(n), PN_NIL, PN_NIL, PN_NIL, ((struct PNSource *)n)->loc.lineno, PN_NIL);
    int k;
    for (k = 0; k < 3; k++) { PN ck = p5_ast_copy(P, PN_S(n, k)); PN_SRC(c)->a[k] = PN_SRC(ck); PN_TOUCH(c); }
    PN_TOUCH(c);
    return c;
  }
  return n;
}
/* the ast for the value V returned by a macro (or an unquote): a quasi tuple is spliced, an ast is
 * used as it is, any other value is a constant */
static PN p5_macro_ast(Potion *P, long lineno, PN line, PN v) {
  if (PN_IS_TUPLE(v) && PN_TUPLE_LEN(v) >= 1 && p5_is_src(PN_TUPLE_AT(v, 0)) && PN_PART(PN_TUPLE_AT(v, 0)) == AST_BLOCK) {
    PN blk = p5_ast_copy(P, PN_TUPLE_AT(v, 0)), vals = PN_TUP0(), stmts;
    PN_SIZE i;
    int pos = 0, holes;
    for (i = 1; i < PN_TUPLE_LEN(v); i++) vals = PN_PUSH(vals, PN_TUPLE_AT(v, i));
    holes = p5_quasi_walk(P, lineno, line, blk, NULL, vals, &pos);
    if (holes != (int)PN_TUPLE_LEN(vals)) potion_fatal("macro: the quasi has a different number of unquotes than values");
    stmts = PN_S(blk, 0);
    if (!PN_IS_TUPLE(stmts) || PN_TUPLE_LEN(stmts) == 0) return potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
    if (PN_TUPLE_LEN(stmts) == 1) return PN_TUPLE_AT(stmts, 0);
    return p5_callv_node(P, lineno, line, p5_sub_proto(P, lineno, line, blk),
                         potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line));
  }
  if (p5_is_src(v)) return v;
  return potion_source(P, AST_VALUE, v, PN_NIL, PN_NIL, lineno, line);
}
/* user operators: `macro '!!' :prefix|:postfix|:infix (..)` and `macro comet :infix (..)`. The grammar must know them
 * while it parses, but a macro is defined by an action after the parse: the source is scanned first. */
static struct { char text[24]; int kind; } p5_mops[32]; /* kind 0 prefix, 1 postfix, 2 infix */
static int p5_mops_n;
static void p5_prescan_macros(const char *src, long n) {
  long i = 0;
  while (i < n) {
    long e = i, k;
    while (e < n && src[e] != '\n') e++;
    k = i;
    while (k < e && (src[k] == ' ' || src[k] == '\t')) k++;
    if (e - k > 6 && !strncmp(src + k, "macro", 5) && (src[k + 5] == ' ' || src[k + 5] == '\t')) {
      long b = k + 5, f, a;
      char text[24];
      int kind = -1, quoted = 0, l;
      while (b < e && (src[b] == ' ' || src[b] == '\t')) b++;
      if (b < e && (src[b] == '\'' || src[b] == '"')) { quoted = 1; b++; f = b; while (f < e && src[f] != src[b - 1]) f++; }
      else { f = b; while (f < e && (isalnum((unsigned char)src[f]) || src[f] == '_')) f++; }
      l = (int)(f - b);
      a = f + quoted;
      while (a < e && src[a] != ':') a++;
      if (l > 0 && l < 24 && a + 1 < e) {
        if (!strncmp(src + a, ":prefix", 7)) kind = 0;
        else if (!strncmp(src + a, ":postfix", 8)) kind = 1;
        else if (!strncmp(src + a, ":infix", 6)) kind = 2;
      }
      if (kind >= 0) {
        int dup = 0, j;
        memcpy(text, src + b, l); text[l] = 0;
        /* the builtin binary operators are handled by p5_opmacro */
        if (kind == 2 && (!strcmp(text, "+") || !strcmp(text, "-") || !strcmp(text, "*") || !strcmp(text, "/") || !strcmp(text, ".") ||
            !strcmp(text, "==") || !strcmp(text, "<") || !strcmp(text, ">") || !strcmp(text, "<=") || !strcmp(text, ">="))) dup = 1;
        for (j = 0; j < p5_mops_n; j++) if (p5_mops[j].kind == kind && !strcmp(p5_mops[j].text, text)) dup = 1;
        if (!dup && p5_mops_n < 32) { strcpy(p5_mops[p5_mops_n].text, text); p5_mops[p5_mops_n++].kind = kind; }
      }
    }
    i = e + 1;
  }
}
/* the expansion of the user operator OP of the macro kinds above applied to ARGS (a tuple of asts) */
static PN p5_mop_call(Potion *P, long lineno, PN line, const char *kind, PN op, PN args) {
  char nm[40];
  PN m;
  snprintf(nm, sizeof nm, "%s:%s", kind, PN_STR_PTR(op));
  if (p5_macro_idx(nm) < 0) snprintf(nm, sizeof nm, "%s", PN_STR_PTR(op));
  m = potion_source(P, AST_MSG, potion_str(P, nm), PN_NIL, PN_NIL, lineno, line);
  if (!p5_macro_call(P, lineno, line, m, args)) potion_fatal("macro operator without a definition");
  return potion_source(P, AST_EXPR, PN_TUP(m), PN_NIL, PN_NIL, lineno, line);
}
/* `a + b` with a user `macro '+' :infix (..)`: the macro gets the asts of both operands (left, right) and
 * the expression is replaced by what it returns */
static PN p5_opmacro(Potion *P, long lineno, PN line, const char *op, PN a, PN b, PN fallback) {
  char nm[40];
  PN m;
  snprintf(nm, sizeof nm, "infix:%s", op);
  if (p5_macro_idx(nm) < 0) return fallback;
  m = potion_source(P, AST_MSG, potion_str(P, nm), PN_NIL, PN_NIL, lineno, line);
  if (!p5_macro_call(P, lineno, line, m, PN_PUSH(PN_TUP(a), b))) return fallback;
  return potion_source(P, AST_EXPR, PN_TUP(m), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_macro_def(Potion *P, long lineno, PN line, PN name, PN attr, PN sig, PN body) {
  PN proto = sig == PN_NIL ? p5_sub_proto(P, lineno, line, body) : potion_source(P, AST_PROTO, sig, body, PN_NIL, lineno, line);
  PN cl;
  if (attr != PN_NIL && !isalpha((unsigned char)PN_STR_PTR(name)[0]) && PN_STR_PTR(name)[0] != '_') {
    char buf[96];
    int len = snprintf(buf, sizeof buf, "%s:%s", PN_STR_PTR(attr), PN_STR_PTR(name));
    name = potion_str2(P, buf, len);
  }
  cl = p2_eval(P, potion_source(P, AST_BLOCK, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(proto), PN_NIL, PN_NIL, lineno, line)),
                                PN_NIL, PN_NIL, lineno, line));
  if (!p5_macro_tab) { p5_macro_tab = PN_TUP0(); potion_gc_root(P, &p5_macro_tab); }
  if (PN_STR_LEN(name) < 32 && p5_macros_n < 64 && p5_macro_idx(PN_STR_PTR(name)) < 0) {
    strcpy(p5_macros[p5_macros_n++], PN_STR_PTR(name));
    p5_macro_tab = PN_PUSH(p5_macro_tab, cl);
  }
  return PN_TUP0();
}
/* call site M (a MSG node) of NAME with the arg asts ARGS (tuple or NIL): if NAME is a macro run it
 * and replace M in place by the expansion; returns 1 if it was a macro */
static int p5_macro_call(Potion *P, long lineno, PN line, PN m, PN args) {
  PN vargs = PN_TUP0(), v, r;
  PN_SIZE i;
  int idx;
  if (!PN_IS_STR(PN_S(m, 0)) || (idx = p5_macro_idx(PN_STR_PTR(PN_S(m, 0)))) < 0) return 0;
  if (PN_IS_TUPLE(args))
    for (i = 0; i < PN_TUPLE_LEN(args); i++)
      vargs = PN_PUSH(vargs, potion_source(P, AST_VALUE, PN_TUPLE_AT(args, i), PN_NIL, PN_NIL, lineno, line));
  v = p2_eval(P, potion_source(P, AST_BLOCK, PN_TUP(
        p5_callv_node(P, lineno, line, potion_source(P, AST_VALUE, PN_TUPLE_AT(p5_macro_tab, idx), PN_NIL, PN_NIL, lineno, line),
                      potion_source(P, AST_LIST, vargs, PN_NIL, PN_NIL, lineno, line))), PN_NIL, PN_NIL, lineno, line));
  r = p5_macro_ast(P, lineno, line, v);
  p5_become(P, m, r);
  return 1;
}

/* END blocks run after the program in reverse order of definition: the blocks are collected
 * (also from required files) and appended to the statements of the main program. A die or an
 * exit skips them. */
/* an identifier: the unicode identifier checks (the old ' package separator is gone) */
static PN p5_idname(Potion *P, const char *file, long line, const char *t, int n) {
  return p5_uni_warn_at(P, file, line, t, n);
}
static PN p5_end_blocks, p5_check_blocks, p5_init_blocks;
static int p5_end_rooted, p5_phase_used;
static void p5_end_root(Potion *P) {
  if (p5_end_rooted) return;
  /* root the variables before allocating: the second PN_TUP0() may collect the first one */
  p5_end_blocks = p5_check_blocks = p5_init_blocks = PN_NIL;
  potion_gc_root(P, &p5_end_blocks); potion_gc_root(P, &p5_check_blocks); potion_gc_root(P, &p5_init_blocks);
  p5_end_rooted = 1;
  p5_end_blocks = PN_TUP0(); p5_check_blocks = PN_TUP0(); p5_init_blocks = PN_TUP0();
}
static void p5_end_add(Potion *P, PN block) { p5_end_root(P); p5_end_blocks = PN_PUSH(p5_end_blocks, block); }
/* CHECK blocks run in reverse order before the main program, INIT blocks in order */
static void p5_check_add(Potion *P, PN block) { p5_end_root(P); p5_check_blocks = PN_PUSH(p5_check_blocks, block); }
static void p5_init_add(Potion *P, PN block) { p5_end_root(P); p5_init_blocks = PN_PUSH(p5_init_blocks, block); }
/* ${^GLOBAL_PHASE} = 'NAME' */
static PN p5_phase_set(Potion *P, const char *name) {
  return potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, PN_STR("$^GLOBAL_PHASE"), PN_NIL, PN_NIL, 0, PN_NIL),
                       potion_source(P, AST_VALUE, PN_STR(name), PN_NIL, PN_NIL, 0, PN_NIL), PN_NIL, 0, PN_NIL);
}
static int p5_main_done; /* the main program is parsed: a later parse of depth 1 is an eval STRING / do FILE at run time */
static PN p5_end_append_all(Potion *P, PN stmts);
static PN p5_end_append(Potion *P, PN stmts) {
  PN_SIZE i;
  PN out;
  int runtime = p5_main_done;
  if (p5_parse_depth <= 1) p5_main_done = 1;
  if (p5_parse_depth > 1) return stmts;
  if (PN_EXEC_MODE(P) == EXEC_CHECK && !runtime) { p5_end_root(P); return p5_end_append_all(P, stmts); } /* perl -c */
  if (!p5_end_rooted) return stmts;
  if (PN_TUPLE_LEN(p5_end_blocks) == 0 && PN_TUPLE_LEN(p5_check_blocks) == 0 && PN_TUPLE_LEN(p5_init_blocks) == 0 && !p5_phase_used) return stmts;
  if (runtime && PN_IS_TUPLE(stmts) && PN_TUPLE_LEN(stmts) > 0) { /* the value of a do FILE / eval STRING is its last statement: the blocks go before it */
    PN last = PN_TUPLE_AT(stmts, PN_TUPLE_LEN(stmts) - 1), rest = PN_TUP0();
    for (i = 0; i + 1 < PN_TUPLE_LEN(stmts); i++) rest = PN_PUSH(rest, PN_TUPLE_AT(stmts, i));
    out = p5_end_append_all(P, rest);
    return PN_PUSH(out, last);
  }
  return p5_end_append_all(P, stmts);
}
static PN p5_end_append_all(Potion *P, PN stmts) {
  PN_SIZE i, n;
  PN out;
  out = PN_TUP0();
  if (p5_phase_used) out = PN_PUSH(out, p5_phase_set(P, "CHECK"));
  n = PN_TUPLE_LEN(p5_check_blocks);
  for (i = n; i > 0; i--) out = PN_PUSH(out, PN_TUPLE_AT(p5_check_blocks, i - 1));
  if (PN_EXEC_MODE(P) == EXEC_CHECK) { /* perl -c: only the CHECK blocks run (front/p2.c) */
    p5_end_blocks = PN_TUP0(); p5_check_blocks = PN_TUP0(); p5_init_blocks = PN_TUP0();
    p5_phase_used = 0;
    return out;
  }
  if (p5_phase_used) out = PN_PUSH(out, p5_phase_set(P, "INIT"));
  n = PN_TUPLE_LEN(p5_init_blocks);
  for (i = 0; i < n; i++) out = PN_PUSH(out, PN_TUPLE_AT(p5_init_blocks, i));
  if (p5_phase_used) out = PN_PUSH(out, p5_phase_set(P, "RUN"));
  if (PN_IS_TUPLE(stmts)) for (i = 0; i < PN_TUPLE_LEN(stmts); i++) out = PN_PUSH(out, PN_TUPLE_AT(stmts, i));
  if (p5_phase_used) out = PN_PUSH(out, p5_phase_set(P, "END"));
  n = PN_TUPLE_LEN(p5_end_blocks);
  for (i = n; i > 0; i--) out = PN_PUSH(out, PN_TUPLE_AT(p5_end_blocks, i - 1));
  if (n) /* END { $? = 3 }: the exit status */
    out = PN_PUSH(out, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5endstatus"),
            potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL),
            PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL));
  p5_end_blocks = PN_TUP0(); p5_check_blocks = PN_TUP0(); p5_init_blocks = PN_TUP0();
  p5_phase_used = 0; /* only the main program: a later eval STRING must not run the phases again */
  return out;
}

/* Perl subs see their arguments as @_. The VM has no varargs, so a plain
 * 'sub f {...}' whose body mentions @_ (shift, pop, $_[N] are rewritten to
 * @_ by the grammar) is compiled with P5_NARGS optional parameters
 * $__a0.. defaulting to the PN_NONE sentinel, and a prologue
 *   @_ = p5args($__a0, ..., $__aN);
 * which drops the unfilled tail (see p5_args in lib/p5/p5table.c).
 * Calls with more than P5_NARGS arguments lose the rest. */
#define P5_NARGS 12

/* does the sub body mention @_ (not in a nested sub, which has its own; but in the block of a map or grep, a closure
   with the parameter $_ that p5_listop makes: `map { $_[0] + $_ } LIST` reads the sub's @_)? */
extern const int potion_ast_sizes[];
static int p5_uses_args(Potion *P, PN t) {
  PN_SIZE i;
  if (PN_IS_TUPLE(t)) {
    for (i = 0; i < PN_TUPLE_LEN(t); i++) if (p5_uses_args(P, PN_TUPLE_AT(t, i))) return 1;
    return 0;
  }
  if (!PN_IS_PTR(t) || PN_VTYPE(t) != PN_TSOURCE) return 0;
  if (PN_PART(t) == AST_PROTO) {
    PN sig = PN_S(t, 0);
    if (!(PN_IS_PTR(sig) && PN_VTYPE(sig) == PN_TSOURCE && PN_IS_TUPLE(PN_S(sig, 0)) && PN_TUPLE_LEN(PN_S(sig, 0)) == 1 &&
          PN_IS_STR(PN_TUPLE_AT(PN_S(sig, 0), 0)) && PN_STR_LEN(PN_TUPLE_AT(PN_S(sig, 0), 0)) == 2 && !memcmp(PN_STR_PTR(PN_TUPLE_AT(PN_S(sig, 0), 0)), "$_", 2)))
      return 0;
    return p5_uses_args(P, PN_S(t, 1));
  }
  if (PN_PART(t) == AST_MSG && PN_IS_STR(PN_S(t, 0)) && PN_STR_LEN(PN_S(t, 0)) == 2 && !memcmp(PN_STR_PTR(PN_S(t, 0)), "@_", 2)) return 1;
  for (i = 0; i < (PN_SIZE)potion_ast_sizes[PN_PART(t)]; i++) if (p5_uses_args(P, PN_S(t, i))) return 1;
  return 0;
}

/* Outside of any sub a bare shift/pop (the grammar emits them on @_) works on
 * @ARGV: rewrite every @_ that is not inside a sub body. */
static PN p5_pat_args;
static void p5_top_args_node(Potion *P, PN node, void *ud) {
  PN caps[PN_AST_CAPS];
  if (potion_ast_match(P, p5_pat_args, node, caps, 0)) {
    PN_SRC(node)->a[0] = PN_SRC(*(PN *)ud); /* made before the walk: it must not allocate */
    PN_TOUCH(node);
  }
}
static void p5_top_args(Potion *P, PN t) {
  if (!p5_pat_args) {
    p5_pat_args = potion_source(P, AST_MSG, PN_STR("@_"), potion_ast_wild(P, -1), potion_ast_wild(P, -1), 0, PN_NIL);
    potion_gc_root(P, &p5_pat_args);
  }
  { PN argv = PN_STR("@ARGV"); potion_ast_walk(P, t, PN_AST_NOPROTO, p5_top_args_node, (void *)&argv); }
}

static void p5_note_args(Potion *P) {
  /* The callee reads its P5_NARGS hidden parameters whatever the caller passed:
   * the x86-64 JIT pads every call site with PN_P5NOARG up to P5_NARGS
   * arguments (P->p5args). Other targets fill missing optional arguments at the
   * call site from protos[0]'s signature (not the callee's) and have too small
   * an outgoing argument area: run those in the bytecode VM, which binds the
   * defaults from the callee's own signature. */
#if defined(POTION_JIT_TARGET) && POTION_JIT_TARGET == POTION_X86 && PN_SIZE_T == 8
  P->p5args = 1;
#else
  if ((P->flags & ((1 << EXEC_BITS) - 1)) == EXEC_JIT)
    P->flags = (Potion_Flags)((P->flags & ~((1 << EXEC_BITS) - 1)) | EXEC_VM);
#endif
}

/* `my $x = shift;` as a body statement: the name of $x, else NIL. */
static PN p5_shift_stmt(Potion *P, PN st) {
  PN caps[PN_AST_CAPS];
  PN pat = potion_source(P, AST_ASSIGN,
    potion_source(P, AST_MSG, potion_ast_wild(P, 0), PN_NIL, PN_NIL, 0, PN_NIL),
    potion_source(P, AST_EXPR, PN_PUSH(PN_PUSH(PN_TUP0(),
        potion_source(P, AST_MSG, PN_STR("@_"), PN_NIL, PN_NIL, 0, PN_NIL)),
        potion_source(P, AST_MSG, PN_STR("shift"), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL),
    PN_NIL, 0, PN_NIL);
  if (!potion_ast_match(P, pat, st, caps, PN_AST_PEEL) || !PN_IS_STR(caps[0]) || PN_STR_PTR(caps[0])[0] != '$' || p5_is_session(caps[0]))
    return PN_NIL;
  while (PN_IS_PTR(st) && PN_VTYPE(st) == PN_TSOURCE && PN_PART(st) == AST_EXPR && PN_IS_TUPLE(PN_S(st, 0)) && PN_TUPLE_LEN(PN_S(st, 0)) == 1)
    st = PN_TUPLE_AT(PN_S(st, 0), 0);
  if (!(PN_IS_PTR(st) && PN_VTYPE(st) == PN_TSOURCE && PN_PART(st) == AST_ASSIGN && (PN)PN_SRC(st)->a[2] == PN_NUM(2))) /* p5_decl_mark */
    return PN_NIL; /* $x = shift without my assigns an outer variable ($@, our $y, a file lexical): no parameter */
  return caps[0];
}

/* `my ($a, $b) = @_;` as a body statement, as p5_aasign lowered it, element by element
 * (a lone @_ on the right is read directly):
 *   EXPR[ ASSIGN($a, @_[0]), ASSIGN($b, @_[1]), .. ]
 * the tuple of the names if all targets are plain scalars taking @_[0], @_[1], .. in order
 * (no undef placeholder, no array or hash slurping the rest), else NIL. */
static PN p5_myargs_stmt(Potion *P, PN st) {
  PN caps[PN_AST_CAPS], names = PN_TUP0(), list;
  PN_SIZE i;
  /* one element: ASSIGN($name, @_(LIST[VALUE(i)])) */
  PN elem = potion_source(P, AST_ASSIGN,
    potion_source(P, AST_MSG, potion_ast_wild(P, 0), PN_NIL, PN_NIL, 0, PN_NIL),
    potion_source(P, AST_MSG, PN_STR("@_"),
      potion_source(P, AST_LIST, PN_PUSH(PN_TUP0(),
        potion_source(P, AST_VALUE, potion_ast_wild(P, 1), PN_NIL, PN_NIL, 0, PN_NIL)),
        PN_NIL, PN_NIL, 0, PN_NIL), PN_NIL, 0, PN_NIL),
    PN_NIL, 0, PN_NIL);
  while (PN_PART(st) == AST_EXPR && PN_IS_TUPLE(PN_S(st, 0)) && PN_TUPLE_LEN(PN_S(st, 0)) == 1 &&
         PN_PART(PN_TUPLE_AT(PN_S(st, 0), 0)) == AST_EXPR)
    st = PN_TUPLE_AT(PN_S(st, 0), 0);
  if (PN_PART(st) != AST_EXPR || !PN_IS_TUPLE(PN_S(st, 0)) || PN_TUPLE_LEN(PN_S(st, 0)) == 0)
    return PN_NIL;
  list = PN_S(st, 0);
  for (i = 0; i < PN_TUPLE_LEN(list); i++) {
    if (!potion_ast_match(P, elem, PN_TUPLE_AT(list, i), caps, PN_AST_PEEL) ||
        !PN_IS_STR(caps[0]) || PN_STR_PTR(caps[0])[0] != '$' || caps[1] != PN_NUM(i) || p5_is_session(caps[0]))
      return PN_NIL;
    names = PN_PUSH(names, caps[0]);
  }
  return names;
}

/* a sub of a program that mentions caller starts with my $__cf = p5callerenter("Pkg::name") (lib/p5/p5eval.c) */
/* eval BLOCK in a program that uses caller: a frame "(eval)" of its own (its block is a closure: the $__cf
   declared here is its own) */
static void p5_eval_frame_node(Potion *P, PN node, void *ud) { /* p5setlocf(.., frame): the frame of the eval */
  PN args;
  if (PN_PART(node) != AST_MSG || !PN_IS_STR(PN_S(node, 0)) || strcmp(PN_STR_PTR(PN_S(node, 0)), "p5setlocf")) return;
  args = PN_S(node, 1);
  if (!PN_IS_PTR(args) || PN_VTYPE(args) != PN_TSOURCE || !PN_IS_TUPLE(PN_S(args, 0)) || PN_TUPLE_LEN(PN_S(args, 0)) != 4) return;
  PN_TUPLE_AT(PN_S(args, 0), 3) = *(PN *)ud; /* made before the walk: it must not allocate */
  PN_TOUCH(PN_S(args, 0));
}
static PN p5_eval_frame(Potion *P, long lineno, PN line, PN b) {
  static int seq;
  char nm[32];
  PN cs, nb, var;
  PN_SIZE i;
  if (!p5_caller_used || !PN_IS_PTR(b) || PN_VTYPE(b) != PN_TSOURCE || PN_PART(b) != AST_BLOCK || !PN_IS_TUPLE(PN_S(b, 0))) return b;
  snprintf(nm, sizeof nm, "$__cfe%d", ++seq); /* its own variable: the enclosing code keeps its $__cf */
  var = potion_source(P, AST_MSG, potion_str(P, nm), PN_NIL, PN_NIL, lineno, line);
  potion_ast_walk(P, b, PN_AST_NOPROTO, p5_eval_frame_node, (void *)&var);
  cs = potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, potion_str(P, nm), PN_NIL, PN_NIL, lineno, line),
         potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5callerenter"),
           potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, PN_STR("(eval)"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  nb = PN_TUP(cs);
  for (i = 0; i < PN_TUPLE_LEN(PN_S(b, 0)); i++) nb = PN_PUSH(nb, PN_TUPLE_AT(PN_S(b, 0), i));
  return potion_source(P, AST_BLOCK, nb, PN_NIL, PN_NIL, lineno, line);
}
static PN p5_cf_proto(Potion *P, long lineno, PN line, PN proto);
/* an anonymous sub's frame is main::__ANON__ (the package's), also inside a named sub */
static PN p5_cf_proto_anon(Potion *P, long lineno, PN line, PN proto) {
  char saved[sizeof p5_cursub];
  PN r;
  memcpy(saved, p5_cursub, sizeof saved);
  p5_cursub[0] = 0;
  r = p5_cf_proto(P, lineno, line, proto);
  memcpy(p5_cursub, saved, sizeof saved);
  return r;
}
static PN p5_cf_proto(Potion *P, long lineno, PN line, PN proto) {
  char qn[160];
  PN body, cs, nb, old0;
  PN_SIZE i;
  if (!p5_caller_used || !PN_IS_PTR(proto) || PN_VTYPE(proto) != PN_TSOURCE || PN_PART(proto) != AST_PROTO) return proto;
  body = PN_S(proto, 1);
  if (!PN_IS_PTR(body) || PN_VTYPE(body) != PN_TSOURCE || PN_PART(body) != AST_BLOCK || !PN_IS_TUPLE(PN_S(body, 0))) return proto;
  snprintf(qn, sizeof qn, "%s::%s", p5_pkg[0] ? p5_pkg : "main", p5_cursub[0] ? p5_cursub : "__ANON__");
  cs = potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, PN_STR("$__cf"), PN_NIL, PN_NIL, lineno, line),
         potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5callerenter"),
           potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, potion_str(P, qn), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  old0 = PN_S(body, 0);
  nb = PN_TUP(cs);
  for (i = 0; i < PN_TUPLE_LEN(old0); i++) nb = PN_PUSH(nb, PN_TUPLE_AT(old0, i));
  return potion_source(P, AST_PROTO, PN_S(proto, 0), potion_source(P, AST_BLOCK, nb, PN_NIL, PN_NIL, lineno, line), PN_S(proto, 2), lineno, line);
}
static int p5_is_listlit(Potion *P, PN item);
/* p5listret(E, COMMA): COMMA for a (a, b) list, whose scalar value is the last element, else the count */
/* \my @a / \my %h: the assignment of the new empty aggregate, which is its value */
static PN p5_my_ref(Potion *P, PN v) {
  PN nm = PN_S(v, 0), init = potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, 0, PN_NIL);
  if (PN_IS_STR(nm) && PN_STR_PTR(nm)[0] == '%')
    init = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(init), potion_source(P, AST_MSG, PN_STR("table"), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, v, init, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
}
/* \EXPR: an array or hash is its own reference (created when the program did not yet), a scalar variable ($0, $x)
   the aliasing p5_scalar_ref, a value (\"x", \f(), \undef, \*foo) a reference to a copy */
static int p5_is_arrvar(PN n);
static int p5_is_rvalue(PN e);
static void p5_viv_store(PN container);
static PN p5_scalar_ref(Potion *P, long lineno, PN line, PN var);
/* the EXPR[%h] nodes of \%h: p5_cond leaves them (a reference, not the count of keys) */
static PN p5_hashrefs;
static PN p5_hashref_note(Potion *P, PN e) {
  if (!p5_hashrefs) { p5_hashrefs = PN_TUP0(); potion_gc_root(P, &p5_hashrefs); }
  p5_hashrefs = PN_PUSH(p5_hashrefs, e);
  return e;
}
static int p5_is_hashref(PN e) {
  PN_SIZE i;
  if (!p5_hashrefs) return 0;
  for (i = PN_TUPLE_LEN(p5_hashrefs); i > 0; i--) if (PN_TUPLE_AT(p5_hashrefs, i - 1) == e) return 1;
  return 0;
}
static PN p5_ref_of(Potion *P, long lineno, PN line, PN e) {
  PN n = e;
  if (p5_is_arrvar(e)) return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(e), potion_source(P, AST_MSG, PN_STR("p5refid"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  while (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 1) n = PN_TUPLE_AT(PN_S(n, 0), 0);
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_MSG && PN_S(n, 1) == PN_NIL && PN_IS_STR(PN_S(n, 0)) && PN_STR_LEN(PN_S(n, 0)) > 1) {
    const char *nm = PN_STR_PTR(PN_S(n, 0));
    if (nm[0] == '%') p5_viv_store(PN_S(n, 0)); /* \%whatever: the hash exists from the start */
    else if (nm[0] == '$' && nm[1] != '_' && !isalpha((unsigned char)nm[1])) return p5_scalar_ref(P, lineno, line, n); /* \$0, \$; */
  }
  if (p5_is_rvalue(e))
    return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5mkvref"), potion_source(P, AST_LIST, PN_TUP(e), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_MSG && PN_IS_STR(PN_S(n, 0)) && PN_STR_PTR(PN_S(n, 0))[0] == '%')
    return p5_hashref_note(P, potion_source(P, AST_EXPR, PN_TUP(e), PN_NIL, PN_NIL, lineno, line));
  return potion_source(P, AST_EXPR, PN_TUP(e), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_listret_wrap(Potion *P, long lineno, PN line, PN e, int comma) {
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5listret"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(e), potion_source(P, AST_VALUE, comma ? PN_TRUE : PN_FALSE, PN_NIL, PN_NIL, lineno, line)),
             PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
static int p5_do_arrayish(Potion *P, PN e);
/* ITEMS ending in an array (a, @b / a, do { .. @b }): p5listretk(HEAD, LAST), whose scalar is the count of LAST (the
   comma operator gives the scalar of its last item); NIL when the last item is no array */
static PN p5_listret_k(Potion *P, long lineno, PN line, PN items) {
  PN last, head = PN_TUP0(), rep = potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
  PN_SIZE i, n;
  if (!PN_IS_TUPLE(items) || (n = PN_TUPLE_LEN(items)) < 2) return PN_NIL;
  last = p5_unparen(P, PN_TUPLE_AT(items, n - 1));
  { /* (do { .. @b }) x N: LAST is the block, its count repeated is the scalar */
    PN w = last;
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1 &&
           PN_IS_PTR(PN_TUPLE_AT(PN_S(w, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(w, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(w, 0), 0)) == AST_EXPR)
      w = PN_TUPLE_AT(PN_S(w, 0), 0);
    if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 2) {
      PN m = PN_TUPLE_AT(PN_S(w, 0), 1);
      if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5lrepeat") &&
          PN_IS_PTR(PN_S(m, 1)) && PN_IS_TUPLE(PN_S(PN_S(m, 1), 0)) && PN_TUPLE_LEN(PN_S(PN_S(m, 1), 0)) == 1) {
        rep = PN_TUPLE_AT(PN_S(PN_S(m, 1), 0), 0);
        last = PN_TUPLE_AT(PN_S(w, 0), 0);
      }
    }
  }
  if (!((p5_arrayish(P, last) || p5_do_arrayish(P, last)) && !p5_is_listlit(P, last))) return PN_NIL;
  {
    PN w = last;
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1) w = PN_TUPLE_AT(PN_S(w, 0), 0);
    if (!(PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_MSG && PN_IS_STR(PN_S(w, 0)) &&
          (PN_STR_PTR(PN_S(w, 0))[0] == '@' || !strcmp(PN_STR_PTR(PN_S(w, 0)), "p5do")))) return PN_NIL; /* @b or do { .. @b } only */
  }
  for (i = 0; i + 1 < n; i++) head = PN_PUSH(head, PN_TUPLE_AT(items, i));
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5listretk"),
           potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(p5_list_items(P, lineno, line, head)), last), rep), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* do { ..; @a }: a do block whose last statement is a list (return do { @a } is a list result) */
static int p5_do_arrayish(Potion *P, PN e) {
  PN m = e, b;
  while (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_EXPR && PN_IS_TUPLE(PN_S(m, 0)) && PN_TUPLE_LEN(PN_S(m, 0)) == 1)
    m = PN_TUPLE_AT(PN_S(m, 0), 0);
  if (!(PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5do"))) return 0;
  b = PN_S(m, 2);
  if (!(PN_IS_PTR(b) && PN_VTYPE(b) == PN_TSOURCE && PN_PART(b) == AST_BLOCK && PN_IS_TUPLE(PN_S(b, 0)) && PN_TUPLE_LEN(PN_S(b, 0)) > 0)) return 0;
  b = PN_TUPLE_AT(PN_S(b, 0), PN_TUPLE_LEN(PN_S(b, 0)) - 1);
  return p5_arrayish(P, b) || p5_do_arrayish(P, b);
}
/* return ITEMS: a list (several items, @a, map ..) is returned as a list result (p5listret, lib/p5/p5table.c),
   which list contexts around the call flatten; a single scalar or [..] stays itself */
static int p5_listret_branches(Potion *P, long lineno, PN line, PN e);
static int p5_is_hashref(PN e);
static PN p5_return_items(Potion *P, long lineno, PN line, PN items) {
  PN lst;
  if (!PN_IS_TUPLE(items) || PN_TUPLE_LEN(items) == 0) return items;
  if (PN_TUPLE_LEN(items) == 1) {
    PN arg = p5_unparen(P, PN_TUPLE_AT(items, 0)), w = arg;
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1) w = PN_TUPLE_AT(PN_S(w, 0), 0);
    if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_LIST && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) >= 2)
      return p5_return_items(P, lineno, line, PN_S(w, 0)); /* return (@a, @b): the items of the list are flattened */
    if (p5_listret_branches(P, lineno, line, arg)) return PN_TUP(arg); /* return C ? do { .. } : do { .. } */
    { PN hp = p5_is_hashref(arg) || p5_is_hashref(PN_TUPLE_AT(items, 0)) ? PN_NIL : p5_hash_pairs(P, arg); /* return %h: its pairs (a list result; in scalar context the count); return \%h is the reference */
      if (hp != PN_NIL) return PN_TUP(p5_listret_wrap(P, lineno, line, hp, 0)); }
    { /* return unpack(..): all the values (a list result; in scalar context the last one, which is the only one for a single value template) */
      PN um = w;
      if (PN_IS_PTR(um) && PN_VTYPE(um) == PN_TSOURCE && PN_PART(um) == AST_EXPR && PN_IS_TUPLE(PN_S(um, 0)) && PN_TUPLE_LEN(PN_S(um, 0)) >= 1)
        um = PN_TUPLE_AT(PN_S(um, 0), PN_TUPLE_LEN(PN_S(um, 0)) - 1);
      if (PN_IS_PTR(um) && PN_VTYPE(um) == PN_TSOURCE && PN_PART(um) == AST_MSG && PN_IS_STR(PN_S(um, 0)) && !strcmp(PN_STR_PTR(PN_S(um, 0)), "p5unpack")) {
        p5_listctx(P, arg);
        return PN_TUP(p5_listret_wrap(P, lineno, line, arg, 1));
      }
    }
    return PN_TUP(p5_arrayish(P, arg) || p5_do_arrayish(P, arg) ? p5_listret_wrap(P, lineno, line, arg, p5_is_listlit(P, arg)) : arg);
  }
  { PN k = p5_listret_k(P, lineno, line, items); /* decided before the do blocks below are changed */
    PN_SIZE ri; /* return do { .. @a }, do { .. }: each block value is a list result, spliced into the list */
    for (ri = 0; ri < PN_TUPLE_LEN(items); ri++) p5_listret_branches(P, lineno, line, PN_TUPLE_AT(items, ri));
    if (k != PN_NIL) return PN_TUP(k); }
  lst = p5_flatten_multi(P, lineno, line, potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line));
  if (PN_PART(lst) == AST_LIST) lst = potion_source(P, AST_EXPR, PN_TUP(lst), PN_NIL, PN_NIL, lineno, line);
  return PN_TUP(p5_listret_wrap(P, lineno, line, lst, 1));
}
/* the last statement of a sub body is its value: a list valued one is a list result */
static PN p5_listret_last(Potion *P, long lineno, PN line, PN body);
/* if (..) { .. @a } elsif .. else ..  /  C ? do { .. } : do { .. }: the value of each branch block (E is changed in place) */
static int p5_listret_branches0(Potion *P, long lineno, PN line, PN e);
/* (C ? A : B): a parenthesized ternary is the ternary itself (its one element list would be the value) */
static int p5_listret_branches(Potion *P, long lineno, PN line, PN e) {
  PN u = e, lists[8];
  int nl = 0, r;
  while (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && (PN_PART(u) == AST_EXPR || PN_PART(u) == AST_LIST) && PN_IS_TUPLE(PN_S(u, 0)) &&
         PN_TUPLE_LEN(PN_S(u, 0)) == 1 && PN_IS_PTR(PN_TUPLE_AT(PN_S(u, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(u, 0), 0)) == PN_TSOURCE &&
         (PN_PART(PN_TUPLE_AT(PN_S(u, 0), 0)) == AST_LIST || (PN_PART(u) == AST_LIST && PN_PART(PN_TUPLE_AT(PN_S(u, 0), 0)) == AST_EXPR)) && nl < 8) {
    if (PN_PART(u) == AST_LIST) lists[nl++] = u;
    u = PN_TUPLE_AT(PN_S(u, 0), 0);
  }
  if (!nl) return p5_listret_branches0(P, lineno, line, e);
  r = p5_listret_branches0(P, lineno, line, u);
  if (r) while (nl > 0) ((struct PNSource *)lists[--nl])->part = AST_EXPR;
  return r;
}
static int p5_listret_branches0(Potion *P, long lineno, PN line, PN e) {
  PN u = e;
  PN_SIZE i;
  int any = 0;
  while (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 1 &&
         PN_IS_PTR(PN_TUPLE_AT(PN_S(u, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(u, 0), 0)) == PN_TSOURCE &&
         (PN_PART(PN_TUPLE_AT(PN_S(u, 0), 0)) == AST_EXPR || PN_PART(PN_TUPLE_AT(PN_S(u, 0), 0)) == AST_AND || PN_PART(PN_TUPLE_AT(PN_S(u, 0), 0)) == AST_OR))
    u = PN_TUPLE_AT(PN_S(u, 0), 0);
  if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 1) {
    PN m = PN_TUPLE_AT(PN_S(u, 0), 0); /* do { ..; @a, @b }: the value of the block */
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5do") &&
        PN_IS_PTR(PN_S(m, 2)) && PN_VTYPE(PN_S(m, 2)) == PN_TSOURCE && PN_PART(PN_S(m, 2)) == AST_BLOCK) {
      PN blk = PN_S(m, 2), nb = p5_listret_last(P, lineno, line, blk);
      if (nb != blk) { PN_SRC(m)->a[2] = PN_SRC(nb); PN_TOUCH(m); return 1; }
      return 0;
    }
  }
  if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && (PN_PART(u) == AST_AND || PN_PART(u) == AST_OR) &&
      PN_IS_PTR(PN_S(u, 1)) && PN_VTYPE(PN_S(u, 1)) == PN_TSOURCE && PN_PART(PN_S(u, 1)) == AST_BLOCK) { /* if (C) { .. } without else */
    PN blk = PN_S(u, 1), nb = p5_listret_last(P, lineno, line, blk);
    if (nb != blk) { PN_SRC(u)->a[1] = PN_SRC(nb); PN_TOUCH(u); return 1; }
    return 0;
  }
  if (!(PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) >= 1)) return 0;
  for (i = 0; i < PN_TUPLE_LEN(PN_S(u, 0)); i++) {
    PN m = PN_TUPLE_AT(PN_S(u, 0), i);
    const char *nm;
    if (!(PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)))) return 0;
    nm = PN_STR_PTR(PN_S(m, 0));
    if (strcmp(nm, "if") && strcmp(nm, "elsif") && strcmp(nm, "else")) return 0;
    if (!(PN_IS_PTR(PN_S(m, 2)) && PN_VTYPE(PN_S(m, 2)) == PN_TSOURCE && PN_PART(PN_S(m, 2)) == AST_BLOCK)) return 0;
  }
  for (i = 0; i < PN_TUPLE_LEN(PN_S(u, 0)); i++) {
    PN m = PN_TUPLE_AT(PN_S(u, 0), i), blk = PN_S(m, 2), nb = p5_listret_last(P, lineno, line, blk);
    if (nb != blk) { PN_SRC(m)->a[2] = PN_SRC(nb); PN_TOUCH(m); any = 1; }
  }
  return any;
}
static PN p5_return_items(Potion *P, long lineno, PN line, PN items);
static PN p5_listret_last(Potion *P, long lineno, PN line, PN body) {
  PN st = PN_S(body, 0), last;
  if (!PN_IS_TUPLE(st) || PN_TUPLE_LEN(st) == 0) return body;
  last = PN_TUPLE_AT(st, PN_TUPLE_LEN(st) - 1);
  if (p5_listret_branches(P, lineno, line, last)) return body;
  if (p5_is_comma(last)) { /* { ..; a, b }: the comma list (flattened) is the value */
    PN nb = PN_TUP0(), k = p5_listret_k(P, lineno, line, p5_comma_items(last)); PN_SIZE i;
    for (i = 0; i + 1 < PN_TUPLE_LEN(st); i++) nb = PN_PUSH(nb, PN_TUPLE_AT(st, i));
    nb = PN_PUSH(nb, k != PN_NIL ? k : p5_listret_wrap(P, lineno, line, last, 1));
    return potion_source(P, AST_BLOCK, nb, PN_NIL, PN_NIL, lineno, line);
  }
  if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_EXPR && (p5_arrayish(P, last) || p5_do_arrayish(P, last))) {
    PN nb = PN_TUP0(), w = last; PN_SIZE i;
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1) w = PN_TUPLE_AT(PN_S(w, 0), 0);
    if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_LIST && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) >= 1) {
      PN ri = p5_return_items(P, lineno, line, PN_S(w, 0)); /* { ..; (@a, "x") }: flattened like return (@a, "x") */
      for (i = 0; i + 1 < PN_TUPLE_LEN(st); i++) nb = PN_PUSH(nb, PN_TUPLE_AT(st, i));
      nb = PN_PUSH(nb, PN_TUPLE_AT(ri, 0));
      return potion_source(P, AST_BLOCK, nb, PN_NIL, PN_NIL, lineno, line);
    }
    for (i = 0; i + 1 < PN_TUPLE_LEN(st); i++) nb = PN_PUSH(nb, PN_TUPLE_AT(st, i));
    if (PN_IS_TUPLE(PN_S(last, 0)) && PN_TUPLE_LEN(PN_S(last, 0)) >= 2) { /* sub { reverse LIST }: a string in scalar context */
      PN m = PN_TUPLE_AT(PN_S(last, 0), PN_TUPLE_LEN(PN_S(last, 0)) - 1);
      if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) &&
          (!strcmp(PN_STR_PTR(PN_S(m, 0)), "reverse") || !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5lreverse"))) {
        PN_SRC(m)->a[0] = PN_SRC(PN_STR("p5creverse")); PN_TOUCH(m);
      } else if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5unpack")) {
        PN_SRC(m)->a[0] = PN_SRC(PN_STR("p5unpackc")); PN_TOUCH(m); /* sub { unpack .. }: the first value in scalar context */
      }
    }
    nb = PN_PUSH(nb, p5_listret_wrap(P, lineno, line, last, p5_is_listlit(P, last)));
    return potion_source(P, AST_BLOCK, nb, PN_NIL, PN_NIL, lineno, line);
  }
  return body;
}
static PN p5_sub_proto(Potion *P, long lineno, PN line, PN body) {
  PN sig = PN_TUP0(), args = PN_TUP0(), stmts, call, assign;
  int i;
  char nm[16];
  if (PN_S(body, 0) == PN_NIL || (PN_IS_TUPLE(PN_S(body, 0)) && PN_TUPLE_LEN(PN_S(body, 0)) == 0)) /* sub f {}: the empty list (undef in scalar context) */
    body = potion_source(P, AST_BLOCK, PN_TUP(p5_listret_wrap(P, lineno, line, potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line), 1)), PN_NIL, PN_NIL, lineno, line);
  else body = p5_listret_last(P, lineno, line, body);
  if (p5_want_used && PN_S(body, 0) != PN_NIL && PN_IS_TUPLE(PN_S(body, 0))) { /* my $__wa = the caller's context */
    PN caps[PN_AST_CAPS];
    PN pat = potion_source(P, AST_MSG, PN_STR("$__wa"), potion_ast_wild(P, -1), PN_NIL, 0, PN_NIL);
    if (potion_ast_find(P, pat, body, caps, PN_AST_NOPROTO)) {
      PN ws = potion_source(P, AST_ASSIGN, potion_source(P, AST_MSG, PN_STR("$__wa"), PN_NIL, PN_NIL, lineno, line),
                potion_source(P, AST_EXPR, PN_TUP(p5_want_call(P, lineno, line, -1)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
      PN nb = PN_TUP(ws), old0 = PN_S(body, 0);
      for (i = 0; i < (int)PN_TUPLE_LEN(old0); i++) nb = PN_PUSH(nb, PN_TUPLE_AT(old0, i));
      body = potion_source(P, AST_BLOCK, nb, PN_NIL, PN_NIL, lineno, line);
    }
  }
  if (!p5_uses_args(P, body))
    return potion_source(P, AST_PROTO, potion_source(P, AST_LIST, PN_NIL, PN_NIL,
                         PN_NIL, lineno, line), body, PN_NIL, lineno, line);
  p5_note_args(P);
  /* The usual `sub f { my $a = shift; my $b = shift; ... }` where @_ is not
   * mentioned afterwards: the shifts are plain optional parameters, no hidden
   * parameters, @_ tuple or shift sends. A missing argument arrives as
   * PN_P5NOARG (the jit pads call sites with it), which is undef. */
  if (PN_S(body, 0) != PN_NIL && PN_IS_TUPLE(PN_S(body, 0))) {
    PN old = PN_S(body, 0), names = PN_TUP0(), rest = PN_TUP0();
    int n = 0, len = (int)PN_TUPLE_LEN(old);
    int nstmt = 0; /* leading statements taken */
    while (nstmt < len && n < P5_NARGS && p5_shift_stmt(P, PN_TUPLE_AT(old, nstmt)) != PN_NIL) {
      names = PN_PUSH(names, p5_shift_stmt(P, PN_TUPLE_AT(old, nstmt)));
      n++; nstmt++;
    }
    /* `my ($a, $b) = @_;` takes the remaining arguments: it can only be the last one, and
     * there must be a statement after it (it would be the value of the sub) */
    if (nstmt + 1 < len) {
      PN mn = p5_myargs_stmt(P, PN_TUPLE_AT(old, nstmt));
      if (mn != PN_NIL && n + (int)PN_TUPLE_LEN(mn) <= P5_NARGS) {
        for (i = 0; i < (int)PN_TUPLE_LEN(mn); i++) names = PN_PUSH(names, PN_TUPLE_AT(mn, i));
        n += (int)PN_TUPLE_LEN(mn); nstmt++;
      }
    }
    if (n > 0) {
      PN tail = PN_TUP0();
      int rest_uses = 0;
      for (i = nstmt; i < len; i++) {
        tail = PN_PUSH(tail, PN_TUPLE_AT(old, i));
        if (p5_uses_args(P, PN_TUPLE_AT(old, i))) rest_uses = 1;
      }
      if (!rest_uses) {
        for (i = 0; i < n; i++) {
          PN nm = PN_TUPLE_AT(names, i), ref, cond, set;
          sig = PN_PUSH(PN_PUSH(PN_PUSH(sig, nm), PN_NUM(':')), PN_P5NOARG);
          /* $x = undef if $x == PN_P5NOARG */
          ref = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, nm, PN_NIL, PN_NIL, lineno, line)),
                              PN_NIL, PN_NIL, lineno, line);
          cond = potion_source(P, AST_EQ, ref, potion_source(P, AST_VALUE, PN_P5NOARG, PN_NIL, PN_NIL, lineno, line),
                               PN_NIL, lineno, line);
          set = potion_source(P, AST_ASSIGN,
                  potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, nm, PN_NIL, PN_NIL, lineno, line)),
                                PN_NIL, PN_NIL, lineno, line),
                  potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
          rest = PN_PUSH(rest, potion_source(P, AST_AND, cond, set, PN_NIL, lineno, line));
        }
        for (i = 0; i < (int)PN_TUPLE_LEN(tail); i++) rest = PN_PUSH(rest, PN_TUPLE_AT(tail, i));
        return potion_source(P, AST_PROTO, potion_source(P, AST_LIST, sig, PN_NIL, PN_NIL, lineno, line),
                 potion_source(P, AST_BLOCK, rest, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
      }
    }
  }

  for (i = 0; i < P5_NARGS; i++) {
    PN n, ref;
    snprintf(nm, sizeof(nm), "$__a%d", i);
    n = PN_STR(nm);
    sig = PN_PUSH(PN_PUSH(PN_PUSH(sig, n), PN_NUM(':')), PN_P5NOARG);
    ref = potion_source(P, AST_MSG, n, PN_NIL, PN_NIL, lineno, line);
    args = PN_PUSH(args, potion_source(P, AST_EXPR, PN_TUP(ref), PN_NIL, PN_NIL,
                                       lineno, line));
  }
  call = potion_source(P, AST_MSG, PN_STR("p5args"),
           potion_source(P, AST_LIST, args, PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line);
  assign = potion_source(P, AST_ASSIGN,
             potion_source(P, AST_MSG, PN_STR("@_"), PN_NIL, PN_NIL, lineno, line),
             potion_source(P, AST_EXPR, PN_TUP(call), PN_NIL, PN_NIL, lineno, line),
             PN_NUM(2), lineno, line); /* p5_decl_mark: @_ is a local of the sub (an upvalue of the file's @_ was shared: a nested call replaced the caller's @_) */
  stmts = PN_PUSH(PN_TUP0(), assign);
  if (PN_S(body, 0) != PN_NIL) {
    PN old = PN_S(body, 0);
    for (i = 0; i < (int)PN_TUPLE_LEN(old); i++)
      stmts = PN_PUSH(stmts, PN_TUPLE_AT(old, i));
  }
  body = potion_source(P, AST_BLOCK, stmts, PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_PROTO,
           potion_source(P, AST_LIST, sig, PN_NIL, PN_NIL, lineno, line),
           body, PN_NIL, lineno, line);
}

/* RHS value for element i of 'my (...) = RHS'. A lone array on the right,
 * '= @_' or '= @a', is flattened to its i-th element; otherwise the i-th
 * list item is used. */
/* '(EXPR)' is always parsed as a one-element list literal. In scalar
 * contexts (rhs of a scalar assignment, ternary condition) it is plain
 * grouping: unwrap EXPR(LIST(EXPR)) to the inner expression. A list of
 * several items is left alone. */
static PN p5_pat_paren;
static PN p5_unparen(Potion *P, PN e) {
  PN caps[PN_AST_CAPS];
  if (!p5_pat_paren) { /* EXPR[ LIST[ ?0 ] ] */
    p5_pat_paren = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST,
                     PN_TUP(potion_ast_wild(P, 0)), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
    potion_gc_root(P, &p5_pat_paren);
  }
  while (potion_ast_match(P, p5_pat_paren, e, caps, 0)) e = caps[0];
  return e;
}

/* a condition that is a plain array (`if @a`, `@a ? x : y`): true iff non-empty,
 * so test its length. Everything else is unchanged. */
static PN p5_pat_cond, p5_pat_cond_arr;
static PN p5_cond(Potion *P, long lineno, PN line, PN e);
#define P5N(e) p5_cond(P, G->lineno, P->line, e) /* an operand in scalar context: @a is its length */
/* the rhs of `L = E`: a plain array is its length only when L is a scalar */
static PN p5_scalar_rhs(Potion *P, long lineno, PN line, PN l, PN e) {
  int scalar = PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MSG && PN_IS_STR(PN_S(l, 0)) && PN_STR_PTR(PN_S(l, 0))[0] == '$';
  if (scalar) { /* $x = reverse LIST: the concatenation reversed (p5_scalar_of) */
    PN w = p5_unparen(P, e), st, last;
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1
           && PN_IS_PTR(PN_TUPLE_AT(PN_S(w, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(w, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(w, 0), 0)) == AST_EXPR)
      w = PN_TUPLE_AT(PN_S(w, 0), 0);
    st = PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR ? PN_S(w, 0) : PN_NIL;
    if (PN_IS_TUPLE(st) && PN_TUPLE_LEN(st) >= 2) {
      last = PN_TUPLE_AT(st, PN_TUPLE_LEN(st) - 1);
      if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) && PN_S(last, 1) == PN_NIL
          && (!strcmp(PN_STR_PTR(PN_S(last, 0)), "reverse") || !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5lreverse")))
        return p5_scalar_of(P, lineno, line, e);
      if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0))
          && (!strcmp(PN_STR_PTR(PN_S(last, 0)), "p5slice") || !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5sliceof")))
        return p5_scalar_of(P, lineno, line, e); /* $x = (LIST)[1, 2] / @a[0, 1]: the last element */
    }
    { /* $p = caller / caller(N): the package name, the first element of the frame */
      PN c = w;
      while (PN_IS_PTR(c) && PN_VTYPE(c) == PN_TSOURCE && PN_PART(c) == AST_EXPR && PN_IS_TUPLE(PN_S(c, 0)) && PN_TUPLE_LEN(PN_S(c, 0)) == 1) c = PN_TUPLE_AT(PN_S(c, 0), 0);
      if (PN_IS_PTR(c) && PN_VTYPE(c) == PN_TSOURCE && PN_PART(c) == AST_MSG && PN_IS_STR(PN_S(c, 0)) && !strcmp(PN_STR_PTR(PN_S(c, 0)), "caller") && PN_S(c, 1) != PN_NIL)
        return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5firstel"),
                 potion_source(P, AST_LIST, PN_TUP(w), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    }
  }
  return scalar ? p5_cond(P, lineno, line, e) : p5_unparen(P, p5_listctx(P, e));
}
/* is E the EXPR[MSG if, MSG else] of C ? X : Y */
static int p5_is_ternary(PN e) {
  PN u = e, a, b;
  while (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 1) u = PN_TUPLE_AT(PN_S(u, 0), 0);
  if (!(PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 2)) return 0;
  a = PN_TUPLE_AT(PN_S(u, 0), 0); b = PN_TUPLE_AT(PN_S(u, 0), 1);
  return PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_MSG && PN_IS_STR(PN_S(a, 0)) && !strcmp(PN_STR_PTR(PN_S(a, 0)), "if") &&
         PN_IS_PTR(b) && PN_VTYPE(b) == PN_TSOURCE && PN_PART(b) == AST_MSG && PN_IS_STR(PN_S(b, 0)) && !strcmp(PN_STR_PTR(PN_S(b, 0)), "else");
}
/* wantarray ? LIST : SCALAR: the false branch is in scalar context, a slice there is its last element */
static int p5_is_wantcond(PN c) {
  while (PN_IS_PTR(c) && PN_VTYPE(c) == PN_TSOURCE && PN_PART(c) == AST_EXPR && PN_IS_TUPLE(PN_S(c, 0)) && PN_TUPLE_LEN(PN_S(c, 0)) == 1) c = PN_TUPLE_AT(PN_S(c, 0), 0);
  return PN_IS_PTR(c) && PN_VTYPE(c) == PN_TSOURCE && PN_PART(c) == AST_MSG && PN_IS_STR(PN_S(c, 0)) && !strcmp(PN_STR_PTR(PN_S(c, 0)), "$__wa");
}
static PN p5_scalar_branch(Potion *P, PN f) {
  PN u = f, last;
  while (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 1 &&
         PN_IS_PTR(PN_TUPLE_AT(PN_S(u, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(u, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(u, 0), 0)) == AST_EXPR)
    u = PN_TUPLE_AT(PN_S(u, 0), 0);
  if (!(PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) >= 2)) return f;
  last = PN_TUPLE_AT(PN_S(u, 0), PN_TUPLE_LEN(PN_S(u, 0)) - 1);
  if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) &&
      (!strcmp(PN_STR_PTR(PN_S(last, 0)), "p5slice") || !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5sliceof")))
    return potion_source(P, AST_EXPR, PN_PUSH(PN_S(u, 0), potion_source(P, AST_MSG, PN_STR("p5lastel"), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
  return f;
}
/* `each %h` in scalar context: the key (array: the index), not the (key, value) pair.
 * Appends p5eachk to the chain; list contexts (p5_listctx, list assignments) keep the pair. */
static PN p5_each_scalar(Potion *P, long lineno, PN line, PN u) {
  if (!(PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0))
        && PN_TUPLE_LEN(PN_S(u, 0)) >= 2)) return u;
  PN m = PN_TUPLE_AT(PN_S(u, 0), PN_TUPLE_LEN(PN_S(u, 0)) - 1);
  if (!(PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && PN_S(m, 1) == PN_NIL
        && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5each"))) return u;
  return potion_source(P, AST_EXPR, PN_PUSH(PN_S(u, 0), potion_source(P, AST_MSG, PN_STR("p5eachk"), PN_NIL, PN_NIL, lineno, line)),
                       PN_NIL, PN_NIL, lineno, line);
}
/* the `...` range nodes (by identity): the flip-flop does not test the right side on the round the left one became true */
static PN p5_range3;
static PN p5_range_note(Potion *P, PN r, PN dots) {
  if (dots == PN_NUM(3)) {
    if (!p5_range3) { p5_range3 = PN_TUP0(); potion_gc_root(P, &p5_range3); }
    p5_range3 = PN_PUSH(p5_range3, r);
  }
  return r;
}
/* EXPR[MSG p5range LIST(a, b)]: a..b */
static int p5_is_range(PN u) {
  PN m, l;
  if (!(PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 1)) return 0;
  m = PN_TUPLE_AT(PN_S(u, 0), 0);
  if (!(PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5range"))) return 0;
  l = PN_S(m, 1);
  return PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 2;
}
/* a..b in scalar context is the flip-flop: p5flip(site, three, A, B, constA, constB), A and B closures, a numeric
 * literal operand stays a value (the native compares it with $.) */
static long p5_ff_sites;
static PN p5_flipflop(Potion *P, long lineno, PN line, PN u) {
  PN m = PN_TUPLE_AT(PN_S(u, 0), 0), ops = PN_S(PN_S(m, 1), 0), args, k[2];
  int three = 0, i;
  PN_SIZE j;
  for (j = 0; p5_range3 && j < PN_TUPLE_LEN(p5_range3); j++) if (PN_TUPLE_AT(p5_range3, j) == u) three = 1;
  args = PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, PN_NUM(p5_ff_sites++), PN_NIL, PN_NIL, lineno, line)),
                 potion_source(P, AST_VALUE, three ? PN_TRUE : PN_FALSE, PN_NIL, PN_NIL, lineno, line));
  for (i = 0; i < 2; i++) {
    PN x = PN_TUPLE_AT(ops, i), v = x;
    while (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_EXPR && PN_IS_TUPLE(PN_S(v, 0)) && PN_TUPLE_LEN(PN_S(v, 0)) == 1)
      v = PN_TUPLE_AT(PN_S(v, 0), 0);
    if (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_VALUE && PN_IS_NUM(PN_S(v, 0))) {
      args = PN_PUSH(args, v); k[i] = PN_TRUE;
    } else {
      PN proto = potion_source(P, AST_PROTO, potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line),
                               potion_source(P, AST_BLOCK, PN_TUP(x), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
      args = PN_PUSH(args, potion_source(P, AST_EXPR, PN_TUP(proto), PN_NIL, PN_NIL, lineno, line)); k[i] = PN_FALSE;
    }
  }
  for (i = 0; i < 2; i++) args = PN_PUSH(args, potion_source(P, AST_VALUE, k[i], PN_NIL, PN_NIL, lineno, line));
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5flip"),
           potion_source(P, AST_LIST, args, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* an operand of && || in a condition: (a..b) is the flip-flop */
static PN p5_ffop(Potion *P, long lineno, PN line, PN e) {
  PN u = p5_unparen(P, e);
  return p5_is_range(u) ? p5_flipflop(P, lineno, line, u) : u;
}
/* the left operand of || && //: scalar context, a list literal (1, 2) is the comma operator (its last item), (@a) a count */
static PN p5_scalar_of(Potion *P, long lineno, PN line, PN e);
static int p5_is_named_call(PN e, const char *name);
static PN p5_lop_left(Potion *P, long lineno, PN line, PN e) {
  PN l = p5_ffop(P, lineno, line, e);
  if (p5_is_named_call(l, "caller")) /* caller || 'main': the package (the first element of the list) */
    return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5firstel"), potion_source(P, AST_LIST, PN_TUP(l), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1) l = PN_TUPLE_AT(PN_S(l, 0), 0);
  if ((PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) >= 1) ||
      (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MSG && PN_S(l, 1) == PN_NIL && PN_IS_STR(PN_S(l, 0)) &&
       PN_STR_LEN(PN_S(l, 0)) > 1 && PN_STR_PTR(PN_S(l, 0))[0] == '@')) /* @a || 0: the count */
    return p5_scalar_of(P, lineno, line, e);
  return p5_ffop(P, lineno, line, e);
}
/* $x = a..b: the flip-flop for a scalar target */
static PN p5_scalar_range(Potion *P, long lineno, PN line, PN l, PN e) {
  int scalar;
  while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1)
    l = PN_TUPLE_AT(PN_S(l, 0), 0); /* the lhs of an expression assignment is EXPR[MSG $x] */
  scalar = PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MSG && PN_IS_STR(PN_S(l, 0)) && PN_STR_PTR(PN_S(l, 0))[0] == '$';
  return scalar && p5_is_range(e) ? p5_flipflop(P, lineno, line, e) : e;
}
static PN p5_cond(Potion *P, long lineno, PN line, PN e) {
  PN caps[PN_AST_CAPS], u = p5_unparen(P, e);
  if (p5_is_range(u)) return p5_flipflop(P, lineno, line, u);
  if (!p5_pat_cond) { /* EXPR[ ?0 ] and a plain array MSG "@*" without args */
    p5_pat_cond = potion_source(P, AST_EXPR, PN_TUP(potion_ast_wild(P, 0)), PN_NIL, PN_NIL, 0, PN_NIL); potion_gc_root(P, &p5_pat_cond);
    p5_pat_cond_arr = potion_source(P, AST_MSG, PN_STR("@*"), PN_NIL, potion_ast_wild(P, -1), 0, PN_NIL);
    potion_gc_root(P, &p5_pat_cond_arr);
  }
  if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 1) {
    PN l = PN_TUPLE_AT(PN_S(u, 0), 0); /* `()` in scalar context: undef */
    if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST && (PN_S(l, 0) == PN_NIL || (PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 0)))
      return potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
  }
  { /* %h in a condition (if (%h), !%h): its number of keys, an empty hash is false */
    PN w = u; /* not \%h, which is EXPR[%h] (a hash is its own reference, p5_hashref_note) */
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1 && !p5_is_hashref(w))
      w = PN_TUPLE_AT(PN_S(w, 0), 0);
    if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_MSG && PN_S(w, 1) == PN_NIL && PN_IS_STR(PN_S(w, 0)) &&
        PN_STR_LEN(PN_S(w, 0)) > 1 && PN_STR_PTR(PN_S(w, 0))[0] == '%' && !(p5_tied_n && p5_tied_name(PN_S(w, 0))))
      return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(w), potion_source(P, AST_MSG, PN_STR("p5hlen"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  }
  if (potion_ast_match(P, p5_pat_cond, u, caps, 0) && potion_ast_match(P, p5_pat_cond_arr, caps[0], caps, 0)) {
    PN m = PN_TUPLE_AT(PN_S(u, 0), 0);
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(m),
             potion_source(P, AST_MSG, PN_STR("p5alen"), PN_NIL, PN_NIL, lineno, line)),
             PN_NIL, PN_NIL, lineno, line);
  }
  { PN w = u, m; /* @$r / @{EXPR} in scalar context: the length */
    while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1 &&
           PN_IS_PTR(PN_TUPLE_AT(PN_S(w, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(w, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(w, 0), 0)) == AST_EXPR)
      w = PN_TUPLE_AT(PN_S(w, 0), 0);
    if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 2) {
      m = PN_TUPLE_AT(PN_S(w, 0), 1);
      if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5aref"))
        return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(w), potion_source(P, AST_MSG, PN_STR("p5alen"), PN_NIL, PN_NIL, lineno, line)),
                 PN_NIL, PN_NIL, lineno, line);
    }
  }
  if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 2) {
    PN a = PN_TUPLE_AT(PN_S(u, 0), 0), b = PN_TUPLE_AT(PN_S(u, 0), 1); /* C ? X : Y in scalar context: each branch is */
    if (PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_MSG && PN_IS_STR(PN_S(a, 0)) && !strcmp(PN_STR_PTR(PN_S(a, 0)), "if") &&
        PN_IS_PTR(b) && PN_VTYPE(b) == PN_TSOURCE && PN_PART(b) == AST_MSG && PN_IS_STR(PN_S(b, 0)) && !strcmp(PN_STR_PTR(PN_S(b, 0)), "else")) {
      PN ms[2] = { a, b };
      int k;
      for (k = 0; k < 2; k++) {
        PN blk = PN_S(ms[k], 2);
        if (PN_IS_PTR(blk) && PN_VTYPE(blk) == PN_TSOURCE && PN_PART(blk) == AST_BLOCK && PN_IS_TUPLE(PN_S(blk, 0)) && PN_TUPLE_LEN(PN_S(blk, 0)) == 1) {
          PN st = PN_S(blk, 0);
          PN it = PN_TUPLE_AT(st, 0);
          while (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) == 1 &&
                 PN_IS_PTR(PN_TUPLE_AT(PN_S(it, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(it, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(it, 0), 0)) == AST_EXPR)
            it = PN_TUPLE_AT(PN_S(it, 0), 0); /* EXPR[EXPR[@a]]: the parenthesis wrapper of the branch */
          it = p5_cond(P, lineno, line, it); /* before the store: it allocates, the tuple may move */
          PN_TUPLE_AT(st, 0) = it;
          PN_TOUCH(st);
        }
      }
      return u;
    }
  }
  if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) >= 2) {
    PN m = PN_TUPLE_AT(PN_S(u, 0), PN_TUPLE_LEN(PN_S(u, 0)) - 1); /* keys %h / values %h in scalar context: the count */
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) &&
        ((PN_S(m, 1) == PN_NIL && (!strcmp(PN_STR_PTR(PN_S(m, 0)), "keys") || !strcmp(PN_STR_PTR(PN_S(m, 0)), "values"))) ||
         !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5grep") || !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5map") || !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5mapr"))) /* grep/map: the count */
      return potion_source(P, AST_EXPR, PN_PUSH(PN_S(u, 0), potion_source(P, AST_MSG, PN_STR("length"), PN_NIL, PN_NIL, lineno, line)),
               PN_NIL, PN_NIL, lineno, line);
    u = p5_each_scalar(P, lineno, line, u); /* each %h in scalar context: the key */
  }
  if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_ASSIGN && PN_IS_PTR(PN_S(u, 1))) { /* $k = each %h in a condition: scalar rhs, and the condition is defined($k = ..) (perl peephole, B::Deparse) */
    PN r = p5_each_scalar(P, lineno, line, PN_S(u, 1));
    if (r != PN_S(u, 1)) {
      PN_SRC(u)->a[1] = PN_SRC(r); PN_TOUCH(u);
      u = potion_source(P, AST_NEQ, u, potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
    } else { /* $f = glob(..) / readdir(D): also defined($f = ..), a file named "0" is no end */
      PN m = r;
      while (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_EXPR && PN_IS_TUPLE(PN_S(m, 0)) && PN_TUPLE_LEN(PN_S(m, 0)) >= 1)
        m = PN_TUPLE_AT(PN_S(m, 0), PN_TUPLE_LEN(PN_S(m, 0)) - 1);
      if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) &&
          (!strcmp(PN_STR_PTR(PN_S(m, 0)), "glob") || !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5readdir")))
        u = potion_source(P, AST_NEQ, u, potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
    }
  }
  if (p5_is_callish(u)) return p5_want_wrap(P, lineno, line, u); /* if (f()): scalar context, an empty list result is false */
  return u;
}
/* local $h{k} OP= EXPR: the element is localized (its new value is undef), then `$h{k} = $h{k} OP EXPR` runs */
static PN p5_local_opassign(Potion *P, long lineno, PN line, PN l, int op, PN e) {
  PN nil = potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), save, rhs, l1, l2, l3;
  int ast = AST_OR;
  p5_local_note(P, l);
  l1 = p5_ast_copy(P, l); l2 = p5_ast_copy(P, l); l3 = p5_ast_copy(P, l);   /* p5_fix_assign rewrites its target in place */
  save = p5_fix_assign(P, lineno, line, potion_source(P, AST_ASSIGN, l1, nil, PN_NIL, lineno, line));
  switch (op) {
  case 1: rhs = p5_cat2(P, lineno, line, l2, e); break;
  case 5: rhs = p5_defor(P, lineno, line, l2, e); break;
  default:
    ast = op == 2 ? AST_OR : op == 3 ? AST_PLUS : op == 4 ? AST_MINUS : op == 6 ? AST_AND : AST_TIMES;
    rhs = potion_source(P, ast, l2, e, PN_NIL, lineno, line);
  }
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_BLOCK, PN_PUSH(PN_TUP(save),
           p5_fix_assign(P, lineno, line, potion_source(P, AST_ASSIGN, l3, rhs, PN_NIL, lineno, line))), PN_NIL, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);   /* one statement node: `statements` only splices a tuple result for the first statement */
}
static PN p5_sliceof(Potion *P, long lineno, PN line, PN items);
static PN p5_index(Potion *P, PN i);
/* (LIST)[INDEXES]: a list slice; one plain index is the element itself */
static PN p5_list_slice(Potion *P, long lineno, PN line, PN l, PN i) {
  PN f, rhs;
  p5_list_assigns(P, PN_S(l, 0)); /* (select(FH), $~ = "X")[0]: an assignment item is an assignment */
  f = p5_flatten_multi(P, lineno, line, l); rhs = f != l ? f : p5_flatten1(P, l);
  if (PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1 && p5_is_call_item(PN_TUPLE_AT(PN_S(l, 0), 0)))
    rhs = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5aslist"),
            potion_source(P, AST_LIST, PN_TUP(PN_TUPLE_AT(PN_S(l, 0), 0)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  if (PN_TUPLE_LEN(i) == 1 && !p5_arrayish(P, PN_TUPLE_AT(i, 0)))
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(rhs), potion_source(P, AST_MSG, PN_STR("at"),
             potion_source(P, AST_LIST, PN_TUP(p5_index(P, PN_TUPLE_AT(i, 0))), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(rhs), p5_sliceof(P, lineno, line, i)), PN_NIL, PN_NIL, lineno, line);
}
/* A, B [, C] if COND / unless COND is `if (COND) { A; B; C }`: every part runs and last / next / return in a part work */
static PN p5_comma_if(Potion *P, long lineno, PN line, PN a, PN b, PN cond, int neg) {
  PN items = PN_TUP(a), m, l, blk;
  if (PN_IS_TUPLE(b)) { PN_SIZE i; for (i = 0; i < PN_TUPLE_LEN(b); i++) items = PN_PUSH(items, PN_TUPLE_AT(b, i)); }
  else items = PN_PUSH(items, b);
  cond = p5_unparen(P, cond);
  if (neg) cond = potion_source(P, AST_NOT, cond, PN_NIL, PN_NIL, lineno, line);
  m = potion_source(P, AST_MSG, PN_if, PN_NIL, PN_NIL, lineno, line);
  l = potion_source(P, AST_LIST, PN_TUP(cond), PN_NIL, PN_NIL, lineno, line);
  blk = potion_source(P, AST_BLOCK, items, PN_NIL, PN_NIL, lineno, line);
  return p5_special_stmt(P, lineno, m, l, blk);
}
/* the ASSIGN node under (..) / EXPR wrappers of e, or PN_NIL */
static PN p5_assign_node(PN e) {
  PN u = e;
  while (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && (PN_PART(u) == AST_EXPR || PN_PART(u) == AST_LIST) && PN_IS_TUPLE(PN_S(u, 0)) &&
         PN_TUPLE_LEN(PN_S(u, 0)) == 1)
    u = PN_TUPLE_AT(PN_S(u, 0), 0);
  return PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_ASSIGN ? u : PN_NIL;
}
/* perl's $s++ magic (the p5inc method, lib/p5/p5number.c): a string of ASCII letters
 * followed by digits is incremented as a string ("az"++ = "ba"), everything else
 * numerically (numeric prefix + 1). ++e (the new value) is e = e.p5inc(); e++ (the old
 * value) stays AST_INC, whose MODE_P2 branch in core/compile.c calls p5inc on the old
 * value and keeps it as the expression. */
static PN p5_pinc_send(Potion *P, long lineno, PN line, PN e) {
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(e),
                potion_source(P, AST_MSG, PN_STR("p5inc"), PN_NIL, PN_NIL, lineno, line)),
                PN_NIL, PN_NIL, lineno, line);
}
static PN p5_pinc(Potion *P, long lineno, PN line, PN e) {
  PN asg = potion_source(P, AST_ASSIGN, e, p5_pinc_send(P, lineno, line, e), PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(asg), PN_NIL, PN_NIL, lineno, line);
}
/* $tied++ / ++$tied / --: one FETCH and one STORE (p5tincdec, lib/p5/p5tie.c); NIL when E is no tied scalar read */
static PN p5_tied_incdec(Potion *P, long lineno, PN line, PN e, int delta, int post) {
  PN w = e, v;
  while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1)
    w = PN_TUPLE_AT(PN_S(w, 0), 0);
  if (!(PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_MSG && PN_IS_STR(PN_S(w, 0)) && !strcmp(PN_STR_PTR(PN_S(w, 0)), "p5tfetch")))
    return PN_NIL;
  v = p5_var_msg(e);
  if (v == PN_NIL) return PN_NIL;
  return p5_fcall(P, lineno, line, "p5tincdec", PN_PUSH(PN_PUSH(PN_TUP(potion_source(P, AST_MSG, PN_S(v, 0), PN_NIL, PN_NIL, lineno, line)),
           potion_source(P, AST_VALUE, PN_NUM(delta), PN_NIL, PN_NIL, lineno, line)), potion_source(P, AST_VALUE, post ? PN_TRUE : PN_FALSE, PN_NIL, PN_NIL, lineno, line)));
}
/* ++($x = EXPR): the assignment runs, then the variable is incremented: $x = ($x = EXPR).p5inc() */
static PN p5_preinc_assign(Potion *P, long lineno, PN line, PN e) {
  PN as = p5_assign_node(e), sum;
  if (as == PN_NIL) as = e;   /* not an assignment: the plain pre-increment of an expression */
  sum = p5_pinc_send(P, lineno, line, potion_source(P, AST_EXPR, PN_TUP(as), PN_NIL, PN_NIL, lineno, line));
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, PN_IS_PTR(as) && PN_PART(as) == AST_ASSIGN ? PN_S(as, 0) : as, sum, PN_NIL, lineno, line)),
                       PN_NIL, PN_NIL, lineno, line);   /* an EXPR: a bare ASSIGN in an argument list is a named argument */
}
/* defined($k = each %h): the right side of an assignment argument is in scalar context (the key, not the pair).
 * The assignment sits under (..) / EXPR wrappers; p5_cond rewrites the ASSIGN node in place. */
static PN p5_defined_arg(Potion *P, long lineno, PN line, PN e) {
  PN u = p5_unparen(P, e);
  if (p5_is_callish(u)) return p5_want_wrap(P, lineno, line, u); /* defined(f()): scalar context, an empty list result is undef */
  while (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && (PN_PART(u) == AST_EXPR || PN_PART(u) == AST_LIST) && PN_IS_TUPLE(PN_S(u, 0)) &&
         PN_TUPLE_LEN(PN_S(u, 0)) == 1)
    u = PN_TUPLE_AT(PN_S(u, 0), 0);
  if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_ASSIGN) {
    p5_cond(P, lineno, line, u);
    /* `defined(my $y = 5)`: the argument is a bare ASSIGN (myassign), whose value is lost as an operand; as (..) it is an EXPR */
    if (u == e) return potion_source(P, AST_EXPR, PN_TUP(e), PN_NIL, PN_NIL, lineno, line);
  }
  return e;
}
/* bare `each` / `keys` / `values` (no %h / @a operand): perl dies with
 * "Not enough arguments for each"; the other named unary operators operate on $_ */
static PN p5_bare_unary(Potion *P, long lineno, PN line, PN u) {
  PN un = PN_S(u, 0);
  const char *nm = PN_IS_STR(un) ? PN_STR_PTR(un) : 0;
  if (nm && (!strcmp(nm, "keys") || !strcmp(nm, "values") || !strcmp(nm, "p5each"))) {
    char buf[64];
    snprintf(buf, sizeof buf, "Not enough arguments for %s", !strcmp(nm, "p5each") ? "each" : nm);
    return potion_source(P, AST_EXPR,
                         PN_PUSH(PN_TUP(p5_str_value(P, PN_STRN(buf, (int)strlen(buf)))),
                                 potion_source(P, AST_MSG, PN_STR("die"), PN_NIL, PN_NIL, lineno, line)),
                         PN_NIL, PN_NIL, lineno, line);
  }
  int sp = nm && (!strcmp(nm, "shift") || !strcmp(nm, "pop"));
  return potion_source(P, AST_EXPR,
                       PN_PUSH(PN_TUP(potion_source(P, AST_MSG, PN_STR(sp ? "@_" : "$_"), PN_NIL, PN_NIL, lineno, line)), u),
                       PN_NIL, PN_NIL, lineno, line);
}
/* require threads / use threads: p2 is a Perl without thread support, like a Perl built
 * without ithreads — perl dies "This Perl not built to support threads" and the
 * `eval {require threads; 1}` guard of the threads SKIP blocks goes false (op/reset.t).
 * The other natively provided modules (p5_native_module) are no-ops. */
static PN p5_modname_stmt(Potion *P, long lineno, PN line, PN name, int no) {
  if (!no && PN_IS_STR(name)) {
    const char *s = PN_STR_PTR(name);
    int l = PN_STR_LEN(name);
    if ((l == 7 && !memcmp(s, "threads", 7)) || (l == 15 && !memcmp(s, "threads::shared", 15))) {
      static char msg[] = "This Perl not built to support threads";
      PN v = p5_str_value(P, PN_STRN(msg, (int)strlen(msg)));
      return potion_source(P, AST_EXPR,
               PN_TUP(potion_source(P, AST_MSG, PN_STR("die"),
                        potion_source(P, AST_LIST, PN_TUP(v), PN_NIL, PN_NIL, lineno, line),
                        PN_NIL, lineno, line)),
               PN_NIL, PN_NIL, lineno, line);
    }
    if (l == 8 && !memcmp(s, "warnings", 8)) /* use warnings: the run-time warnings of the natives are on (not lexical) */
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5warnings"),
               potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, PN_NUM(1), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
               PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  }
  return PN_TUP0();
}
/* use Module LIST / require Module: Module.pm found in @INC (the loader path, -I, use lib) is parsed
 * into the program at this place, once per program; p2's own modules (p5_builtin_mods) win over the ones of perl's
 * library, the pragmas p2 provides natively (p5_native_module) are never loaded, a missing module dies like perl
 * (p5_use_missing: at parse time for use/no, p5_require_missing: at run time for require). `use` then imports:
 * p5import(Module, PKG, \@Module::EXPORT, \@Module::EXPORT_OK, \%Module::EXPORT_TAGS, [LIST])
 * (lib/p5/p5oo.c, Exporter semantics or Module->import), except for `use Module ()`.
 * A module whose source calls XSLoader::load / bootstrap is booted before it is parsed
 * (p5xsload, lib/p5/p5xs.c), so that calls of its XSUBs in the package are qualified. */
static char p5_mods_loaded[128][96];
static char p5_mods_loading[32][96]; /* the modules being parsed (a cycle of requires) */
static int p5_mods_loading_n;
/* a module p2 cannot parse is no error: `use Module` stays the no-op it was before modules were
 * loaded (with a warning); p5_synfail records the error instead of exiting while the module itself is
 * parsed (p5_soft_parse is its p5_parse_depth: an eval STRING of a BEGIN block still sets $@) */
static int p5_mods_n;
/* the XSUBs booted at parse time: a lobby global each, so \&name is a registry lookup (p5_code_ref) */
static char p5_xsnames[1024][96];
static int p5_xsnames_n;
static int p5_is_xsname(const char *name, long len) {
  int i;
  for (i = 0; i < p5_xsnames_n; i++) if (!strncmp(p5_xsnames[i], name, len) && p5_xsnames[i][len] == 0) return 1;
  return 0;
}
static void p5_xs_note(Potion *P, PN names) {
  PN_SIZE i;
  for (i = 0; PN_IS_TUPLE(names) && i < PN_TUPLE_LEN(names); i++) {
    PN nm = PN_TUPLE_AT(names, i);
    long len = PN_STR_LEN(nm);
    p5_note_subc(PN_STR_PTR(nm), len);
    { /* an XSUB prototype with a $ slot (NFC $x eq $y is NFC($x) eq $y): noted like `sub NAME ($)`, also under the unqualified name the module exports */
      PN tab = potion_send(P->lobby, PN_STR("%P5::PROTO")), pr = PN_IS_TABLE(tab) ? potion_table_at(P, PN_NIL, tab, nm) : PN_NIL;
      if (PN_IS_STR(pr)) {
        const char *q = PN_STR_PTR(nm), *u = strrchr(q, ':');
        char pb[16];
        snprintf(pb, sizeof pb, "%s", PN_STR_PTR(pr));
        p5_note_proto("", q, len, pb, (long)strlen(pb));
        if (u) { u++; p5_note_proto("", u, (long)strlen(u), pb, (long)strlen(pb)); }
      }
    }
    if (len < 96 && p5_xsnames_n < 1024 && !p5_is_xsname(PN_STR_PTR(nm), len)) {
      memcpy(p5_xsnames[p5_xsnames_n], PN_STR_PTR(nm), len);
      p5_xsnames[p5_xsnames_n++][len] = 0;
    }
  }
}
static void p5_xs_preload(Potion *P, const char *src, const char *mod) {
  const char *p = src;
  if (!strstr(src, "XSLoader") && !strstr(src, "bootstrap")) return;
  p5_note_args(P);
  p5_xs_note(P, potion_send(P->lobby, PN_STR("p5xsload"), potion_str(P, mod), PN_TRUE));
  while ((p = strstr(p, "XSLoader::load"))) { /* XSLoader::load('Other::Module', ...) */
    char other[96];
    size_t n = 0;
    p += 14;
    while (*p == ' ' || *p == '(' || *p == '\t') p++;
    if (*p != '\'' && *p != '"') continue;
    p++;
    while (n < sizeof other - 1 && (isalnum((unsigned char)*p) || *p == '_' || *p == ':')) other[n++] = *p++;
    other[n] = 0;
    if (!n || !strcmp(other, mod)) continue;
    p5_xs_note(P, potion_send(P->lobby, PN_STR("p5xsload"), potion_str(P, other), PN_TRUE));
  }
}
/* the prescan of a module's source does not look for its own use lines (pod examples) */
static const char *p5_builtin_module(const char *rel);
static int p5_in_perl5_lib(const char *path);
static void p5_prescan_use_xs(Potion *P, const char *mod) {
  char rel[128], *path, *src = NULL;
  const char *s, *bsrc = NULL;
  char *d;
  long sz = 0;
  for (s = mod, d = rel; *s && d < rel + sizeof rel - 4; s++) {
    if (s[0] == ':' && s[1] == ':') { *d++ = '/'; s++; } else *d++ = *s;
  }
  strcpy(d, ".pm");
  path = potion_find_require(P, rel);
  if (path && p5_builtin_module(rel) && p5_in_perl5_lib(path)) { free(path); path = NULL; } /* p2's own module wins over perl's */
  if (!path) { /* p2's own module of the name (List::Util, ..): its block subs and prototypes too */
    bsrc = p5_builtin_module(rel);
    if (!bsrc) return;
    sz = (long)strlen(bsrc);
    src = malloc(sz + 1);
    if (src) memcpy(src, bsrc, sz + 1);
  } else {
    FILE *fp = fopen(path, "rb");
    free(path);
    if (!fp) return;
    fseek(fp, 0, SEEK_END); sz = ftell(fp); fseek(fp, 0, SEEK_SET);
    src = malloc(sz + 1);
    if (src && fread(src, 1, sz, fp) != (size_t)sz) { free(src); src = NULL; }
    fclose(fp);
    if (src) src[sz] = 0;
  }
  if (src) {
    int i, n0 = p5_protos_n, ml = (int)strlen(mod);
    if (!bsrc && (strstr(src, "XSLoader") || strstr(src, "bootstrap"))) p5_xs_preload(P, src, mod);
    p5_prescan_busy++;
    p5_prescan_subs(P, src, sz); /* the prototypes of the module's subs (sub FCD ($) {..}, sub first (&@) {..}), also under the names it exports */
    p5_prescan_busy--;
    for (i = n0; i < p5_protos_n; i++)
      if (!strncmp(p5_proto_names[i], mod, ml) && p5_proto_names[i][ml] == ':' && p5_proto_names[i][ml + 1] == ':' && !strchr(p5_proto_names[i] + ml + 2, ':')) {
        char pb[16];
        snprintf(pb, sizeof pb, "%s", p5_protos[i]);
        p5_note_proto("", p5_proto_names[i] + ml + 2, (long)strlen(p5_proto_names[i] + ml + 2), pb, (long)strlen(pb));
      }
  }
  free(src);
}
/* \&name: the sub itself, from the registry (p5subref): a sub defined inside another sub (`*X::y = sub {..}`
 * assigns a local of that sub), an XSUB or a sub that is a lobby global (a bare message send would call it)
 * are found by name too */
static PN p5_code_ref(Potion *P, long lineno, PN line, PN name) {
  PN m;
  p5_coderef_name = 1;
  m = p5_qualify_call(P, potion_source(P, AST_MSG, name, PN_NIL, PN_NIL, lineno, line));
  p5_coderef_name = 0;
  p5_autoload_call(P, m); /* \&f of a name no sub has, with a sub AUTOLOAD: a reference to the stub */
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5subref"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))), p5_str_value(P, PN_S(m, 0))),
                         PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* p2's own modules: used when @INC has no file of the name (roast5 sets @INC = '../lib'). Pure perl, parsed like a .pm file.
   List::Util, Scalar::Util, Data::Dumper, Benchmark and the POSIX subset stand in for perl's XS modules (p2 cannot load perl's XS .so files);
   Tie::Hash, Tie::Array and Tie::Scalar (with their Std classes) follow perl's, FIRSTKEY/NEXTKEY take the key explicitly (p2 calls them
   without scalar context). They win over the modules of perl's library (P2_PERL5_INC): Carp (perl's needs @DB::args and the
   context of caller in a ternary; a frame shows no arguments here), Cwd and Time::HiRes (XS in perl, natives p5getcwd,
   p5realpath, p5hirestime, p5hiressleep here), Test::More / Test::Simple / Test::Builder (perl's use the Test2 framework,
   which p2 cannot parse yet; the output follows Test::More: "#   Failed test" diagnostics, the exit status is the number
   of failures) */
static const struct { const char *rel, *src; } p5_builtin_mods[] = {
  { "version.pm",
    "package version;\n"
    "# p2's version module: the validation is perl's (p5verscan, lib/p5/p5version.c), objects are hashes\n"
    "our $VERSION = '0.9929';\n"
    "our $CLASS = 'version';\n"
    "our $STRICT = qr/(?:v(?:0|[1-9][0-9]*)(?:\\.[0-9]{1,3}){2,}|(?:0|[1-9][0-9]*)(?:\\.[0-9]+)?)/;\n"
    "our $LAX = qr/(?:v[0-9]+(?:(?:\\.[0-9]+)+(?:_[0-9]+)?)?|[0-9]+(?:\\.[0-9]+){2,}(?:_[0-9]+)?|[0-9]*\\.[0-9]+(?:_[0-9]+)?|[0-9]+\\.?(?:_[0-9]+)?|undef)/;\n"
    "use overload '\"\"' => \\&stringify, '0+' => \\&numify, 'cmp' => \\&vcmp, '<=>' => \\&vcmp, 'bool' => \\&vbool, fallback => 1;\n"
    "sub import {\n"
    "  my $pkg = caller;\n"
    "  no strict 'refs';\n"
    "  *{\"${pkg}::qv\"} = \\&qv unless defined &{\"${pkg}::qv\"};\n"
    "}\n"
    "sub is_strict { defined $_[0] && p5verscan($_[0], 1) eq '' }\n"
    "sub is_lax { defined $_[0] && ($_[0] eq 'undef' || p5verscan($_[0], 0) eq '') }\n"
    "sub _vstr { my $s = shift; return $s if $s =~ /\\A[\\x20-\\x7e]*\\z/; 'v' . join('.', map { ord } split //, $s) }\n"
    "sub new {\n"
    "  my ($class, $v) = @_;\n"
    "  $class = ref($class) || $class;\n"
    "  $v = 'undef' if @_ > 1 && !defined $v;\n"
    "  return bless { original => '0', version => [0] }, $class if @_ < 2;\n"
    "  my $s = _vstr(\"$v\");\n"
    "  $s =~ s/\\A\\s+//; $s =~ s/\\s+\\z//;\n"
    "  return bless { original => $s, version => [0] }, $class if $s eq 'undef' || $s eq '';\n"
    "  my $e = p5verscan($s, 0);\n"
    "  if ($e ne '') { my (undef, $f, $l) = caller(0); die \"$e at $f line $l.\\n\" }\n"
    "  my $self = bless { original => $s }, $class;\n"
    "  my $t = $s;\n"
    "  $self->{alpha} = 1 if $t =~ /_/;\n"
    "  $t =~ s/_//g;\n"
    "  if ($t =~ /\\Av/ || ($t =~ tr/.//) > 1) {\n"
    "    $t =~ s/\\Av//;\n"
    "    $self->{qv} = 1;\n"
    "    $self->{version} = [ map { 0 + $_ } split /\\./, $t ];\n"
    "    push @{$self->{version}}, 0 while @{$self->{version}} < 3;\n"
    "  } else {\n"
    "    my ($i, $f) = split /\\./, $t, 2;\n"
    "    $f = '' unless defined $f;\n"
    "    my @v = (0 + ($i eq '' ? 0 : $i));\n"
    "    while (length $f) { my $g = substr($f, 0, 3); $f = length($f) > 3 ? substr($f, 3) : ''; $g .= '0' x (3 - length $g); push @v, 0 + $g }\n"
    "    $self->{version} = \\@v;\n"
    "  }\n"
    "  $self;\n"
    "}\n"
    "sub parse { my $class = shift; $class->new(@_) }\n"
    "sub declare { my $class = shift; $class = ref($class) || $class; my $v = qv(@_); bless $v, $class }\n"
    "sub qv { my $v = shift; $v = shift if @_ && (ref($v) || $v eq 'version'); my $o = version->new($v); return $o if $o->{qv};\n"
    "  my $s = \"$v\"; $s = \"v$s\" unless $s =~ /\\Av/; version->new($s) }\n"
    "sub is_qv { $_[0]{qv} ? 1 : 0 }\n"
    "sub is_alpha { $_[0]{alpha} ? 1 : 0 }\n"
    "sub stringify { my $s = shift; exists $s->{original} ? $s->{original} : $s->{qv} ? $s->normal : $s->numify }\n"
    "sub numify { my $s = shift; my @v = @{$s->{version}}; my $n = shift(@v) . '.'; $n .= sprintf('%03d', $_) for @v; $n .= '000' unless @v; $n }\n"
    "sub normal { my $s = shift; my @v = @{$s->{version}}; push @v, 0 while @v < 3; 'v' . join('.', @v) }\n"
    "sub vbool { my $s = shift; grep { $_ } @{$s->{version}} }\n"
    "sub vcmp {\n"
    "  my ($l, $r, $swap) = @_;\n"
    "  $r = ref($l)->new($r) unless ref($r) && eval { $r->isa('version') };\n"
    "  my @a = @{$l->{version}}; my @b = @{$r->{version}};\n"
    "  my $c = 0;\n"
    "  for my $i (0 .. ($#a > $#b ? $#a : $#b)) { $c = ($a[$i] || 0) <=> ($b[$i] || 0); last if $c }\n"
    "  $swap ? -$c : $c;\n"
    "}\n"
    "1;\n" },
  { "File/Spec.pm",
    "package File::Spec;\n"
    "sub devnull { return $^O eq 'MSWin32' ? 'nul' : '/dev/null'; }\n"
    "sub curdir { return '.'; }\n"
    "sub updir { return '..'; }\n"
    "sub rootdir { return '/'; }\n"
    "sub case_tolerant { return 0; }\n"
    "sub tmpdir {\n"
    "    my $d = $ENV{TMPDIR};\n"
    "    return $d if defined $d && length($d) && -d $d;\n"
    "    return '/tmp';\n"
    "}\n"
    "sub canonpath {\n"
    "    my ($self, $path) = @_;\n"
    "    return $path unless defined $path;\n"
    "    $path =~ s|/{2,}|/|g;\n"
    "    $path =~ s{(?:/\\.)+(?:/|\\z)}{/}g;\n"
    "    $path =~ s|^(?:\\./)+||s unless $path eq \"./\";\n"
    "    $path =~ s|^/(?:\\.\\./)+|/|;\n"
    "    $path =~ s|^/\\.\\.$|/|;\n"
    "    $path =~ s|/\\z|| unless $path eq \"/\";\n"
    "    return $path;\n"
    "}\n"
    "sub catdir {\n"
    "    my $self = shift;\n"
    "    return $self->canonpath(join('/', @_, ''));\n"
    "}\n"
    "sub catfile {\n"
    "    my $self = shift;\n"
    "    my $file = $self->canonpath(pop @_);\n"
    "    return $file unless @_;\n"
    "    my $dir = $self->catdir(@_);\n"
    "    $dir .= '/' unless substr($dir, -1) eq '/';\n"
    "    return $dir . $file;\n"
    "}\n"
    "sub file_name_is_absolute {\n"
    "    my ($self, $file) = @_;\n"
    "    return $file =~ m{^/} ? 1 : 0;\n"
    "}\n"
    "sub splitdir {\n"
    "    my ($self, $dirs) = @_;\n"
    "    return split m{/}, $dirs, -1;\n"
    "}\n"
    "sub splitpath {\n"
    "    my ($self, $path, $nofile) = @_;\n"
    "    my ($volume, $directory, $file) = ('', '', '');\n"
    "    if ($nofile) { $directory = $path; }\n"
    "    else {\n"
    "        $path =~ m{^ ( (?: .* / (?: \\.\\.?\\z )? )? ) ([^/]*) }xs;\n"
    "        $directory = $1;\n"
    "        $file = $2;\n"
    "    }\n"
    "    return ($volume, $directory, $file);\n"
    "}\n"
    "sub catpath {\n"
    "    my ($self, $volume, $directory, $file) = @_;\n"
    "    if ($directory ne '' && $file ne '' && substr($directory, -1) ne '/' && substr($file, 0, 1) ne '/') {\n"
    "        $directory .= \"/$file\";\n"
    "    } else {\n"
    "        $directory .= $file;\n"
    "    }\n"
    "    return $directory;\n"
    "}\n"
    "sub no_upwards {\n"
    "    my $self = shift;\n"
    "    return grep { !/^\\.{1,2}\\z/s } @_;\n"
    "}\n"
    "sub path {\n"
    "    my $p = defined $ENV{PATH} ? $ENV{PATH} : '';\n"
    "    return map { $_ eq '' ? '.' : $_ } split /:/, $p, -1;\n"
    "}\n"
    "sub rel2abs {\n"
    "    my ($self, $path, $base) = @_;\n"
    "    return $self->canonpath($path) if $self->file_name_is_absolute($path);\n"
    "    if (!defined $base || $base eq '') {\n"
    "        $base = `pwd`;\n"
    "        chomp $base;\n"
    "    }\n"
    "    return $self->catdir($base, $path);\n"
    "}\n"
    "1;\n" },
  { "Errno.pm",
    "package Errno;\n"
    "our @EXPORT_OK = qw(EPERM ENOENT ESRCH EINTR EIO ENXIO E2BIG ENOEXEC EBADF ECHILD EAGAIN ENOMEM EACCES EFAULT EBUSY EEXIST EXDEV ENODEV ENOTDIR EISDIR EINVAL ENFILE EMFILE ENOTTY EFBIG\n"
    "  ENOSPC ESPIPE EROFS EMLINK EPIPE EDOM ERANGE ENOTEMPTY ENAMETOOLONG ELOOP ENOSYS EWOULDBLOCK EINPROGRESS ECONNREFUSED ETIMEDOUT ENOTSOCK EADDRINUSE ECONNRESET EDEADLK ENOLCK EILSEQ EOVERFLOW ENOTSUP EOPNOTSUPP ETXTBSY);\n"
    "our %EXPORT_TAGS = (POSIX => [@EXPORT_OK]);\n"
    "sub EPERM () { p5errnum('EPERM') }\n"
    "sub ENOENT () { p5errnum('ENOENT') }\n"
    "sub ESRCH () { p5errnum('ESRCH') }\n"
    "sub EINTR () { p5errnum('EINTR') }\n"
    "sub EIO () { p5errnum('EIO') }\n"
    "sub ENXIO () { p5errnum('ENXIO') }\n"
    "sub E2BIG () { p5errnum('E2BIG') }\n"
    "sub ENOEXEC () { p5errnum('ENOEXEC') }\n"
    "sub EBADF () { p5errnum('EBADF') }\n"
    "sub ECHILD () { p5errnum('ECHILD') }\n"
    "sub EAGAIN () { p5errnum('EAGAIN') }\n"
    "sub ENOMEM () { p5errnum('ENOMEM') }\n"
    "sub EACCES () { p5errnum('EACCES') }\n"
    "sub EFAULT () { p5errnum('EFAULT') }\n"
    "sub EBUSY () { p5errnum('EBUSY') }\n"
    "sub EEXIST () { p5errnum('EEXIST') }\n"
    "sub EXDEV () { p5errnum('EXDEV') }\n"
    "sub ENODEV () { p5errnum('ENODEV') }\n"
    "sub ENOTDIR () { p5errnum('ENOTDIR') }\n"
    "sub EISDIR () { p5errnum('EISDIR') }\n"
    "sub EINVAL () { p5errnum('EINVAL') }\n"
    "sub ENFILE () { p5errnum('ENFILE') }\n"
    "sub EMFILE () { p5errnum('EMFILE') }\n"
    "sub ENOTTY () { p5errnum('ENOTTY') }\n"
    "sub EFBIG () { p5errnum('EFBIG') }\n"
    "sub ENOSPC () { p5errnum('ENOSPC') }\n"
    "sub ESPIPE () { p5errnum('ESPIPE') }\n"
    "sub EROFS () { p5errnum('EROFS') }\n"
    "sub EMLINK () { p5errnum('EMLINK') }\n"
    "sub EPIPE () { p5errnum('EPIPE') }\n"
    "sub EDOM () { p5errnum('EDOM') }\n"
    "sub ERANGE () { p5errnum('ERANGE') }\n"
    "sub ENOTEMPTY () { p5errnum('ENOTEMPTY') }\n"
    "sub ENAMETOOLONG () { p5errnum('ENAMETOOLONG') }\n"
    "sub ELOOP () { p5errnum('ELOOP') }\n"
    "sub ENOSYS () { p5errnum('ENOSYS') }\n"
    "sub EWOULDBLOCK () { p5errnum('EWOULDBLOCK') }\n"
    "sub EINPROGRESS () { p5errnum('EINPROGRESS') }\n"
    "sub ECONNREFUSED () { p5errnum('ECONNREFUSED') }\n"
    "sub ETIMEDOUT () { p5errnum('ETIMEDOUT') }\n"
    "sub ENOTSOCK () { p5errnum('ENOTSOCK') }\n"
    "sub EADDRINUSE () { p5errnum('EADDRINUSE') }\n"
    "sub ECONNRESET () { p5errnum('ECONNRESET') }\n"
    "sub EDEADLK () { p5errnum('EDEADLK') }\n"
    "sub ENOLCK () { p5errnum('ENOLCK') }\n"
    "sub EILSEQ () { p5errnum('EILSEQ') }\n"
    "sub EOVERFLOW () { p5errnum('EOVERFLOW') }\n"
    "sub ENOTSUP () { p5errnum('ENOTSUP') }\n"
    "sub EOPNOTSUPP () { p5errnum('EOPNOTSUPP') }\n"
    "sub ETXTBSY () { p5errnum('ETXTBSY') }\n"
    "1;\n" },
  { "File/Spec/Functions.pm",
    "package File::Spec::Functions;\n"
    "require File::Spec;\n"
    "our @EXPORT = qw(canonpath catdir catfile curdir rootdir updir no_upwards file_name_is_absolute path);\n"
    "our @EXPORT_OK = qw(devnull tmpdir splitpath splitdir catpath rel2abs case_tolerant);\n"
    "our %EXPORT_TAGS = (ALL => [@EXPORT, @EXPORT_OK]);\n"
    "sub canonpath { return File::Spec->canonpath(@_); }\n"
    "sub catdir { return File::Spec->catdir(@_); }\n"
    "sub catfile { return File::Spec->catfile(@_); }\n"
    "sub curdir { return File::Spec->curdir(@_); }\n"
    "sub rootdir { return File::Spec->rootdir(@_); }\n"
    "sub updir { return File::Spec->updir(@_); }\n"
    "sub no_upwards { return File::Spec->no_upwards(@_); }\n"
    "sub file_name_is_absolute { return File::Spec->file_name_is_absolute(@_); }\n"
    "sub path { return File::Spec->path(@_); }\n"
    "sub devnull { return File::Spec->devnull(@_); }\n"
    "sub tmpdir { return File::Spec->tmpdir(@_); }\n"
    "sub splitpath { return File::Spec->splitpath(@_); }\n"
    "sub splitdir { return File::Spec->splitdir(@_); }\n"
    "sub catpath { return File::Spec->catpath(@_); }\n"
    "sub rel2abs { return File::Spec->rel2abs(@_); }\n"
    "sub case_tolerant { return File::Spec->case_tolerant(@_); }\n"
    "1;\n" },
  { "Fcntl.pm",
    "package Fcntl;\n"
    "our @EXPORT = qw(FD_CLOEXEC F_DUPFD F_GETFD F_GETFL F_GETLK F_SETFD F_SETFL F_SETLK F_SETLKW F_RDLCK F_UNLCK F_WRLCK\n"
    "  O_ACCMODE O_APPEND O_CREAT O_EXCL O_NOCTTY O_NONBLOCK O_RDONLY O_RDWR O_TRUNC O_WRONLY O_NDELAY O_SYNC O_DIRECTORY O_NOFOLLOW O_BINARY O_TEXT);\n"
    "our @EXPORT_OK = qw(LOCK_SH LOCK_EX LOCK_NB LOCK_UN SEEK_SET SEEK_CUR SEEK_END\n"
    "  S_IFMT S_IFSOCK S_IFLNK S_IFREG S_IFBLK S_IFDIR S_IFCHR S_IFIFO S_ISUID S_ISGID S_ISVTX\n"
    "  S_IRWXU S_IRUSR S_IWUSR S_IXUSR S_IRWXG S_IRGRP S_IWGRP S_IXGRP S_IRWXO S_IROTH S_IWOTH S_IXOTH S_IREAD S_IWRITE S_IEXEC\n"
    "  S_ISREG S_ISDIR S_ISLNK S_ISSOCK S_ISBLK S_ISCHR S_ISFIFO S_IMODE S_IFMT);\n"
    "our %EXPORT_TAGS = (\n"
    "  flock => [qw(LOCK_SH LOCK_EX LOCK_NB LOCK_UN)],\n"
    "  seek => [qw(SEEK_SET SEEK_CUR SEEK_END)],\n"
    "  mode => [qw(S_IFMT S_IFSOCK S_IFLNK S_IFREG S_IFBLK S_IFDIR S_IFCHR S_IFIFO S_ISUID S_ISGID S_ISVTX\n"
    "    S_IRWXU S_IRUSR S_IWUSR S_IXUSR S_IRWXG S_IRGRP S_IWGRP S_IXGRP S_IRWXO S_IROTH S_IWOTH S_IXOTH S_IREAD S_IWRITE S_IEXEC\n"
    "    S_ISREG S_ISDIR S_ISLNK S_ISSOCK S_ISBLK S_ISCHR S_ISFIFO S_IMODE)],\n"
    "  Fcompat => [qw(FAPPEND FASYNC FCREAT FDEFER FDSYNC FEXCL FLARGEFILE FNDELAY FNONBLOCK FRSYNC FSYNC FTRUNC)],\n"
    ");\n"
    "sub FD_CLOEXEC () { 1 }\n"
    "sub F_DUPFD () { 0 }\n"
    "sub F_GETFD () { 1 }\n"
    "sub F_SETFD () { 2 }\n"
    "sub F_GETFL () { 3 }\n"
    "sub F_SETFL () { 4 }\n"
    "sub F_GETLK () { 5 }\n"
    "sub F_SETLK () { 6 }\n"
    "sub F_SETLKW () { 7 }\n"
    "sub F_RDLCK () { 0 }\n"
    "sub F_WRLCK () { 1 }\n"
    "sub F_UNLCK () { 2 }\n"
    "sub O_RDONLY () { 0 }\n"
    "sub O_WRONLY () { 1 }\n"
    "sub O_RDWR () { 2 }\n"
    "sub O_ACCMODE () { 3 }\n"
    "sub O_CREAT () { 64 }\n"
    "sub O_EXCL () { 128 }\n"
    "sub O_NOCTTY () { 256 }\n"
    "sub O_TRUNC () { 512 }\n"
    "sub O_APPEND () { 1024 }\n"
    "sub O_NONBLOCK () { 2048 }\n"
    "sub O_NDELAY () { 2048 }\n"
    "sub O_SYNC () { 1052672 }\n"
    "sub O_DIRECTORY () { 65536 }\n"
    "sub O_NOFOLLOW () { 131072 }\n"
    "sub O_BINARY () { 0 }\n"
    "sub O_TEXT () { 0 }\n"
    "sub LOCK_SH () { 1 }\n"
    "sub LOCK_EX () { 2 }\n"
    "sub LOCK_NB () { 4 }\n"
    "sub LOCK_UN () { 8 }\n"
    "sub SEEK_SET () { 0 }\n"
    "sub SEEK_CUR () { 1 }\n"
    "sub SEEK_END () { 2 }\n"
    "sub S_IFMT { @_ ? $_[0] & 61440 : 61440 }\n"
    "sub S_IFSOCK () { 49152 }\n"
    "sub S_IFLNK () { 40960 }\n"
    "sub S_IFREG () { 32768 }\n"
    "sub S_IFBLK () { 24576 }\n"
    "sub S_IFDIR () { 16384 }\n"
    "sub S_IFCHR () { 8192 }\n"
    "sub S_IFIFO () { 4096 }\n"
    "sub S_ISUID () { 2048 }\n"
    "sub S_ISGID () { 1024 }\n"
    "sub S_ISVTX () { 512 }\n"
    "sub S_IRWXU () { 448 }\n"
    "sub S_IRUSR () { 256 }\n"
    "sub S_IWUSR () { 128 }\n"
    "sub S_IXUSR () { 64 }\n"
    "sub S_IRWXG () { 56 }\n"
    "sub S_IRGRP () { 32 }\n"
    "sub S_IWGRP () { 16 }\n"
    "sub S_IXGRP () { 8 }\n"
    "sub S_IRWXO () { 7 }\n"
    "sub S_IROTH () { 4 }\n"
    "sub S_IWOTH () { 2 }\n"
    "sub S_IXOTH () { 1 }\n"
    "sub S_IREAD () { 256 }\n"
    "sub S_IWRITE () { 128 }\n"
    "sub S_IEXEC () { 64 }\n"
    "sub S_IMODE { $_[0] & 4095 }\n"
    "sub S_ISREG { ($_[0] & 61440) == 32768 }\n"
    "sub S_ISDIR { ($_[0] & 61440) == 16384 }\n"
    "sub S_ISLNK { ($_[0] & 61440) == 40960 }\n"
    "sub S_ISSOCK { ($_[0] & 61440) == 49152 }\n"
    "sub S_ISBLK { ($_[0] & 61440) == 24576 }\n"
    "sub S_ISCHR { ($_[0] & 61440) == 8192 }\n"
    "sub S_ISFIFO { ($_[0] & 61440) == 4096 }\n"
    "1;\n" },
  { "Benchmark.pm",
    "package Benchmark;\n"
    "# p2's Benchmark: timeit, timethis, timethese, countit, cmpthese, timediff, timesum, timestr\n"
    "require Exporter;\n"
    "our @ISA = ('Exporter');\n"
    "our @EXPORT = qw(timeit timethis timethese timediff timestr);\n"
    "our @EXPORT_OK = qw(timesum cmpthese countit clearcache clearallcache disablecache enablecache);\n"
    "our %EXPORT_TAGS = (all => [@EXPORT, @EXPORT_OK]);\n"
    "our $VERSION = '1.25';\n"
    "our $Min_Count = 4;\n"
    "our $Min_CPU = 0.4;\n"
    "our $Default_Format = '5.2f';\n"
    "our $Default_Style = 'auto';\n"
    "sub clearcache {} sub clearallcache {} sub disablecache {} sub enablecache {}\n"
    "sub new { my @t = times; return bless [time, $t[0], $t[1], $t[2], $t[3], 0], $_[0]; }\n"
    "sub real  { $_[0]->[0] }\n"
    "sub iters { $_[0]->[5] }\n"
    "sub cpu_p { $_[0]->[1] + $_[0]->[2] }\n"
    "sub cpu_c { $_[0]->[3] + $_[0]->[4] }\n"
    "sub cpu_a { $_[0]->[1] + $_[0]->[2] + $_[0]->[3] + $_[0]->[4] }\n"
    "sub timediff {\n"
    "  my ($a, $b) = @_;\n"
    "  my @r = map { $a->[$_] - $b->[$_] } 0 .. 4;\n"
    "  return bless [@r, $a->[5] - $b->[5]], 'Benchmark';\n"
    "}\n"
    "sub timesum {\n"
    "  my ($a, $b) = @_;\n"
    "  my @r = map { $a->[$_] + $b->[$_] } 0 .. 5;\n"
    "  return bless [@r], 'Benchmark';\n"
    "}\n"
    "sub timestr {\n"
    "  my ($tr, $style, $f) = @_;\n"
    "  $style = $Default_Style unless defined $style && length $style;\n"
    "  return '' if $style eq 'none';\n"
    "  $f = $Default_Format unless defined $f;\n"
    "  my ($r, $pu, $ps, $cu, $cs, $n) = @$tr;\n"
    "  my ($pt, $ct, $tt) = ($tr->cpu_p, $tr->cpu_c, $tr->cpu_a);\n"
    "  $style = $ct > 0 ? 'all' : 'noc' if $style eq 'auto';\n"
    "  my $s;\n"
    "  if ($style eq 'all') {\n"
    "    $s = sprintf(\"%2d wallclock secs (%$f usr %$f sys + %$f cusr %$f csys = %$f CPU)\", $r, $pu, $ps, $cu, $cs, $tt);\n"
    "  } elsif ($style eq 'nop') {\n"
    "    $s = sprintf(\"%2d wallclock secs (%$f cusr + %$f csys = %$f CPU)\", $r, $cu, $cs, $ct);\n"
    "  } else {\n"
    "    $s = sprintf(\"%2d wallclock secs (%$f usr + %$f sys = %$f CPU)\", $r, $pu, $ps, $pt);\n"
    "  }\n"
    "  my $elapsed = $style eq 'nop' ? $ct : $pt;\n"
    "  $s .= sprintf(\" @ %$f/s (n=%d)\", $n / $elapsed, $n) if $n && $elapsed > 0;\n"
    "  return $s;\n"
    "}\n"
    "sub _code {\n"
    "  my $c = shift;\n"
    "  return $c if ref $c;\n"
    "  my $sub = eval \"package main; sub { $c }\";\n"
    "  die $@ if $@;\n"
    "  return $sub;\n"
    "}\n"
    "sub timeit {\n"
    "  my ($n, $code) = @_;\n"
    "  my $c = _code($code);\n"
    "  my $t0 = Benchmark->new;\n"
    "  my $i = 0;\n"
    "  while ($i < $n) { $c->(); $i++ }\n"
    "  my $t1 = Benchmark->new;\n"
    "  my $td = timediff($t1, $t0);\n"
    "  $td->[5] = $n;\n"
    "  return $td;\n"
    "}\n"
    "sub countit {\n"
    "  my ($tmax, $code) = @_;\n"
    "  $tmax = -$tmax if $tmax < 0;\n"
    "  $tmax = 3 unless $tmax;\n"
    "  my $c = _code($code);\n"
    "  my $n = 1;\n"
    "  my $tot;\n"
    "  while (1) {\n"
    "    my $t = timeit($n, $c);\n"
    "    $tot = $tot ? timesum($tot, $t) : $t;\n"
    "    last if $tot->cpu_p >= $tmax;\n"
    "    $n *= 2 if $t->cpu_p < 0.2;\n"
    "  }\n"
    "  return $tot;\n"
    "}\n"
    "sub timethis {\n"
    "  my ($n, $code, $title, $style) = @_;\n"
    "  $n = 0 unless defined $n;\n"
    "  my $t = $n > 0 ? timeit($n, $code) : countit($n < 0 ? -$n : 3, $code);\n"
    "  $title = \"timethis $n\" unless defined $title;\n"
    "  $style = $Default_Style unless defined $style && length $style;\n"
    "  print sprintf(\"%10s: \", $title), timestr($t, $style), \"\\n\" unless $style eq 'none';\n"
    "  return $t;\n"
    "}\n"
    "sub timethese {\n"
    "  my ($n, $alt, $style) = @_;\n"
    "  $style = $Default_Style unless defined $style && length $style;\n"
    "  my @names = sort keys %$alt;\n"
    "  unless ($style eq 'none') {\n"
    "    print $n > 0 ? \"Benchmark: timing $n iterations of \" : \"Benchmark: running \";\n"
    "    print join(', ', @names), \"...\\n\";\n"
    "  }\n"
    "  my %r;\n"
    "  $r{$_} = timethis($n, $alt->{$_}, $_, $style) for @names;\n"
    "  return \\%r;\n"
    "}\n"
    "sub _rate {\n"
    "  my $t = shift;\n"
    "  my $e = $t->cpu_p;\n"
    "  return $e > 0 ? $t->iters / $e : 0;\n"
    "}\n"
    "sub _fmt_rate {\n"
    "  my $r = shift;\n"
    "  return $r >= 100 ? sprintf(\"%.0f/s\", $r) : $r >= 10 ? sprintf(\"%.1f/s\", $r)\n"
    "       : $r >= 1 ? sprintf(\"%.2f/s\", $r) : sprintf(\"%.3f/s\", $r);\n"
    "}\n"
    "sub cmpthese {\n"
    "  my ($results, $style);\n"
    "  if (ref $_[0]) { ($results, $style) = @_ }\n"
    "  else { $results = timethese($_[0], $_[1], $_[2]); $style = $_[2] }\n"
    "  $style = '' unless defined $style;\n"
    "  my @names = sort { _rate($results->{$a}) <=> _rate($results->{$b}) } keys %$results;\n"
    "  my @rows = (['', 'Rate', @names]);\n"
    "  for my $r (@names) {\n"
    "    my $rr = _rate($results->{$r});\n"
    "    my @row = ($r, _fmt_rate($rr));\n"
    "    for my $c (@names) {\n"
    "      if ($c eq $r) { push @row, '--'; next }\n"
    "      my $rc = _rate($results->{$c});\n"
    "      push @row, $rc > 0 ? sprintf(\"%.0f%%\", 100 * $rr / $rc - 100) : '--';\n"
    "    }\n"
    "    push @rows, \\@row;\n"
    "  }\n"
    "  return \\@rows if $style eq 'none';\n"
    "  my @w;\n"
    "  for my $row (@rows) {\n"
    "    for my $i (0 .. $#$row) { my $l = length $row->[$i]; $w[$i] = $l if !defined $w[$i] || $l > $w[$i] }\n"
    "  }\n"
    "  for my $row (@rows) {\n"
    "    print join(' ', map { sprintf(\"%*s\", $w[$_], $row->[$_]) } 0 .. $#$row), \"\\n\";\n"
    "  }\n"
    "  return \\@rows;\n"
    "}\n"
    "1;\n" },
  { "List/Util.pm",
    "package List::Util;\n"
    "our @EXPORT_OK = qw(first any all none notall sum sum0 product max min maxstr minstr reduce reductions shuffle uniq uniqnum uniqstr pairs unpairs pairkeys pairvalues pairmap pairgrep head tail zip mesh);\n"
    "sub first(&@) { my $code = shift; for (@_) { return $_ if $code->() } return undef }\n"
    "sub any(&@) { my $code = shift; for (@_) { return 1 if $code->() } return '' }\n"
    "sub all(&@) { my $code = shift; for (@_) { return '' unless $code->() } return 1 }\n"
    "sub none(&@) { my $code = shift; for (@_) { return '' if $code->() } return 1 }\n"
    "sub notall(&@) { my $code = shift; for (@_) { return 1 unless $code->() } return '' }\n"
    "sub sum { return undef unless @_; my $s = 0; $s += $_ for @_; $s }\n"
    "sub sum0 { my $s = 0; $s += $_ for @_; $s }\n"
    "sub product { my $p = 1; $p *= $_ for @_; $p }\n"
    "sub max { return undef unless @_; my $m = shift; for (@_) { $m = $_ if $_ > $m } $m }\n"
    "sub min { return undef unless @_; my $m = shift; for (@_) { $m = $_ if $_ < $m } $m }\n"
    "sub maxstr { return undef unless @_; my $m = shift; for (@_) { $m = $_ if $_ gt $m } $m }\n"
    "sub minstr { return undef unless @_; my $m = shift; for (@_) { $m = $_ if $_ lt $m } $m }\n"
    "sub reduce(&@) {\n"
    "  my $code = shift;\n"
    "  return undef unless @_;\n"
    "  my $acc = shift;\n"
    "  for my $x (@_) { $a = $acc; $b = $x; $acc = $code->() }\n"
    "  return $acc;\n"
    "}\n"
    "sub reductions(&@) {\n"
    "  my $code = shift;\n"
    "  return () unless @_;\n"
    "  my $acc = shift;\n"
    "  my @r = ($acc);\n"
    "  for my $x (@_) { $a = $acc; $b = $x; $acc = $code->(); push @r, $acc }\n"
    "  return @r;\n"
    "}\n"
    "sub shuffle { my @a = @_; for (my $i = @a - 1; $i > 0; $i--) { my $j = int(rand($i + 1)); @a[$i, $j] = @a[$j, $i] } return @a }\n"
    "sub uniq { my %s; my @r; for (@_) { my $k = defined $_ ? $_ : \"\\0undef\"; push @r, $_ unless $s{$k}++ } return @r }\n"
    "sub uniqstr { my %s; my @r; for (@_) { push @r, $_ unless $s{$_}++ } return @r }\n"
    "sub uniqnum { my %s; my @r; for (@_) { push @r, $_ unless $s{0 + $_}++ } return @r }\n"
    "sub pairs { my @r; for (my $i = 0; $i < @_; $i += 2) { push @r, bless [ $_[$i], $_[$i + 1] ], 'List::Util::_Pair' } return @r }\n"
    "sub unpairs { map { ($_->[0], $_->[1]) } @_ }\n"
    "sub pairkeys { my @r; for (my $i = 0; $i < @_; $i += 2) { push @r, $_[$i] } return @r }\n"
    "sub pairvalues { my @r; for (my $i = 0; $i < @_; $i += 2) { push @r, $_[$i + 1] } return @r }\n"
    "sub pairmap(&@) { my $code = shift; my @r; for (my $i = 0; $i < @_; $i += 2) { $a = $_[$i]; $b = $_[$i + 1]; push @r, $code->() } return @r }\n"
    "sub pairgrep(&@) { my $code = shift; my @r; for (my $i = 0; $i < @_; $i += 2) { $a = $_[$i]; $b = $_[$i + 1]; push @r, $a, $b if $code->() } return @r }\n"
    "sub head { my $n = shift; $n = @_ + $n if $n < 0; $n = @_ if $n > @_; return $n > 0 ? @_[0 .. $n - 1] : () }\n"
    "sub tail { my $n = shift; $n = @_ + $n if $n < 0; $n = @_ if $n > @_; return $n > 0 ? @_[@_ - $n .. $#_] : () }\n"
    "sub zip { my $m = 0; for (@_) { $m = @$_ if @$_ > $m } my @r; for my $i (0 .. $m - 1) { push @r, [ map { $_->[$i] } @_ ] } return @r }\n"
    "sub mesh { my $m = 0; for (@_) { $m = @$_ if @$_ > $m } my @r; for my $i (0 .. $m - 1) { push @r, map { $_->[$i] } @_ } return @r }\n"
    "package List::Util::_Pair;\n"
    "sub key { $_[0][0] }\n"
    "sub value { $_[0][1] }\n"
    "1;\n" },
  { "Scalar/Util.pm",
    "package Scalar::Util;\n"
    "our @EXPORT_OK = qw(blessed reftype looks_like_number refaddr weaken unweaken isweak dualvar readonly openhandle);\n"
    "sub blessed { my $r = ref($_[0]); return undef if $r eq '' || $r eq 'ARRAY' || $r eq 'HASH' || $r eq 'CODE' || $r eq 'SCALAR' || $r eq 'REF' || $r eq 'GLOB' || $r eq 'Regexp'; return $r }\n"
    "sub reftype { my $v = $_[0]; return undef unless ref $v; my $s = \"$v\"; return $1 if $s =~ /=?(ARRAY|HASH|CODE|SCALAR|REF|GLOB)\\(0x/; return ref $v }\n"
    "sub refaddr { my $v = $_[0]; return undef unless ref $v; my $s = \"$v\"; return $s =~ /\\(0x([0-9a-f]+)\\)/ ? hex($1) : undef }\n"
    "sub looks_like_number { my $v = $_[0]; return '' unless defined $v; return 1 if ref $v; return $v =~ /^\\s*[-+]?(?:\\d+\\.?\\d*(?:[eE][-+]?\\d+)?|\\.\\d+(?:[eE][-+]?\\d+)?|0[xX][0-9a-fA-F]+|Inf(inity)?|NaN)\\s*$/i ? 1 : '' }\n"
    "sub weaken { 1 }\n"
    "sub unweaken { 1 }\n"
    "sub isweak { '' }\n"
    "sub dualvar { $_[1] }\n"
    "sub readonly { '' }\n"
    "sub openhandle { my $fh = $_[0]; return defined(fileno($fh)) ? $fh : undef }\n"
    "1;\n" },
  { "POSIX.pm",
    "package POSIX;\n"
    "our @EXPORT_OK = qw(floor ceil fmod pow strtol INT_MAX INT_MIN UINT_MAX LONG_MAX LONG_MIN DBL_MAX DBL_MIN FLT_MAX EXIT_SUCCESS EXIT_FAILURE isatty\n"
    "  setlocale LC_ALL LC_CTYPE LC_NUMERIC LC_COLLATE LC_MONETARY LC_TIME LC_MESSAGES);\n"
    "our @EXPORT = qw(floor ceil fmod pow strtol INT_MAX INT_MIN UINT_MAX LONG_MAX LONG_MIN DBL_MAX DBL_MIN FLT_MAX EXIT_SUCCESS EXIT_FAILURE isatty\n"
    "  setlocale LC_ALL LC_CTYPE LC_NUMERIC LC_COLLATE LC_MONETARY LC_TIME LC_MESSAGES);\n"

    "our %EXPORT_TAGS = (locale_h => [qw(setlocale LC_ALL LC_CTYPE LC_NUMERIC LC_COLLATE LC_MONETARY LC_TIME LC_MESSAGES)],\n"
    "  math_h => [qw(floor ceil fmod pow)], limits_h => [qw(INT_MAX INT_MIN UINT_MAX LONG_MAX LONG_MIN)], float_h => [qw(DBL_MAX DBL_MIN FLT_MAX)],\n"
    "  stdlib_h => [qw(EXIT_SUCCESS EXIT_FAILURE strtol)]);\n"
    "# use POSIX qw(locale_h): a header name is its tag\n"
    "sub import {\n"
    "  my $pkg = shift;\n"
    "  my $caller = caller || 'main';\n"
    "  my @names = @_ ? @_ : @EXPORT;\n"
    "  for my $n (@names) {\n"
    "    my $t = $n; $t =~ s/^://;\n"
    "    my @subs = exists $EXPORT_TAGS{$t} ? @{ $EXPORT_TAGS{$t} } : ($n);\n"
    "    for my $s (@subs) { die \"\\\"$s\\\" is not exported by the POSIX module\\n\" unless defined &{\"POSIX::$s\"}; *{\"${caller}::$s\"} = \\&{\"POSIX::$s\"} }\n"
    "  }\n"
    "}\n"
    "sub floor { my $x = $_[0]; my $i = int($x); return $i > $x ? $i - 1 : $i }\n"
    "sub ceil { my $x = $_[0]; my $i = int($x); return $i < $x ? $i + 1 : $i }\n"
    "sub fmod { my ($x, $y) = @_; return $x - $y * int($x / $y) }\n"
    "sub pow { return $_[0] ** $_[1] }\n"
    "sub strtol { my ($s, $base) = @_; $base ||= 10; return $base == 16 ? hex($s) : $base == 8 ? oct($s) : $base == 2 ? oct(\"0b$s\") : int($s) }\n"
    "sub INT_MAX () { 2147483647 }\n"
    "sub INT_MIN () { -2147483648 }\n"
    "sub UINT_MAX () { 4294967295 }\n"
    "sub LONG_MAX () { 9223372036854775807 }\n"
    "sub LONG_MIN () { -9223372036854775807 - 1 }\n"
    "sub DBL_MAX () { 1.79769313486232e+308 }\n"
    "sub DBL_MIN () { 2.2250738585072e-308 }\n"
    "sub FLT_MAX () { 3.40282346638529e+38 }\n"
    "sub EXIT_SUCCESS () { 0 }\n"
    "sub EXIT_FAILURE () { 1 }\n"
    "sub isatty { -t $_[0] }\n"
    "# p2 has no locales: setlocale reports the C locale and changes nothing\n"
    "sub setlocale { return 'C' }\n"
    "sub LC_CTYPE () { 0 }\n"
    "sub LC_NUMERIC () { 1 }\n"
    "sub LC_TIME () { 2 }\n"
    "sub LC_COLLATE () { 3 }\n"
    "sub LC_MONETARY () { 4 }\n"
    "sub LC_MESSAGES () { 5 }\n"
    "sub LC_ALL () { 6 }\n"
    "1;\n" },
  { "Data/Dumper.pm",
    "package Data::Dumper;\n"
    "our @EXPORT = qw(Dumper);\n"
    "our $Indent = 2;\n"
    "our $Sortkeys = 0;\n"
    "our $Terse = 0;\n"
    "our $Useqq = 0;\n"
    "our $Pad = '';\n"
    "our $Varname = 'VAR';\n"
    "sub _q {\n"
    "  my $s = shift;\n"
    "  return $s if $s =~ /^(?:0|-?[1-9]\\d{0,8})$/;\n"
    "  if ($Useqq) { $s =~ s/([\\\\\"\\$\\@])/\\\\$1/g; $s =~ s/\\n/\\\\n/g; $s =~ s/\\t/\\\\t/g; return \"\\\"$s\\\"\" }\n"
    "  $s =~ s/([\\\\'])/\\\\$1/g;\n"
    "  return \"'$s'\";\n"
    "}\n"
    "sub _key {\n"
    "  my $k = shift;\n"
    "  return $k if $k =~ /^(?:0|-?[1-9]\\d{0,8})$/;\n"
    "  return _q($k);\n"
    "}\n"
    "sub _dump {\n"
    "  my ($v, $col, $lvl) = @_;\n"
    "  return 'undef' unless defined $v;\n"
    "  my $r = ref $v;\n"
    "  return _q($v) unless $r;\n"
    "  my $s = \"$v\";\n"
    "  my $cls = '';\n"
    "  if ($s =~ /^(.+)=(ARRAY|HASH|SCALAR|REF|CODE|GLOB)\\(0x/) { $cls = $1; $r = $2 }\n"
    "  if ($cls ne '') {\n"
    "    my $inner = _dumpref($v, $r, $col + 7, $lvl);\n"
    "    return \"bless( $inner, \" . _q($cls) . \" )\";\n"
    "  }\n"
    "  return _dumpref($v, $r, $col, $lvl);\n"
    "}\n"
    "sub _ind {\n"
    "  my ($col, $lvl) = @_;\n"
    "  return \"\" unless $Indent;\n"
    "  return $Indent >= 2 ? \" \" x $col : \" \" x (2 * $lvl);\n"
    "}\n"
    "sub _dumpref {\n"
    "  my ($v, $r, $col, $lvl) = @_;\n"
    "  my $nl = $Indent ? \"\\n\" : '';\n"
    "  if ($r eq 'ARRAY') {\n"
    "    return '[]' unless @$v;\n"
    "    my @e;\n"
    "    for my $x (@$v) { push @e, _ind($col + 2, $lvl + 1) . _dump($x, $col + 2, $lvl + 1) }\n"
    "    return '[' . $nl . join(',' . $nl, @e) . $nl . _ind($col, $lvl) . ']';\n"
    "  }\n"
    "  if ($r eq 'HASH') {\n"
    "    my @k = keys %$v;\n"
    "    return '{}' unless @k;\n"
    "    @k = sort @k if $Sortkeys;\n"
    "    my @e;\n"
    "    for my $k (@k) {\n"
    "      my $kk = _key($k) . ' => ';\n"
    "      push @e, _ind($col + 2, $lvl + 1) . $kk . _dump($v->{$k}, $col + 2 + length($kk), $lvl + 1);\n"
    "    }\n"
    "    return '{' . $nl . join(',' . $nl, @e) . $nl . _ind($col, $lvl) . '}';\n"
    "  }\n"
    "  if ($r eq 'SCALAR' || $r eq 'REF') { return '\\\\' . _dump($$v, $col + 1, $lvl) }\n"
    "  if ($r eq 'CODE') { return 'sub { \"DUMMY\" }' }\n"
    "  return _q(\"$v\");\n"
    "}\n"
    "sub Dumper {\n"
    "  my $out = '';\n"
    "  my $n = 0;\n"
    "  for my $v (@_) {\n"
    "    $n++;\n"
    "    if ($Terse) { $out .= _dump($v, 0, 0) . ($Indent ? \"\\n\" : '') }\n"
    "    else {\n"
    "      my $pre = '$' . $Varname . $n . ' = ';\n"
    "      $out .= $Pad . $pre . _dump($v, length($pre), 0) . ';' . ($Indent ? \"\\n\" : '');\n"
    "    }\n"
    "  }\n"
    "  return $out;\n"
    "}\n"
    "1;\n" },
  { "Tie/Hash.pm",
    "package Tie::Hash;\n"
    "sub new { my $pkg = shift; $pkg->TIEHASH(@_) }\n"
    "sub TIEHASH { my $pkg = shift; die \"$pkg doesn't define a TIEHASH method\\n\" }\n"
    "sub CLEAR {\n"
    "  my $self = shift;\n"
    "  my $key = $self->FIRSTKEY(@_);\n"
    "  my @keys;\n"
    "  while (defined $key) { push @keys, $key; $key = $self->NEXTKEY(@_, $key) }\n"
    "  foreach $key (@keys) { $self->DELETE(@_, $key) }\n"
    "}\n"
    "package Tie::StdHash;\n"
    "our @ISA = ('Tie::Hash');\n"
    "sub TIEHASH  { bless {}, $_[0] }\n"
    "sub STORE    { $_[0]->{$_[1]} = $_[2] }\n"
    "sub FETCH    { $_[0]->{$_[1]} }\n"
    "sub FIRSTKEY { my $a = scalar keys %{$_[0]}; my ($k) = each %{$_[0]}; $k }\n"
    "sub NEXTKEY  { my ($k) = each %{$_[0]}; $k }\n"
    "sub EXISTS   { exists $_[0]->{$_[1]} }\n"
    "sub DELETE   { delete $_[0]->{$_[1]} }\n"
    "sub CLEAR    { %{$_[0]} = () }\n"
    "sub SCALAR   { scalar %{$_[0]} }\n"
    "package Tie::ExtraHash;\n"
    "our @ISA = ('Tie::Hash');\n"
    "sub TIEHASH  { my $p = shift; bless [{}, @_], $p }\n"
    "sub STORE    { $_[0][0]{$_[1]} = $_[2] }\n"
    "sub FETCH    { $_[0][0]{$_[1]} }\n"
    "sub FIRSTKEY { my $a = scalar keys %{$_[0][0]}; my ($k) = each %{$_[0][0]}; $k }\n"
    "sub NEXTKEY  { my ($k) = each %{$_[0][0]}; $k }\n"
    "sub EXISTS   { exists $_[0][0]->{$_[1]} }\n"
    "sub DELETE   { delete $_[0][0]->{$_[1]} }\n"
    "sub CLEAR    { %{$_[0][0]} = () }\n"
    "sub SCALAR   { scalar %{$_[0][0]} }\n"
    "1;\n" },
  { "Tie/Array.pm",
    "package Tie::Array;\n"
    "sub DESTROY { }\n"
    "sub EXTEND  { }\n"
    "sub UNSHIFT { scalar shift->SPLICE(0, 0, @_) }\n"
    "sub SHIFT   { shift->SPLICE(0, 1) }\n"
    "sub CLEAR   { shift->STORESIZE(0) }\n"
    "sub PUSH {\n"
    "  my $obj = shift;\n"
    "  my $i = $obj->FETCHSIZE;\n"
    "  $obj->STORE($i++, shift) while (@_);\n"
    "}\n"
    "sub POP {\n"
    "  my $obj = shift;\n"
    "  my $newsize = $obj->FETCHSIZE - 1;\n"
    "  my $val;\n"
    "  if ($newsize >= 0) { $val = $obj->FETCH($newsize); $obj->STORESIZE($newsize); }\n"
    "  $val;\n"
    "}\n"
    "sub SPLICE {\n"
    "  my $obj = shift;\n"
    "  my $sz = $obj->FETCHSIZE;\n"
    "  my $off = (@_) ? shift : 0;\n"
    "  $off += $sz if ($off < 0);\n"
    "  my $len = (@_) ? shift : $sz - $off;\n"
    "  $len += $sz - $off if $len < 0;\n"
    "  my @result;\n"
    "  for (my $i = 0; $i < $len; $i++) { push(@result, $obj->FETCH($off + $i)); }\n"
    "  $off = $sz if $off > $sz;\n"
    "  $len -= $off + $len - $sz if $off + $len > $sz;\n"
    "  if (@_ > $len) {\n"
    "    my $d = @_ - $len;\n"
    "    $obj->EXTEND($sz + $d);\n"
    "    for (my $i = $sz - 1; $i >= $off + $len; $i--) { my $val = $obj->FETCH($i); $obj->STORE($i + $d, $val); }\n"
    "  } elsif (@_ < $len) {\n"
    "    my $d = $len - @_;\n"
    "    for (my $i = $off + $len; $i < $sz; $i++) { my $val = $obj->FETCH($i); $obj->STORE($i - $d, $val); }\n"
    "    $obj->STORESIZE($sz - $d);\n"
    "  }\n"
    "  for (my $i = 0; $i < @_; $i++) { $obj->STORE($off + $i, $_[$i]); }\n"
    "  return wantarray ? @result : pop @result;\n"
    "}\n"
    "sub EXISTS { my $pkg = ref $_[0]; die \"$pkg doesn't define an EXISTS method\\n\" }\n"
    "sub DELETE { my $pkg = ref $_[0]; die \"$pkg doesn't define a DELETE method\\n\" }\n"
    "package Tie::StdArray;\n"
    "our @ISA = ('Tie::Array');\n"
    "sub TIEARRAY  { bless [], $_[0] }\n"
    "sub FETCHSIZE { scalar @{$_[0]} }\n"
    "sub STORESIZE { $#{$_[0]} = $_[1] - 1 }\n"
    "sub STORE     { $_[0]->[$_[1]] = $_[2] }\n"
    "sub FETCH     { $_[0]->[$_[1]] }\n"
    "sub CLEAR     { @{$_[0]} = () }\n"
    "sub POP       { pop(@{$_[0]}) }\n"
    "sub PUSH      { my $o = shift; push(@$o, @_) }\n"
    "sub SHIFT     { shift(@{$_[0]}) }\n"
    "sub UNSHIFT   { my $o = shift; unshift(@$o, @_) }\n"
    "sub EXISTS    { exists $_[0]->[$_[1]] }\n"
    "sub DELETE    { delete $_[0]->[$_[1]] }\n"
    "sub SPLICE {\n"
    "  my $ob = shift;\n"
    "  my $sz = $ob->FETCHSIZE;\n"
    "  my $off = @_ ? shift : 0;\n"
    "  $off += $sz if $off < 0;\n"
    "  my $len = @_ ? shift : $sz - $off;\n"
    "  return splice(@$ob, $off, $len, @_);\n"
    "}\n"
    "1;\n" },
  { "Tie/Scalar.pm",
    "package Tie::Scalar;\n"
    "sub new { my $pkg = shift; $pkg->TIESCALAR(@_) }\n"
    "sub TIESCALAR { my $pkg = shift; die \"$pkg doesn't define a TIESCALAR method\\n\" }\n"
    "sub FETCH { my $pkg = ref $_[0]; die \"$pkg doesn't define a FETCH method\\n\" }\n"
    "sub STORE { my $pkg = ref $_[0]; die \"$pkg doesn't define a STORE method\\n\" }\n"
    "package Tie::StdScalar;\n"
    "our @ISA = ('Tie::Scalar');\n"
    "sub TIESCALAR { my $class = shift; my $instance = @_ ? shift : undef; return bless \\$instance => $class; }\n"
    "sub FETCH { ${$_[0]} }\n"
    "sub STORE { ${$_[0]} = $_[1] }\n"
    "sub DESTROY { undef ${$_[0]} }\n"
    "1;\n" },
  { "Carp.pm",
    "package Carp;\n"
    "our $VERSION = '1.54';\n"
    "our @EXPORT = qw(confess croak carp);\n"
    "our @EXPORT_OK = qw(cluck verbose longmess shortmess);\n"
    "our @EXPORT_FAIL = qw(verbose);\n"
    "our $CarpLevel = 0;\n"
    "our $Verbose = 0;\n"
    "our $MaxArgLen = 64;\n"
    "our $MaxArgNums = 8;\n"
    "our %Internal = (Carp => 1, warnings => 1);\n"
    "our %CarpInternal = (Carp => 1, warnings => 1);\n"
    "sub _fmtarg {\n"
    "    my $a = $_[0];\n"
    "    return 'undef' unless defined $a;\n"
    "    return \"$a\" if ref $a;\n"
    "    return $a if $a =~ /\\A-?[0-9]+(?:\\.[0-9]*)?(?:[eE][-+]?[0-9]+)?\\z/;\n"
    "    my $s = '';\n"
    "    if (2 < $MaxArgLen and $MaxArgLen < length($a)) { $a = substr($a, 0, $MaxArgLen - 3); $s = '...' }\n"
    "    $a =~ s/([\\\"\\\\\\$\\@])/\\\\$1/g;\n"
    "    return '\"' . $a . '\"' . $s;\n"
    "}\n"
    "# the backtrace from frame $i on: \"\\tSUB(ARGS) called at FILE line N\\n\" per frame\n"
    "sub _trace {\n"
    "    my $i = shift;\n"
    "    my $t = '';\n"
    "    while (1) {\n"
    "        my @f;\n"
    "        { package DB; @DB::args = (); @f = caller($i + 1); }\n"
    "        last unless @f;\n"
    "        my $sub = $f[3];\n"
    "        if ($sub eq '(eval)') { $sub = defined $f[6] ? \"eval '$f[6]'\" : 'eval {...}' }\n"
    "        else {\n"
    "            my @a = $f[4] ? @DB::args : ();\n"
    "            $sub .= '(' . join(', ', map { _fmtarg($_) } @a) . ')';\n"
    "        }\n"
    "        $t .= \"\\t$sub called at $f[1] line $f[2]\\n\";\n"
    "        $i++;\n"
    "    }\n"
    "    return $t;\n"
    "}\n"
    "# $i: the frame of the croak/confess call (caller($i) of the caller of this sub)\n"
    "sub _long {\n"
    "    my $i = shift;\n"
    "    my $msg = join '', @_;\n"
    "    my @c = caller($i);\n"
    "    return \"$msg at - line 0.\\n\" unless @c;\n"
    "    return \"$msg at $c[1] line $c[2].\\n\" . _trace($i + 1);\n"
    "}\n"
    "sub _short {\n"
    "    my $i = shift;\n"
    "    return $_[0] if ref $_[0] && @_ == 1;\n"
    "    return _long($i + 1, @_) if $Verbose;\n"
    "    my @c = caller($i);\n"
    "    my $pkg = $c[0];\n"
    "    my $lvl = $CarpLevel;\n"
    "    my $j = $i + 1;\n"
    "    while (my @f = caller($j)) {\n"
    "        if ($f[0] ne $pkg && !$CarpInternal{$f[0]} && !_trusts($f[0], $pkg) && !_trusts($pkg, $f[0])) {\n"
    "            if ($lvl-- <= 0) { return join('', @_) . \" at $f[1] line $f[2].\\n\" }\n"
    "        }\n"
    "        $j++;\n"
    "    }\n"
    "    return _long($i + 1, @_);\n"
    "}\n"
    "# $child trusts $parent: in its @CARP_NOT, or else its @ISA\n"
    "sub _trusts {\n"
    "    my ($c, $p) = @_;\n"
    "    no strict 'refs';\n"
    "    my @t = @{\"${c}::CARP_NOT\"};\n"
    "    @t = @{\"${c}::ISA\"} unless @t;\n"
    "    for (@t) { return 1 if $_ eq $p }\n"
    "    return 0;\n"
    "}\n"
    "sub longmess { _long(1, @_) }\n"
    "sub shortmess { _short(1, @_) }\n"
    "sub croak { die _short(1, @_) }\n"
    "sub confess { die _long(1, @_) }\n"
    "sub carp { warn _short(1, @_) }\n"
    "sub cluck { warn _long(1, @_) }\n"
    "sub verbose { $Verbose = 1 }\n"
    "1;\n" },
  { "Cwd.pm",
    "package Cwd;\n"
    "our $VERSION = '3.90';\n"
    "our @EXPORT = qw(cwd getcwd fastcwd fastgetcwd);\n"
    "our @EXPORT_OK = qw(chdir abs_path fast_abs_path realpath fast_realpath);\n"
    "sub getcwd { p5getcwd(0) }\n"
    "sub cwd { p5getcwd(0) }\n"
    "sub fastcwd { p5getcwd(0) }\n"
    "sub fastgetcwd { p5getcwd(0) }\n"
    "sub abs_path { p5realpath(@_ ? $_[0] : '.') }\n"
    "sub realpath { p5realpath(@_ ? $_[0] : '.') }\n"
    "sub fast_abs_path { p5realpath(@_ ? $_[0] : '.') }\n"
    "sub fast_realpath { p5realpath(@_ ? $_[0] : '.') }\n"
    "sub chdir {\n"
    "    my $d = @_ ? $_[0] : ($ENV{HOME} // $ENV{LOGDIR});\n"
    "    my $r = CORE::chdir($d);\n"
    "    $ENV{PWD} = p5getcwd(0) if $r;\n"
    "    return $r;\n"
    "}\n"
    "1;\n" },
  { "Time/HiRes.pm",
    "package Time::HiRes;\n"
    "our $VERSION = '1.9777';\n"
    "our @EXPORT_OK = qw(time sleep usleep nanosleep gettimeofday tv_interval);\n"
    "sub time() { p5hirestime(0) }\n"
    "sub sleep { @_ ? p5hiressleep($_[0]) : CORE::sleep() }\n"
    "sub usleep { p5hiressleep($_[0] / 1e6) * 1e6 }\n"
    "sub nanosleep { p5hiressleep($_[0] / 1e9) * 1e9 }\n"
    "sub gettimeofday {\n"
    "    my $t = p5hirestime(0);\n"
    "    return $t unless wantarray;\n"
    "    my $s = int($t);\n"
    "    return ($s, int(($t - $s) * 1e6 + 0.5));\n"
    "}\n"
    "sub tv_interval {\n"
    "    my ($a, $b) = @_;\n"
    "    $b = [gettimeofday()] unless defined $b;\n"
    "    return ($b->[0] - $a->[0]) + ($b->[1] - $a->[1]) / 1e6;\n"
    "}\n"
    "1;\n" },
  { "Test/More.pm",
    "package Test::Builder;\n"
    "our $VERSION = '1.302199';\n"
    "our $Level = 1;\n"
    "my $TB;\n"
    "sub new { $TB ||= bless { count => 0, planned => 0, failed => 0, done => 0, indent => '', ended => 0 }, $_[0] }\n"
    "sub create { bless { count => 0, planned => 0, failed => 0, done => 0, indent => '', ended => 0 }, $_[0] }\n"
    "sub level { my $s = shift; $Level = shift if @_; $Level }\n"
    "sub plan {\n"
    "    my ($s, $k, $v) = @_;\n"
    "    return unless defined $k;\n"
    "    if ($k eq 'skip_all') { print STDOUT $s->{indent}, \"1..0 # SKIP\", (defined $v ? \" $v\" : ''), \"\\n\"; exit 0 }\n"
    "    if ($k eq 'tests') { $s->{planned} = $v; print STDOUT $s->{indent}, \"1..$v\\n\"; return 1 }\n"
    "    if ($k eq 'no_plan') { $s->{noplan} = 1; return 1 }\n"
    "    die \"plan() doesn't understand $k\";\n"
    "}\n"
    "sub expected_tests { my $s = shift; $s->plan(tests => $_[0]) if @_; $s->{planned} }\n"
    "sub current_test { my $s = shift; $s->{count} = $_[0] if @_; $s->{count} }\n"
    "sub is_passing { $_[0]{failed} == 0 }\n"
    "sub has_plan { $_[0]{planned} || ($_[0]{noplan} ? 'no_plan' : undef) }\n"
    "sub _where {\n"
    "    my @c = caller($Level + 1);\n"
    "    @c = caller($Level) unless @c;\n"
    "    return @c ? \"at $c[1] line $c[2].\" : '';\n"
    "}\n"
    "sub ok {\n"
    "    my ($s, $t, $name) = @_;\n"
    "    $t = $t ? 1 : 0;\n"
    "    $s->{count}++;\n"
    "    my $todo = defined $Test::More::TODO && length $Test::More::TODO ? $Test::More::TODO\n"
    "             : defined $main::TODO && length $main::TODO ? $main::TODO : undef;\n"
    "    my $out = ($t ? '' : 'not ') . \"ok $s->{count}\";\n"
    "    if (defined $name && length $name) { (my $n = $name) =~ s/#/\\\\#/g; $out .= \" - $n\" }\n"
    "    $out .= \" # TODO $todo\" if defined $todo;\n"
    "    print STDOUT $s->{indent}, \"$out\\n\";\n"
    "    unless ($t) {\n"
    "        $s->{failed}++ unless defined $todo;\n"
    "        my $msg = defined $todo ? 'Failed (TODO)' : 'Failed';\n"
    "        my $at = _where();\n"
    "        if (defined $name && length $name) { $s->_diag(defined $todo, \"  $msg test '$name'\\n  $at\") }\n"
    "        else { $s->_diag(defined $todo, \"  $msg test $at\") }\n"
    "    }\n"
    "    return $t;\n"
    "}\n"
    "sub _diag {\n"
    "    my ($s, $todo, $msg) = @_;\n"
    "    my $text = join '', map { \"$s->{indent}# $_\\n\" } split /\\n/, $msg;\n"
    "    if ($todo) { print STDOUT $text } else { print STDERR $text }\n"
    "}\n"
    "sub diag { my $s = shift; return 0 unless @_; $s->_diag(0, join('', map { defined $_ ? $_ : 'undef' } @_)); 0 }\n"
    "sub note { my $s = shift; return 0 unless @_; print STDOUT map { \"$s->{indent}# $_\\n\" } split /\\n/, join('', map { defined $_ ? $_ : 'undef' } @_); 0 }\n"
    "sub skip { my ($s, $why) = @_; $s->{count}++; print STDOUT $s->{indent}, \"ok $s->{count} # skip\", (defined $why && length $why ? \" $why\" : ''), \"\\n\"; 1 }\n"
    "sub todo_skip { my ($s, $why) = @_; $s->{count}++; print STDOUT $s->{indent}, \"not ok $s->{count} # TODO & SKIP \", (defined $why ? $why : ''), \"\\n\"; 1 }\n"
    "sub BAIL_OUT { my ($s, $why) = @_; print STDOUT \"Bail out!  $why\\n\"; exit 255 }\n"
    "sub is_eq { my $s = shift; Test::More::is(@_) }\n"
    "sub is_num { my ($s, $g, $e, $n) = @_; Test::More::cmp_ok($g, '==', $e, $n) }\n"
    "sub like { my $s = shift; Test::More::like(@_) }\n"
    "sub done_testing {\n"
    "    my ($s, $n) = @_;\n"
    "    $n = $s->{count} unless defined $n;\n"
    "    $s->{done} = 1;\n"
    "    print STDOUT $s->{indent}, \"1..$n\\n\" unless $s->{planned};\n"
    "    if ($s->{planned} && $s->{planned} != $s->{count}) { $s->_diag(0, \"Looks like you planned $s->{planned} tests but ran $s->{count}.\") }\n"
    "    return $s->{failed} == 0;\n"
    "}\n"
    "sub subtest {\n"
    "    my ($s, $name, $code) = @_;\n"
    "    my %save = %$s;\n"
    "    $s->{count} = 0; $s->{planned} = 0; $s->{failed} = 0; $s->{noplan} = 0;\n"
    "    print STDOUT $save{indent}, \"# Subtest: $name\\n\";\n"
    "    $s->{indent} = \"$save{indent}    \";\n"
    "    eval { $code->() };\n"
    "    my $err = $@;\n"
    "    print STDOUT $s->{indent}, \"1..$s->{count}\\n\" unless $s->{planned};\n"
    "    my $ok = $s->{failed} == 0 && !$err && ($s->{planned} == 0 || $s->{planned} == $s->{count});\n"
    "    %$s = %save;\n"
    "    $s->ok($ok, $name);\n"
    "    return $ok;\n"
    "}\n"
    "sub _ending {\n"
    "    my $s = shift;\n"
    "    return if $s->{ended}++;\n"
    "    if ($s->{failed}) { $s->_diag(0, \"Looks like you failed $s->{failed} test\" . ($s->{failed} == 1 ? '' : 's') . \" of $s->{count}.\") }\n"
    "    if (!$s->{done} && $s->{planned} && $s->{planned} != $s->{count}) { $s->_diag(0, \"Looks like you planned $s->{planned} tests but ran $s->{count}.\") }\n"
    "    if (!$s->{done} && !$s->{planned} && $s->{count}) {\n"
    "        if ($s->{noplan}) { print STDOUT \"1..$s->{count}\\n\" } else { $s->_diag(0, \"Tests were run but no plan was declared and done_testing() was not seen.\") }\n"
    "    }\n"
    "}\n"
    "END {\n"
    "    if ($TB) {\n"
    "        $TB->_ending;\n"
    "        my $f = $TB->{failed};\n"
    "        $? = $f > 254 ? 254 : $f if $? == 0 && $f;\n"
    "    }\n"
    "}\n"
    "package Test::More;\n"
    "require Scalar::Util;\n"
    "our $VERSION = '1.302199';\n"
    "our @EXPORT = qw(ok use_ok require_ok is isnt like unlike is_deeply cmp_ok skip todo_skip pass fail eq_array eq_hash\n"
    "    eq_set $TODO plan done_testing can_ok isa_ok new_ok diag note explain subtest BAIL_OUT);\n"
    "our $TODO;\n"
    "my $Test = Test::Builder->new;\n"
    "sub import {\n"
    "    my $class = shift;\n"
    "    my $caller = caller;\n"
    "    {\n"
    "        no strict 'refs';\n"
    "        for my $f (@EXPORT) {\n"
    "            next if $f =~ /^\\$/;\n"
    "            *{\"${caller}::$f\"} = \\&{\"Test::More::$f\"};\n"
    "        }\n"
    "    }\n"
    "    my @args = @_;\n"
    "    my @plan;\n"
    "    while (@args) {\n"
    "        my $k = shift @args;\n"
    "        if ($k eq 'import') { shift @args; next }\n"
    "        push @plan, $k;\n"
    "        push @plan, shift @args if $k eq 'tests' || $k eq 'skip_all';\n"
    "    }\n"
    "    plan(@plan) if @plan;\n"
    "}\n"
    "sub plan { $Test->plan(@_) }\n"
    "sub done_testing { $Test->done_testing(@_) }\n"
    "sub ok { my ($t, $name) = @_; $Test->ok($t, $name) }\n"
    "sub pass { $Test->ok(1, $_[0]) }\n"
    "sub fail { $Test->ok(0, $_[0]) }\n"
    "sub diag { $Test->diag(@_) }\n"
    "sub note { $Test->note(@_) }\n"
    "sub BAIL_OUT { $Test->BAIL_OUT(@_) }\n"
    "sub _q { my $v = shift; defined $v ? \"'$v'\" : 'undef' }\n"
    "sub is {\n"
    "    my ($got, $exp, $name) = @_;\n"
    "    my $ok = (!defined $got && !defined $exp) || (defined $got && defined $exp && $got eq $exp);\n"
    "    $Test->ok($ok, $name) or $Test->diag(sprintf(\"%12s: %s\\n%12s: %s\", 'got', _q($got), 'expected', _q($exp)));\n"
    "    return $ok;\n"
    "}\n"
    "sub isnt {\n"
    "    my ($got, $exp, $name) = @_;\n"
    "    my $ok = !((!defined $got && !defined $exp) || (defined $got && defined $exp && $got eq $exp));\n"
    "    $Test->ok($ok, $name) or $Test->diag(sprintf(\"%12s: %s\\n%12s: anything else\", 'got', _q($got), 'expected'));\n"
    "    return $ok;\n"
    "}\n"
    "sub like {\n"
    "    my ($got, $re, $name) = @_;\n"
    "    my $ok = (defined $got ? $got : '') =~ $re ? 1 : 0;\n"
    "    $Test->ok($ok, $name) or $Test->diag(sprintf(\"%18s\\n%18s '%s'\", _q($got), \"doesn't match\", $re));\n"
    "    return $ok;\n"
    "}\n"
    "sub unlike {\n"
    "    my ($got, $re, $name) = @_;\n"
    "    my $ok = (defined $got ? $got : '') =~ $re ? 0 : 1;\n"
    "    $Test->ok($ok, $name) or $Test->diag(sprintf(\"%18s\\n%18s '%s'\", _q($got), \"matches\", $re));\n"
    "    return $ok;\n"
    "}\n"
    "sub cmp_ok {\n"
    "    my ($got, $op, $exp, $name) = @_;\n"
    "    my $ok;\n"
    "    if ($op eq '==') { $ok = $got == $exp } elsif ($op eq '!=') { $ok = $got != $exp }\n"
    "    elsif ($op eq '<') { $ok = $got < $exp } elsif ($op eq '>') { $ok = $got > $exp }\n"
    "    elsif ($op eq '<=') { $ok = $got <= $exp } elsif ($op eq '>=') { $ok = $got >= $exp }\n"
    "    elsif ($op eq 'eq') { $ok = $got eq $exp } elsif ($op eq 'ne') { $ok = $got ne $exp }\n"
    "    elsif ($op eq 'lt') { $ok = $got lt $exp } elsif ($op eq 'gt') { $ok = $got gt $exp }\n"
    "    elsif ($op eq 'le') { $ok = $got le $exp } elsif ($op eq 'ge') { $ok = $got ge $exp }\n"
    "    elsif ($op eq '&&' || $op eq 'and') { $ok = $got && $exp } elsif ($op eq '||' || $op eq 'or') { $ok = $got || $exp }\n"
    "    elsif ($op eq '=~') { $ok = $got =~ $exp }\n"
    "    else { $ok = eval \"\\$got $op \\$exp\" }\n"
    "    $ok = $ok ? 1 : 0;\n"
    "    $Test->ok($ok, $name) or $Test->diag(sprintf(\"    %s\\n        %s\\n    %s\", _q($got), $op, _q($exp)));\n"
    "    return $ok;\n"
    "}\n"
    "# the path of the first difference (\"$got->[1]{a}\"), or '' when the structures are equal\n"
    "sub _deep {\n"
    "    my ($g, $e, $path) = @_;\n"
    "    return '' if !defined $g && !defined $e;\n"
    "    return $path if !defined $g || !defined $e;\n"
    "    my ($rg, $re) = (ref $g, ref $e);\n"
    "    return $path if $rg ne $re;\n"
    "    if ($rg eq 'ARRAY') {\n"
    "        my $n = @$g > @$e ? scalar(@$g) : scalar(@$e);\n"
    "        for my $i (0 .. $n - 1) {\n"
    "            my $d = _deep($g->[$i], $e->[$i], ($path =~ /^\\$\\w+$/ ? \"$path->\" : $path) . \"[$i]\");\n"
    "            return $d if length $d;\n"
    "        }\n"
    "        return '';\n"
    "    }\n"
    "    if ($rg eq 'HASH') {\n"
    "        my %k = map { $_ => 1 } (keys %$g, keys %$e);\n"
    "        for my $k (sort keys %k) {\n"
    "            my $kp = ($path =~ /^\\$\\w+$/ ? \"$path->\" : $path) . \"{$k}\";\n"
    "            return $kp if exists $g->{$k} != exists $e->{$k};\n"
    "            my $d = _deep($g->{$k}, $e->{$k}, $kp);\n"
    "            return $d if length $d;\n"
    "        }\n"
    "        return '';\n"
    "    }\n"
    "    if ($rg eq 'SCALAR' || $rg eq 'REF') { return _deep($$g, $$e, \"\\${$path}\") }\n"
    "    return $rg ? ($g == $e ? '' : $path) : ($g eq $e ? '' : $path);\n"
    "}\n"
    "sub is_deeply {\n"
    "    my ($got, $exp, $name) = @_;\n"
    "    my $d = _deep($got, $exp, '$x');\n"
    "    my $ok = length($d) ? 0 : 1;\n"
    "    unless ($Test->ok($ok, $name)) {\n"
    "        my ($gv, $ev) = (eval \"my \\$x = \\$got; $d\", eval \"my \\$x = \\$exp; $d\");\n"
    "        (my $gp = $d) =~ s/^\\$x/\\$got/;\n"
    "        (my $ep = $d) =~ s/^\\$x/\\$expected/;\n"
    "        $Test->diag(\"    Structures begin differing at:\\n\" . sprintf(\"    %*s = %s\\n    %*s = %s\", length($ep), $gp, _q($gv), length($ep), $ep, _q($ev)));\n"
    "    }\n"
    "    return $ok;\n"
    "}\n"
    "sub eq_array { _deep($_[0], $_[1], '') eq '' }\n"
    "sub eq_hash { _deep($_[0], $_[1], '') eq '' }\n"
    "sub eq_set { my @a = sort @{$_[0]}; my @b = sort @{$_[1]}; _deep(\\@a, \\@b, '') eq '' }\n"
    "sub skip {\n"
    "    my ($why, $n) = @_;\n"
    "    $n = 1 unless defined $n;\n"
    "    $Test->skip($why) for 1 .. $n;\n"
    "    no warnings 'exiting';\n"
    "    last SKIP;\n"
    "}\n"
    "sub todo_skip {\n"
    "    my ($why, $n) = @_;\n"
    "    $n = 1 unless defined $n;\n"
    "    $Test->todo_skip($why) for 1 .. $n;\n"
    "    no warnings 'exiting';\n"
    "    last TODO;\n"
    "}\n"
    "sub can_ok {\n"
    "    my ($proto, @methods) = @_;\n"
    "    my $class = ref $proto || $proto;\n"
    "    my @nok = grep { !$proto->can($_) } @methods;\n"
    "    my $name = @methods == 1 ? \"$class->can('$methods[0]')\" : \"$class->can(...)\";\n"
    "    my $ok = @nok ? 0 : 1;\n"
    "    $Test->ok($ok, $name) or $Test->diag(join(\"\\n\", map { \"    $class->can('$_') failed\" } @nok));\n"
    "    return $ok;\n"
    "}\n"
    "sub isa_ok {\n"
    "    my ($thing, $class, $what) = @_;\n"
    "    my $whatis = !defined $thing ? 'undef' : !ref $thing ? 'class' : Scalar::Util::blessed($thing) ? 'object' : 'reference';\n"
    "    my $ok = defined $thing && (eval { $thing->isa($class) } || UNIVERSAL::isa($thing, $class)) ? 1 : 0;\n"
    "    $what = defined $what ? \"$what\" : $whatis eq 'object' ? \"An object of class '\" . ref($thing) . \"'\"\n"
    "        : $whatis eq 'reference' ? \"A reference of type '\" . ref($thing) . \"'\" : \"The class (or class-like) '\" . (defined $thing ? $thing : 'undef') . \"'\";\n"
    "    $Test->ok($ok, \"$what isa '$class'\") or $Test->diag(\"    $what isn't a '$class'\");\n"
    "    return $ok;\n"
    "}\n"
    "sub new_ok {\n"
    "    my ($class, $args, $name) = @_;\n"
    "    $args ||= [];\n"
    "    my $obj = eval { $class->new(@$args) };\n"
    "    if ($@) { $Test->ok(0, defined $name ? $name : \"$class->new() died\"); $Test->diag(\"    Error was:  $@\"); return undef }\n"
    "    isa_ok($obj, $class, $name);\n"
    "    return $obj;\n"
    "}\n"
    "sub use_ok {\n"
    "    my ($module, @imports) = @_;\n"
    "    my $pkg = caller;\n"
    "    my $ok = eval \"package $pkg; require $module; $module->import(\\@imports); 1\" ? 1 : 0;\n"
    "    $Test->ok($ok, \"use $module;\") or $Test->diag(\"    Tried to use '$module'.\\n    Error:  $@\");\n"
    "    return $ok;\n"
    "}\n"
    "sub require_ok {\n"
    "    my ($module) = @_;\n"
    "    my $ok = eval \"require $module; 1\" ? 1 : 0;\n"
    "    $Test->ok($ok, \"require $module;\") or $Test->diag(\"    Tried to require '$module'.\\n    Error:  $@\");\n"
    "    return $ok;\n"
    "}\n"
    "sub explain {\n"
    "    return map { ref $_ ? _dump($_) : $_ } @_;\n"
    "}\n"
    "sub _dump {\n"
    "    my ($v, $in) = @_;\n"
    "    $in = '' unless defined $in;\n"
    "    return 'undef' unless defined $v;\n"
    "    return $v =~ /^-?(?:0|[1-9]\\d{0,8})$/ ? $v : \"'$v'\" unless ref $v;   # Data::Dumper's Indent=1 style, as explain\n"
    "    if (ref $v eq 'ARRAY') { return \"[\\n\" . join(\",\\n\", map { \"$in  \" . _dump($_, \"$in  \") } @$v) . \"\\n$in]\" }\n"
    "    if (ref $v eq 'HASH') { return \"{\\n\" . join(\",\\n\", map { \"$in  '$_' => \" . _dump($v->{$_}, \"$in  \") } sort keys %$v) . \"\\n$in}\" }\n"
    "    return \"$v\";\n"
    "}\n"
    "sub subtest {\n"
    "    my ($name, $code) = @_;\n"
    "    my $ok = $Test->subtest($name, $code);\n"
    "    return $ok;\n"
    "}\n"
    "1;\n" },
  { "Test/Simple.pm",
    "package Test::Simple;\n"
    "our $VERSION = '1.302199';\n"
    "require Test::More;\n"
    "sub import {\n"
    "    my $class = shift;\n"
    "    my $caller = caller;\n"
    "    { no strict 'refs'; *{\"${caller}::ok\"} = \\&Test::More::ok; }\n"
    "    Test::More::plan(@_) if @_;\n"
    "}\n"
    "sub ok { Test::More::ok(@_) }\n"
    "1;\n" },
  { "Test/Builder.pm",
    "package Test::Builder;\n"
    "require Test::More;\n"
    "1;\n" },
  { 0, 0 }
};
static const char *p5_builtin_module(const char *rel) {
  int i;
  for (i = 0; p5_builtin_mods[i].rel; i++) if (!strcmp(p5_builtin_mods[i].rel, rel)) return p5_builtin_mods[i].src;
  return NULL;
}
/* the modules p2 provides itself (pragmas, natives in libp5): their .pm files of perl's library are never loaded */
static int p5_native_module(const char *m) {
  static const char *const l[] = { "strict", "warnings", "warnings::register", "utf8", "feature", "vars", "integer",
    "overload", "overloading", "mro", "parent", "base", "lib", "constant", "bytes", "open", "re", "locale", "charnames",
    "encoding", "if", "vmsish", "sigtrap", "fields", "experimental", "attributes", "less", "sort", "subs",
    "diagnostics", "filetest", "deprecate", "builtin", "threads", "threads::shared", "Config", "Exporter",
    "Exporter::Heavy", "XSLoader", "DynaLoader", "UNIVERSAL",
    /* $obj->NEXT::m (p5_meth); the handle methods of p2's file handles (seek tell eof binmode getline fileno, lib/p5/p5file.c):
       a method p2 does not have (FileHandle->new) dies at its call */
    "ffi", /* cperl's ffi: ffi::sizeof, ffi::offsetof (lib/p5/p5oo.c) */
    "types", "coretypes", /* cperl's type pragmas: p2 checks the types it knows (p5ctypecheck), no compile time type errors */
    "NEXT", "IO::Handle", "IO::Seekable", "IO::File", "FileHandle", NULL };
  int i;
  for (i = 0; l[i]; i++) if (!strcmp(l[i], m)) return 1;
  return 0;
}
/* PATH is in a directory of the configured perl's library (P2_PERL5_INC): p2's own module of the name wins */
static int p5_in_perl5_lib(const char *path) {
#ifdef P2_PERL5_INC
  const char *s = P2_PERL5_INC, *e;
  while (*s) {
    e = strchr(s, ':');
    if (!e) e = s + strlen(s);
    if (e > s && !strncmp(path, s, (size_t)(e - s)) && path[e - s] == '/') return 1;
    s = *e ? e + 1 : e;
  }
#endif
  (void)path;
  return 0;
}
/* require Module of a module that is not in @INC (yet): p5requiresoft(REL, "FILE line N") loads it at run time if
   it is there then (a program may write it first), else dies "Can't locate REL in @INC .." like perl */
static PN p5_require_missing(Potion *P, long lineno, PN line, const char *rel) {
  char at[300];
  snprintf(at, sizeof at, "%s line %ld", p5_cur_filename ? p5_cur_filename : "-", lineno);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5requiresoft"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, potion_str(P, rel), PN_NIL, PN_NIL, lineno, line)),
                                              potion_source(P, AST_VALUE, potion_str(P, at), PN_NIL, PN_NIL, lineno, line)),
                         PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* use/no of a module that is not in @INC: the require runs at parse time (a BEGIN block), so the error aborts the
   compilation ("BEGIN failed--compilation aborted"), or sets $@ of the eval STRING being compiled */
static PN p5_use_missing(Potion *P, long lineno, PN line, const char *rel) {
  return p5_begin_run(P, lineno, line, potion_source(P, AST_BLOCK, PN_TUP(p5_require_missing(P, lineno, line, rel)), PN_NIL, PN_NIL, lineno, line));
}
/* Foo::Bar -> Foo/Bar.pm */
static void p5_mod_rel(const char *mod, char *rel, size_t n) {
  const char *s;
  char *d;
  for (s = mod, d = rel; *s && d < rel + n - 4; s++) {
    if (s[0] == ':' && s[1] == ':') { *d++ = '/'; s++; } else *d++ = *s;
  }
  strcpy(d, ".pm");
}
/* no Module LIST: a module p2 has (native, its own, in @INC) is the no-op it was, a missing one dies like `use` */
static PN p5_no_module(Potion *P, long lineno, PN line, PN name) {
  char mod[96], rel[128], *path;
  if (!PN_IS_STR(name) || PN_STR_LEN(name) == 0 || PN_STR_LEN(name) >= (long)sizeof mod) return PN_TUP0();
  memcpy(mod, PN_STR_PTR(name), PN_STR_LEN(name) + 1);
  if (p5_native_module(mod)) return PN_TUP0();
  p5_mod_rel(mod, rel, sizeof rel);
  if (p5_builtin_module(rel)) return PN_TUP0();
  if ((path = potion_find_require(P, rel))) { free(path); return PN_TUP0(); }
  return p5_use_missing(P, lineno, line, rel);
}
static PN p5_use_module(Potion *P, long lineno, PN line, PN name, const char *lt, long ll, int import) {
  char mod[96], rel[128], want[64] = "", *path, *src, *text;
  const char *bsrc;
  int k, seen = 0;
  PN stmts = PN_TUP0(), code;
  if (!PN_IS_STR(name) || PN_STR_LEN(name) == 0 || PN_STR_LEN(name) >= (long)sizeof mod) return p5_modname_stmt(P, lineno, line, name, 0);
  memcpy(mod, PN_STR_PTR(name), PN_STR_LEN(name) + 1);
  if (import && !strcmp(mod, "open") && lt && ll > 0) /* use open qw(:std :encoding(UTF-8)): from here on, also at parse time */
    return PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5useopen"), potion_source(P, AST_LIST,
             PN_TUP(potion_source(P, AST_VALUE, PN_STRN(lt, ll), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
  if (p5_native_module(mod)) { /* use: nothing to load; require: true (threads: dies) */
    PN st = p5_modname_stmt(P, lineno, line, name, 0);
    if (import && !strcmp(mod, "types") && lt && ll >= 6 && p5_memfind(lt, ll, "strict", 6)) /* use types 'strict': type errors die */
      return PN_TUP(potion_source(P, AST_MSG, PN_STR("p5typesstrict"), potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, PN_NUM(1),
                    PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line));
    if (import && !strcmp(mod, "vars") && p5_pkg[0]) { /* use vars qw($x @a): the package variables, as `our` (File/Path.pm's @EXPORT_OK) */
      long i = 0;
      while (i < ll) {
        if ((lt[i] == '$' || lt[i] == '@' || lt[i] == '%') && i + 1 < ll && (isalpha((unsigned char)lt[i + 1]) || lt[i + 1] == '_')) {
          char key[160];
          long b = i + 1, e = b;
          int kl, k;
          while (e < ll && (isalnum((unsigned char)lt[e]) || lt[e] == '_')) e++;
          kl = snprintf(key, sizeof key, "%c%s::%.*s", lt[i], p5_pkg, (int)(e - b), lt + b);
          for (k = 0; k < p5_ours_n; k++) if (!strcmp(p5_ours[k], key)) break;
          if (kl < 64 && k == p5_ours_n && p5_ours_n < 256) strcpy(p5_ours[p5_ours_n++], key);
          i = e;
        } else i++;
      }
    }
    if (import || (PN_IS_PTR(st) && PN_VTYPE(st) == PN_TSOURCE)) return st;
    return potion_source(P, AST_VALUE, PN_NUM(1), PN_NIL, PN_NIL, lineno, line);
  }
  p5_mod_rel(mod, rel, sizeof rel);
  { /* BEGIN { $INC{'Foo.pm'} = .. } use Foo; (op/overload_integer.t): loaded, only the import */
    PN inc = potion_send(P->lobby, PN_STR("%INC"));
    if (PN_IS_TABLE(inc) && PN_TEST(potion_table_at(P, PN_NIL, inc, potion_str(P, rel)))) seen = 1;
  }
  path = seen ? strdup(rel) : potion_find_require(P, rel);
  bsrc = seen ? NULL : p5_builtin_module(rel);
  if (bsrc && (!path || p5_in_perl5_lib(path))) { free(path); path = malloc(strlen(rel) + 9); sprintf(path, "builtin:%s", rel); }
  else bsrc = NULL;
  if (!path) return import ? p5_use_missing(P, lineno, line, rel) : p5_require_missing(P, lineno, line, rel);
  for (k = 0; k < p5_mods_n; k++) if (!strcmp(p5_mods_loaded[k], mod)) seen = 1;
  for (k = 0; k < p5_mods_loading_n; k++) if (!strcmp(p5_mods_loading[k], mod)) seen = 1; /* A requires B requires A */
  if (!seen) {
    FILE *fp = bsrc ? NULL : fopen(path, "rb");
    long sz;
    int mods0 = p5_mods_n;
    if (p5_mods_n < 128) strcpy(p5_mods_loaded[p5_mods_n++], mod);
    if (bsrc) { sz = (long)strlen(bsrc); src = malloc(sz + 1); memcpy(src, bsrc, sz + 1); }
    else {
      if (!fp) { free(path); return PN_TUP0(); }
      fseek(fp, 0, SEEK_END); sz = ftell(fp); fseek(fp, 0, SEEK_SET);
      src = malloc(sz + 1);
      if (!src || fread(src, 1, sz, fp) != (size_t)sz) { fclose(fp); free(src); free(path); return PN_TUP0(); }
      fclose(fp);
      src[sz] = 0;
    }
    p5_note_args(P); /* the module's subs may read @_ and get called from anywhere */
    if (import && ll == 0) { /* use Module;: the default exports, @EXPORT = qw(..) of its source (p5_note_imports) */
      const char *ex = strstr(src, "@EXPORT = qw(");
      if (ex) { const char *b = ex + 13, *e = strchr(b, ')'); if (e) p5_note_imports(b, e - b); }
    }
    if (strstr(src, "XSLoader::load()") || strstr(src, "XSLoader::load;")) { /* perl takes the caller's package: the module */
      char *ns = malloc(sz + 1), *o = ns, *q;
      size_t extra = 0;
      for (q = src; (q = strstr(q, "XSLoader::load")); q += 14) extra += strlen(mod) + 4;
      ns = realloc(ns, sz + extra + 1);
      if (!ns) potion_allocation_error();
      o = ns;
      for (q = src; *q; ) {
        if (!strncmp(q, "XSLoader::load()", 16) || !strncmp(q, "XSLoader::load;", 15)) {
          o += sprintf(o, "XSLoader::load('%s')", mod);
          q += q[14] == '(' ? 16 : 14;
        } else *o++ = *q++;
      }
      *o = 0;
      free(src);
      src = ns;
      sz = (long)(o - ns);
    }
    p5_xs_preload(P, src, mod);
    { int outer = p5_soft_parse;
      p5_soft_parse = p5_parse_depth + 1;
      p5_soft_failed = 0;
      if (p5_mods_loading_n < 32) strcpy(p5_mods_loading[p5_mods_loading_n], mod);
      p5_mods_loading_n++;
      code = p2_parse(P, potion_str2(P, src, sz), path);
      p5_mods_loading_n--;
      p5_soft_parse = outer; }
    free(src);
    if (p5_module_fail) { /* a BEGIN block of the module died: the require dies with it (at run time: an eval catches it) */
      char at[300];
      PN msg, die;
      snprintf(at, sizeof at, "%s line %ld", p5_cur_filename ? p5_cur_filename : "-", lineno);
      msg = potion_str_format(P, "%sCompilation failed in require at %s.\n", p5_module_fail, at);
      free(p5_module_fail); p5_module_fail = NULL;
      p5_soft_failed = 0;
      free(path);
      die = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("die"),
              potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, msg, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
              PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
      return import ? p5_begin_run(P, lineno, line, potion_source(P, AST_BLOCK, PN_TUP(die), PN_NIL, PN_NIL, lineno, line)) : die;
    }
    if (p5_soft_failed) {
      p5_soft_failed = 0;
      if (p5_mods_n > mods0 + 1) p5_mods_n = mods0 + 1; /* the modules it used went with its code: a later use loads them again */
      fprintf(stderr, "p2: %s cannot be parsed yet, `%s %s` is ignored\n", path, import ? "use" : "require", mod);
      free(path);
      return PN_TUP0();
    }
    if (code && PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0))) {
      PN_SIZE i;
      for (i = 0; i < PN_TUPLE_LEN(PN_S(code, 0)); i++) stmts = PN_PUSH(stmts, PN_TUPLE_AT(PN_S(code, 0), i));
    }
  }
  free(path);
  /* back in the package of the use statement at run time, then the import */
  while (ll > 0 && isspace((unsigned char)lt[ll - 1])) ll--;
  while (ll > 0 && isspace((unsigned char)*lt)) { lt++; ll--; }
  if (ll > 0 && (isdigit((unsigned char)*lt) || (*lt == 'v' && ll > 1 && isdigit((unsigned char)lt[1])))) { /* use File::Path 2.06 qw(rmtree): the version is no import */
    long v = 1;
    while (v < ll && (isalnum((unsigned char)lt[v]) || lt[v] == '.' || lt[v] == '_')) v++;
    if (v == ll || isspace((unsigned char)lt[v]) || lt[v] == ';') {
      if (v < (long)sizeof want && !p5_builtin_module(rel)) { memcpy(want, lt, v); want[v] = 0; } /* (p2's own modules are as new as it needs) */
      lt += v; ll -= v;
      while (ll > 0 && isspace((unsigned char)*lt)) { lt++; ll--; }
    }
  }
  text = malloc(6 * sizeof mod + ll + 260);
  k = sprintf(text, "p5pkg('%s');", p5_pkg[0] ? p5_pkg : "main");
  if (import && want[0]) k += sprintf(text + k, "'%s'->VERSION('%s');", mod, want); /* use Module VERSION */
  if (import && ll > 0) p5_note_imports(lt, ll);
  if (import && !(ll == 2 && lt[0] == '(' && lt[1] == ')'))
    sprintf(text + k, "p5import('%s', '%s', \\@%s::EXPORT, \\@%s::EXPORT_OK, \\%%%s::EXPORT_TAGS, [%.*s]);",
            mod, p5_pkg[0] ? p5_pkg : "main", mod, mod, mod, (int)ll, lt);
  code = p2_parse(P, potion_str(P, text), "-");
  free(text);
  if (code && PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0))) {
    PN_SIZE i;
    for (i = 0; i < PN_TUPLE_LEN(PN_S(code, 0)); i++) stmts = PN_PUSH(stmts, PN_TUPLE_AT(PN_S(code, 0), i));
  }
  p5_require_seen++;
  if (p5_subnest > 0 && PN_TUPLE_LEN(stmts)) {
    /* require/use inside a sub (File/Path.pm: `sub _carp { require Carp; .. }`): the module's code goes in front of the
       outermost sub, like a named sub inside a sub (p5_subnest_out); its subs would be nested in this one, and a sub
       that never runs would leave the module unloaded for every later site */
    { static int rooted; if (!rooted) { potion_gc_root(P, &p5_hoist); rooted = 1; } }
    if (!p5_hoist) p5_hoist = PN_TUP0();
    p5_hoist = PN_PUSH(p5_hoist, potion_source(P, AST_BLOCK, stmts, PN_NIL, PN_NIL, lineno, line));
    return potion_source(P, AST_VALUE, PN_NUM(1), PN_NIL, PN_NIL, lineno, line);
  }
  return potion_source(P, AST_BLOCK, stmts, PN_NIL, PN_NIL, lineno, line);
}
/* use lib LIST: the quoted or qw() directories are added to @INC at parse time */
static PN p5_use_lib(Potion *P, const char *lt, long ll) {
  const char *p = lt, *e = lt + ll;
  while (p < e) {
    char dir[1024];
    size_t n = 0;
    if (*p == '\'' || *p == '"') {
      char q = *p++;
      while (p < e && *p != q && n < sizeof dir - 1) dir[n++] = *p++;
      p++;
    } else if (p + 2 < e && p[0] == 'q' && p[1] == 'w') {
      p += 2;
      while (p < e && isspace((unsigned char)*p)) p++;
      if (p < e) p++; /* the delimiter */
      continue;
    } else if (isalnum((unsigned char)*p) || *p == '/' || *p == '.' || *p == '_') {
      while (p < e && !isspace((unsigned char)*p) && *p != ')' && *p != ']' && *p != '}' && *p != '>' && *p != ',' && *p != ';' && n < sizeof dir - 1) dir[n++] = *p++;
    } else { p++; continue; }
    dir[n] = 0;
    if (n) potion_loader_add(P, potion_str(P, dir));
  }
  return PN_TUP0();
}
/* the condition of `while (COND) BLOCK` / `if (COND) BLOCK` / `UNTIL` is in scalar context:
 * a one-item list: @a is its length, each %h its key, keys %h the count (p5_cond).
 * Only for while/if/elseif — foreach/for use the list as the iterated list.
 * greg note: single-letter rule symbols (a, m, l, ...) are #defined in the generated action
 * blocks, so macros that use `->a` (PN_S) must not be expanded there — keep such checks in
 * the top-of-file C section. */
static PN p5_special_cond(Potion *P, long lineno, PN line, PN m, PN l) {
  if (!(PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0))
        && (!strcmp(PN_STR_PTR(PN_S(m, 0)), "while") || !strcmp(PN_STR_PTR(PN_S(m, 0)), "if") || !strcmp(PN_STR_PTR(PN_S(m, 0)), "elseif"))))
    return l;
  if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST
      && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1) {
    PN it = p5_cond(P, lineno, line, PN_TUPLE_AT(PN_S(l, 0), 0));
    if (it != PN_TUPLE_AT(PN_S(l, 0), 0)) { PN_TUPLE_AT(PN_S(l, 0), 0) = it; PN_TOUCH(PN_S(l, 0)); } /* the barrier of the tuple written: an old
       tuple not remembered kept a stale node after a minor collection (`while (@a)` made a cyclic AST) */
  }
  return l;
}

/* $r->[i], $h->{k}, and chains like $r->[0]{k}[2]: chain is the tuple
 * [base, key1, key2, ...]. Reads send "at" for every step; an assignment
 * sends "p5put"(key, value) for the last one (like put, but the expression
 * yields the stored value, as perl's element assignment does). Arrays are
 * tuples and hashes are tables, both heap objects, so they already behave
 * as references. */
/* the key of a chain step: `[ i ]` keys are marked EXPR[i, MSG p5ixmark] by elemkey (the chain keeps the subscript kind
 * for autovivification); the mark is stripped here, *ARR tells an array subscript from a hash one */
static PN p5_ixkey(PN k, int *arr) {
  if (arr) *arr = 0;
  if (PN_IS_PTR(k) && PN_VTYPE(k) == PN_TSOURCE && PN_PART(k) == AST_EXPR && PN_IS_TUPLE(PN_S(k, 0)) && PN_TUPLE_LEN(PN_S(k, 0)) == 2) {
    PN m = PN_TUPLE_AT(PN_S(k, 0), 1);
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5ixmark")) {
      if (arr) *arr = 1;
      return PN_TUPLE_AT(PN_S(k, 0), 0);
    }
  }
  return k;
}
static PN p5_anonhash(Potion *P, long lineno, PN line, PN items);
static PN p5_defor(Potion *P, long lineno, PN line, PN a, PN b);
static PN p5_elem_op0(Potion *P, long lineno, PN line, PN chain, const char *op, PN value) {
  long i, n = PN_TUPLE_LEN(chain);
  PN out = PN_TUP(PN_TUPLE_AT(chain, 0));
  int store = op && value != PN_NIL && !strcmp(op, "put");
  for (i = 1; i < n; i++) {
    int last = i == n - 1 && op != NULL && !store;
    int arr;
    PN args, msg;
    PN key = PN_TUP(p5_ixkey(PN_TUPLE_AT(chain, i), &arr));
    if (last && value != PN_NIL) key = PN_PUSH(key, value);
    args = potion_source(P, AST_LIST, key, PN_NIL, PN_NIL, lineno, line);
    /* the other ops (p5delete, p5exists, ...) keep their own message; a store is built from the read chain */
    msg = potion_source(P, AST_MSG, PN_STR(last ? op : "at"), args, PN_NIL, lineno, line);
    if (arr) p5_note_arrstep(P, msg);
    out = PN_PUSH(out, msg);
  }
  out = potion_source(P, AST_EXPR, out, PN_NIL, PN_NIL, lineno, line);
  return store ? p5_elem_store(P, lineno, line, out, value) : out;
}
static PN p5_elem_op(Potion *P, long lineno, PN line, PN chain, const char *op, PN value) {
  return p5_elem_op0(P, lineno, line, chain, op, value);
}
static PN p5_elem_chain(Potion *P, long lineno, PN line, PN chain, PN value) {
  return p5_elem_op(P, lineno, line, chain, value != PN_NIL ? "put" : NULL, value);
}

/* push/unshift @a, i1, i2: EXPR[@a, push(i1), push(i2)]; every send returns
 * the array, so the chain works. unshift items go in reverse order. */
static PN p5_flatten_multi(Potion *P, long lineno, PN line, PN list_ast);
/* the flattened list p5_flatten_multi builds: EXPR[..[x.p5ext(y)]] */
static int p5_is_extlist(PN n) {
  PN st, m;
  while (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) > 0) {
    st = PN_S(n, 0);
    m = PN_TUPLE_AT(st, PN_TUPLE_LEN(st) - 1);
    if (PN_TUPLE_LEN(st) == 1 && PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_EXPR) { n = m; continue; }
    return PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5ext");
  }
  return 0;
}
static PN p5_unparen(Potion *P, PN e);
static int p5_arrayish(Potion *P, PN item);
static PN p5_push(Potion *P, long lineno, PN line, PN op, PN arr, PN items) {
  PN out;
  { /* push @$x, ...: an undef scalar $x springs to life as an array reference */
    PN a0 = PN_IS_PTR(arr) && PN_TYPE(arr) == PN_TSOURCE && PN_SRC(arr)->part == AST_EXPR ? (PN)PN_SRC(arr)->a[0] : PN_NIL;
    if (PN_IS_TUPLE(a0) && PN_TUPLE_LEN(a0) == 2) {
      PN x = PN_TUPLE_AT(a0, 0), m = PN_TUPLE_AT(a0, 1);
      PN xm = PN_IS_PTR(x) && PN_TYPE(x) == PN_TSOURCE && PN_SRC(x)->part == AST_EXPR && PN_IS_TUPLE((PN)PN_SRC(x)->a[0]) &&
              PN_TUPLE_LEN((PN)PN_SRC(x)->a[0]) == 1 ? PN_TUPLE_AT((PN)PN_SRC(x)->a[0], 0) : x;
      if (PN_IS_PTR(m) && PN_TYPE(m) == PN_TSOURCE && PN_SRC(m)->part == AST_MSG && PN_IS_STR((PN)PN_SRC(m)->a[0]) &&
          !strcmp(PN_STR_PTR((PN)PN_SRC(m)->a[0]), "p5aref") &&
          PN_IS_PTR(xm) && PN_TYPE(xm) == PN_TSOURCE && PN_SRC(xm)->part == AST_MSG && PN_IS_STR((PN)PN_SRC(xm)->a[0]) &&
          PN_STR_LEN((PN)PN_SRC(xm)->a[0]) > 1 && PN_STR_PTR((PN)PN_SRC(xm)->a[0])[0] == '$' && (PN)PN_SRC(xm)->a[1] == PN_NIL) {
        PN viv = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(x), potion_source(P, AST_MSG, PN_STR("p5viv"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
        arr = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, x, viv, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
      } else if (PN_IS_PTR(m) && PN_TYPE(m) == PN_TSOURCE && PN_SRC(m)->part == AST_MSG && PN_IS_STR((PN)PN_SRC(m)->a[0]) &&
                 !strcmp(PN_STR_PTR((PN)PN_SRC(m)->a[0]), "p5aref") && p5_is_elem(P, xm)) { /* push @{$h{k}}, ..: the element springs to an array */
        PN nv = p5_defor(P, lineno, line, xm, p5_newcont(P, lineno, line, 1));
        PN viv = PN_PART(xm) == AST_MSG ? p5_fix_assign(P, lineno, line, potion_source(P, AST_ASSIGN, xm, nv, PN_NIL, lineno, line))
                                        : p5_elem_store(P, lineno, line, xm, nv); /* $h{k} is a MSG, $r->{k}{j} an EXPR chain */
        arr = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(viv), arr), PN_NIL, PN_NIL, lineno, line);
      }
    }
  }
  { PN an = arr;
    while (PN_IS_PTR(an) && PN_VTYPE(an) == PN_TSOURCE && PN_PART(an) == AST_EXPR && PN_IS_TUPLE(PN_S(an, 0)) && PN_TUPLE_LEN(PN_S(an, 0)) == 1)
      an = PN_TUPLE_AT(PN_S(an, 0), 0);
    if (PN_IS_PTR(an) && PN_VTYPE(an) == PN_TSOURCE && PN_PART(an) == AST_MSG && PN_S(an, 1) == PN_NIL && PN_IS_STR(PN_S(an, 0)) &&
        PN_STR_PTR(PN_S(an, 0))[0] == '@' && PN_STR_LEN(PN_S(an, 0)) < 32 && p5_viv_depth > 0 && !p5_is_session(PN_S(an, 0)) &&
        !strstr(PN_STR_PTR(PN_S(an, 0)), "::") && !p5_repl_special("@", PN_STR_PTR(PN_S(an, 0)) + 1) && strcmp(PN_STR_PTR(PN_S(an, 0)), "@ISA")) {
      /* push @a, ..: the array exists when the program starts (a package array, or the file's `my @a` created early); the
         push works in place, a nil variable would lose it */
      int vi, have = 0;
      for (vi = 0; vi < p5_viv_n && !have; vi++) if (!strcmp(p5_viv[vi], PN_STR_PTR(PN_S(an, 0)))) have = 1;
      if (!have) p5_viv_add(PN_STR_PTR(PN_S(an, 0)));
    } else if (PN_IS_PTR(an) && PN_VTYPE(an) == PN_TSOURCE && PN_PART(an) == AST_MSG && PN_S(an, 1) == PN_NIL && PN_IS_STR(PN_S(an, 0)) &&
               PN_STR_PTR(PN_S(an, 0))[0] == '@' && strstr(PN_STR_PTR(PN_S(an, 0)), "::")) {
      /* push @Pkg::a, ..: a package array springs to life (@Pkg::ISA too: the method lookup reads it) */
      PN viv = p5_fix_assign(P, lineno, line, potion_source(P, AST_ASSIGN, an, p5_defor(P, lineno, line, an, p5_newcont(P, lineno, line, 1)), PN_NIL, lineno, line));
      arr = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_BLOCK, PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(viv), PN_NIL, PN_NIL, lineno, line)), an),
              PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    }
  }
  out = PN_TUP(arr);
  if (PN_TUPLE_LEN(items) > 0) {
    /* push @a, 1, @b, (): the flattened list is added by one native (p5pushall / p5unshiftall) */
    PN lst = potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line);
    PN flat;
    if (PN_TUPLE_LEN(items) == 1) { /* the item itself when it is a list (@b, (1,2), qw()), else a one element list */
      PN it = p5_unparen(P, PN_TUPLE_AT(items, 0));
      flat = p5_arrayish(P, it) || p5_is_extlist(it) ? it : potion_source(P, AST_LIST, PN_TUP(it), PN_NIL, PN_NIL, lineno, line);
    } else flat = p5_flatten_multi(P, lineno, line, lst);
    PN args = potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(flat), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    out = PN_PUSH(out, potion_source(P, AST_MSG, PN_STR(PN_STR_PTR(op)[0] == 'u' ? "p5unshiftall" : PN_STR_PTR(op)[0] == 'a' ? "p5asetall" : PN_STR_PTR(op)[0] == 'h' ? "p5hsetall" : "p5pushall"), args, PN_NIL, lineno, line));
  } else if (PN_STR_PTR(op)[0] == 'p' || PN_STR_PTR(op)[0] == 'u') /* push @a: a tied array gets its PUSH / UNSHIFT call too */
    out = PN_PUSH(out, potion_source(P, AST_MSG, PN_STR(PN_STR_PTR(op)[0] == 'u' ? "p5unshiftall" : "p5pushall"), potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR,
            PN_TUP(potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line));
  else if (PN_STR_PTR(op)[0] == 'a' || PN_STR_PTR(op)[0] == 'h') /* @$r = () / %$r = (): no elements */
    out = PN_PUSH(out, potion_source(P, AST_MSG, PN_STR(PN_STR_PTR(op)[0] == 'a' ? "p5asetall" : "p5hsetall"), potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR,
            PN_TUP(potion_source(P, AST_LIST, PN_NIL, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line));
  if (PN_STR_PTR(op)[0] != 'a' && PN_STR_PTR(op)[0] != 'h') /* the value is the new number of elements; of an assignment the container */
    out = PN_PUSH(out, potion_source(P, AST_MSG, PN_STR("length"), PN_NIL, PN_NIL, lineno, line));
  return potion_source(P, AST_EXPR, out, PN_NIL, PN_NIL, lineno, line);
}
/* @$r = LIST / @{EXPR} = LIST: the elements are stored in place into the array the reference points to (an undef
   $r or element springs to an array, as for push); any other node is returned unchanged */
static PN p5_aref_assign(Potion *P, long lineno, PN line, PN n) {
  PN l, m;
  if (!(PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_ASSIGN)) return n;
  l = PN_S(n, 0);
  while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1 &&
         PN_IS_PTR(PN_TUPLE_AT(PN_S(l, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(l, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(l, 0), 0)) == AST_EXPR)
    l = PN_TUPLE_AT(PN_S(l, 0), 0);
  if (!(PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 2)) return n;
  m = PN_TUPLE_AT(PN_S(l, 0), 1);
  if (!(PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) &&
        (!strcmp(PN_STR_PTR(PN_S(m, 0)), "p5aref") || !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5href")))) return n;
  { PN r = PN_S(n, 1);   /* a list (3, 4) gives its items, () none */
    PN op = PN_STR(!strcmp(PN_STR_PTR(PN_S(m, 0)), "p5href") ? "hset" : "aset"); /* %$r = LIST: the hash is filled in place too */
    while (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_EXPR && PN_IS_TUPLE(PN_S(r, 0)) && PN_TUPLE_LEN(PN_S(r, 0)) == 1 &&
           PN_IS_PTR(PN_TUPLE_AT(PN_S(r, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(r, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(r, 0), 0)) == AST_LIST)
      r = PN_TUPLE_AT(PN_S(r, 0), 0);
    if (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_LIST)
      return p5_push(P, lineno, line, op, l, PN_IS_TUPLE(PN_S(r, 0)) ? PN_S(r, 0) : PN_TUP0());
    return p5_push(P, lineno, line, op, l, PN_TUP(PN_S(n, 1))); }
}

/* %h = TABLE assigns; %$r = TABLE / %{EXPR} = TABLE fills the hash the reference points to in place (the reference is
   the table: a new one would only rebind the variable $r) */
static PN p5_hash_store(Potion *P, long lineno, PN line, PN l, PN tbl) {
  int deref = !(PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MSG) ||
              (PN_IS_STR(PN_S(l, 0)) && PN_STR_PTR(PN_S(l, 0))[0] == '$');
  if (!deref) { p5_sub_global(PN_S(l, 0)); return potion_source(P, AST_ASSIGN, l, tbl, PN_NIL, lineno, line); }
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(l), potion_source(P, AST_MSG, PN_STR("p5hsetall"),
           potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(tbl), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* \(EXPR): a reference to the one value; \($x) aliases $x, \(@a) stays the array */
static PN p5_paren_ref(Potion *P, long lineno, PN line, PN e) {
  PN u = p5_unparen(P, e);
  while (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 1)
    u = PN_TUPLE_AT(PN_S(u, 0), 0);
  if (p5_is_arrvar(u) || p5_arrayish(P, u)) return potion_source(P, AST_EXPR, PN_TUP(e), PN_NIL, PN_NIL, lineno, line); /* \(map ..): a list */
  if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_MSG && PN_S(u, 1) == PN_NIL && PN_IS_STR(PN_S(u, 0)) && PN_STR_PTR(PN_S(u, 0))[0] == '$')
    return p5_scalar_ref(P, lineno, line, u);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5mkvref"),
           potion_source(P, AST_LIST, PN_TUP(e), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* syswrite FH, LIST without parens: FH->p5syswrite(data, len, off) with the missing ones undef */
static PN p5_syswrite_ast(Potion *P, long lineno, PN line, PN h, PN l) {
  PN args = PN_TUP0();
  PN_SIZE i;
  for (i = 0; i < 3; i++)
    args = PN_PUSH(args, PN_IS_TUPLE(l) && i < PN_TUPLE_LEN(l) ? p5_unparen(P, PN_TUPLE_AT(l, i)) : potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line));
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(h), potion_source(P, AST_MSG, PN_STR("p5syswrite"),
           potion_source(P, AST_LIST, args, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* sort NAME LIST: the comparator block calls NAME, with ($a, $b) when its prototype is ($$) */
/* sort $subref LIST: ($a, $b) are also the arguments, for a sub with the ($$) prototype (perl decides at run time) */
static PN p5_sort_ab(Potion *P) {
  return potion_source(P, AST_LIST, PN_PUSH(PN_TUP(potion_source(P, AST_MSG, PN_STR("$a"), PN_NIL, PN_NIL, 0, PN_NIL)),
           potion_source(P, AST_MSG, PN_STR("$b"), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
}
static PN p5_sort_by(Potion *P, long lineno, PN line, PN n) {
  const char *nm = PN_IS_STR(n) ? PN_STR_PTR(n) : NULL, *pr;
  long nl = nm ? (long)PN_STR_LEN(n) : 0;
  if (nm && nl > 2 && !strncmp(nm, "::", 2)) nm += 2, nl -= 2;           /* sort ::name LIST */
  else if (nm && nl > 6 && !strncmp(nm, "main::", 6)) nm += 6, nl -= 6;
  pr = nm ? p5_proto_of(nm, nl) : NULL;
  PN args = pr && !strcmp(pr, "$$") /* perl passes no arguments to the others: `sort rec 1, 2` of a recursive sub */
    ? PN_PUSH(PN_TUP(potion_source(P, AST_MSG, PN_STR("$a"), PN_NIL, PN_NIL, lineno, line)), potion_source(P, AST_MSG, PN_STR("$b"), PN_NIL, PN_NIL, lineno, line))
    : PN_NIL;
  if (nm && nl != (long)PN_STR_LEN(n)) n = potion_str2(P, nm, nl); /* main's subs have their plain names */
  return potion_source(P, AST_BLOCK, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, n,
           potion_source(P, AST_LIST, args, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* splice(@a, OFF, LEN, LIST): T is (LEN, LIST-or-nil, nil) */
static PN p5_splice_ast(Potion *P, long lineno, PN line, PN arr, PN off, PN t) {
  PN items = PN_TUPLE_LEN(t) > 1 ? PN_TUPLE_AT(t, 1) : potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line);
  PN args = PN_PUSH(PN_PUSH(PN_TUP(p5_cond(P, lineno, line, off)), p5_cond(P, lineno, line, PN_TUPLE_AT(t, 0))), items); /* splice(@a, @a, 0, ..): OFFSET and LENGTH are scalars */
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(arr), potion_source(P, AST_MSG, PN_STR("p5splice"),
           potion_source(P, AST_LIST, args, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* substr($s, OFF [, LEN]) = R and substr($s, OFF, LEN, R): $s = $s->p5substrset(OFF, LEN, R) */
static PN p5_substr_set(Potion *P, long lineno, PN line, PN var, PN off, PN len, PN repl) {
  PN call = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(var), potion_source(P, AST_MSG, PN_STR("p5substrset"),
              potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(p5_unparen(P, off)), len), p5_unparen(P, repl)), PN_NIL, PN_NIL, lineno, line),
              PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, var, call, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* substr($s, OFF, LEN, R): the replaced part is the value, p5first2(substr($s, OFF, LEN), $s = ..); an undef LEN is 0 */
static PN p5_substr4(Potion *P, long lineno, PN line, PN var, PN off, PN len, PN repl) {
  PN l0 = potion_source(P, AST_PLUS, len, potion_source(P, AST_VALUE, PN_NUM(0), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  PN old = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("substr"),
             potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(var), p5_unparen(P, off)), l0), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
             PN_NIL, PN_NIL, lineno, line);
  PN set = p5_substr_set(P, lineno, line, var, off, l0, repl);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5first2"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(old), set), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* {k => v, ...} anonymous hash: LIST -> table */
static PN p5_flatten_multi(Potion *P, long lineno, PN line, PN list_ast);
static PN p5_anonhash(Potion *P, long lineno, PN line, PN items) {
  PN lst = potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line);
  if (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1 && (p5_arrayish(P, PN_TUPLE_AT(items, 0)) || p5_is_call_item(PN_TUPLE_AT(items, 0)))) /* { @l } / { map {..} LIST } / { f() }: the pairs of one list, as %h = LIST */
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUPIF(p5_listctx(P, PN_TUPLE_AT(items, 0))), potion_source(P, AST_MSG, PN_STR("p5table"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  { PN f = p5_flatten_multi(P, lineno, line, lst); /* { n => 0, @_ }: array items are spread */
    if (f != lst) return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(f), potion_source(P, AST_MSG, PN_STR("table"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line); }
  int plain = PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) % 2; /* {1, 2, 3}: an odd number of plain items warns (p5anontable) */
  if (plain) {
    PN_SIZE ai;
    for (ai = 0; ai < PN_TUPLE_LEN(items) && plain; ai++) {
      PN it = PN_TUPLE_AT(items, ai);
      while (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) == 1) it = PN_TUPLE_AT(PN_S(it, 0), 0);
      plain = PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && (PN_PART(it) == AST_VALUE ||
              (PN_PART(it) == AST_MSG && PN_S(it, 1) == PN_NIL && PN_IS_STR(PN_S(it, 0)) && PN_STR_PTR(PN_S(it, 0))[0] == '$'));
    }
  }
  PN msg = potion_source(P, AST_MSG, PN_STR(plain ? "p5anontable" : "table"), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(lst), msg),
                       PN_NIL, PN_NIL, lineno, line);
}

/* '(1..5)' and '(@b)' on the rhs of an array assignment: the one item is
 * itself a list, so use it directly instead of nesting it in a one-element
 * tuple (see also the same special case in p5 foreach). */
/* does the list item evaluate to a list that a surrounding list literal flattens?
 * (@a, @$r, @{...}, slices, ranges, map/grep/sort, keys/values/reverse/split) */
static PN p5_pat_array, p5_pat_array_bare;
static int p5_arrayish(Potion *P, PN item) {
  PN n = item, st, m, caps[PN_AST_CAPS];
  if (!p5_pat_array) { /* LIST | MSG(@* | %*, no args) | MSG(list op name, any args) */
    PN sigil = potion_ast_alt(P, PN_PUSH(PN_PUSH(PN_TUP0(), PN_STR("@*")), PN_STR("%*")));
    PN names = PN_TUP0();
    static const char *ops[] = { "p5aref", "p5slice", "p5sliceof", "p5matchall", "p5matchl", "p5range", "p5map", "p5mapr", "p5grep", "p5sort", "keys",
                                 "values", "reverse", "p5lreverse", "split", "p5each", "p5lrepeat", "p5splice", "glob", "p5unpack", "p5unpackl",
                                 "p5gmtimel", "p5localtimel", "p5readdirall", "p5globall", "p5times", "p5hassign", "p5readall", "p5argvall",
                                 "readpipelist", 0 };
    int k;
    for (k = 0; ops[k]; k++) names = PN_PUSH(names, PN_STR(ops[k]));
    p5_pat_array_bare = potion_source(P, AST_MSG, sigil, PN_NIL, potion_ast_wild(P, -1), 0, PN_NIL); potion_gc_root(P, &p5_pat_array_bare);
    p5_pat_array = potion_ast_alt(P, PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(),
      potion_source(P, AST_LIST, potion_ast_wild(P, -1), potion_ast_wild(P, -1), potion_ast_wild(P, -1), 0, PN_NIL)),
      p5_pat_array_bare),
      potion_source(P, AST_MSG, potion_ast_alt(P, names), potion_ast_wild(P, -1), potion_ast_wild(P, -1), 0, PN_NIL)));
    potion_gc_root(P, &p5_pat_array);
  }
  if (potion_ast_match(P, p5_pat_array_bare, item, caps, 0)) return 1; /* a bare @a / %h item */
  for (;;) { /* the last item of EXPR[EXPR[..]] chains is the one that counts */
    if (!PN_IS_PTR(n) || PN_VTYPE(n) != PN_TSOURCE || PN_PART(n) != AST_EXPR) return 0;
    st = PN_S(n, 0);
    if (!PN_IS_TUPLE(st) || PN_TUPLE_LEN(st) == 0) return 0;
    m = PN_TUPLE_AT(st, PN_TUPLE_LEN(st) - 1);
    if (PN_TUPLE_LEN(st) == 1 && PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_EXPR) { n = m; continue; }
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_LIST && PN_TUPLE_LEN(st) != 1) return 0; /* (1, 2) is a list only alone */
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && p5_is_listconst(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0)))) return 1; /* use constant LIST => (..) */
    return potion_ast_match(P, p5_pat_array, m, caps, 0);
  }
}
/* (@b) x 2: the list literal around a lone array is that array */
static PN p5_listlit_array(Potion *P, PN p) {
  PN l = p;
  if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1) l = PN_TUPLE_AT(PN_S(l, 0), 0);
  if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1 &&
      (p5_arrayish(P, PN_TUPLE_AT(PN_S(l, 0), 0)) || p5_do_arrayish(P, PN_TUPLE_AT(PN_S(l, 0), 0))) && !p5_is_listlit(P, PN_TUPLE_AT(PN_S(l, 0), 0)))
    return PN_TUPLE_AT(PN_S(l, 0), 0); /* (@a) x 2, (do { .. @a }) x 2 */
  return p;
}
/* (0, @a, 3) => [0].p5ext(@a).p5ext([3]): consecutive scalar items stay one run */
/* ((map ...), 7): a parenthesized list holding one list valued item is that item itself (not a nested array) */
static PN p5_unwrap_list1(Potion *P, PN it) {
  PN n = it, l, x;
  while (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 1) n = PN_TUPLE_AT(PN_S(n, 0), 0);
  if (!(PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_LIST && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 1)) return it;
  l = PN_TUPLE_AT(PN_S(n, 0), 0);
  x = l;
  while (PN_IS_PTR(x) && PN_VTYPE(x) == PN_TSOURCE && PN_PART(x) == AST_EXPR && PN_IS_TUPLE(PN_S(x, 0)) && PN_TUPLE_LEN(PN_S(x, 0)) == 1) x = PN_TUPLE_AT(PN_S(x, 0), 0);
  if (PN_IS_PTR(x) && PN_VTYPE(x) == PN_TSOURCE && PN_PART(x) == AST_LIST) return it; /* ((1, 2)): handled as a literal */
  return p5_arrayish(P, l) && !p5_is_listlit(P, l) ? l : it;
}
static PN p5_flatten_multi(Potion *P, long lineno, PN line, PN list_ast) {
  PN items = PN_S(list_ast, 0), acc = PN_NIL, run = PN_TUP0();
  PN_SIZE i;
  int any = 0, calls = 0;
  if (!PN_IS_TUPLE(items) || PN_TUPLE_LEN(items) < 2) return list_ast;
  for (i = 0; i < PN_TUPLE_LEN(items); i++) {
    p5_listctx(P, PN_TUPLE_AT(items, i));
    if (p5_arrayish(P, PN_TUPLE_AT(items, i))) any = 1;
    else if (p5_is_callish(PN_TUPLE_AT(items, i))) calls = 1; /* a sub call: maybe a list result */
  }
  if (!any && calls) /* (f(), 9): the list of the items with f's list result spliced in (p5ext) */
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, lineno, line)),
             potion_source(P, AST_MSG, PN_STR("p5ext"), potion_source(P, AST_LIST,
               PN_TUP(potion_source(P, AST_EXPR, PN_TUP(list_ast), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
             PN_NIL, PN_NIL, lineno, line);
  if (!any) return list_ast;
#define P5_EXT(a, other) \
  potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(a), potion_source(P, AST_MSG, PN_STR("p5ext"), \
    potion_source(P, AST_LIST, PN_TUP(other), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), \
    PN_NIL, PN_NIL, lineno, line)
#define P5_RUNLIST(r) potion_source(P, AST_LIST, r, PN_NIL, PN_NIL, lineno, line)
  for (i = 0; i < PN_TUPLE_LEN(items); i++) {
    PN it = p5_unwrap_list1(P, PN_TUPLE_AT(items, i));
    if (p5_arrayish(P, it)) {
      if (PN_TUPLE_LEN(run) > 0) {
        acc = (acc == PN_NIL) ? P5_RUNLIST(run)
                              : P5_EXT(acc, potion_source(P, AST_EXPR, PN_TUP(P5_RUNLIST(run)), PN_NIL, PN_NIL, lineno, line));
        run = PN_TUP0();
      }
      acc = (acc == PN_NIL) ? P5_EXT(potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, lineno, line), it) : P5_EXT(acc, it);
    } else run = PN_PUSH(run, it);
  }
  if (PN_TUPLE_LEN(run) > 0)
    acc = P5_EXT(acc, potion_source(P, AST_EXPR, PN_TUP(P5_RUNLIST(run)), PN_NIL, PN_NIL, lineno, line));
#undef P5_EXT
#undef P5_RUNLIST
  return potion_source(P, AST_EXPR, PN_TUP(acc), PN_NIL, PN_NIL, lineno, line); /* the list itself, not a LIST ast */
}

/* @b = @a copies: a plain array variable on the right is cloned (arrays are the tuples themselves) */
static int p5_is_arrvar(PN n) {
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 1)
    n = PN_TUPLE_AT(PN_S(n, 0), 0);
  return PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_MSG && PN_IS_STR(PN_S(n, 0)) &&
         PN_STR_LEN(PN_S(n, 0)) > 1 && PN_STR_PTR(PN_S(n, 0))[0] == '@' && PN_S(n, 1) == PN_NIL;
}
/* lhs = rhs where both are plain array variables: the rhs is cloned */
static PN p5_copy_rhs(Potion *P, PN lhs, PN rhs) {
  if (p5_is_arrvar(lhs)) { /* @copy = @$ref / @{$h->{l}}: the deref (p5aref) is the array itself, copy it too */
    PN r = rhs, last;
    while (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_EXPR && PN_IS_TUPLE(PN_S(r, 0)) && PN_TUPLE_LEN(PN_S(r, 0)) == 1 &&
           PN_IS_PTR(PN_TUPLE_AT(PN_S(r, 0), 0)) && PN_VTYPE(PN_TUPLE_AT(PN_S(r, 0), 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(PN_S(r, 0), 0)) == AST_EXPR)
      r = PN_TUPLE_AT(PN_S(r, 0), 0);
    last = PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_EXPR && PN_IS_TUPLE(PN_S(r, 0)) && PN_TUPLE_LEN(PN_S(r, 0)) >= 2
           ? PN_TUPLE_AT(PN_S(r, 0), PN_TUPLE_LEN(PN_S(r, 0)) - 1) : PN_NIL;
    if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) && !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5aref"))
      return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(rhs), potion_source(P, AST_MSG, PN_STR("clone"), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
  }
  if (p5_is_arrvar(lhs) && p5_is_arrvar(rhs))
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(rhs), potion_source(P, AST_MSG, PN_STR("clone"), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
  return rhs;
}
static PN p5_readline_all(Potion *P, PN item);
static PN p5_flatten1(Potion *P, PN list_ast) {
  PN items = PN_S(list_ast, 0), only;
  if (!PN_IS_TUPLE(items) || PN_TUPLE_LEN(items) != 1) return list_ast;
  { PN all = p5_readline_all(P, PN_TUPLE_AT(items, 0)); /* @a = <FH>: all the records */
    if (all != PN_NIL) return all; }
  only = p5_listctx(P, PN_TUPLE_AT(items, 0));
  { /* ((LIST)): the inner parentheses add nothing in list context */
    PN in = only;
    while (PN_IS_PTR(in) && PN_VTYPE(in) == PN_TSOURCE && PN_PART(in) == AST_EXPR && PN_IS_TUPLE(PN_S(in, 0)) && PN_TUPLE_LEN(PN_S(in, 0)) == 1) in = PN_TUPLE_AT(PN_S(in, 0), 0);
    if (PN_IS_PTR(in) && PN_VTYPE(in) == PN_TSOURCE && PN_PART(in) == AST_LIST && PN_IS_TUPLE(PN_S(in, 0)) && PN_TUPLE_LEN(PN_S(in, 0)) > 0)
      return PN_TUPLE_LEN(PN_S(in, 0)) == 1 ? p5_flatten1(P, in) : p5_flatten_multi(P, 0, PN_NIL, in);
  }
  { PN hp = p5_hash_pairs(P, only); if (hp != PN_NIL) return hp; }   /* @l = (%h) */
  if (p5_arrayish(P, only)) return only;
  if (PN_PART(only) == AST_EXPR && PN_IS_TUPLE(PN_S(only, 0)) &&
      PN_TUPLE_LEN(PN_S(only, 0)) == 1) {
    PN m = PN_TUPLE_AT(PN_S(only, 0), 0);
    if (PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0))) {
      PN nm = PN_S(m, 0);
      if (PN_STR_LEN(nm) > 1 && PN_STR_PTR(nm)[0] == '@' && PN_S(m, 1) == PN_NIL)
        return only;
      if (PN_STR_LEN(nm) == 7 && !memcmp(PN_STR_PTR(nm), "p5range", 7))
        return only;
    }
  }
  return list_ast;
}

static PN p5_list_elem(Potion *P, long lineno, PN line, PN r, long i) {
  PN items = PN_S(r, 0);
  if (!PN_IS_TUPLE(items))
    return potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line); /* () : undef */
  if (PN_TUPLE_LEN(items) == 1) {
    PN it = PN_TUPLE_AT(items, 0), m = PN_NIL;
    if (PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) &&
        PN_TUPLE_LEN(PN_S(it, 0)) == 1)
      m = PN_TUPLE_AT(PN_S(it, 0), 0);
    if (m != PN_NIL && PN_PART(m) == AST_MSG && PN_S(m, 1) == PN_NIL &&
        PN_IS_STR(PN_S(m, 0)) && PN_STR_LEN(PN_S(m, 0)) > 1 &&
        PN_STR_PTR(PN_S(m, 0))[0] == '@') {
      PN idx = potion_source(P, AST_VALUE, PN_NUM(i), PN_NIL, PN_NIL, lineno, line);
      PN el;
      if (PN_STR_PTR(PN_S(m, 0))[1] == '$') { /* @$ref: $ref->[i] */
        PN rv = potion_source(P, AST_MSG, potion_str(P, PN_STR_PTR(PN_S(m, 0)) + 1),
                              PN_NIL, PN_NIL, lineno, line);
        el = potion_source(P, AST_MSG, PN_STR("at"),
               potion_source(P, AST_LIST, PN_TUP(idx), PN_NIL, PN_NIL, lineno, line),
               PN_NIL, lineno, line);
        return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(rv), el), PN_NIL, PN_NIL, lineno, line);
      }
      el = potion_source(P, AST_MSG, PN_S(m, 0),
                potion_source(P, AST_LIST, PN_TUP(idx), PN_NIL, PN_NIL, lineno, line),
                PN_NIL, lineno, line);
      return potion_source(P, AST_EXPR, PN_TUP(el), PN_NIL, PN_NIL, lineno, line);
    }
  }
  if (!PN_IS_TUPLE(items) || i >= (long)PN_TUPLE_LEN(items))
    return potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line); /* undef */
  return potion_tuple_at(P, 0, items, PN_NUM(i));
}

/* Build a single-quote-like q value from the raw balanced capture. Only an
 * escaped delimiter or backslash loses its leading backslash, matching Perl's
 * non-interpolating quote rules. */
static PN p5_q_string(Potion *P, long lineno, char *s, long len,
                      unsigned char open, unsigned char close) {
  long i;
  P->pbuf = potion_asm_clear(P, P->pbuf);
  for (i = 0; i < len; i++) {
    if (s[i] == '\\' && i + 1 < len &&
        ((unsigned char)s[i + 1] == open ||
         (unsigned char)s[i + 1] == close || s[i + 1] == '\\')) {
      i++;
    }
    P->pbuf = potion_asm_write(P, P->pbuf, s + i, 1);
  }
  return potion_source(P, AST_VALUE,
                       potion_bytes_string(P, PN_NIL, (PN)P->pbuf),
                       PN_NIL, PN_NIL, lineno, P->line);
}

/* "${\ EXPR}" at S (S[0] is '$'): the length up to and including the matching '}', else 0 */
static long p5_rx_refexpr(const char *s, long n) {
  long j = 2, depth = 1;
  if (n < 4 || s[1] != '{') return 0;
  while (j < n && (s[j] == ' ' || s[j] == '\t')) j++;
  if (j >= n || s[j] != '\\') return 0;
  for (; j < n; j++) {
    if (s[j] == '\\') { j++; continue; }
    if (s[j] == '{') depth++;
    else if (s[j] == '}' && --depth == 0) return j + 1;
  }
  return 0;
}
/* Encode Perl's compile-time /i, /m, /s, and /x modifiers as PCRE2 inline
 * options. Keeping the modifier with the pattern lets both =~ and the existing
 * String regex methods use the same two-argument runtime API. */
static int p5_rx_sq; /* the body of m'PAT' (rxm_d11 / rxm_d14): p5_regexp1 does not interpolate, p5_re_lit clears it */
static PN p5_regexp1(Potion *P, long lineno, char *literal, long len);
/* /..(?{ CODE })../ and (?(?{ COND })yes|no): each code block becomes a closure and the PCRE2 callout (?C"p5:K") /
 * (?C"p5c:K") (a condition) in the pattern; the value is p5rxreg(PATTERN, (K, closure, ..)), which registers the
 * closures for lib/p5/p5string.c's callout handler. (??{ CODE }) is not done. */
static long p5_rxcode_seq;
static PN p5_regexp_code(Potion *P, long lineno, char *literal, long len) {
  char *out;
  long i, o = 0;
  PN regs = PN_TUP0(), dyns = PN_TUP0(), pat;
  for (i = 0; i + 2 < len && !(literal[i] == '(' && literal[i + 1] == '?' && (literal[i + 2] == '{' || (literal[i + 2] == '?' && i + 3 < len && literal[i + 3] == '{'))); i++) ;
  if (i + 2 >= len) return p5_regexp1(P, lineno, literal, len);
  out = malloc(len + 64 * 16 + 1);
  if (!out) potion_allocation_error();
  for (i = 0; i < len; i++) {
    int cond = i + 5 < len && !memcmp(literal + i, "(?(?{", 5);
    if (literal[i] == '\\' && i + 1 < len) { out[o++] = literal[i++]; out[o++] = literal[i]; continue; }
    if (i + 4 < len && !memcmp(literal + i, "(??{", 4) && PN_TUPLE_LEN(dyns) < 16) {
      /* (??{ CODE }): the pattern CODE returns, computed when the match op runs (before the match: no $1 of
         this match), a marker (?#p5d:N) that p5rxdyn replaces */
      long b = i + 4, e = b, depth = 1;
      while (e < len && depth > 0) {
        if (literal[e] == '\\' && e + 1 < len) { e += 2; continue; }
        if (literal[e] == '{') depth++;
        else if (literal[e] == '}' && --depth == 0) break;
        e++;
      }
      int matchvars = 0;
      { long m; /* code that reads the state of this match ($^N, $1, $+, $&, $^R, pos) cannot run before it */
        for (m = b; m + 1 < e && !matchvars; m++)
          if (literal[m] == '$' && (isdigit((unsigned char)literal[m + 1]) || literal[m + 1] == '+' || literal[m + 1] == '&' ||
                                     (literal[m + 1] == '^' && m + 2 < e && (literal[m + 2] == 'N' || literal[m + 2] == 'R'))))
            matchvars = 1;
          else if (!strncmp(literal + m, "pos", 3)) matchvars = 1; }
      if (!matchvars && e + 1 < len && literal[e] == '}' && literal[e + 1] == ')') {
        PN code, stmts = PN_NIL;
        { int outer = p5_soft_parse;
          p5_soft_parse = p5_parse_depth + 1;
          p5_soft_failed = 0;
          code = p2_parse(P, PN_STRCAT(PN_STR_PTR(PN_STRN(literal + b, e - b)), ";"), "<(??{})>");
          p5_soft_parse = outer; }
        if (!p5_soft_failed) {
          if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE) stmts = PN_S(code, 0);
          if (stmts == PN_NIL || !PN_IS_TUPLE(stmts) || PN_TUPLE_LEN(stmts) == 0)
            stmts = PN_TUP(potion_source(P, AST_VALUE, PN_STR(""), PN_NIL, PN_NIL, lineno, P->line));
          dyns = PN_PUSH(dyns, potion_source(P, AST_EXPR, PN_TUP(p5_sub_proto(P, lineno, P->line, potion_source(P, AST_BLOCK, stmts, PN_NIL, PN_NIL, lineno, P->line))),
                   PN_NIL, PN_NIL, lineno, P->line));
          o += sprintf(out + o, "(?#p5d:%ld)", (long)PN_TUPLE_LEN(dyns));
          i = e + 1;
          continue;
        }
        p5_soft_failed = 0;
      }
    }
    if ((cond || (i + 3 < len && !memcmp(literal + i, "(?{", 3))) && PN_TUPLE_LEN(regs) < 32) {
      long b = i + (cond ? 5 : 3), e = b, depth = 1;
      while (e < len && depth > 0) { /* the code up to its matching } */
        if (literal[e] == '\\' && e + 1 < len) { e += 2; continue; }
        if (literal[e] == '{') depth++;
        else if (literal[e] == '}' && --depth == 0) break;
        e++;
      }
      if (e + 1 < len && literal[e] == '}' && literal[e + 1] == ')') {
        long k;
        PN code, stmts = PN_NIL;
        { int outer = p5_soft_parse; /* code p2 cannot parse: the block stays (the pattern does not compile, as before) */
          p5_soft_parse = p5_parse_depth + 1;
          p5_soft_failed = 0;
          code = p2_parse(P, PN_STRCAT(PN_STR_PTR(PN_STRN(literal + b, e - b)), ";"), "<(?{})>");
          p5_soft_parse = outer; }
        if (p5_soft_failed) { p5_soft_failed = 0; out[o++] = literal[i]; continue; }
        k = ++p5_rxcode_seq;
        if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE) stmts = PN_S(code, 0);
        if (stmts == PN_NIL || !PN_IS_TUPLE(stmts) || PN_TUPLE_LEN(stmts) == 0)
          stmts = PN_TUP(potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, P->line));
        { /* $_ is the subject (a parameter: also inside a map block, whose $_ is its own parameter) */
          PN sig = PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(), PN_STR("$_")), PN_NUM(':')), PN_NIL);
          PN pr = potion_source(P, AST_PROTO, potion_source(P, AST_LIST, sig, PN_NIL, PN_NIL, lineno, P->line),
                    potion_source(P, AST_BLOCK, stmts, PN_NIL, PN_NIL, lineno, P->line), PN_NIL, lineno, P->line);
          regs = PN_PUSH(PN_PUSH(regs, potion_source(P, AST_VALUE, PN_NUM(k), PN_NIL, PN_NIL, lineno, P->line)),
                   potion_source(P, AST_EXPR, PN_TUP(pr), PN_NIL, PN_NIL, lineno, P->line)); }
        o += sprintf(out + o, cond ? "(?(?=(?C\"p5c:%ld\"))" : "(?C\"p5:%ld\")", k); /* the condition: a lookahead the callout fails */
        i = e + 1; /* the ) of (?{..}); a condition keeps its own ( (?(..) open */
        if (cond) i = e + 1;
        continue;
      }
    }
    out[o++] = literal[i];
  }
  pat = p5_regexp1(P, lineno, out, o);
  free(out);
  if (PN_TUPLE_LEN(dyns))
    pat = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5rxdyn"),
            potion_source(P, AST_LIST, PN_PUSH(PN_TUP(pat), potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST, dyns, PN_NIL, PN_NIL, lineno, P->line)), PN_NIL, PN_NIL, lineno, P->line)), PN_NIL, PN_NIL, lineno, P->line),
            PN_NIL, lineno, P->line)), PN_NIL, PN_NIL, lineno, P->line);
  if (PN_TUPLE_LEN(regs) == 0) return pat;
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5rxreg"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(pat), potion_source(P, AST_LIST, regs, PN_NIL, PN_NIL, lineno, P->line)), PN_NIL, PN_NIL, lineno, P->line),
           PN_NIL, lineno, P->line)), PN_NIL, PN_NIL, lineno, P->line);
}
static PN p5_listsep(Potion *P);
/* @name / @Pkg::name / @{name} / @{+} / @{-} at S (n bytes): the length of the array in a pattern, its name in NM; 0 if none
   (perl does not interpolate @- and @+ in a pattern) */
static long p5_rx_arr(const char *s, long n, char *nm, long nmmax) {
  long j = 1, k = 0;
  int brace = 0;
  if (n < 2 || s[0] != '@') return 0;
  if (s[1] == '{') { brace = 1; j = 2; }
  if (brace && j + 1 < n && (s[j] == '+' || s[j] == '-') && s[j + 1] == '}') { nm[0] = s[j]; nm[1] = 0; return j + 2; }
  if (j >= n || !(isalpha((unsigned char)s[j]) || s[j] == '_')) return 0;
  while (j < n && (isalnum((unsigned char)s[j]) || s[j] == '_' || (s[j] == ':' && j + 2 < n && s[j + 1] == ':' && (isalnum((unsigned char)s[j + 2]) || s[j + 2] == '_')))) {
    if (k < nmmax - 2) nm[k++] = s[j];
    if (s[j] == ':') { if (k < nmmax - 2) nm[k++] = ':'; j++; }
    j++;
  }
  nm[k] = 0;
  if (brace) { if (j < n && s[j] == '}') j++; else return 0; }
  return j;
}
static PN p5_regexp1(Potion *P, long lineno, char *literal, long len) {
  long close = len - 1;
  int caseless = 0, multiline = 0, dotall = 0, extended = 0;

  while (close > 0) {
    switch (literal[close]) {
    case 'i': caseless = 1; break;
    case 'm': multiline = 1; break;
    case 's': dotall = 1; break;
    case 'x': extended = 1; break;
    default: goto modifiers_done;
    }
    close--;
  }
modifiers_done:
  /* /$re/, /[$class]/: a '$name' (not '$)' '$|' or '\\$') interpolates the variable; /${\ EXPR}/ the value of EXPR */
  {
    long i, n = close - 1, start = 0;
    int interp = 0;
    for (i = 0; i < n && !p5_rx_sq; i++) {
      if (literal[1 + i] == '\\') { i++; continue; }
      if (literal[1 + i] == '$' && i + 1 < n &&
          (isalpha((unsigned char)literal[2 + i]) || literal[2 + i] == '_' || (literal[2 + i] == '{' && i + 2 < n && isalpha((unsigned char)literal[3 + i])) ||
           (literal[2 + i] >= '0' && literal[2 + i] <= '9') || p5_rx_refexpr(literal + 1 + i, n - i) > 0)) { interp = 1; break; }
      if (literal[1 + i] == '@') { char an[80]; if (p5_rx_arr(literal + 1 + i, n - i, an, sizeof an) > 0) { interp = 1; break; } }
    }
    if (interp) {
      PN acc = PN_NIL;
      char pre[8]; int np = 0;
      if (caseless || multiline || dotall || extended) {
        pre[np++] = '('; pre[np++] = '?';
        if (caseless) pre[np++] = 'i';
        if (multiline) pre[np++] = 'm';
        if (dotall) pre[np++] = 's';
        if (extended) pre[np++] = 'x';
        pre[np++] = ')';
      }
      acc = potion_source(P, AST_VALUE, PN_STRN(pre, np), PN_NIL, PN_NIL, lineno, P->line);
      for (i = 0; i < n; i++) {
        long rl;
        char an[80];
        if (literal[1 + i] == '\\') { i++; continue; }
        if (literal[1 + i] == '@' && (rl = p5_rx_arr(literal + 1 + i, n - i, an, sizeof an)) > 0) { /* /@a/: the elements joined with $" */
          acc = p5_cat2(P, lineno, P->line, acc,
                  potion_source(P, AST_VALUE, PN_STRN(literal + 1 + start, i - start), PN_NIL, PN_NIL, lineno, P->line));
          acc = p5_cat2(P, lineno, P->line, acc, potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(potion_source(P, AST_MSG, p5_vn(P, "@", PN_STR(an)), PN_NIL, PN_NIL, lineno, P->line)),
                  potion_source(P, AST_MSG, PN_STR("p5joins"), potion_source(P, AST_LIST, PN_TUP(p5_listsep(P)), PN_NIL, PN_NIL, lineno, P->line), PN_NIL, lineno, P->line)),
                  PN_NIL, PN_NIL, lineno, P->line));
          start = i + rl; i = start - 1;
          continue;
        }
        if (literal[1 + i] == '$' && (rl = p5_rx_refexpr(literal + 1 + i, n - i)) > 0) {
          PN code = p2_parse(P, PN_STRCAT(PN_STR_PTR(PN_STRN(literal + 1 + i, rl)), ";"), "<@{[]}>"), first = PN_NIL;
          if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)) && PN_TUPLE_LEN(PN_S(code, 0)) > 0)
            first = PN_TUPLE_AT(PN_S(code, 0), 0);
          acc = p5_cat2(P, lineno, P->line, acc,
                  potion_source(P, AST_VALUE, PN_STRN(literal + 1 + start, i - start), PN_NIL, PN_NIL, lineno, P->line));
          if (first != PN_NIL) acc = p5_cat2(P, lineno, P->line, acc, first);
          start = i + rl; i = start - 1;
          continue;
        }
        if (literal[1 + i] == '$' && i + 1 < n && literal[2 + i] >= '0' && literal[2 + i] <= '9') { /* /$1/: the group of the last match, /$0/ the program */
          long j = i + 1;
          PN code, first = PN_NIL;
          if (literal[2 + i] == '0') j++;
          else while (j < n && isdigit((unsigned char)literal[1 + j])) j++;
          code = p2_parse(P, PN_STRCAT(PN_STR_PTR(PN_STRN(literal + 1 + i, j - i)), ";"), "<@{[]}>");
          if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)) && PN_TUPLE_LEN(PN_S(code, 0)) > 0)
            first = PN_TUPLE_AT(PN_S(code, 0), 0);
          acc = p5_cat2(P, lineno, P->line, acc,
                  potion_source(P, AST_VALUE, PN_STRN(literal + 1 + start, i - start), PN_NIL, PN_NIL, lineno, P->line));
          if (first != PN_NIL) acc = p5_cat2(P, lineno, P->line, acc, first);
          start = j; i = j - 1;
          continue;
        }
        if (literal[1 + i] == '$' && i + 1 < n &&
            (isalpha((unsigned char)literal[2 + i]) || literal[2 + i] == '_' || (literal[2 + i] == '{' && i + 2 < n && isalpha((unsigned char)literal[3 + i])))) {
          long j = i + 1;
          char nm[80]; int k = 0;
          int brace = literal[1 + j] == '{';
          if (brace) j++;
          while (j < n && (isalnum((unsigned char)literal[1 + j]) || literal[1 + j] == '_') && k < 70)
            nm[k++] = literal[1 + j++];
          if (brace && j < n && literal[1 + j] == '}') j++;
          if (!brace) { /* $a[1], $h{k}, $r->[$i]{k}: an element, parsed as code (an index or key that looks like one) */
            long e = j, s2;
            for (;;) {
              long q;
              s2 = e;
              if (e + 1 < n && literal[1 + e] == '-' && literal[2 + e] == '>') e += 2;
              if (e < n && (literal[1 + e] == '[' || literal[1 + e] == '{')) {
                char cl = literal[1 + e] == '[' ? ']' : '}';
                int okk = 1;
                q = e + 1;
                if (q < n && literal[1 + q] == '-' && cl == ']') q++;
                int dol = q < n && literal[1 + q] == '$';
                if (dol) q++;
                if (q < n && (literal[1 + q] == '\'' || literal[1 + q] == '"') && cl == '}') {
                  char qc = literal[1 + q++];
                  while (q < n && literal[1 + q] != qc) q++;
                  q++;
                } else {
                  long w = q;
                  while (q < n && (isalnum((unsigned char)literal[1 + q]) || literal[1 + q] == '_')) q++;
                  if (q == w) okk = 0;
                  if (cl == ']' && !dol) { long d; for (d = w; d < q; d++) if (!isdigit((unsigned char)literal[1 + d])) okk = 0; }
                }
                if (okk && q < n && literal[1 + q] == cl) { e = q + 1; continue; }
              }
              e = s2;
              break;
            }
            if (e > j) {
              PN code = p2_parse(P, PN_STRCAT(PN_STR_PTR(PN_STRN(literal + 1 + i, e - i)), ";"), "<@{[]}>"), first = PN_NIL;
              if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)) && PN_TUPLE_LEN(PN_S(code, 0)) > 0)
                first = PN_TUPLE_AT(PN_S(code, 0), 0);
              acc = p5_cat2(P, lineno, P->line, acc,
                      potion_source(P, AST_VALUE, PN_STRN(literal + 1 + start, i - start), PN_NIL, PN_NIL, lineno, P->line));
              if (first != PN_NIL) acc = p5_cat2(P, lineno, P->line, acc, first);
              start = e; i = e - 1;
              continue;
            }
          }
          acc = p5_cat2(P, lineno, P->line, acc,
                  potion_source(P, AST_VALUE, PN_STRN(literal + 1 + start, i - start), PN_NIL, PN_NIL, lineno, P->line));
          nm[k] = 0;
          acc = p5_cat2(P, lineno, P->line, acc,
                  potion_source(P, AST_MSG, p5_vn(P, "$", PN_STR(nm)), PN_NIL, PN_NIL, lineno, P->line)); /* p5_vn: a shadowing `my $x` of a block, our $x */
          start = j; i = j - 1;
        }
      }
      return p5_cat2(P, lineno, P->line, acc,
               potion_source(P, AST_VALUE, PN_STRN(literal + 1 + start, n - start), PN_NIL, PN_NIL, lineno, P->line));
    }
  }
  if (!caseless && !multiline && !dotall && !extended)
    return potion_source(P, AST_VALUE, PN_STRN(literal + 1, close - 1),
                         PN_NIL, PN_NIL, lineno, P->line);

  P->pbuf = potion_asm_clear(P, P->pbuf);
  P->pbuf = potion_asm_write(P, P->pbuf, "(?", 2);
  if (caseless) P->pbuf = potion_asm_write(P, P->pbuf, "i", 1);
  if (multiline) P->pbuf = potion_asm_write(P, P->pbuf, "m", 1);
  if (dotall) P->pbuf = potion_asm_write(P, P->pbuf, "s", 1);
  if (extended) P->pbuf = potion_asm_write(P, P->pbuf, "x", 1);
  P->pbuf = potion_asm_write(P, P->pbuf, ")", 1);
  P->pbuf = potion_asm_write(P, P->pbuf, literal + 1, close - 1);
  return potion_source(P, AST_VALUE,
                       potion_bytes_string(P, PN_NIL, (PN)P->pbuf),
                       PN_NIL, PN_NIL, lineno, P->line);
}

/* the pattern of m 0PAT0 with each \0 (the escaped delimiter) turned into the plain character */
static PN p5_rxad_body(Potion *P, PN d, PN a) {
  char c = PN_STR_PTR(d)[0], *buf;
  long n = PN_STR_LEN(a), i, o = 0;
  PN out;
  buf = malloc(n + 1);
  for (i = 0; i < n; i++) {
    if (PN_STR_PTR(a)[i] == '\\' && i + 1 < n && PN_STR_PTR(a)[i + 1] == c) { buf[o++] = c; i++; }
    else buf[o++] = PN_STR_PTR(a)[i];
  }
  out = PN_STRN(buf, o);
  free(buf);
  return out;
}
/* ${^NAME}: the global $^NAME; ${^PREMATCH} / ${^MATCH} / ${^POSTMATCH} (the /p variables) are $` $& $' */
static PN p5_caret_var(Potion *P, const char *name) {
  return PN_STRCAT("$^", name);
}
/* /g and /c of the regex literal parsed last: not part of the pattern, the callers choose the match */
static int p5_re_g, p5_re_c;
/* LITERAL is "/pat/flags": the flags g and c are removed and noted in p5_re_g / p5_re_c */
static int p5_rx_nomark;
static PN p5_regexp(Potion *P, long lineno, char *literal, long len) {
  long close = len - 1, n = 0, i;
  { long nl; char *nm = p5_rx_names(literal, len, &nl); /* \\N{NAME} */
    if (nm) { PN nr = p5_regexp(P, lineno, nm, nl); free(nm); return nr; } }
  char ebuf[len + 16];
  while (close > 0 && literal[close] != '/') close--;
  if (close == 1 && literal[0] == '/' && !p5_rx_nomark) { /* //: the last successful pattern (perl), a marked empty pattern (p5_rx_empty, lib/p5/p5string.c) */
    memcpy(ebuf, "/(?#empty)", 10); memcpy(ebuf + 10, literal + 1, len - 1);
    literal = ebuf; len += 9; close = 10;
  }
  char buf[len + 16];
  memcpy(buf, literal, close + 1); n = close + 1;
  p5_re_g = p5_re_c = 0;
  if (memchr(literal + close + 1, 'p', len - close - 1) && close > 0) { /* /p: a marker the match publishes as ${^MATCH} being set */
    memmove(buf + 6, buf + 1, close); memcpy(buf + 1, "(?#p)", 5); n += 5;
  }
  { /* /a, /aa: ASCII classes, and no folding between ASCII and other characters (PCRE2's (?a) and (?ar)) */
    int a = 0;
    for (i = close + 1; i < len; i++) if (literal[i] == 'a') a++;
    if (a && close > 0) {
      const char *m = a > 1 ? "(?ar)" : "(?a)";
      long ml = a > 1 ? 5 : 4;
      memmove(buf + 1 + ml, buf + 1, n - 1); memcpy(buf + 1, m, ml); n += ml;
    }
  }
  for (i = close + 1; i < len; i++) {
    if (literal[i] == 'g') p5_re_g = 1;
    else if (literal[i] == 'c') p5_re_c = 1;
    else if (literal[i] == 'u' || literal[i] == 'a' || literal[i] == 'd' || literal[i] == 'o' || literal[i] == 'p') {}   /* unicode semantics, compile-once, /p: no-ops, but they must not reach p5_regexp1, whose trailing i/m/s/x scan stops at any other character (re/pat.t: /.../o, /.../iu) */
    else buf[n++] = literal[i];
  }
  return p5_regexp_code(P, lineno, buf, n);
}
/* m{PAT}flags, s!PAT!REPL!, qr|PAT|: the body without its delimiters as the literal /PAT/flags */
static PN p5_re_lit(Potion *P, long lineno, PN body, PN flags) {
  size_t bl = PN_STR_LEN(body), fl = PN_STR_LEN(flags), i, n = 0;
  char *buf = malloc(bl * 2 + fl + 3);
  PN r;
  if (!buf) potion_allocation_error();
  buf[n++] = '/';
  for (i = 0; i < bl; i++) {
    char c = PN_STR_PTR(body)[i];
    if (c == '\\' && i + 1 < bl) { buf[n++] = c; buf[n++] = PN_STR_PTR(body)[++i]; }
    else { if (c == '/') buf[n++] = '\\'; buf[n++] = c; }
  }
  buf[n++] = '/';
  memcpy(buf + n, PN_STR_PTR(flags), fl); n += fl;
  r = p5_regexp(P, lineno, buf, (long)n);
  p5_rx_sq = 0;
  free(buf);
  return r;
}

/* qr/PAT/flags: the string perl gives it, (?^flags:PAT) (PCRE2 knows (?^); a charset flag u/a/l is removed by
 * rx_fix_flags when the pattern compiles) */
static PN p5_qr_value(Potion *P, long lineno, PN body, PN flags) {
  char fl[16], rest[16];
  const char *f = PN_STR_PTR(flags);
  size_t n = 0, rn = 0, i;
  int a = 0;
  PN r;
  for (i = 0; f[i]; i++) if (f[i] == 'a') a++;
  if (strchr(f, 'u')) fl[n++] = 'u';
  else if (strchr(f, 'l')) fl[n++] = 'l';
  else if (a) { fl[n++] = 'a'; if (a > 1) fl[n++] = 'a'; }
  if (strchr(f, 'm')) fl[n++] = 'm';
  if (strchr(f, 's')) fl[n++] = 's';
  if (strchr(f, 'i')) fl[n++] = 'i';
  if (strchr(f, 'x')) { fl[n++] = 'x'; if (strstr(f, "xx")) fl[n++] = 'x'; }
  if (strchr(f, 'n')) fl[n++] = 'n';
  fl[n] = 0;
  for (i = 0; f[i] && rn < sizeof rest - 1; i++) if (!strchr("imsxnual", f[i])) rest[rn++] = f[i];
  rest[rn] = 0;
  p5_rx_nomark = 1; /* qr//: no last-pattern marker */
  r = p5_re_lit(P, lineno, body, PN_STR(rest));
  p5_rx_nomark = 0;
  {
    char pre[24];
    int pl = snprintf(pre, sizeof pre, "(?^%s:", fl);
    if (PN_IS_PTR(r) && PN_VTYPE(r) == PN_TSOURCE && PN_PART(r) == AST_VALUE && PN_IS_STR(PN_S(r, 0))) {
      const char *b = PN_STR_PTR(PN_S(r, 0)), *close = ")";
      long k;
      if (strchr(fl, 'x')) /* a # comment runs to the end of the line: perl ends the pattern with a newline */
        for (k = 0; b[k]; k++) { if (b[k] == '\\' && b[k + 1]) k++; else if (b[k] == '#') { close = "\n)"; break; } }
      return potion_source(P, AST_VALUE, PN_STRCAT(pre, PN_STR_PTR(PN_STRCAT(PN_STR_PTR(PN_S(r, 0)), close))), PN_NIL, PN_NIL, lineno, P->line);
    }
    (void)pl;
    return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5qrwrap"),
             potion_source(P, AST_LIST, PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, PN_STR(fl), PN_NIL, PN_NIL, lineno, P->line)), r), PN_NIL, PN_NIL, lineno, P->line),
             PN_NIL, lineno, P->line)), PN_NIL, PN_NIL, lineno, P->line);
  }
}
/* m?pat?: like m/pat/ but matches only once until reset (perl's PMf_ONCE).
 * The pattern text carries a \001<id>; marker prefix, unique per textual
 * occurrence (perl's once state is per op, not per pattern text);
 * p5match/p5matchl enforce the once state and p5reset clears it. */
static long p5_once_seq;
static PN p5_re_once(Potion *P, long lineno, PN body, PN flags) {
  char pre[24];
  int n = snprintf(pre, sizeof(pre), "\001%ld;", p5_once_seq++);
  PN marked = PN_STRN(pre, n);
  marked = potion_strcat(P, PN_STR_PTR(marked), PN_STR_PTR(body));
  return p5_re_lit(P, lineno, marked, flags);
}

/* desugar 'for[each] [my] $x (LIST) { BODY }' into:
 *   my @__for_arr_N = LIST;
 *   my $__for_i_N = 0;
 *   while ($__for_i_N < @__for_arr_N->length) {
 *     $x = @__for_arr_N($__for_i_N);
 *     BODY
 *     $__for_i_N = $__for_i_N + 1;
 *   }
 * p2 has no native iterator protocol exposed to p5 yet, so this reuses
 * plain tuple indexing (call-with-index, same as $arr[i]) + the
 * existing Tuple#length method + the existing 'while' special-form
 * (MSG("while", cond_list, body)) instead of inventing new codegen. */
/* if (IDX > 0) { @ARR(IDX - 1) = $var } : the element the loop variable was bound to (the index is already advanced) */
static PN p5_for_writeback(Potion *P, long lineno, PN line, PN arr, PN idxname, PN var) {
  PN idx1 = potion_source(P, AST_MSG, idxname, PN_NIL, PN_NIL, lineno, line);
  PN idx2 = potion_source(P, AST_MSG, idxname, PN_NIL, PN_NIL, lineno, line);
  PN zero = potion_source(P, AST_VALUE, PN_ZERO, PN_NIL, PN_NIL, lineno, line);
  PN one = potion_source(P, AST_VALUE, PN_NUM(1), PN_NIL, PN_NIL, lineno, line);
  PN cond = potion_source(P, AST_GT, idx1, zero, PN_NIL, lineno, line);
  PN elem = potion_source(P, AST_MSG, arr, potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_MINUS, idx2, one, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  PN val = potion_source(P, AST_MSG, PN_S(var, 0), PN_NIL, PN_NIL, lineno, line);
  PN asg = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, elem, val, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_if,
           potion_source(P, AST_LIST, PN_TUP(cond), PN_NIL, PN_NIL, lineno, line),
           potion_source(P, AST_BLOCK, PN_TUP(asg), PN_NIL, PN_NIL, lineno, line), lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
static int p5_lex_my; /* the last foreach variable had a `my` */
/* the `my` flags of the foreach variables being parsed: the actions of the body (lexglobal) overwrite p5_lex_my
 * before the foreach's own action runs */
static int p5_formy[64], p5_formy_n;
static void p5_formy_push(int my) { if (p5_formy_n < 64) p5_formy[p5_formy_n] = my; p5_formy_n++; p5_lex_my = my; }
static void p5_formy_pop(void) { if (p5_formy_n > 0 && --p5_formy_n < 64) p5_lex_my = p5_formy[p5_formy_n]; }
/* is the loop variable a global (a plain `$name`, not `$_`, no `my`)? */
static int p5_lex_my_global(PN loopvar) {
  return !p5_lex_my && PN_IS_PTR(loopvar) && PN_PART(loopvar) == AST_MSG && PN_IS_STR(PN_S(loopvar, 0)) &&
         PN_STR_PTR(PN_S(loopvar, 0))[0] == '$' && strcmp(PN_STR_PTR(PN_S(loopvar, 0)), "$_") &&
         !strstr(PN_STR_PTR(PN_S(loopvar, 0)), "__for_");
}
/* is NAME a `my` variable of the scopes being parsed? */
static int p5_has_proto(PN n) {
  long i;
  if (n == PN_NIL || !PN_IS_PTR(n)) return 0;
  if (PN_IS_TUPLE(n)) { for (i = 0; i < (long)PN_TUPLE_LEN(n); i++) if (p5_has_proto(PN_TUPLE_AT(n, i))) return 1; return 0; }
  if (potion_ptr_type(n) != PN_TSOURCE) return 0;
  if (PN_PART(n) == AST_PROTO) return 1;
  for (i = 0; i < P5_KIDS(n); i++) if (p5_has_proto(PN_S(n, i))) return 1;
  return 0;
}
static int p5_name_is_lex(PN name) {
  int i;
  if (!PN_IS_STR(name)) return 0;
  for (i = 0; i < p5_lex_n; i++) if (!strcmp(p5_lex_name(i), PN_STR_PTR(name))) return 1;
  return 0;
}
static PN p5_for_cont = PN_NIL; /* the continue block of the foreach p5_forlist makes next (set by the rule) */
static void p5_for_cont_set(Potion *P, PN cb) { /* rooted: the nodes made before p5_forlist reads it may collect */
  static int rooted;
  if (!rooted) { rooted = 1; potion_gc_root(P, &p5_for_cont); }
  p5_for_cont = cb;
}
static PN p5_forlist(Potion *P, long lineno, PN line, PN loopvar, PN list_ast, PN body_block) {
  static int ctr = 0;
  int n = ctr++;
  char arrbuf[40], idxbuf[40];
  int an = snprintf(arrbuf, sizeof(arrbuf), "@__for_arr_%d", n);
  int in_ = snprintf(idxbuf, sizeof(idxbuf), "$__for_i_%d", n);
  PN arrname = PN_STRN(arrbuf, an);
  PN idxname = PN_STRN(idxbuf, in_);

  PN arrmsg  = potion_source(P, AST_MSG, arrname, PN_NIL, PN_NIL, lineno, line);
  PN idxmsg  = potion_source(P, AST_MSG, idxname, PN_NIL, PN_NIL, lineno, line);
  PN idxmsg2 = potion_source(P, AST_MSG, idxname, PN_NIL, PN_NIL, lineno, line);
  PN idxmsg3 = potion_source(P, AST_MSG, idxname, PN_NIL, PN_NIL, lineno, line);

  /* if the parenthesized iterable is exactly one bare array variable,
   * e.g. 'for my $x (@a)', use it directly as the assign RHS instead
   * of the list_ast (which would nest @a as a single list item instead
   * of flattening it -- same root cause as the documented '(EXPR) is
   * always a list-literal' gap). Bare 'for my $x (1,2,3)' or qw()
   * literals are unaffected: multi-item lists still use list_ast. */
  PN items0 = PN_S(list_ast, 0);
  PN for_rhs = list_ast;
  if (PN_IS_TUPLE(items0)) { PN_SIZE fi; for (fi = 0; fi < PN_TUPLE_LEN(items0); fi++) p5_listctx(P, PN_TUPLE_AT(items0, fi)); } /* the list of a foreach is in list context */
  if (PN_IS_TUPLE(items0) && PN_TUPLE_LEN(items0) == 1) {
    PN only = potion_tuple_at(P, 0, items0, PN_NUM(0));
    if (PN_PART(only) == AST_EXPR && PN_TUPLE_LEN(PN_S(only,0)) == 1)
      only = potion_tuple_at(P, 0, PN_S(only,0), PN_NUM(0));
    if (p5_arrayish(P, only) && PN_PART(only) == AST_EXPR) for_rhs = only; /* @$r, slices, keys ...: the list itself */
    else if (PN_PART(only) == AST_MSG) {
      PN nm = PN_S(only, 0);
      if (PN_STR_LEN(nm) > 0 && PN_STR_PTR(nm)[0] == '@') for_rhs = only;
      else if (PN_STR_LEN(nm) == 7 && !memcmp(PN_STR_PTR(nm), "p5range", 7))
        for_rhs = potion_tuple_at(P, 0, items0, PN_NUM(0));
      else if (p5_arrayish(P, PN_TUPLE_AT(items0, 0))) for_rhs = only; /* split(..), reverse(..): the list itself */
      else if (p5_is_callish(PN_TUPLE_AT(items0, 0))) /* foreach (f()): a list result is iterated, a scalar is one element */
        for_rhs = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5aslist"),
                    potion_source(P, AST_LIST, PN_TUP(PN_TUPLE_AT(items0, 0)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    } else if (PN_PART(only) == AST_LIST) {
      for_rhs = p5_flatten_multi(P, lineno, line, only); /* for ((100, 2..99, 1)): the range is spread */
    }
  }

  if (for_rhs == list_ast && PN_IS_TUPLE(items0) && PN_TUPLE_LEN(items0) > 1) { /* for ("a", qw(b c)): the array like items are spread */
    PN_SIZE fi; int any = 0;
    for (fi = 0; fi < PN_TUPLE_LEN(items0); fi++) if (p5_arrayish(P, PN_TUPLE_AT(items0, fi)) || p5_is_callish(PN_TUPLE_AT(items0, fi))) any = 1;
    if (any) for_rhs = p5_flatten_multi(P, lineno, line, list_ast);
  }
  /* the loop variable aliases the elements of a plain array: it is written back (p5_for_writeback) */
  PN alias_arr = PN_NIL;
  if (for_rhs != list_ast && PN_IS_PTR(for_rhs) && PN_PART(for_rhs) == AST_MSG && PN_IS_STR(PN_S(for_rhs, 0)) &&
      PN_STR_PTR(PN_S(for_rhs, 0))[0] == '@' && PN_S(for_rhs, 1) == PN_NIL)
    alias_arr = PN_S(for_rhs, 0);
  if (alias_arr != PN_NIL && p5_tied_name(alias_arr)) { /* foreach over a tied array: its elements, no write back */
    for_rhs = p5_fcall(P, lineno, line, "p5tlist", PN_TUP(for_rhs));
    alias_arr = PN_NIL;
  }
  /* my @__for_arr_N = LIST; */
  PN stmt_arr = potion_source(P, AST_ASSIGN, arrmsg, for_rhs, PN_NIL, lineno, line);

  /* my $__for_i_N = 0; */
  PN zero = potion_source(P, AST_VALUE, PN_NUM(0), PN_NIL, PN_NIL, lineno, line);
  PN stmt_idx = potion_source(P, AST_ASSIGN, idxmsg, zero, PN_NIL, lineno, line);

  /* $x = @__for_arr_N($__for_i_N); */
  PN idxaccess = potion_source(P, AST_MSG, arrname,
                    potion_source(P, AST_LIST, PN_TUP(idxmsg2), PN_NIL, PN_NIL, lineno, line),
                    PN_NIL, lineno, line);
  PN stmt_bind = potion_source(P, AST_ASSIGN, loopvar, idxaccess, PN_NIL, lineno, line);
  if (((alias_arr != PN_NIL || p5_lex_my) && !p5_lex_my_global(loopvar)) || (p5_lex_my_global(loopvar) && p5_name_is_lex(PN_S(loopvar, 0)) && p5_has_proto(body_block)))
    PN_SRC(stmt_bind)->a[2] = PN_SRC(PN_NUM(1)); /* for $x (..) of a `my $x`: closures made in the body keep their own value
                                                    (else the variable is the one other subs and formats see) */ /* compile.c: a fresh variable per iteration although the name exists */

  /* $__for_i_N = $__for_i_N + 1; */
  PN one = potion_source(P, AST_VALUE, PN_NUM(1), PN_NIL, PN_NIL, lineno, line);
  PN incrval = potion_source(P, AST_PLUS, idxmsg3, one, PN_NIL, lineno, line);
  PN idxmsg4 = potion_source(P, AST_MSG, idxname, PN_NIL, PN_NIL, lineno, line);
  PN stmt_incr = potion_source(P, AST_ASSIGN, idxmsg4, incrval, PN_NIL, lineno, line);

  /* new body = [bind, ...orig body stmts..., incr] */
  PN newstmts = PN_TUP0();
  /* the index is advanced right after the bind, not at the end of the body:
   * 'next' jumps to the loop test and would otherwise skip the increment
   * and loop forever */
  if (alias_arr != PN_NIL && PN_PART(loopvar) == AST_MSG) newstmts = PN_PUSH(newstmts, p5_for_writeback(P, lineno, line, alias_arr, idxname, loopvar));
  newstmts = PN_PUSH(newstmts, stmt_bind);
  newstmts = PN_PUSH(newstmts, stmt_incr);
  /* redo must restart the body WITHOUT re-binding the loop variable or advancing the index: the
   * `__redo` marker sets the loop's redo target to the position right after it (compile.c) */
  newstmts = PN_PUSH(newstmts, potion_source(P, AST_EXPR,
           PN_TUP(potion_source(P, AST_MSG, PN_STR("__redo"), PN_NIL, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line));
  { PN origstmts = PN_S(body_block, 0);
    if (PN_IS_TUPLE(origstmts))
      PN_TUPLE_EACH(origstmts, i, v, { newstmts = PN_PUSH(newstmts, v); }); }
  PN newbody = potion_source(P, AST_BLOCK, newstmts, PN_NIL, PN_NIL, lineno, line);

  /* $__for_i_N < @__for_arr_N->length */
  PN arrname2 = PN_STRN(arrbuf, an);
  PN arrmsg2 = potion_source(P, AST_MSG, arrname2, PN_NIL, PN_NIL, lineno, line);
  PN lenmsg = potion_source(P, AST_MSG, PN_STR("length"), PN_NIL, PN_NIL, lineno, line);
  PN lencall = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(arrmsg2), lenmsg), PN_NIL, PN_NIL, lineno, line);
  PN idxmsg5 = potion_source(P, AST_MSG, idxname, PN_NIL, PN_NIL, lineno, line);
  PN cond = potion_source(P, AST_LT, idxmsg5, lencall, PN_NIL, lineno, line);
  PN stmts = PN_TUP0(), cont = p5_for_cont, contfirst = PN_NIL;
  p5_for_cont = PN_NIL;
  if (cont != PN_NIL) { /* foreach .. continue { CB }: CB runs at the loop test (also after next), as in p5_cfor */
    static int cctr = 0;
    char nb[40];
    int nn = snprintf(nb, sizeof nb, "$__fc_%d", cctr++);
#define P5_V(part, a1) potion_source(P, part, a1, PN_NIL, PN_NIL, lineno, line)
    PN first = potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line);
    PN setfirst = P5_V(AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, first, P5_V(AST_VALUE, PN_ZERO), PN_NIL, lineno, line)));
    PN choose = P5_V(AST_EXPR, PN_PUSH(PN_TUP(
                  potion_source(P, AST_MSG, PN_if, first, P5_V(AST_BLOCK, PN_TUP(setfirst)), lineno, line)),
                  potion_source(P, AST_MSG, PN_else, PN_NIL, cont, lineno, line)));
    cond = potion_source(P, AST_AND, potion_source(P, AST_OR, choose, P5_V(AST_VALUE, PN_NUM(1)), PN_NIL, lineno, line), cond, PN_NIL, lineno, line);
    contfirst = P5_V(AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, first, P5_V(AST_VALUE, PN_NUM(1)), PN_NIL, lineno, line)));
#undef P5_V
  }
  PN condlist = potion_source(P, AST_LIST, PN_TUP(cond), PN_NIL, PN_NIL, lineno, line);

  /* while (cond) newbody */
  PN whilemsg = potion_source(P, AST_MSG, PN_while, condlist, newbody, lineno, line);

  /* for $n (..) with a global $n (no `my`): perl saves the global and restores it when the loop ends, closures
   * read the global. Here: $__for_sv_N = $n; $n = $__for_sv_N (the cell exists before the loop, so the body only
   * assigns it); the loop; $n = $__for_sv_N. */
  int global_var = !p5_lex_my && PN_IS_PTR(loopvar) && PN_PART(loopvar) == AST_MSG && PN_IS_STR(PN_S(loopvar, 0)) &&
                   PN_STR_PTR(PN_S(loopvar, 0))[0] == '$' &&
                   !strstr(PN_STR_PTR(PN_S(loopvar, 0)), "__for_");
  char svbuf[40];
  int svn = snprintf(svbuf, sizeof svbuf, "$__for_sv_%d", n);
  PN svname = PN_STRN(svbuf, svn);
  if (global_var) {
    PN lv1 = potion_source(P, AST_MSG, PN_S(loopvar, 0), PN_NIL, PN_NIL, lineno, line);
    PN lv2 = potion_source(P, AST_MSG, PN_S(loopvar, 0), PN_NIL, PN_NIL, lineno, line);
    PN sv1 = potion_source(P, AST_MSG, svname, PN_NIL, PN_NIL, lineno, line);
    PN sv2 = potion_source(P, AST_MSG, svname, PN_NIL, PN_NIL, lineno, line);
    stmts = PN_PUSH(stmts, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, sv1, lv1, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
    stmts = PN_PUSH(stmts, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, lv2, sv2, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
  }
  if (alias_arr != PN_NIL && !global_var && PN_PART(loopvar) == AST_MSG) /* the write-back reads the variable before the bind: it must exist as a local */
    stmts = PN_PUSH(stmts, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN,
              potion_source(P, AST_MSG, PN_S(loopvar, 0), PN_NIL, PN_NIL, lineno, line),
              potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
  stmts = PN_PUSH(stmts, stmt_arr);
  stmts = PN_PUSH(stmts, stmt_idx);
  if (contfirst != PN_NIL) {
    stmts = PN_PUSH(stmts, contfirst);
    if (!global_var && PN_PART(loopvar) == AST_MSG && alias_arr == PN_NIL) /* the continue block in the test reads the loop variable before the body binds it */
      stmts = PN_PUSH(stmts, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN,
                potion_source(P, AST_MSG, PN_S(loopvar, 0), PN_NIL, PN_NIL, lineno, line),
                potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
  }
  stmts = PN_PUSH(stmts, potion_source(P, AST_EXPR, PN_TUP(whilemsg), PN_NIL, PN_NIL, lineno, line));
  if (alias_arr != PN_NIL && PN_PART(loopvar) == AST_MSG) stmts = PN_PUSH(stmts, p5_for_writeback(P, lineno, line, alias_arr, idxname, loopvar));
  if (global_var) {
    PN lv3 = potion_source(P, AST_MSG, PN_S(loopvar, 0), PN_NIL, PN_NIL, lineno, line);
    PN sv3 = potion_source(P, AST_MSG, svname, PN_NIL, PN_NIL, lineno, line);
    PN rs = potion_source(P, AST_ASSIGN, lv3, sv3, PN_NIL, lineno, line);
    if (p5_name_is_lex(PN_S(loopvar, 0)) && p5_has_proto(body_block)) PN_SRC(rs)->a[2] = PN_SRC(PN_NUM(1)); /* the variable before the loop, not the last iteration's */
    stmts = PN_PUSH(stmts, potion_source(P, AST_EXPR, PN_TUP(rs), PN_NIL, PN_NIL, lineno, line));
  }
  p5_for_my_end(loopvar);
  return potion_source(P, AST_BLOCK, stmts, PN_NIL, PN_NIL, lineno, line);
}
/* when (EXPR): an expression that already is a truth value (a comparison, a match, defined, !, &&, ||) is the
 * condition itself, anything else is smartmatched against $_ (p5smartmatch, lib/p5/p5table.c) */
static int p5_when_bool(PN e) {
  static const char *bools[] = { "p5match", "p5matchg", "p5numeq", "p5numne", "defined", "exists", "p5exists", "eof", "p5ftest", "p5meth", 0 };
  PN_SIZE i;
  int k;
  while (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && (PN_PART(e) == AST_EXPR || PN_PART(e) == AST_LIST) && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) == 1)
    e = PN_TUPLE_AT(PN_S(e, 0), 0); /* (f()) */
  if (!(PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE)) return 0;
  switch (PN_PART(e)) {
    case AST_EQ: case AST_NEQ: case AST_LT: case AST_LTE: case AST_GT: case AST_GTE: case AST_NOT: case AST_AND: case AST_OR:
      return 1;
    case AST_EXPR:
      if (!PN_IS_TUPLE(PN_S(e, 0))) return 0;
      for (i = 0; i < PN_TUPLE_LEN(PN_S(e, 0)); i++) {
        PN m = PN_TUPLE_AT(PN_S(e, 0), i);
        if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)))
          for (k = 0; bools[k]; k++) if (!strcmp(PN_STR_PTR(PN_S(m, 0)), bools[k])) return 1;
      }
      return 0;
    case AST_MSG:
      if (PN_IS_STR(PN_S(e, 0))) {
        for (k = 0; bools[k]; k++) if (!strcmp(PN_STR_PTR(PN_S(e, 0)), bools[k])) return 1;
        if (PN_S(e, 1) != PN_NIL && p5_is_subname(PN_STR_PTR(PN_S(e, 0)), PN_STR_LEN(PN_S(e, 0)))) return 1; /* when (f()): a sub call is a boolean */
      }
      return 0;
    default: return 0;
  }
}
/* when (EXPR) BLOCK / default BLOCK: if (COND) { BLOCK; next } (given is a once-loop over its topic, so the
 * next leaves it; in a for loop it goes on with the next element) */
static PN p5_when(Potion *P, long lineno, PN line, PN cond_list, PN block) {
  PN stmts = PN_IS_PTR(block) && PN_VTYPE(block) == PN_TSOURCE && PN_IS_TUPLE(PN_S(block, 0)) ? PN_S(block, 0) : PN_TUP0(), ns = PN_TUP0();
  PN body, cond;
  PN_SIZE i;
  int fall = 0;
  if (PN_TUPLE_LEN(stmts) > 0) { /* when (..) { ..; continue }: falls through to the next statement of the given block */
    PN last = PN_TUPLE_AT(stmts, PN_TUPLE_LEN(stmts) - 1);
    while (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_EXPR && PN_IS_TUPLE(PN_S(last, 0)) && PN_TUPLE_LEN(PN_S(last, 0)) == 1)
      last = PN_TUPLE_AT(PN_S(last, 0), 0);
    fall = PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_S(last, 0) == PN_continue && PN_S(last, 1) == PN_NIL;
  }
  for (i = 0; i + (fall ? 1 : 0) < PN_TUPLE_LEN(stmts); i++) ns = PN_PUSH(ns, PN_TUPLE_AT(stmts, i));
  if (!fall) ns = PN_PUSH(ns, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_continue, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
  else if (PN_TUPLE_LEN(ns) == 0) ns = PN_PUSH(ns, potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line));
  body = potion_source(P, AST_BLOCK, ns, PN_NIL, PN_NIL, lineno, line);
  if (cond_list == PN_NIL) cond = potion_source(P, AST_VALUE, PN_TRUE, PN_NIL, PN_NIL, lineno, line);
  else {
    PN e = p5_unparen(P, cond_list);
    while (PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE && PN_PART(e) == AST_LIST && PN_IS_TUPLE(PN_S(e, 0)) && PN_TUPLE_LEN(PN_S(e, 0)) == 1)
      e = PN_TUPLE_AT(PN_S(e, 0), 0); /* when (($x)): the item, not a one element list (a list is true) */
    cond = p5_when_bool(e) ? e
      : potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5smartmatch"),
          potion_source(P, AST_LIST, PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("$_"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)), e),
            PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  }
  return PN_TUP(potion_source(P, AST_MSG, PN_if, potion_source(P, AST_LIST, PN_TUP(cond), PN_NIL, PN_NIL, lineno, line), body, lineno, line));
}

/* Perl's 'eq'/'ne' are STRING comparison operators, distinct from
 * '=='/'!=' (numeric) -- unlike Potion's native AST_EQ/AST_NEQ,
 * which compare by identity/bit-pattern (correct for '==' on two
 * numbers, or two interned strings, but NOT for comparing a number
 * to a string -- '1 == "1"'-shaped bit patterns never match). Wrap
 * each operand in a '->string' self-chained call (reusing every
 * type's existing #string method, e.g. potion_num_string) before
 * the existing AST_EQ/AST_NEQ, matching Perl's eq/ne coercion rule.
 * String literals are interned, so two different values that
 * stringify to the same text still compare equal afterwards. */
/* (p5_strcmp_ovl: see p5_use_module) */
static PN p5_strop_call(Potion *P, long lineno, PN line, const char *op, PN a, PN b) {
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5strop"), potion_source(P, AST_LIST,
           PN_PUSH(PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, PN_STR(op), PN_NIL, PN_NIL, lineno, line)), a), b), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_strval(Potion *P, long lineno, PN line, PN v) {
  PN m = potion_source(P, AST_MSG, PN_STR("p5str"), PN_NIL, PN_NIL, lineno, line); /* p5_tostr: overloaded "" */
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(v), m), PN_NIL, PN_NIL, lineno, line);
}
/* a plain variable or constant: safe to evaluate twice */
static int p5_simple_operand(PN e) {
  PN st, m;
  if (PN_PART(e) == AST_VALUE) return 1;
  if (PN_PART(e) != AST_EXPR) return 0;
  st = PN_S(e, 0);
  if (!PN_IS_TUPLE(st) || PN_TUPLE_LEN(st) != 1) return 0;
  m = PN_TUPLE_AT(st, 0);
  if (PN_PART(m) == AST_VALUE) return 1;
  return PN_PART(m) == AST_MSG && PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0));
}
/* A == B: the native AST_EQ compares bit patterns, which is right for two ints
 * and for references but wrong for "6" == 6 or two equal doubles. When both
 * operands are simple, fall back to p5numeq (numeric compare of numbers and
 * numeric strings) if the fast test fails. */
/* a comparison result is the boolean value: numify it so that '(a > b) == 1' holds */
static PN p5_boolnum(Potion *P, long lineno, PN line, PN e) {
  int part = PN_IS_PTR(e) && PN_VTYPE(e) == PN_TSOURCE ? (int)PN_PART(e) : -1;
  if (part == AST_NOT || (part >= AST_EQ && part <= AST_LTE))
    return potion_source(P, AST_PLUS, e, potion_source(P, AST_VALUE, PN_ZERO, PN_NIL, PN_NIL, lineno, line),
                         PN_NIL, lineno, line);
  return e;
}
static PN p5_numeq(Potion *P, long lineno, PN line, PN a, PN b) {
  PN eq;
  a = p5_boolnum(P, lineno, line, a); b = p5_boolnum(P, lineno, line, b);
  eq = potion_source(P, AST_EQ, a, b, PN_NIL, lineno, line);
  PN call;
  int simple = p5_simple_operand(a) && p5_simple_operand(b);
  if (PN_PART(a) == AST_ASSIGN || PN_PART(b) == AST_ASSIGN) return eq; /* an assignment as a call argument is lost */
  call = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5numeq"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(a), b), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  (void)simple; (void)eq; /* no identity shortcut: two identical strings "NaN" are not equal */
  return call;
}
/* A lt B, gt, le, ge: (A cmp B) OP 0 on the string values */
static PN p5_strcmp(Potion *P, long lineno, PN line, int op, PN a, PN b) {
  PN c = potion_source(P, AST_CMP, p5_strval(P, lineno, line, a), p5_strval(P, lineno, line, b), PN_NIL, lineno, line);
  return potion_source(P, op, c, potion_source(P, AST_VALUE, PN_ZERO, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
}
/* $a["1foo"]: a string literal index is numified at parse time (perl: 1) */
static PN p5_index(Potion *P, PN i) {
  while (PN_IS_PTR(i) && PN_VTYPE(i) == PN_TSOURCE && PN_PART(i) == AST_EXPR && PN_IS_TUPLE(PN_S(i, 0)) && PN_TUPLE_LEN(PN_S(i, 0)) == 1)
    i = PN_TUPLE_AT(PN_S(i, 0), 0);
  if (PN_IS_PTR(i) && PN_VTYPE(i) == PN_TSOURCE && PN_PART(i) == AST_VALUE && PN_IS_STR(PN_S(i, 0))) {
    char *p = PN_STR_PTR(PN_S(i, 0));
    return potion_source(P, AST_VALUE, PN_NUM(strtoll(p, NULL, 10)), PN_NIL, PN_NIL, 0, PN_NIL);
  }
  return i;
}
/* the elements of [ ITEMS ]: array items (@a, qw(..), a slice, (list), gmtime(..)) are spread; the items are in
   list context ([gmtime($t)] is the 9 elements) */
static PN p5_list_items(Potion *P, long lineno, PN line, PN items) {
  PN lst = potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line);
  PN f;
  if (PN_IS_TUPLE(items)) { PN_SIZE i; for (i = 0; i < PN_TUPLE_LEN(items); i++) p5_listctx(P, PN_TUPLE_AT(items, i)); }
  if (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1 && p5_arrayish(P, PN_TUPLE_AT(items, 0))) return PN_TUPLE_AT(items, 0);
  f = p5_flatten_multi(P, lineno, line, lst);
  return f;
}
/* until (COND): the while condition list (!COND) */
static PN p5_until_cond(Potion *P, long lineno, PN line, PN l) {
  PN c = p5_unparen(P, PN_TUPLE_AT(PN_S(l, 0), 0));
  return potion_source(P, AST_LIST,
           PN_TUP(potion_source(P, AST_NOT, potion_source(P, AST_EXPR, PN_TUPIF(c), PN_NIL, PN_NIL, lineno, line), PN_NIL, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
/* last LABEL / next LABEL: break/continue with the label as its argument */
static PN p5_loopctl_label(Potion *P, long lineno, PN line, PN kind, PN name) {
  PN args = potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, name, PN_NIL, PN_NIL, lineno, line)),
                          PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_MSG, kind, args, PN_NIL, lineno, line);
}
/* the first (outermost) while in a statement */
static PN p5_find_while(PN n) {
  PN_SIZE i;
  int k;
  if (PN_IS_TUPLE(n)) {
    for (i = 0; i < PN_TUPLE_LEN(n); i++) { PN r = p5_find_while(PN_TUPLE_AT(n, i)); if (r != PN_NIL) return r; }
    return PN_NIL;
  }
  if (!(PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE)) return PN_NIL;
  if (PN_PART(n) == AST_MSG && PN_S(n, 0) == PN_while) return n;
  for (k = 0; k < P5_KIDS(n); k++) { PN r = p5_find_while(PN_S(n, k)); if (r != PN_NIL) return r; }
  return PN_NIL;
}
/* SKIP: { ... skip "why", N if COND; ... }: skip() prints the skipped tests and then leaves the block like
 * `last SKIP`. Every statement of the block whose value is a skip(..) call gets the `last LABEL` after it
 * (nested subs are left alone). Returns the node, or the replacement of it. */
static PN p5_skip_walk(Potion *P, long lineno, PN line, PN n, PN label) {
  int k;
  PN_SIZE i;
  if (PN_IS_TUPLE(n)) {
    for (i = 0; i < PN_TUPLE_LEN(n); i++) {
      PN e = PN_TUPLE_AT(n, i), w = p5_skip_walk(P, lineno, line, e, label);
      if (w != e) { PN_TUPLE_AT(n, i) = w; PN_TOUCH(n); }
    }
    return n;
  }
  if (!(PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE) || PN_PART(n) == AST_PROTO) return n;
  for (k = 0; k < P5_KIDS(n); k++) {
    PN kid = PN_S(n, k), w;
    if (!(PN_IS_TUPLE(kid) || (PN_IS_PTR(kid) && PN_VTYPE(kid) == PN_TSOURCE))) continue;
    w = p5_skip_walk(P, lineno, line, kid, label);
    if (w != kid) { PN_SRC(n)->a[k] = PN_SRC(w); PN_TOUCH(n); }
  }
  if (PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) >= 1) {
    PN last = PN_TUPLE_AT(PN_S(n, 0), PN_TUPLE_LEN(PN_S(n, 0)) - 1);
    if (PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)) &&
        p5_is_skip(PN_STR_PTR(PN_S(last, 0))) && PN_S(last, 1) != PN_NIL)
      return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(n), potion_source(P, AST_EXPR,
               PN_TUP(p5_loopctl_label(P, lineno, line, PN_break, label)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  }
  return n;
}
/* LABEL: loop => the loop body starts with a `__label_LABEL` marker message that the
 * compiler turns into the loop's label (last/next LABEL) */
static int p5_goto_used; /* the source has `goto LABEL`: labeled statements get a `__glabel_NAME` marker */
static PN p5_label_stmt1(Potion *P, long lineno, PN line, PN label, PN stmt);
static PN p5_label_stmt(Potion *P, long lineno, PN line, PN label, PN stmt) {
  PN mk, out;
  PN_SIZE i;
  stmt = p5_label_stmt1(P, lineno, line, label, stmt);
  if (!p5_goto_used) return stmt;
  mk = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STRCAT("__glabel_", PN_STR_PTR(label)),
         PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  out = PN_TUP(mk); /* the goto target, then the statement(s) */
  if (!PN_IS_TUPLE(stmt)) return PN_PUSH(out, stmt);
  for (i = 0; i < PN_TUPLE_LEN(stmt); i++) out = PN_PUSH(out, PN_TUPLE_AT(stmt, i));
  return out;
}
static PN p5_label_stmt1(Potion *P, long lineno, PN line, PN label, PN stmt) {
  PN w = p5_find_while(stmt), body, stmts, marker, ns;
  PN_SIZE i;
  if (w == PN_NIL) return stmt; /* a label on a non loop statement */
  body = PN_S(w, 2);
  if (!(PN_IS_PTR(body) && PN_VTYPE(body) == PN_TSOURCE && PN_IS_TUPLE(PN_S(body, 0)))) return stmt;
  stmts = PN_S(body, 0);
  if (PN_STR_LEN(label) == 4 && !memcmp(PN_STR_PTR(label), "SKIP", 4)) p5_skip_walk(P, lineno, line, stmts, label);
  marker = potion_source(P, AST_EXPR,
             PN_TUP(potion_source(P, AST_MSG, PN_STRCAT("__label_", PN_STR_PTR(label)), PN_NIL, PN_NIL, lineno, line)),
             PN_NIL, PN_NIL, lineno, line);
  ns = PN_TUP(marker);
  for (i = 0; i < PN_TUPLE_LEN(stmts); i++) ns = PN_PUSH(ns, PN_TUPLE_AT(stmts, i));
  PN_SRC(body)->a[0] = PN_SRC(ns); PN_TOUCH(body);
  return stmt;
}
/* The value operated on by `X =~ s///` / `tr///` and the variable it is stored in: for
 * `(my $t = $s) =~ s/a/b/` the source is the assignment expression, the target its lvalue. */
static PN p5_mod_subject(Potion *P, PN subject, PN *target) {
  PN u = p5_unparen(P, subject);
  PN k = u;
  while (PN_IS_PTR(k) && PN_VTYPE(k) == PN_TSOURCE && PN_PART(k) == AST_EXPR && PN_IS_TUPLE(PN_S(k, 0)) && PN_TUPLE_LEN(PN_S(k, 0)) == 1)
    k = PN_TUPLE_AT(PN_S(k, 0), 0);
  if (PN_IS_PTR(k) && PN_VTYPE(k) == PN_TSOURCE && PN_PART(k) == AST_ASSIGN) {
    PN t = PN_S(k, 0);
    while (PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_EXPR && PN_IS_TUPLE(PN_S(t, 0)) && PN_TUPLE_LEN(PN_S(t, 0)) == 1)
      t = PN_TUPLE_AT(PN_S(t, 0), 0);
    *target = t;
    return potion_source(P, AST_EXPR, PN_TUP(k), PN_NIL, PN_NIL, 0, PN_NIL);
  }
  *target = u;
  { /* a tied $x: the read is p5tfetch($x), the store goes to the variable (p5tstore, p5_mod_assign) */
    PN vm = p5_var_msg(u);
    if (vm != PN_NIL && p5_tied_n && PN_STR_PTR(PN_S(vm, 0))[0] == '$' && p5_tied_name(PN_S(vm, 0))) *target = vm;
  }
  return u;
}
static PN p5_mod_assign(Potion *P, long lineno, PN target, PN call) {
  PN a = potion_source(P, AST_ASSIGN, target, call, PN_NIL, lineno, P->line);
  return p5_tied_n ? p5_fix_assign(P, lineno, P->line, a) : a;
}
/* `$s =~ s/PAT/REPL/flags`  =>  `($s = $s->subst(/PAT/, "REPL", global))->p5subcount`: the new
 * string is stored, the value of the expression is the number of substitutions. REPL is literal
 * text using PCRE2's $1/${1} group syntax. */
static PN p5_pos_key(Potion *P, PN subject);
static int p5_rx_has_G(PN pattern);
static PN p5_subst(Potion *P, long lineno, PN subject, PN pat, PN repl, int global, PN flags) {
  PN target, source = p5_mod_subject(P, subject, &target);
  PN regex, valrepl, args, msg, call, assign;
  char fl[16];
  size_t i, n = 0;
  int rflag = memchr(PN_STR_PTR(flags), 'r', PN_STR_LEN(flags)) != NULL;
  for (i = 0; i < PN_STR_LEN(flags) && n < 8; i++) {
    char c = PN_STR_PTR(flags)[i];
    if (c == 'i' || c == 'm' || c == 's' || c == 'x' || c == 'p') fl[n++] = c;
  }
  regex = p5_re_lit(P, lineno, pat, PN_STRN(fl, n));
  /* a replacement with variables, escapes or code (/e) is evaluated for every match: a closure */
  {
    int e = memchr(PN_STR_PTR(flags), 'e', PN_STR_LEN(flags)) != NULL;
    const char *r = PN_STR_PTR(repl);
    size_t rl = PN_STR_LEN(repl);
    int hasg = p5_rx_has_G(regex); /* s/\G../: p5substf starts at pos() */
    if (e || hasg || memchr(r, '$', rl) || memchr(r, '@', rl) || memchr(r, '\\', rl)) {
      PN code, stmts = PN_NIL, text;
      if (e && memchr(PN_STR_PTR(flags), 'e', PN_STR_LEN(flags)) != strrchr(PN_STR_PTR(flags), 'e')) /* /ee: the value is code */
        text = PN_STRCAT("eval(do { ", PN_STR_PTR(PN_STRCAT(PN_STR_PTR(repl), " })")));
      else if (e) text = repl;
      else { /* a double quoted string */
        char *b = malloc(rl * 2 + 3);
        size_t k, o = 0;
        if (!b) potion_allocation_error();
        b[o++] = '"';
        for (k = 0; k < rl; k++) {
          if (r[k] == '\\' && k + 1 < rl && r[k + 1] >= '1' && r[k + 1] <= '9' && !(k + 2 < rl && isdigit((unsigned char)r[k + 2]))) {
            /* \1 in a replacement is $1 (perl), not chr(1); \101 is octal */
            b[o++] = '$'; b[o++] = r[++k];
          }
          else if (r[k] == '\\' && k + 1 < rl) { b[o++] = r[k]; b[o++] = r[++k]; }
          else { if (r[k] == '"') b[o++] = '\\'; b[o++] = r[k]; }
        }
        b[o++] = '"';
        text = potion_str2(P, b, o);
        free(b);
      }
      code = p2_parse(P, text, "<s///>");
      if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE) stmts = PN_S(code, 0);
      if (stmts != PN_NIL) {
        PN proto = p5_sub_proto(P, lineno, P->line, potion_source(P, AST_BLOCK, stmts, PN_NIL, PN_NIL, lineno, P->line));
        args = potion_source(P, AST_LIST,
            PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(regex), potion_source(P, AST_EXPR, PN_TUP(proto), PN_NIL, PN_NIL, lineno, P->line)),
                    potion_source(P, AST_VALUE, global ? PN_TRUE : PN_FALSE, PN_NIL, PN_NIL, lineno, P->line)),
                    potion_source(P, AST_VALUE, hasg ? p5_pos_key(P, target) : PN_STR(""), PN_NIL, PN_NIL, lineno, P->line)),
            PN_NIL, PN_NIL, lineno, P->line);
        msg = potion_source(P, AST_MSG, PN_STR("p5substf"), args, PN_NIL, lineno, P->line);
        call = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(source), msg), PN_NIL, PN_NIL, lineno, P->line);
        if (rflag) return call;   /* s///r: the new string is the value, the subject is not changed */
        assign = p5_mod_assign(P, lineno, target, call);
        return potion_source(P, AST_EXPR,
                 PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(assign), PN_NIL, PN_NIL, lineno, P->line)),
                         potion_source(P, AST_MSG, PN_STR("p5subcount"), PN_NIL, PN_NIL, lineno, P->line)),
                 PN_NIL, PN_NIL, lineno, P->line);
      }
    }
  }
  valrepl = potion_source(P, AST_VALUE, repl, PN_NIL, PN_NIL, lineno, P->line);
  args = potion_source(P, AST_LIST,
      PN_PUSH(PN_PUSH(PN_TUP(regex), valrepl),
              potion_source(P, AST_VALUE, global ? PN_TRUE : PN_FALSE,
                            PN_NIL, PN_NIL, lineno, P->line)),
      PN_NIL, PN_NIL, lineno, P->line);
  msg = potion_source(P, AST_MSG, PN_STR("p5subst"), args, PN_NIL, lineno, P->line);
  call = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(source), msg), PN_NIL, PN_NIL, lineno, P->line);
  if (rflag) return call;   /* s///r */
  assign = p5_mod_assign(P, lineno, target, call);
  return potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(assign), PN_NIL, PN_NIL, lineno, P->line)),
                   potion_source(P, AST_MSG, PN_STR("p5subcount"), PN_NIL, PN_NIL, lineno, P->line)),
           PN_NIL, PN_NIL, lineno, P->line);
}
/* X = (pattern, replacement, flags) of the rxs rule */
static PN p5_subst2(Potion *P, long lineno, PN subject, PN x) {
  PN flags = PN_TUPLE_AT(x, 2);
  return p5_subst(P, lineno, subject, PN_TUPLE_AT(x, 0), PN_TUPLE_AT(x, 1),
                  memchr(PN_STR_PTR(flags), 'g', PN_STR_LEN(flags)) != NULL, flags);
}
/* `$s =~ tr/FROM/TO/flags`  =>  `($s = $s->p5tr(FROM, TO, flags))->p5trcount`; with the r flag
 * the new string is the value and $s is not changed */
static PN p5_tr(Potion *P, long lineno, PN subject, PN x) {
  PN target, source = p5_mod_subject(P, subject, &target);
  PN flags = PN_TUPLE_AT(x, 2), args, call, assign;
  args = potion_source(P, AST_LIST,
           PN_PUSH(PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, PN_TUPLE_AT(x, 0), PN_NIL, PN_NIL, lineno, P->line)),
                           potion_source(P, AST_VALUE, PN_TUPLE_AT(x, 1), PN_NIL, PN_NIL, lineno, P->line)),
                   potion_source(P, AST_VALUE, flags, PN_NIL, PN_NIL, lineno, P->line)),
           PN_NIL, PN_NIL, lineno, P->line);
  call = potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(source), potion_source(P, AST_MSG, PN_STR("p5tr"), args, PN_NIL, lineno, P->line)),
           PN_NIL, PN_NIL, lineno, P->line);
  if (memchr(PN_STR_PTR(flags), 'r', PN_STR_LEN(flags))) return call;
  if (!memchr(PN_STR_PTR(flags), 'd', PN_STR_LEN(flags)) && !memchr(PN_STR_PTR(flags), 's', PN_STR_LEN(flags)) &&
      PN_IS_STR(PN_TUPLE_AT(x, 0)) && PN_IS_STR(PN_TUPLE_AT(x, 1)) &&
      (!PN_STR_LEN(PN_TUPLE_AT(x, 1)) || (PN_STR_LEN(PN_TUPLE_AT(x, 1)) == PN_STR_LEN(PN_TUPLE_AT(x, 0)) &&
       !memcmp(PN_STR_PTR(PN_TUPLE_AT(x, 1)), PN_STR_PTR(PN_TUPLE_AT(x, 0)), PN_STR_LEN(PN_TUPLE_AT(x, 0))))))
    /* tr/a-z// and tr/N/N/ only count: the subject is not stored (a read-only or a not existing element is fine) */
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(call), potion_source(P, AST_MSG, PN_STR("p5trcount"), PN_NIL, PN_NIL, lineno, P->line)),
             PN_NIL, PN_NIL, lineno, P->line);
  assign = p5_mod_assign(P, lineno, target, call);
  return potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(assign), PN_NIL, PN_NIL, lineno, P->line)),
                   potion_source(P, AST_MSG, PN_STR("p5trcount"), PN_NIL, PN_NIL, lineno, P->line)),
           PN_NIL, PN_NIL, lineno, P->line);
}

/* utf8::encode($s) / utf8::decode($s) change $s: $s = p5utf8encode($s); decode's value is whether the octets were UTF-8 */
static PN p5_utf8_inplace(Potion *P, long lineno, PN line, PN var, int dec) {
  PN call = potion_source(P, AST_MSG, PN_STR(dec ? "p5utf8decode" : "p5utf8encode"),
              potion_source(P, AST_LIST, PN_TUP(var), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  PN asg = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, var, call, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  if (!dec) return asg;
  return potion_source(P, AST_OR, potion_source(P, AST_AND, asg, potion_source(P, AST_MSG, PN_STR("$^UTF8OK"), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line), potion_source(P, AST_MSG, PN_STR("$^UTF8OK"), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
}
/* chomp $x  =>  $x = $x->p5chomp */
static PN p5_chompx(Potion *P, long lineno, PN line, PN var, const char *meth) {
  PN call = potion_source(P, AST_EXPR,
              PN_PUSH(PN_TUP(var), potion_source(P, AST_MSG, PN_STR(meth), PN_NIL, PN_NIL, lineno, line)),
              PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, var, call, PN_NIL, lineno, line)),
                       PN_NIL, PN_NIL, lineno, line);
}

/* chomp's value is the number of characters removed (p5chomp leaves it in $^CHOMPED) */
static PN p5_chomp(Potion *P, long lineno, PN line, PN var) {
  PN asg = p5_chompx(P, lineno, line, var, "p5chomp");
  PN g1 = potion_source(P, AST_MSG, PN_STR("$^CHOMPED"), PN_NIL, PN_NIL, lineno, line);
  PN g2 = potion_source(P, AST_MSG, PN_STR("$^CHOMPED"), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_OR, potion_source(P, AST_AND, asg, g1, PN_NIL, lineno, line), g2, PN_NIL, lineno, line);
}
/* chop's value is the removed character (p5chop leaves it in $^CHOPPED): (var = var->p5chop) && G || G */
static PN p5_chop(Potion *P, long lineno, PN line, PN v);
static PN p5_chomp(Potion *P, long lineno, PN line, PN v);
/* chop($a, $b, @c) / chomp(..): each variable in turn (arrays and hashes as a whole) */
static PN p5_chop_list(Potion *P, long lineno, PN line, PN first, PN rest, int chomp) {
  PN seq = PN_TUP(chomp ? p5_chomp(P, lineno, line, first) : p5_chop(P, lineno, line, first));
  PN_SIZE i;
  for (i = 0; PN_IS_TUPLE(rest) && i < PN_TUPLE_LEN(rest); i++) {
    PN v = PN_TUPLE_AT(rest, i);
    while (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_EXPR && PN_IS_TUPLE(PN_S(v, 0)) && PN_TUPLE_LEN(PN_S(v, 0)) == 1)
      v = PN_TUPLE_AT(PN_S(v, 0), 0);
    seq = PN_PUSH(seq, potion_source(P, AST_EXPR, PN_TUP(chomp ? p5_chomp(P, lineno, line, v) : p5_chop(P, lineno, line, v)), PN_NIL, PN_NIL, lineno, line));
  }
  return potion_source(P, AST_BLOCK, seq, PN_NIL, PN_NIL, lineno, line);
}
static PN p5_chop(Potion *P, long lineno, PN line, PN var) {
  PN asg = p5_chompx(P, lineno, line, var, "p5chop");
  PN g1 = potion_source(P, AST_MSG, PN_STR("$^CHOPPED"), PN_NIL, PN_NIL, lineno, line);
  PN g2 = potion_source(P, AST_MSG, PN_STR("$^CHOPPED"), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_OR, potion_source(P, AST_AND, asg, g1, PN_NIL, lineno, line), g2, PN_NIL, lineno, line);
}
/* chomp $h->{k} / chop $a[0]: the element is stored back like ++ does (p5_elem_incdec); the value is the
   chomp count / the removed character */
static PN p5_chomp_elem(Potion *P, long lineno, PN line, PN e, int chomp) {
  PN val = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(p5_ast_copy(P, e)), potion_source(P, AST_MSG, PN_STR(chomp ? "p5chomp" : "p5chop"),
             PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  PN st = PN_PART(e) == AST_MSG ? p5_fix_assign(P, lineno, line, potion_source(P, AST_ASSIGN, e, val, PN_NIL, lineno, line))
                                : p5_elem_store(P, lineno, line, e, val);
  PN g1 = potion_source(P, AST_MSG, PN_STR(chomp ? "$^CHOMPED" : "$^CHOPPED"), PN_NIL, PN_NIL, lineno, line);
  PN g2 = potion_source(P, AST_MSG, PN_STR(chomp ? "$^CHOMPED" : "$^CHOPPED"), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_OR, potion_source(P, AST_AND, st, g1, PN_NIL, lineno, line), g2, PN_NIL, lineno, line);
}

/* chop(@a[LIST]) / chomp(@h{LIST}): CONTAINER.p5chopsl((LIST), chomp) chops the elements in place (lib/p5/p5table.c) */
static PN p5_chop_slice(Potion *P, long lineno, PN line, PN pair, int chomp) {
  PN container = PN_TUPLE_AT(pair, 0), items = PN_TUPLE_AT(pair, 1);
  PN cont = PN_IS_PTR(container) && PN_VTYPE(container) == PN_TSOURCE ? container
            : potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, container, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  PN idx = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  PN args = potion_source(P, AST_LIST, PN_PUSH(PN_TUP(idx),
              potion_source(P, AST_VALUE, chomp ? PN_TRUE : PN_FALSE, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(cont), potion_source(P, AST_MSG, PN_STR("p5chopsl"), args, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
/* chop($x .= EXPR) / chomp($x OP= EXPR): the assignment, then the chop of its variable (perldoc: chop works on any
   lvalue, including an assignment); any other EXPR stays the call of the name (as before) */
static PN p5_chop_expr(Potion *P, long lineno, PN line, PN e, int chomp) {
  PN a, t;
  e = PN_TUPLE_AT(p5_list_assigns(P, PN_TUP(e)), 0); /* an assignment item, not a named argument */
  a = e;
  while (PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && (PN_PART(a) == AST_EXPR || PN_PART(a) == AST_LIST) &&
         PN_IS_TUPLE(PN_S(a, 0)) && PN_TUPLE_LEN(PN_S(a, 0)) == 1)
    a = PN_TUPLE_AT(PN_S(a, 0), 0);
  t = PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_ASSIGN ? PN_S(a, 0) : PN_NIL;
  while (PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_EXPR && PN_IS_TUPLE(PN_S(t, 0)) && PN_TUPLE_LEN(PN_S(t, 0)) == 1)
    t = PN_TUPLE_AT(PN_S(t, 0), 0);
  if (PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_MSG && PN_S(t, 1) == PN_NIL && PN_IS_STR(PN_S(t, 0)) &&
      PN_STR_PTR(PN_S(t, 0))[0] == '$') {
    PN v = potion_source(P, AST_MSG, PN_S(t, 0), PN_NIL, PN_NIL, lineno, line);
    return potion_source(P, AST_BLOCK, PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(a), PN_NIL, PN_NIL, lineno, line)),
             potion_source(P, AST_EXPR, PN_TUP(chomp ? p5_chomp(P, lineno, line, v) : p5_chop(P, lineno, line, v)), PN_NIL, PN_NIL, lineno, line)),
             PN_NIL, PN_NIL, lineno, line);
  }
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR(chomp ? "chomp" : "chop"),
           potion_source(P, AST_LIST, PN_TUP(e), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* chomp(my $x = EXPR)  =>  $x = ($x = EXPR)->p5chomp */
static PN p5_chomp_assign(Potion *P, long lineno, PN line, PN var, PN e, const char *op) {
  PN inner = potion_source(P, AST_ASSIGN, var, e, PN_NIL, lineno, line);
  PN call = potion_source(P, AST_EXPR,
              PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(inner), PN_NIL, PN_NIL, lineno, line)),
                      potion_source(P, AST_MSG, PN_STR(op), PN_NIL, PN_NIL, lineno, line)),
              PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, var, call, PN_NIL, lineno, line)),
                       PN_NIL, PN_NIL, lineno, line);
}

/* pos($s): the position after the last m//g match on $s */
/* pos($s) = N */
static PN p5_pos_assign(Potion *P, long lineno, PN line, PN var, PN val) {
  PN args = potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, PN_S(var, 0), PN_NIL, PN_NIL, lineno, line)), var), val),
                          PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5posset"), args, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_pos(Potion *P, long lineno, PN line, PN var) {
  PN args = potion_source(P, AST_LIST, PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, PN_S(var, 0), PN_NIL, PN_NIL, lineno, line)), var),
                          PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5pos"), args, PN_NIL, lineno, line)),
                       PN_NIL, PN_NIL, lineno, line);
}
/* the name of the variable a match is made on ("$s", "$_"), the key of its pos(): "" for others */
static PN p5_pos_key(Potion *P, PN subject) {
  PN k = subject;
  while (PN_IS_PTR(k) && PN_VTYPE(k) == PN_TSOURCE && PN_PART(k) == AST_EXPR && PN_IS_TUPLE(PN_S(k, 0)) && PN_TUPLE_LEN(PN_S(k, 0)) == 1)
    k = PN_TUPLE_AT(PN_S(k, 0), 0);
  if (PN_IS_PTR(k) && PN_VTYPE(k) == PN_TSOURCE && PN_PART(k) == AST_MSG && PN_IS_STR(PN_S(k, 0)) && PN_S(k, 1) == PN_NIL)
    return PN_S(k, 0);
  return PN_STR("");
}
/* a /g match is the walking p5matchg(pattern, pos key) in scalar context; a list context
 * (p5_listctx) turns it into p5matchall(pattern) */
/* a literal pattern with \G */
static int p5_rx_has_G(PN pattern) {
  PN v = pattern;
  const char *s;
  long i, n;
  while (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_EXPR && PN_IS_TUPLE(PN_S(v, 0)) && PN_TUPLE_LEN(PN_S(v, 0)) == 1) v = PN_TUPLE_AT(PN_S(v, 0), 0);
  if (!(PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_VALUE && PN_IS_STR(PN_S(v, 0)))) return 0;
  s = PN_STR_PTR(PN_S(v, 0)); n = PN_STR_LEN(PN_S(v, 0));
  for (i = 0; i + 1 < n; i++) {
    if (s[i] == '\\' && s[i + 1] == 'G') return 1;
    if (s[i] == '\\') i++;
  }
  return 0;
}
static PN p5_matchval(Potion *P, long lineno, PN line, PN subject,
                      PN pattern, int negate) {
  int g = p5_re_g, c = p5_re_c;
  PN args, msg, call;
  p5_re_g = p5_re_c = 0;
  subject = p5_unparen(P, subject);   /* ($s) =~ /re/ / ("str") =~ /re/: the string is the subject, not a one-element list */
  if (PN_IS_PTR(subject) && PN_VTYPE(subject) == PN_TSOURCE && PN_PART(subject) == AST_ASSIGN)   /* (my $x = "abc") =~ /re/: the assigned value */
    subject = potion_source(P, AST_EXPR, PN_TUP(subject), PN_NIL, PN_NIL, lineno, line);
  args = potion_source(P, AST_LIST, g ? PN_PUSH(PN_PUSH(PN_TUP(pattern), potion_source(P, AST_VALUE, p5_pos_key(P, subject), PN_NIL, PN_NIL, lineno, line)),
                                                 potion_source(P, AST_VALUE, c ? PN_TRUE : PN_FALSE, PN_NIL, PN_NIL, lineno, line)) : PN_TUP(pattern),
                       PN_NIL, PN_NIL, lineno, line);
  if (!g && p5_rx_has_G(pattern)) { /* /\G../ without /g: the match starts at pos() */
    args = potion_source(P, AST_LIST, PN_PUSH(PN_TUP(pattern), potion_source(P, AST_VALUE, p5_pos_key(P, subject), PN_NIL, PN_NIL, lineno, line)),
                         PN_NIL, PN_NIL, lineno, line);
    msg = potion_source(P, AST_MSG, PN_STR("p5matchpos"), args, PN_NIL, lineno, line);
  } else
  msg = potion_source(P, AST_MSG, PN_STR(g ? "p5matchg" : "p5match"), args, PN_NIL, lineno, line);
  call = potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(subject), msg), PN_NIL, PN_NIL, lineno, line);
  return negate
    ? potion_source(P, AST_NOT, call, PN_NIL, PN_NIL, lineno, line)
    : call;
}
/* die / warn say " at FILE line N.": a statement that mentions them starts with p5setloc(FILE, LINE), which
 * records the position of the statement (perl reports the line of the statement too). So does a statement
 * that may call an XSUB (when a module booted XSUBs): a croak there is a die at the caller's line. */
/* the natives whose die/warn message carries the position: die, warn, substr (outside of string), sprintf (invalid conversion) */
static const char *const p5_loc_names[] = { "die", "warn", "p5pack", "p5unpack", "p5unpackl", "p5unpacks", "substr", "p5substrset", "sprintf", "p5sprintf", "p5ftest",
                                              "p5meth", "p5open3", "p5table", "p5anontable", "lstat", "chdir", "kill", NULL }; /* $o->m: "Can't locate object method .. at FILE line N." */
static PN p5_pat_loc[sizeof p5_loc_names / sizeof p5_loc_names[0]];
static void p5_xscall_node(Potion *P, PN node, void *ud) { /* must not allocate */
  const char *n;
  long l, i;
  if (*(int *)ud || PN_PART(node) != AST_MSG || !PN_IS_STR(PN_S(node, 0))) return;
  n = PN_STR_PTR(PN_S(node, 0));
  l = PN_STR_LEN(PN_S(node, 0));
  if ((l == 6 && !memcmp(n, "p5meth", 6)) || (l == 7 && !memcmp(n, "p5callv", 7)) || p5_is_xsname(n, l)) { *(int *)ud = 1; return; }
  for (i = 0; i < p5_xsnames_n; i++) { /* an imported XSUB: its short name */
    long xl = (long)strlen(p5_xsnames[i]);
    if (xl > l + 2 && !memcmp(p5_xsnames[i] + xl - l, n, l) && p5_xsnames[i][xl - l - 1] == ':') { *(int *)ud = 1; return; }
  }
}
/* @_ aliasing at the statement level: a statement of a sub that assigns $_[N] publishes @_ after it (its value is kept),
   a call of an aliasing sub with variable arguments becomes p5argwb(p5argsave(), CALL, (targets)) */
static void p5_argstore_node(Potion *P, PN node, void *ud) { /* an assignment to $_[N] (also an op= one, whose target is wrapped) */
  PN l;
  if (PN_PART(node) == AST_MSG && PN_IS_STR(PN_S(node, 0)) && PN_STR_LEN(PN_S(node, 0)) == 10 && !memcmp(PN_STR_PTR(PN_S(node, 0)), "p5sliceset", 10)) {
    PN a = PN_S(node, 1); /* @_[0, 1] = ..: p5sliceset(@_, VALUES) */
    if (PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_IS_TUPLE(PN_S(a, 0)) && PN_TUPLE_LEN(PN_S(a, 0)) >= 1) {
      l = PN_TUPLE_AT(PN_S(a, 0), 0);
      while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1)
        l = PN_TUPLE_AT(PN_S(l, 0), 0);
      if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MSG && PN_IS_STR(PN_S(l, 0)) && PN_STR_LEN(PN_S(l, 0)) == 2 &&
          !memcmp(PN_STR_PTR(PN_S(l, 0)), "@_", 2)) *(int *)ud = 1;
    }
    return;
  }
  if (PN_PART(node) != AST_ASSIGN) return;
  l = PN_S(node, 0);
  while (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1)
    l = PN_TUPLE_AT(PN_S(l, 0), 0);
  if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_MSG && PN_IS_STR(PN_S(l, 0)) && PN_STR_LEN(PN_S(l, 0)) == 2 &&
      !memcmp(PN_STR_PTR(PN_S(l, 0)), "@_", 2) && PN_S(l, 1) != PN_NIL)
    *(int *)ud = 1;
}
#define P5_ALIAS_MAX 16
struct p5_alias_walk { int n, nx; PN parent, calls[P5_ALIAS_MAX], skip[P5_ALIAS_MAX]; };
static void p5_alias_node(Potion *P, PN node, void *ud) { /* must not allocate */
  struct p5_alias_walk *w = ud;
  int i;
  if (PN_PART(node) == AST_EXPR) { w->parent = node; return; } /* pre-order: the EXPR before its kids */
  if (PN_PART(node) != AST_MSG || !PN_IS_STR(PN_S(node, 0))) return;
  if (PN_STR_LEN(PN_S(node, 0)) == 7 && !memcmp(PN_STR_PTR(PN_S(node, 0)), "p5argwb", 7)) { /* already done: its inner call */
    PN l = PN_S(node, 1), x;
    if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) >= 2) {
      x = PN_TUPLE_AT(PN_S(l, 0), 1);
      if (PN_IS_PTR(x) && PN_VTYPE(x) == PN_TSOURCE && PN_PART(x) == AST_EXPR && PN_IS_TUPLE(PN_S(x, 0)) && PN_TUPLE_LEN(PN_S(x, 0)) && w->nx + 1 < P5_ALIAS_MAX) {
        w->skip[w->nx++] = PN_TUPLE_AT(PN_S(x, 0), 0); /* f(..) */
        w->skip[w->nx++] = x; /* EXPR[f, p5callv(..)] */
      }
    }
    return;
  }
  if (!PN_IS_PTR(PN_S(node, 1)) || PN_VTYPE(PN_S(node, 1)) != PN_TSOURCE || PN_PART(PN_S(node, 1)) != AST_LIST) return;
  if (PN_STR_LEN(PN_S(node, 0)) == 7 && !memcmp(PN_STR_PTR(PN_S(node, 0)), "p5callv", 7)) { /* f(@a): EXPR[MSG f, MSG p5callv(ARGS)] (p5_spread_call) */
    if (w->n < P5_ALIAS_MAX && w->parent != PN_NIL && PN_IS_TUPLE(PN_S(w->parent, 0)) && PN_TUPLE_LEN(PN_S(w->parent, 0)) == 2 && PN_TUPLE_AT(PN_S(w->parent, 0), 1) == node) {
      PN f = PN_TUPLE_AT(PN_S(w->parent, 0), 0);
      for (i = 0; i < w->nx; i++) if (w->skip[i] == w->parent) return;
      if (PN_IS_PTR(f) && PN_VTYPE(f) == PN_TSOURCE && PN_PART(f) == AST_MSG && PN_IS_STR(PN_S(f, 0)) && PN_S(f, 1) == PN_NIL &&
          p5_is_alias(PN_STR_PTR(PN_S(f, 0)), PN_STR_LEN(PN_S(f, 0))))
        w->calls[w->n++] = w->parent;
    }
    return;
  }
  if (!p5_is_alias(PN_STR_PTR(PN_S(node, 0)), PN_STR_LEN(PN_S(node, 0)))) return;
  for (i = 0; i < w->nx; i++) if (w->skip[i] == node) return;
  if (w->n < P5_ALIAS_MAX) w->calls[w->n++] = node;
}
static PN p5_alias_target(Potion *P, long lineno, PN line, PN item, int *flat) { /* \$x, (@_, N) or undef for an argument */
  PN x = item;
  while (PN_IS_PTR(x) && PN_VTYPE(x) == PN_TSOURCE && PN_PART(x) == AST_EXPR && PN_IS_TUPLE(PN_S(x, 0)) && PN_TUPLE_LEN(PN_S(x, 0)) == 1)
    x = PN_TUPLE_AT(PN_S(x, 0), 0);
  if (*flat) return PN_NIL;
  if (PN_IS_PTR(x) && PN_VTYPE(x) == PN_TSOURCE && PN_PART(x) == AST_VALUE) return PN_IS_TUPLE(PN_S(x, 0)) ? (*flat = 1, potion_source(P, AST_VALUE, PN_FALSE, PN_NIL, PN_NIL, lineno, line)) : PN_NIL; /* a constant (a qw list: several) */
  if (PN_IS_PTR(x) && PN_VTYPE(x) == PN_TSOURCE && PN_PART(x) == AST_MSG && PN_IS_STR(PN_S(x, 0))) {
    const char *nm = PN_STR_PTR(PN_S(x, 0));
    long len = PN_STR_LEN(PN_S(x, 0));
    if (nm[0] == '$' && len > 1 && PN_S(x, 1) == PN_NIL && PN_S(x, 2) == PN_NIL && (isalpha((unsigned char)nm[1]) || nm[1] == '_') && strcmp(nm, "$_"))
      return p5_scalar_ref(P, lineno, line, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_S(x, 0), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
    if (len == 2 && !memcmp(nm, "@_", 2) && PN_IS_PTR(PN_S(x, 1)) && PN_VTYPE(PN_S(x, 1)) == PN_TSOURCE && PN_PART(PN_S(x, 1)) == AST_LIST &&
        PN_IS_TUPLE(PN_S(PN_S(x, 1), 0)) && PN_TUPLE_LEN(PN_S(PN_S(x, 1), 0)) == 1) { /* $_[N] of the caller */
      PN ix = PN_TUPLE_AT(PN_S(PN_S(x, 1), 0), 0);
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST,
               PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("@_"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)), ix),
               PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    }
    if (nm[0] == '@' && len > 1 && PN_S(x, 1) == PN_NIL && PN_S(x, 2) == PN_NIL) /* @a: its elements, in place (p5argwb knows its length) */
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST,
               PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_S(x, 0), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)),
                       potion_source(P, AST_VALUE, PN_NUM(-1), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    if (nm[0] == '%' || PN_S(x, 1) != PN_NIL) *flat = 1; /* may be several arguments: the positions after it are unknown */
    return *flat ? potion_source(P, AST_VALUE, PN_FALSE, PN_NIL, PN_NIL, lineno, line) : PN_NIL;
  }
  *flat = 1;
  return potion_source(P, AST_VALUE, PN_FALSE, PN_NIL, PN_NIL, lineno, line); /* false: the width is unknown, p5argwb stops here */
}
static PN p5_argwb_msg(Potion *P, long lineno, PN line, PN call, PN targets) { /* p5argwb(p5argsave(), CALL, (targets)) */
  return potion_source(P, AST_MSG, PN_STR("p5argwb"), potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(
           potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5argsave"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)),
           call), potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST, targets, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
}
/* the p5argwb call of CALL with the argument ASTs ITEMS, NIL when no argument is a variable */
static PN p5_alias_wrap(Potion *P, long lineno, PN line, PN items, PN call) {
  PN targets = PN_TUP0();
  PN_SIZE k;
  int flat = 0, any = 0;
  for (k = 0; PN_IS_TUPLE(items) && k < PN_TUPLE_LEN(items); k++) {
    PN t = p5_alias_target(P, lineno, line, PN_TUPLE_AT(items, k), &flat);
    if (t != PN_NIL && !(PN_PART(t) == AST_VALUE && PN_S(t, 0) == PN_FALSE)) any = 1;
    targets = PN_PUSH(targets, t != PN_NIL ? t : potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line));
  }
  return any ? p5_argwb_msg(P, lineno, line, call, targets) : PN_NIL;
}
static PN p5_alias_stmt(Potion *P, long lineno, PN stmt) {
  PN line = P->line;
  if (!p5_alias_n || !PN_IS_PTR(stmt) || PN_VTYPE(stmt) != PN_TSOURCE) return stmt;
  { /* the callers: walk first (no allocation), then rewrite */
    struct p5_alias_walk w;
    int i;
    w.n = w.nx = 0; w.parent = PN_NIL;
    potion_ast_walk(P, stmt, PN_AST_NOPROTO, p5_alias_node, &w);
    for (i = 0; i < w.n; i++) {
      PN m = w.calls[i], items, targets = PN_TUP0(), inner;
      int spread = PN_PART(m) == AST_EXPR; /* EXPR[MSG f, MSG p5callv(ARGS)] */
      items = spread ? PN_S(PN_S(PN_TUPLE_AT(PN_S(m, 0), 1), 1), 0) : PN_S(PN_S(m, 1), 0);
      PN_SIZE k;
      int flat = 0, any = 0;
      for (k = 0; PN_IS_TUPLE(items) && k < PN_TUPLE_LEN(items); k++) {
        PN t = p5_alias_target(P, lineno, line, PN_TUPLE_AT(items, k), &flat);
        if (t != PN_NIL && !(PN_PART(t) == AST_VALUE && PN_S(t, 0) == PN_FALSE)) any = 1;
        targets = PN_PUSH(targets, t != PN_NIL ? t : potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line));
      }
      if (!any) continue;
      if (spread) {
        PN wb = p5_argwb_msg(P, lineno, line, potion_source(P, AST_EXPR, PN_S(m, 0), PN_NIL, PN_NIL, lineno, line), targets);
        PN_SRC(m)->a[0] = PN_SRC(PN_TUP(wb));
        PN_TOUCH(m);
        continue;
      }
      inner = potion_source(P, AST_MSG, PN_S(m, 0), PN_S(m, 1), PN_S(m, 2), lineno, line);
      PN_SRC(m)->a[0] = PN_SRC(PN_STR("p5argwb"));
      PN_SRC(m)->a[1] = PN_SRC(potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(
          potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5argsave"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)),
          potion_source(P, AST_EXPR, PN_TUP(inner), PN_NIL, PN_NIL, lineno, line)),
          potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST, targets, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)),
          PN_NIL, PN_NIL, lineno, line));
      PN_SRC(m)->a[2] = NULL;
      PN_TOUCH(m);
    }
  }
  if (p5_subnest > 0) { /* the callee: $_[N] = v (also a foreach over @_ writing back, @_[..] = ..) publishes @_ */
    int found = 0;
    potion_ast_walk(P, stmt, PN_AST_NOPROTO, p5_argstore_node, &found);
    if (found && PN_PART(stmt) != AST_EXPR && PN_PART(stmt) != AST_ASSIGN) /* a loop: run it, then publish */
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_BLOCK, PN_PUSH(PN_TUP(stmt),
               potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5argpub"), potion_source(P, AST_LIST, PN_PUSH(PN_TUP(
                 potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line)),
                 potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("@_"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)),
                 PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    if (found)
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5argpub"), potion_source(P, AST_LIST, PN_PUSH(PN_TUP(
               potion_source(P, AST_EXPR, PN_TUP(stmt), PN_NIL, PN_NIL, lineno, line)),
               potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("@_"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)),
               PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  }
  return stmt;
}
static PN p5_alias_stmts(Potion *P, long lineno, PN t) { /* a statement that is several (`$_[1] .= v` and the like) */
  PN_SIZE i;
  if (!p5_alias_n) return t;
  for (i = 0; i < PN_TUPLE_LEN(t); i++) {
    PN a = PN_TUPLE_AT(t, i), b = p5_alias_stmt(P, lineno, a);
    if (b != a) { ((struct PNTuple *)potion_fwd(t))->set[i] = b; PN_TOUCH(t); }
  }
  return t;
}
static PN p5_with_loc(Potion *P, const char *file, long line, PN stmt) {
  PN caps[PN_AST_CAPS], set;
  int xs = 0, k, found = 0;
  if (!p5_pat_loc[0])
    for (k = 0; p5_loc_names[k]; k++) {
      p5_pat_loc[k] = potion_source(P, AST_MSG, PN_STR(p5_loc_names[k]), potion_ast_wild(P, -1), PN_NIL, 0, PN_NIL);
      potion_gc_root(P, &p5_pat_loc[k]);
    }
  if (p5_xsnames_n && PN_IS_PTR(stmt) && PN_VTYPE(stmt) == PN_TSOURCE) potion_ast_walk(P, stmt, PN_AST_NOPROTO, p5_xscall_node, &xs);
  if (p5_caller_used) { /* p5setlocf(FILE, LINE, PACKAGE, the frame of the running sub): caller reads them */
    set = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5setlocf"),
            potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, potion_str(P, file ? file : "-"), PN_NIL, PN_NIL, line, PN_NIL)),
                                               potion_source(P, AST_VALUE, PN_NUM(line), PN_NIL, PN_NIL, line, PN_NIL)),
                                               potion_source(P, AST_VALUE, potion_str(P, p5_pkg[0] ? p5_pkg : "main"), PN_NIL, PN_NIL, line, PN_NIL)),
                                               p5_subnest > 0 ? potion_source(P, AST_MSG, PN_STR("$__cf"), PN_NIL, PN_NIL, line, PN_NIL)
                                               : p5_evalparse ? potion_source(P, AST_MSG, PN_STR("$__cfev"), PN_NIL, PN_NIL, line, PN_NIL)
                                                              : potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, line, PN_NIL)), PN_NIL, PN_NIL, line, PN_NIL),
            PN_NIL, line, PN_NIL)), PN_NIL, PN_NIL, line, PN_NIL);
    return PN_PUSH(PN_TUP(set), stmt);
  }
  if (file && file[0] == '<' && !p5_caller_used && strcmp(file, "<eval>")) return PN_TUP(stmt); /* "@{[ .. ]}", s///e: the value is the first statement */
  for (k = 0; !xs && !found && p5_loc_names[k]; k++) found = potion_ast_find(P, p5_pat_loc[k], stmt, caps, 0);
  if (!xs && !found) return PN_TUP(stmt);
  set = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5setloc"),
          potion_source(P, AST_LIST, PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, potion_str(P, file ? file : "-"), PN_NIL, PN_NIL, line, PN_NIL)),
                                             potion_source(P, AST_VALUE, PN_NUM(line), PN_NIL, PN_NIL, line, PN_NIL)), PN_NIL, PN_NIL, line, PN_NIL),
          PN_NIL, line, PN_NIL)), PN_NIL, PN_NIL, line, PN_NIL);
  return PN_PUSH(PN_TUP(set), stmt);
}
/* a statement that is just `$x =~ m//g;` has no context to walk the matches: a plain match, unless the
 * program reads pos() */
static PN p5_voidctx(Potion *P, PN stmt) {
  PN k = stmt, st, m;
  if (p5_pos_used) return stmt;
  while (PN_IS_PTR(k) && PN_VTYPE(k) == PN_TSOURCE && PN_PART(k) == AST_EXPR && PN_IS_TUPLE(PN_S(k, 0))) {
    st = PN_S(k, 0);
    if (PN_TUPLE_LEN(st) == 1 && PN_IS_PTR(PN_TUPLE_AT(st, 0)) && PN_VTYPE(PN_TUPLE_AT(st, 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(st, 0)) == AST_EXPR) { k = PN_TUPLE_AT(st, 0); continue; }
    m = PN_TUPLE_AT(st, PN_TUPLE_LEN(st) - 1);
    if (PN_TUPLE_LEN(st) > 1 && PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5matchg")) {
      PN args = PN_S(m, 1), items = PN_S(args, 0);
      { PN nm = PN_STR("p5match"); PN_SRC(m)->a[0] = PN_SRC(nm); PN_TOUCH(m); }
      { PN a0 = PN_TUP(PN_TUPLE_AT(items, 0)); PN_SRC(args)->a[0] = PN_SRC(a0); PN_TOUCH(args); }
      PN_TOUCH(args); PN_TOUCH(m);
    }
    break;
  }
  return stmt;
}
/* a list context for the item: `m//g` there returns all the matches */
static PN p5_listctx(Potion *P, PN item) {
  PN k = item, st, m;
  while (PN_IS_PTR(k) && PN_VTYPE(k) == PN_TSOURCE && PN_PART(k) == AST_EXPR && PN_IS_TUPLE(PN_S(k, 0))) {
    st = PN_S(k, 0);
    if (PN_TUPLE_LEN(st) == 1 && PN_IS_PTR(PN_TUPLE_AT(st, 0)) && PN_VTYPE(PN_TUPLE_AT(st, 0)) == PN_TSOURCE && PN_PART(PN_TUPLE_AT(st, 0)) == AST_EXPR) { k = PN_TUPLE_AT(st, 0); continue; }
    m = PN_TUPLE_AT(st, PN_TUPLE_LEN(st) - 1);
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5eval")
        && PN_IS_PTR(PN_S(m, 2)) && PN_VTYPE(PN_S(m, 2)) == PN_TSOURCE && PN_PART(PN_S(m, 2)) == AST_BLOCK && PN_IS_TUPLE(PN_S(PN_S(m, 2), 0))
        && PN_TUPLE_LEN(PN_S(PN_S(m, 2), 0))) { /* @x = eval { .. }: the last statement is in list context */
      PN bl = PN_S(PN_S(m, 2), 0);
      p5_listctx(P, PN_TUPLE_AT(bl, PN_TUPLE_LEN(bl) - 1));
    } else
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5readdir")) {
      PN_SRC(m)->a[0] = PN_SRC(PN_STR("p5readdirall")); PN_TOUCH(m); /* readdir in list context: all the remaining names */
    } else
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) &&
        (!strcmp(PN_STR_PTR(PN_S(m, 0)), "localtime") || !strcmp(PN_STR_PTR(PN_S(m, 0)), "gmtime"))) {
      PN_SRC(m)->a[0] = PN_SRC(PN_STRCAT(!strcmp(PN_STR_PTR(PN_S(m, 0)), "gmtime") ? "p5gmtime" : "p5localtime", "l")); PN_TOUCH(m); /* the 9 element list */
    } else
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "glob")) {
      PN_SRC(m)->a[0] = PN_SRC(PN_STR("p5globall")); PN_TOUCH(m); /* glob in list context: all the matches, not the scalar iterator */
    } else
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "reverse")
        && PN_S(m, 1) == PN_NIL) {
      PN_SRC(m)->a[0] = PN_SRC(PN_STR("p5lreverse")); PN_TOUCH(m); /* the list backwards: one scalar is itself, not the string reversed */
    } else
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5unpack")) {
      PN_SRC(m)->a[0] = PN_SRC(PN_STR("p5unpackl")); PN_TOUCH(m); /* unpack in list context: all the values */
    } else
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) &&
        (!strcmp(PN_STR_PTR(PN_S(m, 0)), "p5readline") || !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5argvread") || !strcmp(PN_STR_PTR(PN_S(m, 0)), "readpipe"))) {
      const char *rn = PN_STR_PTR(PN_S(m, 0)); /* <FH>, <>, `cmd` in list context: all the records (join, map, foreach, call args, ($a, $b) = ..) */
      PN nm = PN_STR(!strcmp(rn, "p5readline") ? "p5readall" : !strcmp(rn, "p5argvread") ? "p5argvall" : "readpipelist");
      PN_SRC(m)->a[0] = PN_SRC(nm); PN_TOUCH(m);
    } else
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5match")) {
      PN_SRC(m)->a[0] = PN_SRC(PN_STR("p5matchl")); PN_TOUCH(m); /* the groups, or (1) */
    } else
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5matchg")) {
      PN args = PN_S(m, 1), items = PN_S(args, 0);
      { PN nm = PN_STR("p5matchall"); PN_SRC(m)->a[0] = PN_SRC(nm); PN_TOUCH(m); }
      { PN a0 = PN_PUSH(PN_PUSH(PN_TUP(PN_TUPLE_AT(items, 0)), PN_TUPLE_AT(items, 1)), PN_TUPLE_AT(items, 2)); PN_SRC(args)->a[0] = PN_SRC(a0); PN_TOUCH(args); }   /* pattern, pos key, /c */
      PN_TOUCH(args); PN_TOUCH(m);
    }
    break;
  }
  return item;
}


/* a . b: string concatenation is (a, b, ...).p5concat (p5join plus the overloaded '.'), one flat node per chain
 * (nested calls would exhaust the registers); '+' is always numeric in p5 */
/* a concatenation chain: EXPR[ LIST, MSG p5concat ] */
static int p5_is_cat(Potion *P, PN n) {
  PN t, m;
  (void)P;
  if (!PN_IS_PTR(n) || PN_VTYPE(n) != PN_TSOURCE || PN_PART(n) != AST_EXPR || !PN_IS_TUPLE(PN_S(n, 0)) || PN_TUPLE_LEN(PN_S(n, 0)) != 2) return 0;
  t = PN_S(n, 0); m = PN_TUPLE_AT(t, 1);
  if (!PN_IS_PTR(PN_TUPLE_AT(t, 0)) || PN_VTYPE(PN_TUPLE_AT(t, 0)) != PN_TSOURCE || PN_PART(PN_TUPLE_AT(t, 0)) != AST_LIST) return 0;
  return PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && PN_SRC(m)->a[1] == PN_NIL &&
         !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5concat");
}
static PN p5_cat_item(Potion *P, long lineno, PN line, PN a) {
  a = p5_unparen(P, a); /* "f" . ($x || ""): a parenthesized single item is not a list */
  /* a bare MSG (a variable or an element read like $a[1]) must be an expression */
  if (PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && (PN_PART(a) == AST_MSG || PN_PART(a) == AST_ASSIGN)) /* ($x = 1) . "b": the assigned value */
    return potion_source(P, AST_EXPR, PN_TUP(a), PN_NIL, PN_NIL, lineno, line);
  return a;
}
/* join(SEP, LIST): the flattened LIST is the receiver of p5joins(SEP) */
static PN p5_join_node(Potion *P, long lineno, PN line, PN sep, PN l) {
  PN lst;
  { PN_SIZE ji; for (ji = 0; ji < PN_TUPLE_LEN(l); ji++) p5_listctx(P, PN_TUPLE_AT(l, ji)); } /* join's list is in list context */
  if (PN_TUPLE_LEN(l) == 1 && p5_arrayish(P, PN_TUPLE_AT(l, 0))) lst = PN_TUPLE_AT(l, 0);
  else lst = p5_flatten_multi(P, lineno, line, potion_source(P, AST_LIST, l, PN_NIL, PN_NIL, lineno, line));
  return potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(lst), potion_source(P, AST_MSG, PN_STR("p5joins"),
             potion_source(P, AST_LIST, PN_TUP(sep), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
/* pack(TPL, LIST) / unpack(TPL, LIST): the flattened LIST is the receiver of p5pack/p5unpack(TPL).
 * pack's list is consumed in list context; unpack's argument is a single string (not flattened). */
static PN p5_pack_node(Potion *P, long lineno, PN line, PN tpl, PN l) {
  PN lst;
  { PN_SIZE ji; for (ji = 0; ji < PN_TUPLE_LEN(l); ji++) p5_listctx(P, PN_TUPLE_AT(l, ji)); }
  if (PN_TUPLE_LEN(l) == 1 && p5_arrayish(P, PN_TUPLE_AT(l, 0))) lst = PN_TUPLE_AT(l, 0);
  else lst = p5_flatten_multi(P, lineno, line, potion_source(P, AST_LIST, l, PN_NIL, PN_NIL, lineno, line));
  return potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(lst), potion_source(P, AST_MSG, PN_STR("p5pack"),
             potion_source(P, AST_LIST, PN_TUP(tpl), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
static PN p5_unpack_node(Potion *P, long lineno, PN line, PN tpl, PN l) {
  PN str = PN_TUPLE_AT(l, 0);
  return potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(str), potion_source(P, AST_MSG, PN_STR("p5unpack"),
             potion_source(P, AST_LIST, PN_TUP(tpl), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
/* a '.' chain used as an arithmetic operand ('1 . 1 + 1'): evaluated as a whole */
static PN p5_cat_operand(Potion *P, PN a) {
  return p5_is_cat(P, a) ? potion_source(P, AST_EXPR, PN_TUP(a), PN_NIL, PN_NIL, 0, PN_NIL) : a;
}
/* $Pkg::{KEY}: the name "Pkg::KEY" (main:: for $::{KEY}) as an expression */
static PN p5_stash_name(Potion *P, long lineno, PN line, PN pkg, PN key) {
  char buf[256];
  snprintf(buf, sizeof buf, "%s::", PN_STR_LEN(pkg) ? PN_STR_PTR(pkg) : "main");
  return p5_cat2(P, lineno, line, potion_source(P, AST_VALUE, potion_str(P, buf), PN_NIL, PN_NIL, lineno, line), key);
}
/* $Pkg::{KEY} = VALUE: with a constant KEY a sub value defines the sub Pkg::KEY (as *Pkg::KEY = sub {..} does), local saves it
   for the block end; else the glob of the computed name is set. No VALUE (E is nil, `local $Pkg::{KEY};`): the glob is undefined */
static PN p5_stash_undef(Potion *P, long lineno, PN line, PN name, PN pkg) {
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5globundef"),
           potion_source(P, AST_LIST, PN_PUSH(PN_TUP(name), p5_str_value(P, pkg)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
static PN p5_stashput_ast(Potion *P, long lineno, PN line, PN name, PN pkg, PN v) {
  PN m = p5_globset_ast(P, lineno, line, name, pkg, v);
  PN_SRC(m)->a[0] = PN_SRC(PN_STR("p5stashput")); PN_TOUCH(m);
  return m;
}
static PN p5_stash_set(Potion *P, long lineno, PN line, PN pkg, PN key, PN e, int local, int issub) {
  PN v = e == PN_NIL ? PN_NIL : p5_unparen(P, e);
  while (PN_IS_PTR(key) && PN_VTYPE(key) == PN_TSOURCE && PN_PART(key) == AST_EXPR && PN_IS_TUPLE(PN_S(key, 0)) && PN_TUPLE_LEN(PN_S(key, 0)) == 1)
    key = PN_TUPLE_AT(PN_S(key, 0), 0);   /* {"name"} */
  if (PN_IS_PTR(key) && PN_VTYPE(key) == PN_TSOURCE && PN_PART(key) == AST_VALUE && PN_IS_STR(PN_S(key, 0))) {
    char buf[256];
    PN qn;
    snprintf(buf, sizeof buf, "%s::%s", PN_STR_LEN(pkg) ? PN_STR_PTR(pkg) : "main", PN_STR_PTR(PN_S(key, 0)));
    qn = potion_str(P, buf);
    if (local) p5_local_glob(P, qn);
    if (v == PN_NIL) return p5_stash_undef(P, lineno, line, p5_str_value(P, qn), PN_STR(""));
    return potion_source(P, AST_EXPR, PN_TUP(issub ? p5_sub_def(P, lineno, line, qn, v)
             : p5_stashput_ast(P, lineno, line, p5_str_value(P, qn), PN_STR(""), v)), PN_NIL, PN_NIL, lineno, line);
  }
  if (v == PN_NIL) return p5_stash_undef(P, lineno, line, p5_stash_name(P, lineno, line, pkg, key), potion_str(P, p5_pkg[0] ? p5_pkg : "main"));
  return potion_source(P, AST_EXPR, PN_TUP(p5_stashput_ast(P, lineno, line, p5_stash_name(P, lineno, line, pkg, key),
           potion_str(P, p5_pkg[0] ? p5_pkg : "main"), v)), PN_NIL, PN_NIL, lineno, line);
}
/* %Pkg:: */
static PN p5_stash_ast(Potion *P, long lineno, PN line, PN name) {
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5stash"),
           potion_source(P, AST_LIST, PN_TUP(p5_str_value(P, name)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* @Pkg::{qw(a b)} = (sub {..}, \&f) (local: restored at the block end): constant names and a list literal are
   assigned name by name as $Pkg::{name} = VALUE; else p5globsetall(NAMES, "Pkg", VALUES) at run time */
static PN p5_stash_slice(Potion *P, long lineno, PN line, PN pkg, PN keys, PN vals, int local) {
  PN ks = keys, kt, vt, out = PN_TUP0();
  PN_SIZE i;
  while (PN_IS_PTR(ks) && PN_VTYPE(ks) == PN_TSOURCE && PN_PART(ks) == AST_EXPR && PN_IS_TUPLE(PN_S(ks, 0)) && PN_TUPLE_LEN(PN_S(ks, 0)) == 1)
    ks = PN_TUPLE_AT(PN_S(ks, 0), 0);
  kt = PN_IS_PTR(ks) && PN_VTYPE(ks) == PN_TSOURCE && PN_PART(ks) == AST_LIST ? PN_S(ks, 0) : PN_NIL;
  vt = PN_IS_PTR(vals) && PN_VTYPE(vals) == PN_TSOURCE && PN_PART(vals) == AST_LIST ? PN_S(vals, 0) : PN_NIL;
  if (vals == PN_NIL) vt = PN_TUP0();   /* local @Pkg::{NAMES}; */
  if (PN_IS_TUPLE(kt) && PN_IS_TUPLE(vt)) {
    for (i = 0; i < PN_TUPLE_LEN(kt); i++) {
      PN k = PN_TUPLE_AT(kt, i);
      if (!(PN_IS_PTR(k) && PN_VTYPE(k) == PN_TSOURCE && PN_PART(k) == AST_VALUE && PN_IS_STR(PN_S(k, 0)))) break;
    }
    if (i == PN_TUPLE_LEN(kt)) {
      for (i = 0; i < PN_TUPLE_LEN(kt); i++) {
        PN v = vals == PN_NIL ? PN_NIL : i < PN_TUPLE_LEN(vt) ? PN_TUPLE_AT(vt, i) : potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), u = v;
        int issub;
        while (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 1)
          u = PN_TUPLE_AT(PN_S(u, 0), 0);
        issub = PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && (PN_PART(u) == AST_PROTO ||
                (PN_PART(u) == AST_MSG && PN_IS_STR(PN_S(u, 0)) && !strcmp(PN_STR_PTR(PN_S(u, 0)), "p5subref")));
        out = PN_PUSH(out, p5_stash_set(P, lineno, line, pkg, PN_TUPLE_AT(kt, i), v, local, issub));
      }
      return potion_source(P, AST_EXPR, out, PN_NIL, PN_NIL, lineno, line);
    }
  }
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5globsetall"),
           potion_source(P, AST_LIST, PN_PUSH(PN_PUSH(PN_TUP(potion_source(P, AST_EXPR, PN_TUP(keys), PN_NIL, PN_NIL, lineno, line)),
               p5_str_value(P, PN_STR_LEN(pkg) ? pkg : PN_STR("main"))),
               vals == PN_NIL ? potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line) : potion_source(P, AST_EXPR, PN_TUP(vals), PN_NIL, PN_NIL, lineno, line)),
             PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* a . b, and the pieces of an interpolated string ("$o" uses an overloaded '.' too, as perl 5.44 does) */
static PN p5_cat2(Potion *P, long lineno, PN line, PN a, PN b) {
  b = p5_cat_item(P, lineno, line, b);
  if (p5_is_cat(P, a)) { /* extend the chain */
    PN lst = PN_TUPLE_AT(PN_S(a, 0), 0);
    PN_SRC(lst)->a[0] = PN_SRC(PN_PUSH(PN_S(lst, 0), b)); PN_TOUCH(lst);
    return a;
  }
  a = p5_cat_item(P, lineno, line, a);
  return potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(potion_source(P, AST_LIST, PN_PUSH(PN_TUP(a), b), PN_NIL, PN_NIL, lineno, line)),
                   potion_source(P, AST_MSG, PN_STR("p5concat"), PN_NIL, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}

/* a | b, a & b, a ^ b: the p5bor/p5band/p5bxor natives (integer operands) */
static PN p5_bitop(Potion *P, long lineno, PN line, const char *name, PN a, PN b) {
  PN args = potion_source(P, AST_LIST,
              PN_PUSH(PN_TUP(p5_cat_item(P, lineno, line, a)), p5_cat_item(P, lineno, line, b)),
              PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR,
           PN_TUP(potion_source(P, AST_MSG, PN_STR(name), args, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}

/* an integer literal: a tagged integer, a bigint up to 2**64-1 (perl's UV; negative: down to -2**63), else a double */
static PN p5_int_lit(Potion *P, const char *c, long n, int base) {
  char buf[96], *end;
  unsigned long long v;
  int neg;
  if (n <= 0 || n >= (long)sizeof buf) return potion_strtod(P, (char *)c, n);
  memcpy(buf, c, n); buf[n] = '\0';
  neg = buf[0] == '-';
  errno = 0;
  v = strtoull(buf + neg, &end, base);
  if (errno == ERANGE || (neg && v > 9223372036854775808ULL)) return potion_strtod(P, (char *)c, n);
  if (neg) return potion_big_from_i64(P, v == 9223372036854775808ULL ? INT64_MIN : -(int64_t)v);
  return potion_big_from_u64(P, (uint64_t)v);
}
/* numeric literal text without the '_' digit separators (10_000) */
static char p5_numbuf[128];
static const char *p5_num_clean(const char *s, long n, long *outn) {
  long i, k = 0;
  for (i = 0; i < n && k < (long)sizeof(p5_numbuf) - 1; i++)
    if (s[i] != '_') p5_numbuf[k++] = s[i];
  p5_numbuf[k] = 0;
  *outn = k;
  return p5_numbuf;
}

static PN p5_prepend(Potion *P, PN first, PN items) {
  PN t = PN_TUP(first);
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(items); i++) t = PN_PUSH(t, PN_TUPLE_AT(items, i));
  return t;
}
/* split PATTERN, STRING [, LIMIT] and printf FORMAT, LIST: lobby calls with padded arguments */
static PN p5_call_padded(Potion *P, long lineno, PN line, const char *name, PN items) {
  PN m = potion_source(P, AST_MSG, PN_STR(name), PN_NIL, PN_NIL, lineno, line);
  PN_SRC(m)->a[1] = PN_SRC(potion_source(P, AST_LIST, p5_pad_args(P, m, items), PN_NIL, PN_NIL, lineno, line)); PN_TOUCH(m);
  return potion_source(P, AST_EXPR, PN_TUP(m), PN_NIL, PN_NIL, lineno, line);
}
/* split ' ', ...: the awk mode pattern is the marker "\001" (a regex /\s+/ would not skip
 * leading white space) */
static PN p5_split_awk(Potion *P, long lineno, PN line, PN e) {
  PN n = e;
  while (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR &&
         PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 1)
    n = PN_TUPLE_AT(PN_S(n, 0), 0);
  if (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_VALUE &&
      PN_IS_STR(PN_S(n, 0)) && PN_STR_LEN(PN_S(n, 0)) == 1 && PN_STR_PTR(PN_S(n, 0))[0] == ' ')
    return potion_source(P, AST_VALUE, PN_STRN("\001", 1), PN_NIL, PN_NIL, lineno, line);
  return e;
}
/* printf FORMAT, LIST: print(sprintf(...)) */
/* the sprintf call of printf LIST: `printf FH ("%s", 1)` hands over the one list literal */
static PN p5_sprintf_call(Potion *P, long lineno, PN line, PN items) {
  if (PN_IS_TUPLE(items) && PN_TUPLE_LEN(items) == 1 && p5_is_listlit(P, PN_TUPLE_AT(items, 0))) {
    PN l = p5_unparen(P, PN_TUPLE_AT(items, 0));
    if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_EXPR && PN_IS_TUPLE(PN_S(l, 0)) && PN_TUPLE_LEN(PN_S(l, 0)) == 1) l = PN_TUPLE_AT(PN_S(l, 0), 0);
    if (PN_IS_PTR(l) && PN_VTYPE(l) == PN_TSOURCE && PN_PART(l) == AST_LIST && PN_IS_TUPLE(PN_S(l, 0))) items = PN_S(l, 0);
  }
  return p5_call_padded(P, lineno, line, "sprintf", items);
}
/* printf HANDLE LIST: the formatted text printed with `method` (p5print / eprint / p5lprint) */
static PN p5_printf_fh(Potion *P, long lineno, PN line, PN h, const char *method, PN items) {
  PN fmt = p5_sprintf_call(P, lineno, line, items);
  if (h == PN_NIL)
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(fmt), potion_source(P, AST_MSG, PN_STR(method), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(h), potion_source(P, AST_MSG, PN_STR(method),
           potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUPIF(fmt), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
static PN p5_printf(Potion *P, long lineno, PN line, PN items) {
  return potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(p5_sprintf_call(P, lineno, line, items)),
                   potion_source(P, AST_MSG, PN_STR("p5lprint"), PN_NIL, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}

static PN p5_scalar_ref(Potion *P, long lineno, PN line, PN var) {
  PN body = potion_source(P, AST_BLOCK,
              PN_TUP(potion_source(P, AST_EXPR, PN_TUP(var), PN_NIL, PN_NIL, lineno, line)),
              PN_NIL, PN_NIL, lineno, line);
  PN proto = p5_sub_proto(P, lineno, line, body);
  PN args = potion_source(P, AST_LIST,
              PN_TUP(potion_source(P, AST_EXPR, PN_TUP(proto), PN_NIL, PN_NIL, lineno, line)),
              PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR,
           PN_TUP(potion_source(P, AST_MSG, PN_STR("p5mkref"), args, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}

/* @a[1,2] / @h{'a','b'}: the index list is the receiver, the container the argument.
 * VALUES (not nil) makes it the assignment @a[1,2] = LIST: INDICES.p5sliceset(container, values) */
/* a store into an element or slice of the array/hash CONTAINER (a name) the program has not created yet:
   it exists from the start (as for push) */
static void p5_viv_store(PN container) {
  if (PN_IS_STR(container) && PN_STR_LEN(container) < 32 && (PN_STR_PTR(container)[0] == '@' || PN_STR_PTR(container)[0] == '%') &&
      p5_viv_depth > 0 && !p5_is_session(container) && !strstr(PN_STR_PTR(container), "::") && !p5_repl_special("@", PN_STR_PTR(container) + 1) &&
      !(PN_STR_LEN(container) == 2 && !memcmp(PN_STR_PTR(container), "@_", 2))) { /* $_[0] = v: @_ is the sub's own (a file level @_ made every sub share it) */
    int vi, have = 0;
    for (vi = 0; vi < p5_viv_n && !have; vi++) if (!strcmp(p5_viv[vi], PN_STR_PTR(container))) have = 1;
    for (vi = 0; vi < p5_lex_n && !have; vi++) if (!strcmp(p5_lex_name(vi), PN_STR_PTR(container))) have = 1; /* a `my @a` */
    if (!have) p5_viv_add(PN_STR_PTR(container));
  }
}
static PN p5_slice_op(Potion *P, long lineno, PN line, PN container, PN items, PN values) {
  PN lst = potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line);
  if (values != PN_NIL) p5_viv_store(container); /* @a[1, 2] = LIST */
  PN cont = PN_IS_PTR(container) && PN_VTYPE(container) == PN_TSOURCE ? container /* @{EXPR}[..]: the value of the expression */
            : potion_source(P, AST_EXPR,
              PN_TUP(potion_source(P, AST_MSG, container, PN_NIL, PN_NIL, lineno, line)),
              PN_NIL, PN_NIL, lineno, line);
  PN args = potion_source(P, AST_LIST, PN_TUP(cont), PN_NIL, PN_NIL, lineno, line);
  if (values != PN_NIL) args = potion_source(P, AST_LIST, PN_PUSH(PN_TUP(cont), values), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR,
           PN_PUSH(PN_TUP(lst), potion_source(P, AST_MSG, PN_STR(values != PN_NIL ? "p5sliceset" : "p5slice"), args, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
/* CONTAINER->@[LIST]: the message p5sliceof(indices) */
static PN p5_sliceof(Potion *P, long lineno, PN line, PN items) {
  PN lst = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_LIST, items, PN_NIL, PN_NIL, lineno, line)),
             PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_MSG, PN_STR("p5sliceof"),
           potion_source(P, AST_LIST, PN_TUP(lst), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
}
static PN p5_slice(Potion *P, long lineno, PN line, PN container, PN items) {
  return p5_slice_op(P, lineno, line, container, items, PN_NIL);
}

static int p5_ofs_used; /* the source mentions `$,` */
static int p5_lsep_used; /* ... or `$\"` */
/* the separator of an interpolated list: " ", or the global $\" when the program mentions it */
static PN p5_listsep(Potion *P) {
  if (p5_lsep_used)
    return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("$\""), PN_NIL, PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
  return potion_source(P, AST_VALUE, PN_STR(" "), PN_NIL, PN_NIL, 0, PN_NIL);
}
/* print/say LIST: the items concatenated (join ""); a lone item is itself */
/* print <>; print <FH>;: the whole input in list context. The readline node is EXPR[(.., MSG p5argvread|p5readline)];
 * returns the same node with the "all lines" message, or nil */
static PN p5_readline_all(Potion *P, PN item) {
  PN t, last;
  if (!(PN_IS_PTR(item) && PN_VTYPE(item) == PN_TSOURCE && PN_PART(item) == AST_EXPR && PN_IS_TUPLE(PN_S(item, 0)))) return PN_NIL;
  t = PN_S(item, 0);
  while (PN_TUPLE_LEN(t) == 1 && PN_IS_PTR(PN_TUPLE_AT(t, 0)) && PN_VTYPE(PN_TUPLE_AT(t, 0)) == PN_TSOURCE &&
         PN_PART(PN_TUPLE_AT(t, 0)) == AST_EXPR && PN_IS_TUPLE(PN_S(PN_TUPLE_AT(t, 0), 0))) /* EXPR[EXPR[..]] */
    t = PN_S(PN_TUPLE_AT(t, 0), 0);
  if (!PN_TUPLE_LEN(t)) return PN_NIL;
  last = PN_TUPLE_AT(t, PN_TUPLE_LEN(t) - 1);
  if (!(PN_IS_PTR(last) && PN_VTYPE(last) == PN_TSOURCE && PN_PART(last) == AST_MSG && PN_IS_STR(PN_S(last, 0)))) return PN_NIL;
  if (!strcmp(PN_STR_PTR(PN_S(last, 0)), "p5argvread") || !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5readline") ||
      !strcmp(PN_STR_PTR(PN_S(last, 0)), "readpipe") || !strcmp(PN_STR_PTR(PN_S(last, 0)), "p5readdir")) {
    PN nt = PN_TUP0(); PN_SIZE k;
    const char *ln = PN_STR_PTR(PN_S(last, 0));
    for (k = 0; k + 1 < PN_TUPLE_LEN(t); k++) nt = PN_PUSH(nt, PN_TUPLE_AT(t, k));
    nt = PN_PUSH(nt, potion_source(P, AST_MSG, PN_STR(!strcmp(ln, "p5argvread") ? "p5argvall" : !strcmp(ln, "readpipe") ? "readpipelist" : !strcmp(ln, "p5readdir") ? "p5readdirall" : "p5readall"),
                                   PN_S(last, 1), PN_NIL, 0, PN_NIL));
    return potion_source(P, AST_EXPR, nt, PN_NIL, PN_NIL, 0, PN_NIL);
  }
  return PN_NIL;
}
static PN p5_cat(Potion *P, long lineno, PN line, PN l) {
  PN lst;
  if (PN_TUPLE_LEN(l) == 1 && p5_readline_all(P, PN_TUPLE_AT(l, 0)) != PN_NIL) {
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(p5_readline_all(P, PN_TUPLE_AT(l, 0))),
             potion_source(P, AST_MSG, PN_STR("p5join"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  }
  if (PN_TUPLE_LEN(l) == 1) {
    PN only = PN_TUPLE_AT(l, 0);
    if (p5_is_callish(only)) lst = potion_source(P, AST_LIST, PN_TUP(only), PN_NIL, PN_NIL, lineno, line); /* print f(): every element of its list */
    else if (!p5_arrayish(P, only)) return p5_unparen(P, only);
    else lst = only; /* print @a: the elements, joined */
  } else { /* print "x", @a: array items are flattened, (EXPR) items are plain values */
    PN un = PN_TUP0(); PN_SIZE k;
    for (k = 0; k < PN_TUPLE_LEN(l); k++) un = PN_PUSH(un, p5_unparen(P, PN_TUPLE_AT(l, k)));
    lst = p5_flatten_multi(P, lineno, line, potion_source(P, AST_LIST, un, PN_NIL, PN_NIL, lineno, line));
  }
  if (p5_ofs_used) /* $, : the output field separator (only when the program mentions it) */
    return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(lst), potion_source(P, AST_MSG, PN_STR("p5joins"),
             potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("$,"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
             PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return potion_source(P, AST_EXPR, PN_PUSH(PN_TUP(lst), potion_source(P, AST_MSG, PN_STR("p5join"), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}

/* 'use integer' / 'no integer': $^H |= 1 / $^H &= ~1 (HINT_INTEGER), restored at
 * the end of the enclosing block (block scoped) */
static PN p5_hint_pragma(Potion *P, long lineno, PN line, int bit, int on) { /* use integer: 1, use bytes: 8 */
  PN v = potion_source(P, AST_VALUE, on ? PN_NUM(bit) : PN_NUM(~(long)bit), PN_NIL, PN_NIL, lineno, line);
  PN h = p5_hints_read(P, lineno, line);
  PN val = p5_bitop(P, lineno, line, on ? "p5bor" : "p5band", h, v);
  p5_local_note(P, PN_STR("$^H"));
  return p5_hints_call(P, lineno, line, val);
}

/* (yytext is NUL terminated; yyleng is not valid inside a predicate)
 * lowercase bareword file handles ('open(tmp, ...)' then 'print tmp "x"') are
 * only recognised after their open(), else 'print lc "X"' would be a handle */
static char p5_fh_names[64][32];
static int p5_fh_n;
static int p5_fh_known(const char *s) {
  int i, n = strlen(s);
  for (i = 0; i < p5_fh_n; i++)
    if ((int)strlen(p5_fh_names[i]) == n && !memcmp(p5_fh_names[i], s, n)) return 1;
  return 0;
}
static int p5_fh_note(const char *s) {
  int n = strlen(s);
  if (n < 32 && p5_fh_n < 64 && !p5_fh_known(s)) {
    memcpy(p5_fh_names[p5_fh_n], s, n);
    p5_fh_names[p5_fh_n++][n] = 0;
  }
  return 1;
}

/* the name perl gives the handle of open(TARGET, ..) in ", <NAME> line N" of die/warn: FH, $f, $a[...], $h{...}; nil if none */
static PN p5_fh_label(Potion *P, PN t) {
  const char *n;
  long len;
  char buf[80];
  while (PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_EXPR && PN_IS_TUPLE(PN_S(t, 0)) && PN_TUPLE_LEN(PN_S(t, 0)) == 1)
    t = PN_TUPLE_AT(PN_S(t, 0), 0);
  if (!(PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_MSG && PN_IS_STR(PN_S(t, 0)))) return PN_NIL;
  n = PN_STR_PTR(PN_S(t, 0)); len = PN_STR_LEN(PN_S(t, 0));
  if (len < 2 || len > 60 || !strchr("$@%*", n[0])) return PN_NIL;
  if (!strncmp(n + 1, "main::", 6)) { snprintf(buf, sizeof buf, "%c%s", n[0], n + 7); n = buf; }
  else { memcpy(buf, n, len + 1); n = buf; }
  if (n[0] == '*') return PN_S(t, 1) == PN_NIL ? potion_str(P, n + 1) : PN_NIL;
  if (PN_S(t, 1) == PN_NIL) return n[0] == '$' ? potion_str(P, n) : PN_NIL;
  if (n[0] == '$') return PN_NIL;
  { char e[80];
    snprintf(e, sizeof e, "$%s%s", n + 1, n[0] == '@' ? "[...]" : "{...}");
    return potion_str(P, e); }
}

/* pipe(R, W): { $__pp = p5pipe(); R = $__pp; W = p5pipew(); $__pp } (the read end, undef when it failed) */
static PN p5_pipe_ast(Potion *P, long lineno, PN line, PN r, PN w) {
  static int ctr;
  char nb[32];
  int nn = snprintf(nb, sizeof nb, "$__pp_%d", ctr++);
  PN tmp = potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line), s1, as;
  s1 = PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, tmp, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5pipe"),
         potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
  as = p5_aa_asg(P, lineno, line, r, potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line));
  s1 = PN_PUSH(s1, PN_IS_PTR(as) && PN_VTYPE(as) == PN_TSOURCE && PN_PART(as) == AST_ASSIGN ? potion_source(P, AST_EXPR, PN_TUP(as), PN_NIL, PN_NIL, lineno, line) : as);
  as = p5_aa_asg(P, lineno, line, w, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5pipew"),
         potion_source(P, AST_LIST, PN_TUP0(), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
  s1 = PN_PUSH(s1, PN_IS_PTR(as) && PN_VTYPE(as) == PN_TSOURCE && PN_PART(as) == AST_ASSIGN ? potion_source(P, AST_EXPR, PN_TUP(as), PN_NIL, PN_NIL, lineno, line) : as);
  s1 = PN_PUSH(s1, potion_source(P, AST_MSG, PN_STRN(nb, nn), PN_NIL, PN_NIL, lineno, line));
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_BLOCK, s1, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}
/* open($fh, ..) with a declared-before $fh: the value may be a handle name (open($TST, ..) with $TST = 'TST') */
static PN p5_symfhs;
static PN p5_symfh_note(Potion *P, PN t) {
  if (!p5_symfhs) { p5_symfhs = PN_TUP0(); potion_gc_root(P, &p5_symfhs); }
  p5_symfhs = PN_PUSH(p5_symfhs, t);
  return t;
}
/* open(FH, MODE, PATH) / open(FH, "<PATH"): FH = p5open3(MODE, PATH) / p5open2(SPEC) */
static PN p5_open(Potion *P, long lineno, PN line, PN target, PN args) {
  long n = PN_TUPLE_LEN(args);
  PN lst, call;
  if (n > 2) n = 2;
  if (n < 1) n = 1;
  if (n == 1)
    lst = potion_source(P, AST_LIST, PN_TUP(PN_TUPLE_AT(args, 0)), PN_NIL, PN_NIL, lineno, line);
  else {
    PN path = PN_TUPLE_AT(args, 1), m = path;   /* open(my $o, ">&", STDOUT): the bareword is the handle's name */
    while (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_EXPR && PN_IS_TUPLE(PN_S(m, 0)) && PN_TUPLE_LEN(PN_S(m, 0)) == 1) m = PN_TUPLE_AT(PN_S(m, 0), 0);
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_S(m, 1) == PN_NIL && PN_IS_STR(PN_S(m, 0)) &&
        PN_STR_LEN(PN_S(m, 0)) > 0 && isupper((unsigned char)PN_STR_PTR(PN_S(m, 0))[0]) && !p5_is_subname(PN_STR_PTR(PN_S(m, 0)), PN_STR_LEN(PN_S(m, 0))))
      path = potion_source(P, AST_VALUE, PN_S(m, 0), PN_NIL, PN_NIL, lineno, line);
    lst = potion_source(P, AST_LIST, PN_PUSH(PN_TUP(PN_TUPLE_AT(args, 0)), path),
                        PN_NIL, PN_NIL, lineno, line);
  }
  call = potion_source(P, AST_EXPR,
           PN_TUP(potion_source(P, AST_MSG, PN_STR(n == 1 ? "p5open2" : "p5open3"), lst, PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
  { PN lb = p5_fh_label(P, target);
    if (lb != PN_NIL)
      call = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5fhlabel"),
               potion_source(P, AST_LIST, PN_PUSH(PN_TUP(call), potion_source(P, AST_VALUE, lb, PN_NIL, PN_NIL, lineno, line)),
                             PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line); }
  { PN_SIZE si; int sym = 0;
    for (si = 0; p5_symfhs && si < PN_TUPLE_LEN(p5_symfhs) && !sym; si++) if (PN_TUPLE_AT(p5_symfhs, si) == target) sym = 1;
    if (sym) { /* $fh holding a name ('TST') opens the handle TST and keeps the name: { $t = p5symfh($fh, OPEN); $fh = p5symkeep($fh, $t); $t } */
      static int ctr;
      char tn[32];
      PN tmp, s1;
      snprintf(tn, sizeof tn, "$__sf_%d", ctr++);
      tmp = potion_source(P, AST_MSG, potion_str(P, tn), PN_NIL, PN_NIL, lineno, line);
      s1 = PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, tmp,
             potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5symfh"), potion_source(P, AST_LIST, PN_PUSH(PN_TUP(target), call), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
             PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
      s1 = PN_PUSH(s1, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, target,
             potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5symkeep"), potion_source(P, AST_LIST, PN_PUSH(PN_TUP(target), tmp), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
             PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line));
      s1 = PN_PUSH(s1, tmp);
      return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_BLOCK, s1, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
    } }
  /* an EXPR: a bare assignment as a call argument (ok(open(my $fh, ..))) is lost; the value is p5openval(handle):
     the child's pid for a command pipe, as in perl, else the handle */
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5openval"),
           potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, target, call, PN_NIL, lineno, line)),
                                                           PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
           PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
}

/* 'while (<FH>) {...}' => while (defined($_ = <FH>)) {...}; same for
 * 'while (my $l = <FH>)' */
/* the condition list of while (VAR = <>): (VAR = <>) != undef */
static PN p5_rl_cond(Potion *P, long lineno, PN line, PN var, PN rd) {
  PN asg = potion_source(P, AST_ASSIGN, var, rd, PN_NIL, lineno, line);
  PN cond = potion_source(P, AST_NEQ, asg,
              potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line);
  return potion_source(P, AST_LIST, PN_TUP(cond), PN_NIL, PN_NIL, lineno, line);
}
/* while (VAR = <>) BODY continue CB: like p5_while_cont, the readline condition is not a truth test */
static PN p5_while_rl_cont(Potion *P, long lineno, PN line, PN var, PN rd, PN body, PN cont) {
  PN l = p5_rl_cond(P, lineno, line, var, rd);
  /* the variable must exist before the test: an assignment inside the condition would make a local of its own */
  PN decl = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_ASSIGN, var, potion_source(P, AST_VALUE, PN_NIL, PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return p5_cfor(P, lineno, line, decl, PN_TUPLE_AT(PN_S(l, 0), 0), cont, body);
}
static PN p5_while_rl(Potion *P, long lineno, PN line, PN var, PN rd, PN block) {
  PN l = p5_rl_cond(P, lineno, line, var, rd);
  PN m = potion_source(P, AST_MSG, PN_STR("while"), PN_NIL, PN_NIL, lineno, line);
  return p5_special_stmt(P, lineno, m, l, block);
}

/* ---- perl 5.38 `use feature 'class'`: class / field / method / ADJUST ----
 *
 * A class block becomes a Potion class: `Name = class (ctor params) { field inits;
 * ADJUST blocks }` plus `Name meth = proto` for every method. A scalar field `$x` is
 * the ivar /x, so a reference to `$x` inside a method, ADJUST block or field
 * initializer is rewritten to a PATH node (p5_subst_fields); `field @a`/`%h` are
 * tuples/tables held in the ivar, a method binds them to local aliases
 * on entry. `$self` is `my $self = self;` on entry. :param fields are optional ctor
 * parameters (PN_P5NOARG = not given) named $__p_NAME, Name->new(k => v, ..) is
 * rewritten at parse time to Name(positional args) when the class is known.
 *
 * A class body item is a tuple: (1 field: varname param dkind dexpr reader)
 * (2 method: name siglist-or-nil body) (3 ADJUST: body) (4 other statement: stmt). */
#define P5_MAXCLS 128
#define P5_MAXPAR 32
typedef struct { char name[64]; int n; char par[P5_MAXPAR][48]; } p5_class_t;
static p5_class_t p5_classes[P5_MAXCLS];
static int p5_nclasses;
static p5_class_t *p5_cls_cur;

static p5_class_t *p5_class_find(const char *name, size_t len) {
  int i;
  for (i = 0; i < p5_nclasses; i++)
    if (strlen(p5_classes[i].name) == len && !memcmp(p5_classes[i].name, name, len))
      return &p5_classes[i];
  return NULL;
}

/* action at the start of `class NAME [:isa(PARENT)]`: (re)start the record of the class */
static void p5_class_begin(PN name, PN parent) {
  p5_class_t *c = p5_class_find(PN_STR_PTR(name), PN_STR_LEN(name)), *par = NULL;
  p5_cls_cur = NULL;
  if (!c) {
    if (p5_nclasses == P5_MAXCLS || PN_STR_LEN(name) >= sizeof(c->name)) return;
    c = &p5_classes[p5_nclasses++];
    memcpy(c->name, PN_STR_PTR(name), PN_STR_LEN(name)); c->name[PN_STR_LEN(name)] = 0;
  }
  c->n = 0;
  if (parent != PN_NIL) par = p5_class_find(PN_STR_PTR(parent), PN_STR_LEN(parent));
  if (par) {
    memcpy(c->par, par->par, sizeof(c->par[0]) * par->n);
    c->n = par->n;
  }
  p5_cls_cur = c;
}

/* a :param field: the next positional constructor parameter */
static void p5_class_param(PN ext) {
  if (p5_cls_cur && p5_cls_cur->n < P5_MAXPAR && PN_STR_LEN(ext) < sizeof(p5_cls_cur->par[0])) {
    memcpy(p5_cls_cur->par[p5_cls_cur->n], PN_STR_PTR(ext), PN_STR_LEN(ext));
    p5_cls_cur->par[p5_cls_cur->n++][PN_STR_LEN(ext)] = 0;
  }
}

#define CS(t, a, b, c)  potion_source(P, AST_##t, (a), (b), (c), lineno, line)
#define CS1(t, a)       CS(t, a, PN_NIL, PN_NIL)
#define CS2(t, a, b)    CS(t, a, b, PN_NIL)
#define CEXPR(x)        CS1(EXPR, PN_TUP(x))
#define CMSG(n)         CS(MSG, PN_STR(n), PN_NIL, PN_NIL)

/* the item kind of a class body item, 0 for anything else (empty statements) */
static int p5_item_kind(PN it) {
  return PN_IS_TUPLE(it) && PN_TUPLE_LEN(it) > 0 && !PN_IS_PTR(PN_TUPLE_AT(it, 0))
         ? (int)PN_INT(PN_TUPLE_AT(it, 0)) : 0;
}

static int p5_in_names(PN names, PN n) {
  long i;
  for (i = 0; i < (long)PN_TUPLE_LEN(names); i++)
    if (!strcmp(PN_STR_PTR(PN_TUPLE_AT(names, i)), PN_STR_PTR(n))) return 1;
  return 0;
}

/* is N a plain read/write of one of the scalar fields: MSG("$x") without arguments? */
static PN p5_pat_fieldref;
static int p5_is_field_ref(Potion *P, PN n, PN fields) {
  PN caps[PN_AST_CAPS];
  if (!p5_pat_fieldref) { /* a plain variable MSG */
    p5_pat_fieldref = potion_source(P, AST_MSG, potion_ast_wild(P, 0), PN_NIL, PN_NIL, 0, PN_NIL);
    potion_gc_root(P, &p5_pat_fieldref);
  }
  return potion_ast_match(P, p5_pat_fieldref, n, caps, 0) && PN_IS_STR(caps[0]) &&
         PN_STR_PTR(caps[0])[0] == '$' && p5_in_names(fields, caps[0]);
}

/* the ivar name of the field VN ("$x"): x, or Class::x in a class with a parent
 * (PFX = "Class::"), so that a field does not share its slot with a parent class field */
static PN p5_ivname(Potion *P, PN pfx, PN vn) {
  char buf[256];  /* an interned string: potion_str_format makes a bytes object, which has no uniq */
  int l;
  if (pfx == PN_NIL) return PN_STRN(PN_STR_PTR(vn) + 1, PN_STR_LEN(vn) - 1);
  l = snprintf(buf, sizeof(buf), "%s%s", PN_STR_PTR(pfx), PN_STR_PTR(vn) + 1);
  return PN_STRN(buf, l < (int)sizeof(buf) ? l : (int)sizeof(buf) - 1);
}

static PN p5_field_path(Potion *P, PN ref, PN pfx) {
  return potion_source(P, AST_PATH, p5_ivname(P, pfx, PN_S(ref, 0)), PN_NIL, PN_NIL,
                       PN_SRC(ref)->loc.lineno, PN_SRC(ref)->line);
}

/* rewrite the references to the scalar FIELDS in the tree NODE to ivar paths. In an
 * EXPR tuple only the first element can be a variable, the later ones are messages. */
static void p5_subst_fields(Potion *P, PN node, PN fields, int in_expr, PN pfx) {
  long i;
  if (!PN_IS_PTR(node)) return;
  if (PN_IS_TUPLE(node)) {
    for (i = 0; i < (long)PN_TUPLE_LEN(node); i++) {
      PN el = PN_TUPLE_AT(node, i);
      if (p5_is_field_ref(P, el, fields) && !(in_expr && i > 0)) {
        PN fp = p5_field_path(P, el, pfx); /* before the store: it allocates, the tuple may move */
        PN_TUPLE_AT(node, i) = fp;
        PN_TOUCH(node);
      } else
        p5_subst_fields(P, el, fields, 0, pfx);
    }
  } else if (PN_VTYPE(node) == PN_TSOURCE) {
    if (PN_PART(node) == AST_INC) {
      /* $x++ / $x-- on a field: INC only knows locals, so $x = $x + 1 */
      PN lhs = PN_S(node, 0);
      while (PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_EXPR &&
             PN_IS_TUPLE(PN_S(lhs, 0)) && PN_TUPLE_LEN(PN_S(lhs, 0)) == 1)
        lhs = PN_TUPLE_AT(PN_S(lhs, 0), 0);
      if (p5_is_field_ref(P, lhs, fields)) {
        PN d = (PN)((_PN)PN_S(node, 1) | PN_FINTEGER), path = p5_field_path(P, lhs, pfx);
        long ln = PN_SRC(lhs)->loc.lineno;
        PN ln_line = PN_SRC(lhs)->line;
        PN plus = potion_source(P, AST_PLUS, potion_source(P, AST_EXPR, PN_TUP(p5_field_path(P, lhs, pfx)),
                                  PN_NIL, PN_NIL, ln, ln_line),
                                potion_source(P, AST_VALUE, d, PN_NIL, PN_NIL, ln, ln_line),
                                PN_NIL, ln, ln_line);
        PN_SRC(node)->part = AST_ASSIGN;
        { PN ex = potion_source(P, AST_EXPR, PN_TUP(path), PN_NIL, PN_NIL, ln, ln_line); PN_SRC(node)->a[0] = PN_SRC(ex); PN_TOUCH(node); }
        PN_SRC(node)->a[1] = PN_SRC(plus); PN_TOUCH(node);
        PN_TOUCH(node);
      }
    }
    for (i = 0; i < P5_KIDS(node); i++) {
      PN ch = PN_S(node, i);
      if (p5_is_field_ref(P, ch, fields)) {
        PN_SRC(node)->a[i] = PN_SRC(p5_field_path(P, ch, pfx));
        PN_TOUCH(node);
      } else
        p5_subst_fields(P, ch, fields, PN_PART(node) == AST_EXPR && i == 0, pfx);
    }
  }
}

/* the variables named in a signature list (the p5-siglist LIST node) */
static PN p5_sig_names(Potion *P, PN sig) {
  PN names = PN_TUP0();
  long i;
  if (sig == PN_NIL || PN_S(sig, 0) == PN_NIL || !PN_IS_TUPLE(PN_S(sig, 0))) return names;
  for (i = 0; i < (long)PN_TUPLE_LEN(PN_S(sig, 0)); i++) {
    PN e = PN_TUPLE_AT(PN_S(sig, 0), i);
    if (PN_IS_STR(e)) names = PN_PUSH(names, e);
  }
  return names;
}

/* sub f($a, $b = 2, @rest) / (.., %opts): the VM binds one value per parameter, so a signature that ends with an
 * array or hash parameter is lowered to statements on @_ in front of the body (then the usual @_ machinery of
 * p5_sub_proto applies): $a = $_[0]; $b = 2 if @_ <= 1, else $_[1]; @rest = @_[2..]; %opts = (@_[2..]) as a hash.
 * Other signatures stay real parameters. (The slurpy parameter used to stay empty.) */
static PN p5_sig_proto(Potion *P, long lineno, PN line, PN sig, PN body) {
  PN e = sig != PN_NIL ? PN_S(sig, 0) : PN_NIL, stmts = PN_TUP0(), old;
  long i, n, idx = 0, slurpy = 0;
  if (!PN_IS_TUPLE(e) || !(n = (long)PN_TUPLE_LEN(e))) return CS2(PROTO, sig, body);
  for (i = 0; i < n; i++) {
    PN x = PN_TUPLE_AT(e, i);
    if (PN_IS_STR(x) && (PN_STR_PTR(x)[0] == '@' || PN_STR_PTR(x)[0] == '%')) slurpy = 1;
  }
  if (!slurpy) {
    PN caps[PN_AST_CAPS], pat = potion_source(P, AST_MSG, PN_STR("@_"), potion_ast_wild(P, -1), potion_ast_wild(P, -1), 0, PN_NIL);
    PN f0 = PN_TUPLE_AT(e, 0);
    if (!(PN_IS_STR(f0) && !strncmp(PN_STR_PTR(f0), "$__", 3)) /* (not the hidden @_ parameters of a plain sub) */
        && potion_ast_find(P, pat, body, caps, PN_AST_NOPROTO)) { /* goto &f, &f; in a signature sub: @_ is the parameters */
      PN items = PN_TUP0(), nb;
      for (i = 0; i < n; i++) {
        PN nm = PN_TUPLE_AT(e, i);
        if (!PN_IS_STR(nm)) continue;
        if (i + 2 < n && PN_TUPLE_AT(e, i + 1) == PN_NUM(':')) i += 2;
        items = PN_PUSH(items, CS1(MSG, nm));
      }
      nb = PN_TUP(CS2(ASSIGN, CMSG("@_"), CS1(LIST, items)));
      old = PN_S(body, 0);
      for (i = 0; PN_IS_TUPLE(old) && i < (long)PN_TUPLE_LEN(old); i++) nb = PN_PUSH(nb, PN_TUPLE_AT(old, i));
      body = CS1(BLOCK, nb);
    }
    return CS2(PROTO, sig, body);
  }
  for (i = 0; i < n; i++) {
    PN nm = PN_TUPLE_AT(e, i), def = PN_NONE, args;
    char s;
    if (!PN_IS_STR(nm)) continue; /* types, modifiers, the '|' and '...' markers */
    if (i + 2 < n && PN_TUPLE_AT(e, i + 1) == PN_NUM(':')) { def = PN_TUPLE_AT(e, i + 2); i += 2; }
    s = PN_STR_PTR(nm)[0];
    if (s == '@' || s == '%') {
      args = PN_PUSH(PN_TUP(CMSG("@_")), CS2(MSG, PN_STR("p5rest"), CS1(LIST, PN_TUP(CS1(VALUE, PN_NUM(idx))))));
      if (s == '%') args = PN_PUSH(args, CMSG("p5table")); /* p5rest is already a fresh list */
      args = CS1(EXPR, args);
      stmts = PN_PUSH(stmts, CS2(ASSIGN, CS1(MSG, nm), args));
      break; /* the slurpy parameter takes the rest */
    }
    args = CS2(MSG, PN_STR("@_"), CS1(LIST, PN_TUP(CS1(VALUE, PN_NUM(idx)))));
    if (def != PN_NONE && def != PN_NIL) /* the default when the argument is missing: @_ <= idx */
      args = CS1(EXPR, PN_PUSH(PN_TUP(CS(MSG, PN_if, CS1(LIST, PN_TUP(CS2(GT, CS1(EXPR, PN_PUSH(PN_TUP(CMSG("@_")), CMSG("length"))),
                                                                              CS1(VALUE, PN_NUM(idx))))), CS1(BLOCK, PN_TUP(args)))),
                               CS(MSG, PN_else, PN_NIL, CS1(BLOCK, PN_TUP(CS1(VALUE, def))))));
    stmts = PN_PUSH(stmts, CS2(ASSIGN, CS1(MSG, nm), args));
    idx++;
  }
  old = PN_S(body, 0);
  if (PN_IS_TUPLE(old)) for (i = 0; i < (long)PN_TUPLE_LEN(old); i++) stmts = PN_PUSH(stmts, PN_TUPLE_AT(old, i));
  return p5_sub_proto(P, lineno, line, CS1(BLOCK, stmts));
}

/* the statements of a method / ADJUST body, with field references rewritten and
 * `my $self = self;` plus aliases for the array and hash fields in front of them.
 * SIGVARS are the parameter names, which shadow fields. */
static PN p5_class_body(Potion *P, long lineno, PN line, PN body, PN fields, PN aliases, PN sigvars, PN pfx) {
  PN use = PN_TUP0(), stmts = PN_TUP0();
  long i;
  for (i = 0; i < (long)PN_TUPLE_LEN(fields); i++)
    if (!p5_in_names(sigvars, PN_TUPLE_AT(fields, i))) use = PN_PUSH(use, PN_TUPLE_AT(fields, i));
  p5_subst_fields(P, body, use, 0, pfx);
  stmts = PN_PUSH(stmts, CS2(ASSIGN, CS1(MSG, PN_STR("$self")), CEXPR(CMSG("self"))));
  for (i = 0; i < (long)PN_TUPLE_LEN(aliases); i++) {
    PN nm = PN_TUPLE_AT(aliases, i);
    if (p5_in_names(sigvars, nm)) continue;
    stmts = PN_PUSH(stmts, CS2(ASSIGN, CS1(MSG, nm),
                   CEXPR(CS1(PATH, p5_ivname(P, pfx, nm)))));
  }
  return stmts;
}

/* BODY (a BLOCK node) prefixed with the statements PRE */
static PN p5_prepend_stmts(Potion *P, PN body, PN pre) {
  PN stmts = pre;
  long i;
  if (PN_S(body, 0) != PN_NIL)
    for (i = 0; i < (long)PN_TUPLE_LEN(PN_S(body, 0)); i++)
      stmts = PN_PUSH(stmts, PN_TUPLE_AT(PN_S(body, 0), i));
  PN_SRC(body)->a[0] = PN_SRC(stmts); PN_TOUCH(body);
  PN_TOUCH(body);
  return body;
}

/* A method is called through a message send, whose call site does not know the callee's
 * defaults ($m = 0 in `method f($n, $m = 0)`): a defaulted parameter is received as
 * PN_P5NOARG, the sentinel the call sites pad with, and the body assigns the default. Returns
 * these `$m = DEFAULT if $m == PN_P5NOARG` statements. */
static PN p5_sig_defaults(Potion *P, long lineno, PN line, PN sig) {
  PN stmts = PN_TUP0(), t;
  long i, n;
  if (sig == PN_NIL || PN_S(sig, 0) == PN_NIL || !PN_IS_TUPLE(PN_S(sig, 0))) return stmts;
  t = PN_S(sig, 0);
  n = PN_TUPLE_LEN(t);
  for (i = 0; i < n; i++) {
    PN nm = PN_TUPLE_AT(t, i);
    if (PN_IS_PTR(nm) && PN_IS_STR(nm) && i + 2 < n && !PN_IS_PTR(PN_TUPLE_AT(t, i + 1)) &&
        PN_INT(PN_TUPLE_AT(t, i + 1)) == ':') {
      PN dv = PN_TUPLE_AT(t, i + 2);
      stmts = PN_PUSH(stmts, CS2(AND,
                CS2(EQ, CEXPR(CS1(MSG, nm)), CS1(VALUE, PN_P5NOARG)),
                CS2(ASSIGN, CEXPR(CS1(MSG, nm)), CS1(VALUE, dv))));
      PN_TUPLE_AT(t, i + 2) = PN_P5NOARG;
      PN_TOUCH(t);
      i += 2;
    }
  }
  return stmts;
}

static PN p5_class_method(Potion *P, long lineno, PN line, PN sig, PN body, PN fields, PN aliases, PN pfx) {
  PN pre = p5_class_body(P, lineno, line, body, fields, aliases, p5_sig_names(P, sig), pfx), proto;
  long i;
  p5_note_args(P);
  if (sig != PN_NIL) {
    PN defs = p5_sig_defaults(P, lineno, line, sig);
    for (i = 0; i < (long)PN_TUPLE_LEN(defs); i++) pre = PN_PUSH(pre, PN_TUPLE_AT(defs, i));
    proto = CS2(PROTO, sig, body);
    p5_prepend_stmts(P, body, pre);
  } else {
    proto = p5_sub_proto(P, lineno, line, body);
    p5_prepend_stmts(P, PN_S(proto, 1), pre);
  }
  return proto;
}

/* a field item (1 varname param dkind dexpr reader) */
static PN p5_class_field_item(Potion *P, PN v, PN attrs, int dkind, PN dexpr) {
  PN item = PN_TUP(PN_NUM(1)), param = PN_NIL, reader = PN_NIL;
  char nmb[96]; /* a copy: PN_PUSH below may move the GC string */
  const char *nm = nmb;
  long i;
  snprintf(nmb, sizeof nmb, "%.*s", (int)PN_STR_LEN(PN_S(v, 0)), PN_STR_PTR(PN_S(v, 0)));
  p5_see(nm, PN_STR_LEN(PN_S(v, 0))); /* a field is declared: no program level autovivification */
  item = PN_PUSH(item, PN_S(v, 0));
  if (attrs != PN_NIL)
    for (i = 0; i < (long)PN_TUPLE_LEN(attrs); i++) {
      PN a = PN_TUPLE_AT(attrs, i), ext = PN_TUPLE_AT(a, 1);
      if (ext == PN_NIL) ext = PN_STRN((char *)nm + 1, strlen(nm + 1));
      if (!strcmp(PN_STR_PTR(PN_TUPLE_AT(a, 0)), "param")) {
        param = ext;
        p5_class_param(ext);
      } else reader = ext;
    }
  item = PN_PUSH(item, param);
  item = PN_PUSH(item, PN_NUM(dkind));
  item = PN_PUSH(item, dexpr);
  return PN_PUSH(item, reader);
}

/* (name sig ctor) of every class assembled so far: a subclass starts with the
 * parameters and the field initializers/ADJUST blocks of its parent. */
static PN p5_cls_store = PN_NIL;

static PN p5_cls_get(PN name) {
  long i;
  if (p5_cls_store == PN_NIL) return PN_NIL;
  for (i = 0; i < (long)PN_TUPLE_LEN(p5_cls_store); i++) {
    PN e = PN_TUPLE_AT(p5_cls_store, i);
    if (!strcmp(PN_STR_PTR(PN_TUPLE_AT(e, 0)), PN_STR_PTR(name))) return e;
  }
  return PN_NIL;
}

static void p5_cls_put(Potion *P, PN name, PN sig, PN ctor) {
  PN e = PN_PUSH(PN_PUSH(PN_TUP(name), sig), ctor);
  if (p5_cls_store == PN_NIL) {
    p5_cls_store = PN_TUP0();
    potion_gc_root(P, &p5_cls_store);
  }
  p5_cls_store = PN_PUSH(p5_cls_store, e);
}

static PN p5_tuple_copy(Potion *P, PN t) {
  PN c = PN_TUP0();
  long i;
  for (i = 0; i < (long)PN_TUPLE_LEN(t); i++) c = PN_PUSH(c, PN_TUPLE_AT(t, i));
  return c;
}

/* the assembled class: head is (name parent), items the tuple of body items (or NIL) */
static PN p5_class_end(Potion *P, long lineno, PN line, PN head, PN items) {
  PN name = PN_TUPLE_AT(head, 0), parent = PN_TUPLE_AT(head, 1), pfx = PN_NIL, pdata = PN_NIL;
  PN fields = PN_TUP0(), aliases = PN_TUP0(), outer = PN_TUP0(), sig = PN_TUP0(), ctor = PN_TUP0(),
     meths = PN_TUP0(), stmts, cls, recv;
  PN noarg = potion_source(P, AST_VALUE, PN_P5NOARG, PN_NIL, PN_NIL, lineno, line);
  long n = items == PN_NIL ? 0 : (long)PN_TUPLE_LEN(items), i;
  if (parent != PN_NIL) {
    pdata = p5_cls_get(parent);
    if (pdata == PN_NIL)
      potion_syntax_error(P, PN_SRC(PN_AST_(MSG, name)), "Class :isa attribute requires a class but \"%s\" is not one",
                          PN_STR_PTR(parent));
    pfx = PN_STRCAT(PN_STR_PTR(name), "::");
    sig = p5_tuple_copy(P, PN_TUPLE_AT(pdata, 1));
    ctor = p5_tuple_copy(P, PN_TUPLE_AT(pdata, 2));
  }
  for (i = 0; i < n; i++) {
    PN it = PN_TUPLE_AT(items, i);
    if (p5_item_kind(it) == 1) {
      PN vn = PN_TUPLE_AT(it, 1);
      if (PN_STR_PTR(vn)[0] == '$') fields = PN_PUSH(fields, vn);
      else aliases = PN_PUSH(aliases, vn);
    }
  }
  for (i = 0; i < n; i++) {
    PN it = PN_TUPLE_AT(items, i);
    switch (p5_item_kind(it)) {
    case 1: {
      PN vn = PN_TUPLE_AT(it, 1), param = PN_TUPLE_AT(it, 2), dexpr = PN_TUPLE_AT(it, 4),
         reader = PN_TUPLE_AT(it, 5);
      int dkind = (int)PN_INT(PN_TUPLE_AT(it, 3)), sc = PN_STR_PTR(vn)[0] == '$';
      PN ivn = p5_ivname(P, pfx, vn), pv;
      PN lhs = CEXPR(CS1(PATH, ivn));
      if (dexpr != PN_NIL) p5_subst_fields(P, dexpr, fields, 0, pfx);
      if (param != PN_NIL) {
        char pn[64];
        snprintf(pn, sizeof(pn), "$__p_%s", PN_STR_PTR(param));
        pv = CS1(MSG, PN_STRN(pn, strlen(pn)));
        sig = PN_PUSH(PN_PUSH(PN_PUSH(sig, PN_STRN(pn, strlen(pn))), PN_NUM(':')), PN_P5NOARG);
        ctor = PN_PUSH(ctor, CS2(ASSIGN, lhs, CEXPR(pv)));
        if (dkind == 0) {
          char msg[160];
          snprintf(msg, sizeof(msg), "Required parameter '%s' is missing for \"%s\" constructor",
                   PN_STR_PTR(param), PN_STR_PTR(name));
          ctor = PN_PUSH(ctor, CS2(AND,
                   CS2(EQ, CEXPR(CS1(MSG, PN_STRN(pn, strlen(pn)))), noarg),
                   CEXPR(CS2(MSG, PN_STR("die"), CS1(LIST,
                     PN_TUP(CEXPR(CS1(VALUE, PN_STRN(msg, strlen(msg))))))))));
        } else {
          PN cond = CS2(EQ, CEXPR(CS1(MSG, PN_STRN(pn, strlen(pn)))), noarg);
          if (dkind == 2)
            cond = CS2(OR, cond, CS2(EQ, CEXPR(CS1(MSG, PN_STRN(pn, strlen(pn)))),
                                     CS1(VALUE, PN_NIL)));
          else if (dkind == 3)
            cond = CS2(OR, cond, CS1(NOT, CEXPR(CS1(MSG, PN_STRN(pn, strlen(pn))))));
          ctor = PN_PUSH(ctor, CS2(AND, cond, CS2(ASSIGN, CEXPR(CS1(PATH, ivn)), dexpr)));
        }
      } else if (sc) {
        ctor = PN_PUSH(ctor, CS2(ASSIGN, lhs, dexpr != PN_NIL ? dexpr : CS1(VALUE, PN_NIL)));
      } else if (PN_STR_PTR(vn)[0] == '@') {
        ctor = PN_PUSH(ctor, CS2(ASSIGN, lhs, dexpr != PN_NIL ? dexpr : CS1(LIST, PN_NIL)));
      } else {
        PN hinit = CS1(EXPR, PN_PUSH(PN_TUP(CS1(LIST, PN_NIL)), CMSG("table")));
        ctor = PN_PUSH(ctor, CS2(ASSIGN, lhs, dexpr != PN_NIL ? dexpr : hinit));
      }
      if (reader != PN_NIL) {
        PN rbody = CS1(BLOCK, PN_TUP(CEXPR(CS1(PATH, ivn))));
        PN proto = CS2(PROTO, CS1(LIST, PN_NIL), rbody);
        meths = PN_PUSH(meths, CS2(ASSIGN, CS1(EXPR, PN_PUSH(PN_TUP(CS1(MSG, name)), CS1(MSG, reader))),
                                   CEXPR(proto)));
      }
      break;
    }
    case 2: {
      PN mname = PN_TUPLE_AT(it, 1), proto;
      proto = p5_class_method(P, lineno, line, PN_TUPLE_AT(it, 2), PN_TUPLE_AT(it, 3), fields, aliases, pfx);
      meths = PN_PUSH(meths, CS2(ASSIGN, CS1(EXPR, PN_PUSH(PN_TUP(CS1(MSG, name)), CS1(MSG, mname))),
                                 CEXPR(proto)));
      break;
    }
    case 3: {
      PN blk = PN_TUPLE_AT(it, 1);
      PN pre = p5_class_body(P, lineno, line, blk, fields, aliases, PN_TUP0(), pfx);
      ctor = PN_PUSH(ctor, p5_prepend_stmts(P, blk, pre));
      break;
    }
    case 4:
      if (!PN_IS_TUPLE(PN_TUPLE_AT(it, 1))) outer = PN_PUSH(outer, PN_TUPLE_AT(it, 1));
      break;
    }
  }
  p5_cls_put(P, name, p5_tuple_copy(P, sig), p5_tuple_copy(P, ctor));
  cls = CS(MSG, PN_class, CS1(LIST, sig), CS1(BLOCK, ctor));
  /* `Parent class (sig) {..}` derives from Parent, `class (sig) {..}` from Object */
  recv = parent != PN_NIL ? CEXPR(CS1(MSG, parent)) : PN_NIL;
  stmts = outer;
  stmts = PN_PUSH(stmts, CS2(ASSIGN, CEXPR(CS1(MSG, name)),
                             parent != PN_NIL ? CS1(EXPR, PN_PUSH(PN_TUP(CS1(MSG, parent)), cls)) : CEXPR(cls)));
  {
    p5_class_t *rec = p5_class_find(PN_STR_PTR(name), PN_STR_LEN(name));
    PN pars = PN_TUP0();
    int k;
    for (k = 0; rec && k < rec->n; k++)
      pars = PN_PUSH(pars, CEXPR(CS1(VALUE, PN_STRN(rec->par[k], strlen(rec->par[k])))));
    stmts = PN_PUSH(stmts, CEXPR(CS2(MSG, PN_STR("p5classname"), CS1(LIST,
               PN_PUSH(PN_PUSH(PN_TUP(CEXPR(CS1(MSG, name))), CEXPR(CS1(VALUE, name))),
                       CEXPR(CS1(LIST, pars)))))));
  }
  for (i = 0; i < (long)PN_TUPLE_LEN(meths); i++) stmts = PN_PUSH(stmts, PN_TUPLE_AT(meths, i));
  (void)recv;
  return CS1(CODE, stmts);
}

/* the key of the constructor argument K: a literal string, else NIL */
static PN p5_arg_key(PN k) {
  while (PN_PART(k) == AST_EXPR && PN_IS_TUPLE(PN_S(k, 0)) && PN_TUPLE_LEN(PN_S(k, 0)) == 1)
    k = PN_TUPLE_AT(PN_S(k, 0), 0);
  return PN_PART(k) == AST_VALUE && PN_IS_STR(PN_S(k, 0)) ? PN_S(k, 0) : PN_NIL;
}

/* the error text of a class constructor call that cannot be right */
static void p5_class_err(Potion *P, PN node, const char *what, const char *cls, const char *key) {
  char buf[256];
  snprintf(buf, sizeof(buf), "%s \"%s\" constructor%s%s", what, cls, key ? ": " : "", key ? key : "");
  potion_syntax_error(P, PN_SRC(node), "%s", buf);
}

/* `Name->new(k => v, ..)` of a class declared earlier: Name(v1, .., vN) in the order of
 * the :param fields, PN_P5NOARG for the parameters not given. recv is the AST of Name and
 * msg the `new` message. If the argument names are not literal strings, e.g. `Name->new(%h)`,
 * p5new(Name, [args]) matches them at run time. NIL if this is not a call of `new` on a
 * class. */
static PN p5_class_new(Potion *P, long lineno, PN line, PN recv, PN msg) {
  p5_class_t *c;
  PN args = PN_TUP0(), vals[P5_MAXPAR], argl = PN_S(msg, 1), el;
  long i, ne;
  int k, dynamic = 0;
  if (PN_PART(recv) != AST_MSG || !PN_IS_STR(PN_S(recv, 0)) || PN_S(recv, 1) != PN_NIL ||
      strcmp(PN_STR_PTR(PN_S(msg, 0)), "new"))
    return PN_NIL;
  c = p5_class_find(PN_STR_PTR(PN_S(recv, 0)), PN_STR_LEN(PN_S(recv, 0)));
  if (!c) return PN_NIL;
  for (k = 0; k < P5_MAXPAR; k++) vals[k] = PN_NIL;
  el = argl != PN_NIL && PN_S(argl, 0) != PN_NIL ? PN_S(argl, 0) : PN_TUP0();
  ne = PN_TUPLE_LEN(el);
  if (ne % 2) dynamic = 1;
  for (i = 0; !dynamic && i + 1 < ne; i += 2) {
    PN key = p5_arg_key(PN_TUPLE_AT(el, i));
    if (key == PN_NIL) { dynamic = 1; break; }
    for (k = 0; k < c->n; k++)
      if (!strcmp(c->par[k], PN_STR_PTR(key))) break;
    if (k == c->n) p5_class_err(P, msg, "Unrecognised parameters for", c->name, PN_STR_PTR(key));
    vals[k] = PN_TUPLE_AT(el, i + 1);
  }
  if (dynamic) {
    PN cargs = CS1(EXPR, PN_PUSH(PN_TUP(CS1(LIST, el)), CMSG("clone")));
    return CS(MSG, PN_STR("p5new"), CS1(LIST, PN_PUSH(PN_TUP(CEXPR(recv)), cargs)), PN_NIL);
  }
  for (k = 0; k < c->n; k++)  /* all of them: the callee default fill is not relied on */
    args = PN_PUSH(args, vals[k] != PN_NIL ? vals[k]
                   : potion_source(P, AST_VALUE, PN_P5NOARG, PN_NIL, PN_NIL, lineno, line));
  return CS(MSG, PN_S(recv, 0), CS1(LIST, args), PN_NIL);
}

/* the text after __END__/__DATA__ is bound to DATA by a first statement of the program, so that
 * compiled programs have it too */
static PN p5_data_text;
static PN p5_data_stmts(Potion *P, PN s) {
  PN out, call;
  long i;
  if (!p5_data_text) return s;
  if (p5_parse_depth > 1) { p5_data_text = PN_NIL; return s; } /* a module's __END__ is no DATA of the program (Tie/RefHash.pm's pod) */
  call = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5data"),
           potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, p5_data_text, PN_NIL, PN_NIL, 0, PN_NIL)),
                         PN_NIL, PN_NIL, 0, PN_NIL), PN_NIL, 0, PN_NIL)), PN_NIL, PN_NIL, 0, PN_NIL);
  p5_data_text = PN_NIL;
  out = PN_TUP(call);
  if (PN_IS_TUPLE(s)) for (i = 0; i < (long)PN_TUPLE_LEN(s); i++) out = PN_PUSH(out, PN_TUPLE_AT(s, i));
  return out;
}

/* the assignments of the statement rules, made by p5_wordop_asg: `L = X or Y` is (L = X) or Y */
struct p5_asgud { long lineno; PN line; PN l; };
static PN p5_mk_scalar_asg(Potion *P, void *ud, PN e) { /* $x = E, my $x :attr = E */
  struct p5_asgud *u = ud;
  PN asg = potion_source(P, AST_ASSIGN, u->l, p5_split_scalar(P, u->lineno, u->line, u->l, p5_scalar_rhs(P, u->lineno, u->line, u->l, e)), PN_NIL, u->lineno, u->line);
  if (!p5_lex_my) p5_top_scalar(asg);
  return p5_fix_assign(P, u->lineno, u->line, asg);
}
static PN p5_mk_my_asg(Potion *P, void *ud, PN e) { /* my $x = E */
  struct p5_asgud *u = ud;
  PN rhs = p5_each_scalar(P, u->lineno, u->line, p5_unparen(P, e));
  if (p5_is_callish(rhs) || (p5_want_used && p5_is_ternary(rhs))) rhs = p5_want_wrap(P, u->lineno, u->line, rhs);
  return potion_source(P, AST_ASSIGN, u->l, rhs, PN_NIL, u->lineno, u->line);
}
static PN p5_mk_list_asg(Potion *P, void *ud, PN e) { /* ($a, $b) = E */
  struct p5_asgud *u = ud;
  return p5_aasign(P, u->lineno, u->line, u->l, potion_source(P, AST_LIST, PN_TUP(p5_listctx(P, e)), PN_NIL, PN_NIL, u->lineno, u->line));
}
static PN p5_mk_list_asgc(Potion *P, void *ud, PN e) { /* (($a, $b) = E) or ..: the count is the condition */
  struct p5_asgud *u = ud;
  return p5_aasign_count(P, u->lineno, u->line, u->l, potion_source(P, AST_LIST, PN_TUP(e), PN_NIL, PN_NIL, u->lineno, u->line));
}
static PN p5_asg_stmt(Potion *P, long lineno, PN line, PN l, PN e, PN (*mk)(Potion *, void *, PN)) {
  struct p5_asgud u = { lineno, line, l };
  if (mk == p5_mk_list_asg && p5_wordop_root(e) != PN_NIL) mk = p5_mk_list_asgc;
  return p5_wordop_asg(P, e, mk, &u);
}

/* `#line N "FILE"`: the next line is line N (of FILE): the actions run in source order, the end-of-line action counts */
#define p5_line_directive(G, num, file, flen) p5_line_dir(&(G)->lineno, &(G)->filename, num, file, flen)
static void p5_line_dir(int *lineno, char **filename, const char *num, const char *file, long flen) {
  if (num) *lineno = atoi(num) - 1;
  if (file) { char *f = malloc(flen + 1); if (f) { memcpy(f, file, flen); f[flen] = 0; *filename = f; p5_cur_filename = f; } }
}

/* ---- attribute lists: `sub f :lvalue :method`, `my $x :shared`, `sub :Foo(1) {..}` (perl's toke.c rules) ----
 * p5_attr_scan (a predicate at the position after the sub name/prototype or the declared variable) finds the end of the
 * list in p5_attr_end; a malformed list is perl's compile error, raised here (:= after a declaration, an unterminated
 * parameter, a separator other than ':' and white space). The rule action makes the list (p5_attr_list), the
 * declaration's action queues the run-time call of lib/p5/p5oo.c (p5_attr_pending), which the statement that contains
 * it appends after itself (p5_attr_flush): a named sub is defined at the program start, its attributes are applied in
 * place. */
static int p5_attr_end;
static PN p5_attr_pending; /* (rooted) the queued p5attrcode/p5attrvar statements */
static int p5_attr_idch(unsigned char c) { return isalnum(c) || c == '_' || c >= 0x80; }
static int p5_attr_scan(struct _GREG *G, int decl);
static void p5_attr_decl(Potion *P, struct _GREG *G, long lineno, PN line, int begin, PN attrs);
/* the attributes of the text TEXT (a scanned list), separated by \001; nil if there are none */
static PN p5_attr_list(Potion *P, const char *t, long n) {
  char out[1024];
  long i = 0, o = 0;
  while (i < n && (isspace((unsigned char)t[i]) || t[i] == ':')) i++;
  while (i < n && o < (long)sizeof out - 2) {
    long st = i;
    if (!(isalpha((unsigned char)t[i]) || t[i] == '_' || ((unsigned char)t[i] & 0x80))) break;
    while (i < n && p5_attr_idch((unsigned char)t[i])) i++;
    if (i < n && t[i] == '(') {
      int d = 0;
      for (; i < n; i++) {
        if (t[i] == '\\' && i + 1 < n) { i++; continue; }
        if (t[i] == '(') d++;
        else if (t[i] == ')' && --d == 0) { i++; break; }
      }
    }
    if (o) out[o++] = '\001';
    if (o + (i - st) >= (long)sizeof out - 1) break;
    memcpy(out + o, t + st, i - st);
    o += i - st;
    while (i < n && (isspace((unsigned char)t[i]) || t[i] == ':')) i++;
  }
  return o ? potion_str2(P, out, o) : PN_NIL;
}
static PN p5_attr_call(Potion *P, long lineno, PN line, const char *fn, PN a0, PN attrs, const char *pkg) {
  char at[300];
  snprintf(at, sizeof at, "%s line %ld", p5_cur_filename ? p5_cur_filename : "-", lineno);
  return potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, potion_str(P, fn), potion_source(P, AST_LIST,
           PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(a0), potion_source(P, AST_VALUE, potion_str(P, pkg ? pkg : p5_pkg[0] ? p5_pkg : "main"), PN_NIL, PN_NIL, lineno, line)),
                           potion_source(P, AST_VALUE, potion_str(P, at), PN_NIL, PN_NIL, lineno, line)),
                   potion_source(P, AST_VALUE, attrs, PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line), PN_NIL, lineno, line)),
           PN_NIL, PN_NIL, lineno, line);
}
static void p5_attr_queue(Potion *P, PN st) {
  if (!p5_attr_pending) { p5_attr_pending = PN_TUP0(); potion_gc_root(P, &p5_attr_pending); }
  p5_attr_pending = PN_PUSH(p5_attr_pending, st);
}
/* sub NAME :ATTRS (a definition or a declaration) */
static void p5_attr_sub(Potion *P, long lineno, PN line, PN name, PN attrs) {
  if (attrs == PN_NIL || !PN_IS_STR(name)) return;
  p5_attr_queue(P, p5_attr_call(P, lineno, line, "p5attrcode", potion_source(P, AST_VALUE, name, PN_NIL, PN_NIL, lineno, line), attrs, NULL));
}
/* sub :ATTRS {..}: the closure goes through p5attranon */
static PN p5_attr_anonsub(Potion *P, long lineno, PN line, PN code, PN attrs) {
  if (attrs == PN_NIL) return code;
  return p5_attr_call(P, lineno, line, "p5attranon", code, attrs, NULL);
}
/* my VAR :ATTRS / my (VARS) :ATTRS: the variables are the text before the list (BEGIN is its offset in the buffer) */
/* the statement tuple T with the queued attribute calls after it */
static PN p5_attr_flush(Potion *P, PN t) {
  PN_SIZE i;
  if (!p5_attr_pending || !PN_TUPLE_LEN(p5_attr_pending)) return t;
  if (!PN_IS_TUPLE(t)) t = t == PN_NIL ? PN_TUP0() : PN_TUP(t);
  for (i = 0; i < PN_TUPLE_LEN(p5_attr_pending); i++) t = PN_PUSH(t, PN_TUPLE_AT(p5_attr_pending, i));
  p5_attr_pending = PN_TUP0();
  return t;
}

/* ---- cperl classes (perlclass): class NAME [is P].. [does R].. [:native] { has [TYPE] $x [= D]; method m [(SIG)] {..}; sub f {..} }
 * and role NAME { .. }. Without `use feature 'class'` (p5_class538: perl 5.38's syntax) `class` is cperl's. An object is a blessed
 * array, one slot per field: the fields of the parents (in their order), of the roles, then the class's own. A method is a sub
 * NAME::m with `my $self = shift;` (or a $self in front of its signature); a field name in a method body is the hidden accessor
 * $self->__cf_x (p5_cfield_rewrite), so role methods (subs of the role package, aliased into the class) and inherited methods
 * find the field of the object's own layout. The constructor `new` (Mu::new: positional arguments in field order, else the
 * defaults of the class block), the accessors (`$o->x`, `$o->x = v` is `$o->x(v)`), `fields` and @ISA (with Mu, mro c3) are Perl
 * text made by p5_cclass_end and parsed in place. */
#define P5_MAXCC 128
typedef struct {
  char name[64]; int role, n, np, nr; char f[32][48], t[32][32], par[8][64], roles[8][64];
  int nm, own0; char meth[64][64]; /* own0: the first own field (the method bodies see only the own fields as lexicals) */
  char *def[32]; /* the default text of the own fields (malloc'ed), by the index of dn */
  int dn; char dv[32][48];
  char repr; /* the native representation: 's' CStruct (also :native), 'u' CUnion, 'p' CPointer, 0 a plain class */
} p5_cclass_t;
static p5_cclass_t p5_ccls[P5_MAXCC];
static int p5_nccls, p5_class538;
static p5_cclass_t *p5_ccls_cur;
static char p5_ccls_prevpkg[64];
static p5_cclass_t *p5_ccls_find(const char *n) {
  int i;
  for (i = 0; i < p5_nccls; i++) if (!strcmp(p5_ccls[i].name, n)) return &p5_ccls[i];
  return NULL;
}
static int p5_ccls_known(const char *n) { return p5_ccls_find(n) != NULL; }
/* Class::method as a sub call: Class::__invalid_method, which dies "Invalid subroutine call" */
static int p5_cmeth_qualified(const char *qn, char *out, size_t on) {
  const char *e = strrchr(qn, ':');
  char cn[64];
  p5_cclass_t *c;
  int i;
  if (!e || e - qn < 2 || (size_t)(e - 1 - qn) >= sizeof cn) return 0;
  memcpy(cn, qn, e - 1 - qn); cn[e - 1 - qn] = 0;
  if (!(c = p5_ccls_find(cn)) || c->role) return 0;
  for (i = 0; i < c->nm; i++)
    if (!strcmp(c->meth[i], e + 1)) { snprintf(out, on, "%s::__invalid_%s", cn, e + 1); return 1; }
  return 0;
}
static int p5_ccls_hasmeth(p5_cclass_t *c, const char *m) {
  int i;
  for (i = 0; i < c->nm; i++) if (!strcmp(c->meth[i], m)) return 1;
  return 0;
}
static void p5_cclass_begin(Potion *P, PN name, int role) {
  p5_cclass_t *c = p5_ccls_find(PN_STR_PTR(name));
  if (!c && p5_nccls < P5_MAXCC) c = &p5_ccls[p5_nccls++];
  if (!c) return;
  { int d; for (d = 0; d < c->dn; d++) free(c->def[d]); } /* a class declared again (an eval STRING run twice) */
  memset(c, 0, sizeof *c);
  snprintf(c->name, sizeof c->name, "%s", PN_STR_PTR(name));
  c->role = role;
  p5_ccls_cur = c;
  strcpy(p5_ccls_prevpkg, p5_pkg);
  p5_set_pkg(name);
}
/* has [TYPE] $x [= DEFAULT]: (1, "$x", TYPE, default text) */
static PN p5_cfield_item(Potion *P, PN var, PN type, PN def) {
  return PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(PN_NUM(1)), var), type), def == PN_NIL ? PN_NIL : PN_TUPLE_AT(def, 1)), PN_NIL);
}

/* ---- multi dispatch (perlclass MULTI): `multi [sub] NAME (SIG) BODY`, `multi method NAME (SIG) BODY` ----
 * A candidate is the sub "NAME(Int, Str)"; p5multi (lib/p5/p5oo.c) registers it with its parameter types and arity, and makes
 * NAME the dispatcher (a native), which picks the candidate by the run-time types of the arguments, left to right. */
static PN p5_multi_reg(Potion *P, long lineno, PN line, PN disp, PN cand, PN sig, int skipself, int ismeth) {
  PN types = p5_sig_types(P, sig), e = sig != PN_NIL ? PN_S(sig, 0) : PN_NIL;
  char tb[512];
  long i, n = 0, mn = 0, mx = 0, k = 0, t = 0;
  int slurpy = 0;
  tb[0] = 0;
  if (PN_IS_TUPLE(e)) n = (long)PN_TUPLE_LEN(e);
  for (i = 0; i < n; i++) {
    PN x = PN_TUPLE_AT(e, i);
    if (!PN_IS_STR(x)) continue;
    if (skipself && t == 0 && !strcmp(PN_STR_PTR(x), "$self")) { t++; continue; }
    if (PN_STR_PTR(x)[0] == '@' || PN_STR_PTR(x)[0] == '%') { slurpy = 1; t++; continue; }
    if (i + 1 < n && PN_TUPLE_AT(e, i + 1) == PN_NUM(':')) mx++; else { mn++; mx++; }
    k += snprintf(tb + k, sizeof tb - k, "%s%s", k ? "\001" : "",
                  PN_IS_TUPLE(types) && t < (long)PN_TUPLE_LEN(types) && PN_STR_LEN(PN_TUPLE_AT(types, t)) ? PN_STR_PTR(PN_TUPLE_AT(types, t)) : "Any");
    t++;
    if (k >= (long)sizeof tb) break;
  }
  return CS1(EXPR, PN_TUP(CS2(MSG, PN_STR("p5multi"), CS1(LIST, PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(
           CS1(VALUE, disp)), CS1(VALUE, cand)), CS1(VALUE, potion_str(P, tb))), CS1(VALUE, PN_NUM(mn))),
           CS1(VALUE, PN_NUM(slurpy ? -1 : mx))), CS1(VALUE, PN_NUM(ismeth))), CS1(VALUE, potion_str(P, "")))))));
}
/* the long name NAME(T1, T2) of a candidate */
static void p5_note_args(Potion *P);
static PN p5_multi_longname(Potion *P, PN name, PN sig, int skipself) {
  p5_note_args(P); /* the dispatcher is a native counting its 12 hidden arguments up to the sentinel: call sites must pad */
  PN types = p5_sig_types(P, sig), e = sig != PN_NIL ? PN_S(sig, 0) : PN_NIL;
  char b[256];
  long i, k, t = 0;
  k = snprintf(b, sizeof b, "%s(", PN_STR_PTR(name));
  for (i = 0; PN_IS_TUPLE(e) && i < (long)PN_TUPLE_LEN(e) && k < (long)sizeof b - 8; i++) {
    PN x = PN_TUPLE_AT(e, i);
    if (!PN_IS_STR(x)) continue;
    if (skipself && t == 0 && !strcmp(PN_STR_PTR(x), "$self")) { t++; continue; }
    k += snprintf(b + k, sizeof b - k, "%s%s", b[k - 1] == '(' ? "" : ", ",
                  PN_IS_TUPLE(types) && t < (long)PN_TUPLE_LEN(types) && PN_STR_LEN(PN_TUPLE_AT(types, t)) ? PN_STR_PTR(PN_TUPLE_AT(types, t))
                  : PN_STR_PTR(x)[0] == '@' ? "@" : PN_STR_PTR(x)[0] == '%' ? "%" : "Any");
    t++;
  }
  if (k < (long)sizeof b - 1) { b[k++] = ')'; b[k] = 0; }
  return potion_str(P, b);
}
static void p5_attr_queue(Potion *P, PN st);
/* multi [sub] NAME (SIG) BODY: the candidate sub and its registration */
/* a candidate long name already defined in this process: the duplicate is defined under another name, so that its
   registration dies ("Duplicate multi candidate") without replacing the first candidate */
static int p5_multi_dup(PN qc) {
  static char seen[256][128];
  static int n;
  int i;
  for (i = 0; i < n; i++) if (!strcmp(seen[i], PN_STR_PTR(qc))) return 1;
  if (n < 256 && PN_STR_LEN(qc) < 128) strcpy(seen[n++], PN_STR_PTR(qc));
  return 0;
}
static PN p5_multi_def(Potion *P, long lineno, PN line, PN name, PN sig, PN body) {
  PN ln = p5_multi_longname(P, name, sig, 0), qn = p5_qname(P, name), qc = p5_qname(P, ln), def;
  if (p5_multi_dup(qc)) ln = potion_str2(P, PN_STR_PTR(PN_STRCAT(PN_STR_PTR(ln), "#dup")), PN_STR_LEN(ln) + 4);
  p5_xs_note(P, p5_pkg[0] ? PN_TUP(qn) : PN_PUSH(PN_TUP(qn), name)); /* the dispatcher is a native lobby global, as an XSUB:
                                         f(@a) goes through p5subref (a bare message would call it) */
  def = p5_subnest_out(P, lineno, line, p5_sub_def(P, lineno, line, ln, p5_cf_proto(P, lineno, line,
          p5_sig_proto(P, lineno, line, sig, p5_cursub_named(P, lineno, line, body)))), 1);
  p5_attr_queue(P, p5_multi_reg(P, lineno, line, PN_STR_LEN(qn) > 6 && !strncmp(PN_STR_PTR(qn), "main::", 6) ? qn : qn, qc, sig, 0, 0));
  return def;
}
/* method NAME [(SIG)] [:ATTRS] BODY: the sub NAME of the class package; (2, name, stmt, body) */
static PN p5_cmethod_item(Potion *P, long lineno, PN line, PN name, PN sig, PN attrs, PN body, int multi) {
  PN stmts, nb, proto, def, mreg = PN_NIL;
  long i;
  if (multi && PN_IS_STR(attrs)) { /* cperl: no method combinations of multi methods */
    const char *ks[] = { "before", "after", "around" };
    int q;
    for (q = 0; q < 3; q++) {
      const char *a = PN_STR_PTR(attrs), *f = strstr(a, ks[q]);
      size_t kl = strlen(ks[q]);
      if (f && (f == a || f[-1] == '\001') && (f[kl] == 0 || f[kl] == '\001')) {
        char mb[96];
        snprintf(mb, sizeof mb, "A multi method cannot have the :%s attribute", ks[q]);
        potion_syntax_error(P, PN_SRC(CMSG("method")), "%s", mb);
      }
    }
  }
  if (multi && sig != PN_NIL) { /* multi method m (SIG): the candidate m(T..), registered after the class (p5_attr_queue) */
    PN ln = p5_multi_longname(P, name, sig, 1), qd = p5_qname(P, name);
    mreg = p5_multi_reg(P, lineno, line, qd, p5_qname(P, ln), sig, 1, 1);
    name = ln;
  }
  if (PN_IS_STR(attrs)) { /* method m :before / :after / :around: the combination __before_m (p5combs, lib/p5/p5oo.c) */
    static const char *const kinds[] = { "before", "after", "around", NULL };
    char ab[256], nb2[128];
    int q;
    snprintf(ab, sizeof ab, "\001%s\001", PN_STR_PTR(attrs));
    int nk = 0;
    for (q = 0; kinds[q]; q++) { char k[16]; snprintf(k, sizeof k, "\001%s\001", kinds[q]); if (strstr(ab, k)) nk++; }
    if (nk > 1) {
      char eb[160];
      snprintf(eb, sizeof eb, "Too many method combination attributes for %s::%s", p5_pkg, PN_STR_PTR(name));
      potion_syntax_error(P, PN_SRC(CMSG("method")), "%s", eb);
    }
    for (q = 0; kinds[q]; q++) {
      char k[16];
      snprintf(k, sizeof k, "\001%s\001", kinds[q]);
      if (strstr(ab, k)) { snprintf(nb2, sizeof nb2, "%s:%s", PN_STR_PTR(name), kinds[q]); name = potion_str(P, nb2); break; }
    }
  }
  if (p5_ccls_cur && p5_ccls_cur->nm < 64) snprintf(p5_ccls_cur->meth[p5_ccls_cur->nm++], 64, "%s", PN_STR_PTR(name));
  if (sig != PN_NIL && PN_IS_TUPLE(PN_S(sig, 0)) && !(PN_TUPLE_LEN(PN_S(sig, 0)) && PN_IS_STR(PN_TUPLE_AT(PN_S(sig, 0), 0))
                                                     && !strcmp(PN_STR_PTR(PN_TUPLE_AT(PN_S(sig, 0), 0)), "$self"))) {
    PN ns = PN_TUP(PN_STR("$self")), os = PN_S(sig, 0);
    for (i = 0; i < (long)PN_TUPLE_LEN(os); i++) ns = PN_PUSH(ns, PN_TUPLE_AT(os, i));
    PN_SRC(sig)->a[0] = PN_SRC(ns); PN_TOUCH(sig);
  } else if (sig == PN_NIL || !PN_IS_TUPLE(PN_S(sig, 0))) { /* my $self = shift; */
    nb = PN_TUP(CS2(ASSIGN, CMSG("$self"), CS1(EXPR, PN_PUSH(PN_TUP(CMSG("@_")), CMSG("shift")))));
    stmts = PN_S(body, 0);
    if (PN_IS_TUPLE(stmts)) for (i = 0; i < (long)PN_TUPLE_LEN(stmts); i++) nb = PN_PUSH(nb, PN_TUPLE_AT(stmts, i));
    PN_SRC(body)->a[0] = PN_SRC(nb); PN_TOUCH(body);
    sig = PN_NIL;
  }
  body = p5_cursub_named(P, lineno, line, body);
  proto = sig != PN_NIL ? p5_sig_proto(P, lineno, line, sig, body) : p5_sub_proto(P, lineno, line, body);
  def = p5_subnest_out(P, lineno, line, p5_sub_def(P, lineno, line, name, p5_cf_proto(P, lineno, line, proto)), 1);
  if (PN_IS_STR(attrs)) { /* the other attributes (:lvalue, :method, a MODIFY_CODE_ATTRIBUTES handler's ..): applied as for a sub */
    char ab[512], out[512];
    long b = 0, i2, o = 0, len;
    snprintf(ab, sizeof ab, "%s", PN_STR_PTR(attrs));
    len = (long)strlen(ab);
    for (i2 = 0; i2 <= len; i2++)
      if (i2 == len || ab[i2] == '\001') {
        ab[i2] = 0;
        if (i2 > b && strcmp(ab + b, "before") && strcmp(ab + b, "after") && strcmp(ab + b, "around") && o < (long)sizeof out - 2)
          o += snprintf(out + o, sizeof out - o, "%s%s", o ? "\001" : "", ab + b);
        b = i2 + 1;
      }
    if (o) {
      PN st = p5_attr_call(P, lineno, line, "p5attrcode", CS1(VALUE, p5_qname(P, name)), potion_str(P, out), NULL);
      mreg = mreg == PN_NIL ? PN_TUP(st) : PN_PUSH(PN_TUP(mreg), st);
    }
  }
  /* the registrations go after the class (p5_cclass_end): queued, the statements of the next method body would take them */
  return PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(PN_NUM(2)), name), def), body), mreg);
}
static void p5_cdefault_set(p5_cclass_t *c, const char *v, const char *def) {
  if (c->dn < 32) { snprintf(c->dv[c->dn], 48, "%s", v); c->def[c->dn] = strdup(def); c->dn++; }
}
/* the default text of the field V of class C: its own, else of a parent or role (depth first) */
static const char *p5_cdefault1(p5_cclass_t *c, const char *v, int depth) {
  int i;
  if (!c || depth > 16) return NULL;
  for (i = 0; i < c->dn; i++) if (!strcmp(c->dv[i], v)) return c->def[i];
  for (i = 0; i < c->np; i++) { const char *d = p5_cdefault1(p5_ccls_find(c->par[i]), v, depth + 1); if (d) return d; }
  for (i = 0; i < c->nr; i++) { const char *d = p5_cdefault1(p5_ccls_find(c->roles[i]), v, depth + 1); if (d) return d; }
  return NULL;
}
#define p5_cdefault(c, v) p5_cdefault1(c, v, 0)
static int p5_cfield_idx(p5_cclass_t *c, const char *v) {
  int i;
  for (i = 0; i < c->n; i++) if (!strcmp(c->f[i], v)) return i;
  return -1;
}
/* the field variables of class C in the method body NODE: $x is $self->__cf_x, $x = v is $self->__cf_x(v), @a / %h the
   dereferenced field */
static PN p5_cfield_get(Potion *P, long lineno, PN line, const char *v, PN arg) {
  char an[64];
  PN st, call;
  snprintf(an, sizeof an, "__cf_%s", v + 1);
  st = CS2(MSG, potion_str(P, an), arg == PN_NIL ? PN_NIL : CS1(LIST, PN_TUP(arg)));
  call = CS1(EXPR, p5_meth_step(P, PN_TUP(CMSG("$self")), st));
  if (v[0] == '$') return call;
  return p5_deref(P, lineno, line, call) == PN_NIL ? call : CS1(EXPR, PN_PUSH(PN_TUP(call), CMSG(v[0] == '@' ? "p5aref" : "p5href")));
}
static int p5_cfield_ref(p5_cclass_t *c, PN n) {
  return PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_MSG && PN_S(n, 1) == PN_NIL && PN_IS_STR(PN_S(n, 0)) &&
         p5_cfield_idx(c, PN_STR_PTR(PN_S(n, 0))) >= c->own0;
}
static void p5_cfield_rewrite(Potion *P, p5_cclass_t *c, PN node) {
  long i;
  if (!PN_IS_PTR(node)) return;
  if (PN_IS_TUPLE(node)) {
    for (i = 0; i < (long)PN_TUPLE_LEN(node); i++) {
      PN el = PN_TUPLE_AT(node, i);
      if (p5_cfield_ref(c, el)) {
        PN g = p5_cfield_get(P, PN_SRC(el)->loc.lineno, PN_SRC(el)->line, PN_STR_PTR(PN_S(el, 0)), PN_NIL);
        PN_TUPLE_AT(node, i) = g; PN_TOUCH(node);
      } else p5_cfield_rewrite(P, c, el);
    }
    return;
  }
  if (PN_VTYPE(node) != PN_TSOURCE) return;
  if (PN_PART(node) == AST_PROTO) { /* an inner sub: its own variables (a field is still the field: closures) */ }
  if (PN_PART(node) == AST_ASSIGN || PN_PART(node) == AST_INC) {
    PN lhs = PN_S(node, 0);
    while (PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_EXPR && PN_IS_TUPLE(PN_S(lhs, 0)) && PN_TUPLE_LEN(PN_S(lhs, 0)) == 1)
      lhs = PN_TUPLE_AT(PN_S(lhs, 0), 0);
    if (p5_cfield_ref(c, lhs) && PN_STR_PTR(PN_S(lhs, 0))[0] == '$') {
      long lineno = PN_SRC(node)->loc.lineno;
      PN line = PN_SRC(node)->line, rhs, call;
      const char *v = PN_STR_PTR(PN_S(lhs, 0));
      if (PN_PART(node) == AST_INC) /* $x++: $x = $x + 1 */
        rhs = CS2(PLUS, p5_cfield_get(P, lineno, line, v, PN_NIL), CS1(VALUE, (PN)((_PN)PN_S(node, 1) | PN_FINTEGER)));
      else { rhs = PN_S(node, 1); p5_cfield_rewrite(P, c, rhs); }
      call = p5_cfield_get(P, lineno, line, v, rhs);
      PN_SRC(node)->part = AST_EXPR;
      PN_SRC(node)->a[0] = PN_SRC(PN_S(call, 0)); PN_TOUCH(node);
      PN_SRC(node)->a[1] = NULL;
      return;
    }
  }
  for (i = 0; i < P5_KIDS(node); i++) {
    PN ch = PN_S(node, i);
    if (p5_cfield_ref(c, ch)) {
      PN g = p5_cfield_get(P, PN_SRC(ch)->loc.lineno, PN_SRC(ch)->line, PN_STR_PTR(PN_S(ch, 0)), PN_NIL);
      PN_SRC(node)->a[i] = PN_SRC(g); PN_TOUCH(node);
    } else p5_cfield_rewrite(P, c, ch);
  }
}
/* the fields of class or role NAME (composed): into C, the names not yet there */
static void p5_ccls_compose(p5_cclass_t *c, const char *name, int depth) {
  p5_cclass_t *p = p5_ccls_find(name);
  int i;
  if (!p || depth > 16) return;
  for (i = 0; i < p->n && c->n < 32; i++)
    if (p5_cfield_idx(c, p->f[i]) < 0) { strcpy(c->f[c->n], p->f[i]); strcpy(c->t[c->n], p->t[i]); c->n++; }
}
static int p5_ctype_known(const char *t) {
  static const char *const core[] = { "int", "uint", "num", "str", "Int", "UInt", "Num", "Str", "Bool", "Numeric", "Scalar", "Any",
    "Ref", "Sub", "Array", "Hash", "List", "Undef", "Void", "char", "short", "long", "double", "float", "int8", "int16", "int32",
    "int64", "uint8", "uint16", "uint32", "uint64", "size_t", "ptr", "bool", NULL };
  int i;
  for (i = 0; core[i]; i++) if (!strcmp(core[i], t)) return 1;
  return p5_ccls_find(t) != NULL;
}
/* class :native / is repr(CStruct|CUnion|CPointer): the representation and its compile time errors (cperl's messages) */
static void p5_cclass_native(Potion *P, p5_cclass_t *c, PN heads) {
  long lineno = 0;
  PN line = PN_NIL;
  char eb[256];
  long i;
  int j, native = 0, nrepr = 0;
  const char *rp = NULL;
  for (i = 0; PN_IS_TUPLE(heads) && i < (long)PN_TUPLE_LEN(heads); i++) {
    PN h = PN_TUPLE_AT(heads, i);
    const char *kd = PN_STR_PTR(PN_TUPLE_AT(h, 0)), *v = PN_STR_PTR(PN_TUPLE_AT(h, 1));
    if (!strcmp(kd, ":") && !strcmp(v, "native")) native = 1;
    else if (!strcmp(kd, "repr")) { rp = v; nrepr++; }
  }
  eb[0] = 0;
  if (!native && !rp) return;
  if ((native && rp) || nrepr > 1) snprintf(eb, sizeof eb, "Conflicting class representation in class %s", c->name);
  else if (rp && strcmp(rp, "CStruct") && strcmp(rp, "CUnion") && strcmp(rp, "CPointer")) snprintf(eb, sizeof eb, "Invalid class repr %s", rp);
  else {
    c->repr = native || !strcmp(rp, "CStruct") ? 's' : !strcmp(rp, "CUnion") ? 'u' : 'p';
    if (c->repr == 'p' && c->n) snprintf(eb, sizeof eb, "repr(CPointer) class %s cannot have fields", c->name);
    else if (c->repr != 'p' && !c->n) snprintf(eb, sizeof eb, "Native class %s has no fields", c->name);
    for (j = 0; !eb[0] && j < c->n; j++) {
      p5_cclass_t *fc;
      if (c->f[j][0] != '$') snprintf(eb, sizeof eb, "Invalid native field %s in class %s, must be a scalar", c->f[j], c->name);
      else if (!c->t[j][0]) snprintf(eb, sizeof eb, "Missing type for native field %s in class %s", c->f[j], c->name);
      else if ((fc = p5_ccls_find(c->t[j])) ? fc->repr != 'p'
               : (isupper((unsigned char)c->t[j][0]) || !strcmp(c->t[j], "bool")))
        snprintf(eb, sizeof eb, "Invalid type %s for native field %s in class %s", c->t[j], c->f[j], c->name);
    }
  }
  if (eb[0]) potion_syntax_error(P, PN_SRC(CMSG("class")), "%s", eb);
}
static PN p5_extern_def(Potion *P, PN name, PN sig, PN attrs);
/* a forward declaration `sub f();` or an extern `extern sub f()` has no () prototype */
static void p5_proto_forget(PN name) {
  int i;
  for (i = 0; i < p5_protos_n; i++)
    if (!strcmp(p5_proto_names[i], PN_STR_PTR(name))) p5_protos[i][0] = 0;
  for (i = 0; i < p5_noargs_n; i++)
    if (!strcmp(p5_noargs[i], PN_STR_PTR(name))) p5_noargs[i][0] = 0;
}
/* sub NAME(SIG) :native [:RET] [:symbol("s")]; (extern.t): a declaration with :native is an extern sub */
static PN p5_extern_subdecl(Potion *P, long lineno, PN line, PN name, PN sig, PN attrs) {
  PN types = p5_sig_types(P, sig), e = sig != PN_NIL ? PN_S(sig, 0) : PN_NIL, out;
  char sb[512], tb[512];
  long i, k = 0;
  if (!PN_IS_STR(attrs) || (!strstr(PN_STR_PTR(attrs), "native") && !strstr(PN_STR_PTR(attrs), "symbol"))) return PN_TUP0();
  sb[0] = 0;
  for (i = 0; PN_IS_TUPLE(e) && i < (long)PN_TUPLE_LEN(e); i++) {
    PN x = PN_TUPLE_AT(e, i);
    if (!PN_IS_STR(x)) continue;
    if (i + 2 < (long)PN_TUPLE_LEN(e) && PN_TUPLE_AT(e, i + 1) == PN_NUM(':')) i += 2; /* optional default: externs take none */
    if (strchr(PN_STR_PTR(x), '(')) continue;
    snprintf(tb, sizeof tb, "%s %s,", PN_IS_TUPLE(types) && k < (long)PN_TUPLE_LEN(types) && PN_STR_LEN(PN_TUPLE_AT(types, k)) ? PN_STR_PTR(PN_TUPLE_AT(types, k)) : "long",
             PN_STR_PTR(x));
    k++;
    if (strlen(sb) + strlen(tb) < sizeof sb - 1) strcat(sb, tb);
  }
  if (k) sb[strlen(sb) - 1] = 0;
  { char ab[256], *d = ab; const char *q = PN_STR_PTR(attrs);
    while (*q && d < ab + sizeof ab - 2) { *d++ = ':'; while (*q && *q != '\001') *d++ = *q++; if (*q) q++; }
    *d = 0;
    p5_proto_forget(name);
  out = p5_extern_def(P, name, potion_str(P, sb), potion_str(P, ab)); }
  return out;
}
/* extern sub NAME (SIG) ATTRS: a sub that calls the C function (p5extern in lib/p5/p5oo.c) */
static char p5_ext_names[128][96], p5_ext_sigs[128][256];
static int p5_ext_n;
/* a NAME() call: the arity check, or a macro call, else the call with padded arguments */
static PN p5_empty_call(Potion *P, long lineno, PN line, PN m);
/* a constant call of an extern sub: cperl's compile time arity and literal string type checks */
static PN p5_extern_callcheck(Potion *P, long lineno, PN line, PN m, PN items) {
  const char *nm = PN_STR_PTR(PN_S(m, 0));
  char qn[128], msg[256];
  int i, j, np = 0, na;
  PN types[16], names[16], r;
  if (p5_pkg[0] && !strchr(nm, ':')) snprintf(qn, sizeof qn, "%s::%s", p5_pkg, nm);
  else snprintf(qn, sizeof qn, "%s", nm);
  for (j = 0; j < p5_ext_n; j++) if (!strcmp(p5_ext_names[j], qn) || (!strncmp(p5_ext_names[j], "main::", 6) && !strcmp(p5_ext_names[j] + 6, qn)) || (!strncmp(qn, "main::", 6) && !strcmp(p5_ext_names[j], qn + 6))) break;
  if (j == p5_ext_n) return PN_NIL;
  for (i = 0; i < 16; i++) { types[i] = PN_NIL; names[i] = PN_NIL; }
  { char sb[256], *f, *save = NULL;
    snprintf(sb, sizeof sb, "%s", p5_ext_sigs[j]);
    for (f = strtok_r(sb, ",", &save); f && np < 16; f = strtok_r(NULL, ",", &save)) {
      char *sp;
      while (*f == ' ') f++;
      sp = strrchr(f, ' ');
      if (!sp) break;
      *sp = 0;
      types[np] = potion_str(P, f); names[np] = potion_str(P, sp + 1); np++;
    }
  }
  na = 0;
  for (i = 0; i < (long)PN_TUPLE_LEN(items); i++) {
    PN it = p5_unparen(P, PN_TUPLE_AT(items, i));
    while (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) == 1) it = PN_TUPLE_AT(PN_S(it, 0), 0);
    if (p5_arrayish(P, it)) return PN_NIL; /* a spliced array: unknown count */
    na++;
  }
  if (na < np) snprintf(msg, sizeof msg, "Not enough arguments for extern call %s. Missing %s", nm, PN_STR_PTR(names[na]));
  else if (na > np) snprintf(msg, sizeof msg, "Too many arguments for extern call %s exceeding max %d args", nm, np);
  else {
    for (i = 0; i < na; i++) {
      PN it = p5_unparen(P, PN_TUPLE_AT(items, i));
      const char *t = PN_STR_PTR(types[i]);
      while (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_EXPR && PN_IS_TUPLE(PN_S(it, 0)) && PN_TUPLE_LEN(PN_S(it, 0)) == 1) it = PN_TUPLE_AT(PN_S(it, 0), 0);
      if (PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_VALUE && PN_IS_STR(PN_S(it, 0)) &&
          (!strncmp(t, "int", 3) || !strncmp(t, "uint", 4) || !strcmp(t, "long") || !strcmp(t, "longlong") || !strcmp(t, "short") ||
           !strcmp(t, "char") || !strcmp(t, "size_t") || !strcmp(t, "float") || !strcmp(t, "double") || !strcmp(t, "num"))) {
        snprintf(msg, sizeof msg, "Type of arg %s to %s must be %s (not Str)", PN_STR_PTR(names[i]), nm, t);
        break;
      }
    }
  }
  if (i == na && na >= np && na <= np) return PN_NIL;
  r = potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("die"),
          potion_source(P, AST_LIST, PN_TUP(potion_source(P, AST_VALUE, potion_str(P, msg), PN_NIL, PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line),
          PN_NIL, lineno, line)), PN_NIL, PN_NIL, lineno, line);
  return r;
}
static PN p5_extern_def(Potion *P, PN name, PN sig, PN attrs) {
  char t[2048], ab[256], sb[512], sym[128], ret[64], lib[64] = "", *a, *e;
  PN stmts = PN_TUP0(), code;
  PN_SIZE i;
  snprintf(ab, sizeof ab, "%s", PN_STR_PTR(attrs));
  snprintf(sb, sizeof sb, "%s", PN_STR_PTR(sig));
  { const char *nm = PN_STR_PTR(name), *c = strrchr(nm, ':'); snprintf(sym, sizeof sym, "%s", c ? c + 1 : nm); }
  snprintf(ret, sizeof ret, "void");
  for (a = ab; (a = strchr(a, ':')); ) {
    a++;
    while (*a == ' ') a++;
    if (!strncmp(a, "native", 6)) {
      a += 6;
      if (*a == '(') {
        char *q = a + 1;
        while (*q == '"' || *q == '\'' || *q == ' ') q++;
        for (e = q; *e && *e != '"' && *e != '\'' && *e != ')'; e++) ;
        snprintf(lib, sizeof lib, "%.*s", (int)(e - q), q);
        a = *e == ')' ? e + 1 : e;
      }
    } else if (!strncmp(a, "symbol(", 7)) {
      char *q = a + 7;
      while (*q == '"' || *q == '\'' || *q == ' ') q++;
      for (e = q; *e && *e != '"' && *e != '\'' && *e != ')'; e++) ;
      snprintf(sym, sizeof sym, "%.*s", (int)(e - q), q);
      a = e;
    } else {
      for (e = a; *e && (isalnum((unsigned char)*e) || *e == '_' || *e == ':') && !(e[0] == ':' && e[1] != ':'); e++) if (*e == ':') e++;
      if (e > a) snprintf(ret, sizeof ret, "%.*s", (int)(e - a), a);
      a = e;
    }
  }
  p5_proto_forget(name);
  { char qn[128];
    if (p5_pkg[0] && !strchr(PN_STR_PTR(name), ':')) snprintf(qn, sizeof qn, "%s::%s", p5_pkg, PN_STR_PTR(name));
    else snprintf(qn, sizeof qn, "%s", PN_STR_PTR(name));
    if (p5_ext_n < 128 && strlen(qn) < 96 && strlen(sb) < 256) {
      strcpy(p5_ext_names[p5_ext_n], qn);
      strcpy(p5_ext_sigs[p5_ext_n], sb);
      p5_ext_n++;
    }
  }
  for (e = sb; *e; e++) if (*e == '\'' || *e == '\n' || *e == '\t') *e = ' ';
  snprintf(t, sizeof t, "sub %s { p5extern('%s', '%s', '%s', '%s', '%s', [@_]) } 1;", PN_STR_PTR(name), PN_STR_PTR(name), lib, sym, ret, sb);
  code = p2_parse(P, potion_str(P, t), "-");
  if (code && PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)))
    for (i = 0; i < PN_TUPLE_LEN(PN_S(code, 0)); i++) stmts = PN_PUSH(stmts, PN_TUPLE_AT(PN_S(code, 0), i));
  return stmts;
}
static PN p5_cclass_end(Potion *P, long lineno, PN line, PN name, PN heads, PN items) {
  p5_cclass_t *c = p5_ccls_find(PN_STR_PTR(name));
  PN stmts = PN_TUP0(), code;
  long i, nit = items == PN_NIL ? 0 : (long)PN_TUPLE_LEN(items), k = 0, cap;
  int j, own0, hasnew;
  char *t;
  if (!c) return stmts;
  p5_ccls_cur = NULL;
  for (i = 0; PN_IS_TUPLE(heads) && i < (long)PN_TUPLE_LEN(heads); i++) {
    PN h = PN_TUPLE_AT(heads, i);
    const char *kd = PN_STR_PTR(PN_TUPLE_AT(h, 0)), *v = PN_STR_PTR(PN_TUPLE_AT(h, 1));
    p5_cclass_t *pc = p5_ccls_find(v);
    if (!strcmp(kd, "does") || (!strcmp(kd, "is") && pc && pc->role)) { if (c->nr < 8) snprintf(c->roles[c->nr++], 64, "%s", v); }
    else if (!strcmp(kd, "is") && c->np < 8) snprintf(c->par[c->np++], 64, "%s", v);
  }
  c->n = 0;
  for (j = 0; j < c->np; j++) p5_ccls_compose(c, c->par[j], 0);
  for (j = 0; j < c->nr; j++) p5_ccls_compose(c, c->roles[j], 0);
  own0 = c->own0 = c->n;
  for (i = 0; i < nit; i++) {
    PN it = PN_TUPLE_AT(items, i);
    if (PN_TUPLE_AT(it, 0) == PN_NUM(1) && c->n < 32) {
      const char *v = PN_STR_PTR(PN_TUPLE_AT(it, 1));
      PN ty = PN_TUPLE_AT(it, 2);
      if (PN_IS_STR(ty) && !p5_ctype_known(PN_STR_PTR(ty))) {
        char tb[96]; /* a copy: the error allocates before it formats, a GC string moves */
        snprintf(tb, sizeof tb, "No such class %s", PN_STR_PTR(ty));
        potion_syntax_error(P, PN_SRC(CMSG("has")), "%s", tb);
      }
      if (p5_cfield_idx(c, v) < 0) {
        snprintf(c->f[c->n], 48, "%s", v);
        snprintf(c->t[c->n], 32, "%s", PN_IS_STR(ty) ? PN_STR_PTR(ty) : "");
        c->n++;
      }
    }
  }
  p5_cclass_native(P, c, heads);
  /* the Perl text: package, @ISA, the constructor, accessors, fields, the role methods */
  cap = 8192;
  t = malloc(cap);
  if (!t) potion_allocation_error();
#define P5CT(...) do { long r_ = snprintf(t + k, cap - k, __VA_ARGS__); \
    if (k + r_ >= cap) { cap = 2 * (k + r_) + 1024; t = realloc(t, cap); if (!t) potion_allocation_error(); snprintf(t + k, cap - k, __VA_ARGS__); } k += r_; } while (0)
  P5CT("package Mu::Field; sub name { $_[0]->{name} } package %s;", c->name);
  if (!c->role) {
    P5CT("our @ISA = (");
    for (j = 0; j < c->np; j++) P5CT("'%s', ", c->par[j]);
    P5CT("'Mu'); use mro 'c3';");
  }
  hasnew = p5_ccls_hasmeth(c, "new");
  if (c->repr) { /* the C layout, for ffi::sizeof / ffi::offsetof */
    P5CT("p5ffilayout('%s', '%c', '", c->name, c->repr);
    for (j = 0; j < c->n; j++) {
      P5CT("%s%s %s", j ? "," : "", c->f[j], c->t[j]); /* a CPointer class field: the class name, an address */
    }
    P5CT("');");
  }
  for (j = 0; j < c->n; j++) { /* the accessors: __cf_x for the method bodies, x for everybody */
    const char *v = c->f[j];
    if (v[0] == '$') P5CT("sub __cf_%s { $#_ ? ($_[0]->[%d] = $_[1]) : $_[0]->[%d] }", v + 1, j, j);
    else P5CT("sub __cf_%s { $#_ ? ($_[0]->[%d] = $_[1]) : $_[0]->[%d] }", v + 1, j, j);
    if (c->role || p5_ccls_hasmeth(c, v + 1)) continue;
    if (v[0] == '$') P5CT("sub %s { $_[0]->[%d] = $_[1] if @_ > 1; $_[0]->[%d] }", v + 1, j, j);
    else if (v[0] == '@') P5CT("sub %s { my $s = shift; $s->[%d] = [@_] if @_; @{$s->[%d]} }", v + 1, j, j);
    else P5CT("sub %s { my $s = shift; $s->[%d] = +{@_} if @_; my %%h = %%{$s->[%d]}; return %%h if wantarray; scalar(keys %%h) }", v + 1, j, j);
  }
  if (!c->role) {
    P5CT("sub fields { map { bless { name => $_ }, 'Mu::Field' } (");
    for (j = 0; j < c->n; j++) P5CT("'%s', ", c->f[j]);
    P5CT(") }");
  }
  for (j = 0; j < c->nr; j++) { /* the methods of the roles that the class does not define itself */
    p5_cclass_t *r = p5_ccls_find(c->roles[j]);
    int m, hasmulti = 0;
    for (m = 0; r && m < r->nm; m++) if (strchr(r->meth[m], '(')) hasmulti = 1;
    if (hasmulti) P5CT("p5multicompose('%s', '%s');", c->name, r->name); /* the role's multi candidates are the class's too */
    for (m = 0; r && m < r->nm; m++)
      if (!p5_ccls_hasmeth(c, r->meth[m])) { P5CT("*{'%s::%s'} = \\&{'%s::%s'};", c->name, r->meth[m], r->name, r->meth[m]); if (c->nm < 64) strcpy(c->meth[c->nm++], r->meth[m]); }
  }
  if (!c->role && !hasnew) { /* Mu::new: positional arguments in field order, else the defaults */
    P5CT("sub new { my $c = shift; $c = ref($c) || $c; die \"Too many arguments for method %s::new\\n\" if @_ > %d; my @o;", c->name, c->n);
    for (j = 0; j < c->n; j++) {
      const char *v = c->f[j], *def = NULL;
      long d;
      for (d = 0; d < nit && !def; d++) { /* the default of the declaring class (this one, a parent's or a role's text) */
        PN it = PN_TUPLE_AT(items, d);
        if (PN_TUPLE_AT(it, 0) == PN_NUM(1) && !strcmp(PN_STR_PTR(PN_TUPLE_AT(it, 1)), v) && PN_IS_STR(PN_TUPLE_AT(it, 3))) def = PN_STR_PTR(PN_TUPLE_AT(it, 3));
      }
      if (!def) def = p5_cdefault(c, v);
      if (c->t[j][0]) P5CT("p5ctypecheck('%s', \\@_, %d, '%s', '%s');", c->t[j], j, v, c->name);
      if (v[0] == '$') P5CT("$o[%d] = @_ > %d ? $_[%d] : (%s);", j, j, j, def ? def : "undef");
      else if (v[0] == '@') P5CT("$o[%d] = @_ > %d ? $_[%d] : [%s];", j, j, j, def ? def : "");
      else P5CT("$o[%d] = @_ > %d ? $_[%d] : +{%s};", j, j, j, def ? def : "");
    }
    P5CT("bless \\@o, $c }");
  }
  for (i = 0; i < nit; i++) { /* plain subs of the class are no methods */
    PN it = PN_TUPLE_AT(items, i);
    (void)it;
  }
  for (j = 0; j < c->nm; j++) /* the method names with combinations (m:before, m:after, m:around) */
    if (strchr(c->meth[j], ':')) P5CT("p5comb('%.*s');", (int)(strchr(c->meth[j], ':') - c->meth[j]), c->meth[j]);
  for (j = 0; !c->role && j < c->nm; j++) if (!strchr(c->meth[j], ':') && !strchr(c->meth[j], '('))
    P5CT("sub __invalid_%s { die \"Invalid subroutine call of method %s::%s\\n\" }", c->meth[j], c->name, c->meth[j]);
  for (i = 0; i < nit; i++) { /* the plain subs of a class are no methods: p5csub notes them for p5meth */
    PN it = PN_TUPLE_AT(items, i), st = PN_TUPLE_AT(it, 0) == PN_NUM(4) ? PN_TUPLE_AT(it, 1) : PN_NIL, nm = PN_NIL;
    if (st != PN_NIL && p5_is_subdef(P, st)) nm = p5_assign_name(st);
    if (PN_IS_STR(nm)) P5CT("p5csub('%s');", PN_STR_PTR(nm));
  }
  P5CT("1;");
#undef P5CT
  { /* the defaults of a parent's or role's fields are kept for the subclasses */
    long d;
    for (d = 0; d < nit; d++) {
      PN it = PN_TUPLE_AT(items, d);
      if (PN_TUPLE_AT(it, 0) == PN_NUM(1) && PN_IS_STR(PN_TUPLE_AT(it, 3))) p5_cdefault_set(c, PN_STR_PTR(PN_TUPLE_AT(it, 1)), PN_STR_PTR(PN_TUPLE_AT(it, 3)));
    }
  }
  if (getenv("P2_CCLASS_DEBUG")) fprintf(stderr, "%s\n", t);
  code = p2_parse(P, potion_str(P, t), "-");
  free(t);
  if (code && PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)))
    for (i = 0; i < (long)PN_TUPLE_LEN(PN_S(code, 0)); i++) stmts = PN_PUSH(stmts, PN_TUPLE_AT(PN_S(code, 0), i));
  for (i = 0; i < nit; i++) {
    PN it = PN_TUPLE_AT(items, i), st;
    if (PN_TUPLE_AT(it, 0) == PN_NUM(2)) { p5_cfield_rewrite(P, c, PN_TUPLE_AT(it, 3)); st = PN_TUPLE_AT(it, 2); }
    else if (PN_TUPLE_AT(it, 0) == PN_NUM(4)) st = PN_TUPLE_AT(it, 1);
    else continue;
    if (PN_IS_TUPLE(st)) { long q; for (q = 0; q < (long)PN_TUPLE_LEN(st); q++) stmts = PN_PUSH(stmts, PN_TUPLE_AT(st, q)); }
    else if (st != PN_NIL) stmts = PN_PUSH(stmts, st);
  }
  for (i = 0; i < nit; i++) { /* the multi candidates, after the subs are defined */
    PN it = PN_TUPLE_AT(items, i);
    PN r4 = PN_TUPLE_AT(it, 0) == PN_NUM(2) && PN_TUPLE_LEN(it) > 4 ? PN_TUPLE_AT(it, 4) : PN_NIL;
    if (PN_IS_TUPLE(r4)) { long q; for (q = 0; q < (long)PN_TUPLE_LEN(r4); q++) stmts = PN_PUSH(stmts, PN_TUPLE_AT(r4, q)); }
    else if (r4 != PN_NIL) stmts = PN_PUSH(stmts, r4);
  }
  (void)own0;
  snprintf(p5_pkg, sizeof p5_pkg, "%s", p5_ccls_prevpkg);
  return stmts;
}

/* ---- cperl native lexicals: my int $x, my uint $x, my num $x, my str $x (p5nint .. in lib/p5/p5number.c) ----
 * The parser remembers the names (by name for the whole parse), converts every assignment to them and wraps the int
 * arithmetic of them: + - * wrap around at 64 bits (p5iwrap), % is C's (p5imod). */

static int p5_native_type(const char *n) {
  int i;
  for (i = p5_nat_n - 1; i >= 0; i--) if (!strcmp(p5_nat_names[i], n)) return p5_nat_types[i];
  return 0;
}
static void p5_native_decl(Potion *P, PN t, PN v) {
  const char *tn, *vn;
  char k = 0;
  if (PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_MSG) t = PN_S(t, 0);
  while (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_EXPR && PN_IS_TUPLE(PN_S(v, 0)) && PN_TUPLE_LEN(PN_S(v, 0)) == 1) v = PN_TUPLE_AT(PN_S(v, 0), 0);
  if (t == PN_NIL) t = PN_STR(""); /* an untyped declaration shadows a native one */
  if (!PN_IS_STR(t) || !(PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_MSG && PN_IS_STR(PN_S(v, 0)))) return;
  tn = PN_STR_PTR(t); vn = PN_STR_PTR(PN_S(v, 0));
  k = !strcmp(tn, "int") ? 'i' : !strcmp(tn, "uint") ? 'u' : !strcmp(tn, "num") ? 'n' : !strcmp(tn, "str") ? 's' : 0;
  if (!k && !p5_native_type(vn)) return;
  if ((vn[0] == '$' || (vn[0] == '@' && k != 's')) && p5_nat_n < 256 && strlen(vn) < 48) { /* scoped: p5_local_blockend drops the names of the block */
    strcpy(p5_nat_names[p5_nat_n], vn); p5_nat_depth[p5_nat_n] = p5_local_depth; p5_nat_types[p5_nat_n++] = k;
  }
}
static int p5_native_type_of(Potion *P, PN v) {
  while (PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_EXPR && PN_IS_TUPLE(PN_S(v, 0)) && PN_TUPLE_LEN(PN_S(v, 0)) == 1) v = PN_TUPLE_AT(PN_S(v, 0), 0);
  return PN_IS_PTR(v) && PN_VTYPE(v) == PN_TSOURCE && PN_PART(v) == AST_MSG && PN_IS_STR(PN_S(v, 0)) ? p5_native_type(PN_STR_PTR(PN_S(v, 0))) : 0;
}
static PN p5_nat_wrap(Potion *P, const char *fn, PN a, PN b);
static PN p5_flatten_multi(Potion *P, long lineno, PN line, PN list_ast);
/* my @a[] = (0, (1, 2)): the list flattened */
static PN p5_shape_rhs(Potion *P, long lineno, PN line, PN e) {
  PN w = e;
  while (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_EXPR && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) == 1) w = PN_TUPLE_AT(PN_S(w, 0), 0);
  if (PN_IS_PTR(w) && PN_VTYPE(w) == PN_TSOURCE && PN_PART(w) == AST_LIST && PN_IS_TUPLE(PN_S(w, 0)) && PN_TUPLE_LEN(PN_S(w, 0)) >= 2) return p5_flatten_multi(P, lineno, line, w);
  return e;
}
static PN p5_shape_decl(Potion *P, long lineno, PN line, PN l, PN c, PN t) {
  PN tn = PN_IS_PTR(t) && PN_VTYPE(t) == PN_TSOURCE && PN_PART(t) == AST_MSG ? PN_S(t, 0) : t;
  PN ln = l;
  while (PN_IS_PTR(ln) && PN_VTYPE(ln) == PN_TSOURCE && PN_PART(ln) == AST_EXPR && PN_IS_TUPLE(PN_S(ln, 0)) && PN_TUPLE_LEN(PN_S(ln, 0)) == 1) ln = PN_TUPLE_AT(PN_S(ln, 0), 0);
  if (PN_IS_PTR(ln) && PN_VTYPE(ln) == PN_TSOURCE && PN_PART(ln) == AST_MSG && PN_IS_STR(PN_S(ln, 0)) && PN_STR_LEN(PN_S(ln, 0)) < 48 && p5_shp_n < 64) {
    strcpy(p5_shp_names[p5_shp_n], PN_STR_PTR(PN_S(ln, 0)));
    p5_shp_size[p5_shp_n] = PN_INT(c); p5_shp_depth[p5_shp_n++] = p5_local_depth;
    return CS2(ASSIGN, l, p5_nat_wrap(P, "p5nshape", CS1(VALUE, c), p5_str_value(P, PN_IS_STR(tn) ? tn : PN_STR(""))));
  }
  return CS2(ASSIGN, l, p5_nat_wrap(P, "p5nshape", CS1(VALUE, c), p5_str_value(P, PN_IS_STR(tn) ? tn : PN_STR(""))));
}
static PN p5_nat_peel(PN n) {
  while (PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 1) n = PN_TUPLE_AT(PN_S(n, 0), 0);
  return n;
}
static int p5_nat_call(PN n, const char *fn) { /* EXPR(MSG fn(..)) */
  n = p5_nat_peel(n);
  return PN_IS_PTR(n) && PN_VTYPE(n) == PN_TSOURCE && PN_PART(n) == AST_MSG && PN_IS_STR(PN_S(n, 0)) && !strcmp(PN_STR_PTR(PN_S(n, 0)), fn);
}
/* 2: an int lexical (or an int expression of them), 1: an integer constant, 0: something else */
static int p5_nat_int(PN n) {
  n = p5_nat_peel(n);
  if (!PN_IS_PTR(n) || PN_VTYPE(n) != PN_TSOURCE) return 0;
  if (PN_PART(n) == AST_MSG && PN_IS_STR(PN_S(n, 0))) {
    if (PN_S(n, 1) == PN_NIL || PN_STR_PTR(PN_S(n, 0))[0] == '@') { int t = p5_native_type(PN_STR_PTR(PN_S(n, 0))); return t == 'i' || t == 'u' ? 2 : 0; }
    return !strcmp(PN_STR_PTR(PN_S(n, 0)), "p5iwrap") || !strcmp(PN_STR_PTR(PN_S(n, 0)), "p5imod") ? 2 : 0;
  }
  if (PN_PART(n) == AST_VALUE) return PN_IS_INT(PN_S(n, 0)) ? 1 : 0;
  return 0;
}
static PN p5_nat_wrap(Potion *P, const char *fn, PN a, PN b) {
  long lineno = PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE ? PN_SRC(a)->loc.lineno : 0;
  PN line = lineno ? PN_SRC(a)->line : PN_NIL, l = b == PN_NONE ? PN_TUP(a) : PN_PUSH(PN_TUP(a), b);
  return CS1(EXPR, PN_TUP(CS2(MSG, potion_str(P, fn), CS1(LIST, l))));
}
static long p5_shaped(const char *nm) { /* the size of a shaped array, else -1 */
  int i;
  static char b[64];
  if (!strncmp(nm + 1, "REPL::", 6) && strlen(nm) < 60) { b[0] = nm[0]; strcpy(b + 1, nm + 7); nm = b; } /* in an eval STRING: the site's lexical */
  for (i = p5_shp_n - 1; i >= 0; i--) if (!strcmp(p5_shp_names[i], nm)) return p5_shp_size[i];
  return -1;
}
static const char *p5_shp_plain(const char *nm) {
  static char b[64];
  const char *q = !strncmp(nm + 1, "REPL::", 6) ? nm + 7 : nm + 1;
  const char *e = strchr(q, '\002');
  if (!e) return q;
  snprintf(b, sizeof b, "%.*s", (int)(e - q), q);
  return b;
}
static void p5_shape_check(Potion *P, PN n) { /* cperl's compile time errors of shaped arrays */
  char eb[160];
  PN st, a, m;
  long sz;
  eb[0] = 0;
  if (PN_PART(n) == AST_MSG && PN_IS_STR(PN_S(n, 0)) && PN_STR_PTR(PN_S(n, 0))[0] == '@' && PN_IS_PTR(PN_S(n, 1)) &&
      PN_VTYPE(PN_S(n, 1)) == PN_TSOURCE && PN_PART(PN_S(n, 1)) == AST_LIST && (sz = p5_shaped(PN_STR_PTR(PN_S(n, 0)))) >= 0) {
    PN l = PN_S(PN_S(n, 1), 0), ix;
    if (PN_IS_TUPLE(l) && PN_TUPLE_LEN(l) == 1) {
      ix = p5_nat_peel(PN_TUPLE_AT(l, 0));
      if (PN_IS_PTR(ix) && PN_VTYPE(ix) == PN_TSOURCE && PN_PART(ix) == AST_VALUE && PN_IS_INT(PN_S(ix, 0))) {
        long k = PN_INT(PN_S(ix, 0));
        if (k >= sz || k <= -sz) snprintf(eb, sizeof eb, "Array index out of bounds @%s[%ld]", p5_shp_plain(PN_STR_PTR(PN_S(n, 0))), k);
      }
    }
  }
  st = PN_PART(n) == AST_EXPR ? PN_S(n, 0) : PN_NIL;
  if (!eb[0] && PN_IS_TUPLE(st) && PN_TUPLE_LEN(st) >= 2) {
    a = p5_nat_peel(PN_TUPLE_AT(st, 0)); m = PN_TUPLE_AT(st, 1);
    { int g; /* EXPR(BLOCK(viv, @a)): a vivifying push in an eval STRING, the array is the block's last item */
      for (g = 0; g < 4 && PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && (PN_PART(a) == AST_EXPR || PN_PART(a) == AST_BLOCK) &&
                  PN_IS_TUPLE(PN_S(a, 0)) && PN_TUPLE_LEN(PN_S(a, 0)) >= 1; g++)
        a = PN_TUPLE_AT(PN_S(a, 0), PN_TUPLE_LEN(PN_S(a, 0)) - 1); }
    if (PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_MSG && PN_S(a, 1) == PN_NIL && PN_IS_STR(PN_S(a, 0)) &&
        (sz = p5_shaped(PN_STR_PTR(PN_S(a, 0)))) >= 0 && PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0))) {
      const char *mn = PN_STR_PTR(PN_S(m, 0)), *op = !strcmp(mn, "p5pushall") || !strcmp(mn, "push") ? "push"
        : !strcmp(mn, "p5unshiftall") || !strcmp(mn, "unshift") ? "unshift" : !strcmp(mn, "pop") ? "pop" : !strcmp(mn, "shift") ? "shift" : NULL;
      if (op) snprintf(eb, sizeof eb, "Invalid modification of shaped array: %s @%s", op, p5_shp_plain(PN_STR_PTR(PN_S(a, 0))));
      else if ((!strcmp(mn, "p5splice") || !strcmp(mn, "splice")) && PN_S(m, 1) == PN_NIL) {
        snprintf(eb, sizeof eb, "Invalid modification of shaped array: splice @%s", p5_shp_plain(PN_STR_PTR(PN_S(a, 0))));
      }
      else if (!strcmp(mn, "p5splice") || !strcmp(mn, "splice")) { /* only a constant replacement of as many elements as it removes */
        PN l = PN_S(m, 1) != PN_NIL ? PN_S(PN_S(m, 1), 0) : PN_NIL, off, len;
        long nl = PN_IS_TUPLE(l) ? (long)PN_TUPLE_LEN(l) : 0, ins = 0, o, c;
        int bad = 1;
        if (nl >= 1) {
          off = p5_nat_peel(PN_TUPLE_AT(l, 0)); len = nl >= 2 ? p5_nat_peel(PN_TUPLE_AT(l, 1)) : PN_NIL;
          if (nl >= 3) { PN it = p5_nat_peel(PN_TUPLE_AT(l, 2));
            ins = PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_LIST && PN_IS_TUPLE(PN_S(it, 0)) ? (long)PN_TUPLE_LEN(PN_S(it, 0))
                : PN_IS_PTR(it) && PN_VTYPE(it) == PN_TSOURCE && PN_PART(it) == AST_VALUE && PN_S(it, 0) == PN_NIL ? 0 : 1; } /* (padded with undef) */
          if (PN_IS_PTR(off) && PN_VTYPE(off) == PN_TSOURCE && PN_PART(off) == AST_VALUE && PN_IS_INT(PN_S(off, 0))) {
            o = PN_INT(PN_S(off, 0)); if (o < 0) o += sz;
            if (len == PN_NIL || (PN_IS_PTR(len) && PN_VTYPE(len) == PN_TSOURCE && PN_PART(len) == AST_VALUE && PN_S(len, 0) == PN_NIL)) c = sz - o;
            else if (PN_IS_PTR(len) && PN_VTYPE(len) == PN_TSOURCE && PN_PART(len) == AST_VALUE && PN_IS_INT(PN_S(len, 0))) c = PN_INT(PN_S(len, 0));
            else c = -1;
            if (c >= 0 && c == ins) bad = 0; /* a variable length stays bad: routed to p5splice_shape below */
          } else if (PN_IS_PTR(off) && PN_VTYPE(off) == PN_TSOURCE && !(PN_PART(off) == AST_VALUE && PN_S(off, 0) == PN_NIL)) bad = 0; /* a variable offset */
        }
        if (bad) {
          PN l = PN_S(m, 1) != PN_NIL ? PN_S(PN_S(m, 1), 0) : PN_NIL, off, len;
          long nl = PN_IS_TUPLE(l) ? (long)PN_TUPLE_LEN(l) : 0;
          off = nl >= 1 ? p5_nat_peel(PN_TUPLE_AT(l, 0)) : PN_NIL;
          len = nl >= 2 ? p5_nat_peel(PN_TUPLE_AT(l, 1)) : PN_NIL;
          if (nl == 0 || (PN_IS_PTR(off) && PN_VTYPE(off) == PN_TSOURCE && PN_PART(off) == AST_VALUE && PN_S(off, 0) == PN_NIL)) { snprintf(eb, sizeof eb, "Invalid modification of shaped array: splice @%s", p5_shp_plain(PN_STR_PTR(PN_S(a, 0)))); return; }
          if (PN_IS_PTR(off) && PN_VTYPE(off) == PN_TSOURCE && PN_PART(off) == AST_VALUE && PN_IS_INT(PN_S(off, 0)) && PN_INT(PN_S(off, 0)) >= 0 &&
              nl >= 2 && PN_IS_PTR(len) && PN_VTYPE(len) == PN_TSOURCE && !(PN_PART(len) == AST_VALUE && (PN_IS_INT(PN_S(len, 0)) || PN_S(len, 0) == PN_NIL)))
            PN_SRC(m)->a[0] = PN_SRC(PN_STR("p5splice_shape")); /* checked at run time */
          else snprintf(eb, sizeof eb, "Invalid modification of shaped array: splice @%s", p5_shp_plain(PN_STR_PTR(PN_S(a, 0))));
        }
      }
    }
  }
  if (eb[0]) potion_syntax_error(P, PN_SRC(n), "%s", eb);
}
static PN p5_native_walk(Potion *P, PN n) {
  long i;
  if (!PN_IS_PTR(n) || (!p5_nat_n && !p5_shp_n)) return n;
  if (p5_shp_n && PN_VTYPE(n) == PN_TSOURCE) p5_shape_check(P, n);
  if (PN_IS_TUPLE(n)) {
    for (i = 0; i < (long)PN_TUPLE_LEN(n); i++) {
      PN o = PN_TUPLE_AT(n, i), r = p5_native_walk(P, o);
      if (r != o) { PN_TUPLE_AT(n, i) = r; PN_TOUCH(n); }
    }
    return n;
  }
  if (PN_VTYPE(n) != PN_TSOURCE) return n;
  if (p5_nat_call(n, "p5iwrap") || p5_nat_call(n, "p5imod") || p5_nat_call(n, "p5nafill") || p5_nat_call(n, "p5nalist") || p5_nat_call(n, "p5nint") || p5_nat_call(n, "p5nuint") ||
      p5_nat_call(n, "p5nnum") || p5_nat_call(n, "p5nstr")) return n; /* done by an inner statement */
  for (i = 0; i < P5_KIDS(n); i++) {
    PN o = PN_S(n, i), r = p5_native_walk(P, o);
    if (r != o) { PN_SRC(n)->a[i] = PN_SRC(r); PN_TOUCH(n); }
  }
  if (PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 2) { /* length($s) of a native str: "" for undef */
    PN a = p5_nat_peel(PN_TUPLE_AT(PN_S(n, 0), 0)), m = PN_TUPLE_AT(PN_S(n, 0), 1);
    if (PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_MSG && PN_S(a, 1) == PN_NIL && PN_IS_STR(PN_S(a, 0)) &&
        PN_STR_PTR(PN_S(a, 0))[0] == '$' && p5_native_type(PN_STR_PTR(PN_S(a, 0))) == 's' &&
        PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "length")) {
      PN_TUPLE_AT(PN_S(n, 0), 0) = p5_nat_wrap(P, "p5nstr", a, PN_NONE); PN_TOUCH(PN_S(n, 0));
      return n;
    }
  }
  if (PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) == 2) { /* @a[..] = LIST: (idx).p5sliceset(@a, LIST) */
    PN m = PN_TUPLE_AT(PN_S(n, 0), 1), args, c;
    if (PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && !strcmp(PN_STR_PTR(PN_S(m, 0)), "p5sliceset")
        && PN_IS_PTR(PN_S(m, 1)) && PN_IS_TUPLE(PN_S(PN_S(m, 1), 0)) && PN_TUPLE_LEN(PN_S(PN_S(m, 1), 0)) == 2) {
      int t;
      args = PN_S(PN_S(m, 1), 0);
      c = p5_nat_peel(PN_TUPLE_AT(args, 0));
      t = PN_IS_PTR(c) && PN_VTYPE(c) == PN_TSOURCE && PN_PART(c) == AST_MSG && PN_S(c, 1) == PN_NIL && PN_IS_STR(PN_S(c, 0)) &&
          PN_STR_PTR(PN_S(c, 0))[0] == '@' ? p5_native_type(PN_STR_PTR(PN_S(c, 0))) : 0;
      if (t && !p5_nat_call(PN_TUPLE_AT(args, 1), "p5nalist")) {
        char kb[2] = { (char)t, 0 };
        PN_TUPLE_AT(args, 1) = p5_nat_wrap(P, "p5nalist", PN_TUPLE_AT(args, 1), p5_str_value(P, potion_str(P, kb))); PN_TOUCH(args);
        return n;
      }
    }
  }
  if (PN_PART(n) == AST_EXPR && PN_IS_TUPLE(PN_S(n, 0)) && PN_TUPLE_LEN(PN_S(n, 0)) >= 2) { /* @a.p5pushall(LIST)[.length] .. */
    PN a = PN_TUPLE_AT(PN_S(n, 0), 0), m = PN_TUPLE_AT(PN_S(n, 0), 1);
    int t = PN_IS_PTR(a) && PN_VTYPE(a) == PN_TSOURCE && PN_PART(a) == AST_MSG && PN_S(a, 1) == PN_NIL && PN_IS_STR(PN_S(a, 0))
            && PN_STR_PTR(PN_S(a, 0))[0] == '@' ? p5_native_type(PN_STR_PTR(PN_S(a, 0))) : 0;
    if (t && PN_IS_PTR(m) && PN_VTYPE(m) == PN_TSOURCE && PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m, 0)) && PN_S(m, 1) != PN_NIL) {
      const char *mn = PN_STR_PTR(PN_S(m, 0));
      PN args = PN_S(PN_S(m, 1), 0);
      if (!strcmp(mn, "p5setlast")) { /* $#a = N: the new elements are zeros */
        char kb[2] = { (char)t, 0 };
        long lineno = PN_SRC(m)->loc.lineno;
        PN line = PN_SRC(m)->line;
        PN l = PN_PUSH(PN_PUSH(PN_TUP(CS1(EXPR, PN_TUP(n))), CS2(MSG, PN_S(a, 0), PN_NIL)), p5_str_value(P, potion_str(P, kb)));
        return CS1(EXPR, PN_TUP(CS2(MSG, PN_STR("p5nafill"), CS1(LIST, l))));
      }
      long ai = !strcmp(mn, "p5pushall") || !strcmp(mn, "p5unshiftall") || !strcmp(mn, "push") || !strcmp(mn, "unshift") ? 0
              : !strcmp(mn, "p5splice") ? 2 : -1;
      if (ai >= 0 && PN_IS_TUPLE(args) && (long)PN_TUPLE_LEN(args) > ai && !p5_nat_call(PN_TUPLE_AT(args, ai), "p5nalist")) {
        char kb[2] = { (char)t, 0 }; /* the items from ai on: one converted list */
        long q, lineno = PN_SRC(m)->loc.lineno;
        PN line = PN_SRC(m)->line, rest = PN_TUP0(), na = PN_TUP0();
        for (q = ai; q < (long)PN_TUPLE_LEN(args); q++) rest = PN_PUSH(rest, PN_TUPLE_AT(args, q));
        for (q = 0; q < ai; q++) na = PN_PUSH(na, PN_TUPLE_AT(args, q));
        na = PN_PUSH(na, p5_nat_wrap(P, "p5nalist", PN_TUPLE_LEN(rest) == 1 ? PN_TUPLE_AT(rest, 0) : p5_flatten_multi(P, lineno, line, CS1(LIST, rest)),
                                     p5_str_value(P, potion_str(P, kb))));
        PN_SRC(PN_S(m, 1))->a[0] = PN_SRC(na); PN_TOUCH(PN_S(m, 1));
      }
    }
    return n;
  }
  if (PN_PART(n) == AST_ASSIGN) {
    PN lhs = p5_nat_peel(PN_S(n, 0));
    if (PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_MSG && PN_IS_STR(PN_S(lhs, 0))
        && PN_STR_PTR(PN_S(lhs, 0))[0] == '@' && p5_native_type(PN_STR_PTR(PN_S(lhs, 0))) && !p5_nat_call(PN_S(n, 1), "p5nshape")) {
      int t = p5_native_type(PN_STR_PTR(PN_S(lhs, 0)));
      char kb[2] = { (char)t, 0 };
      PN kv = p5_str_value(P, potion_str(P, kb));
      if (PN_S(lhs, 1) == PN_NIL) { /* @a = LIST: converted (a bare my int @a; keeps its empty list) */
        PN rv = p5_nat_peel(PN_S(n, 1));
        if (!(PN_IS_PTR(rv) && PN_VTYPE(rv) == PN_TSOURCE && PN_PART(rv) == AST_VALUE && PN_S(rv, 0) == PN_NIL)) {
          PN r = p5_nat_wrap(P, "p5nalist", PN_S(n, 1), kv);
          PN_SRC(n)->a[1] = PN_SRC(r); PN_TOUCH(n);
        }
        return n;
      } else { /* $a[i] = v: the value converted, the gap filled with zeros: p5nafill(ASSIGN, @a, kind) */
        PN r = p5_nat_wrap(P, t == 'i' ? "p5nint" : t == 'u' ? "p5nuint" : "p5nnum", PN_S(n, 1), PN_NONE), l;
        long lineno = PN_SRC(n)->loc.lineno;
        PN line = PN_SRC(n)->line;
        PN_SRC(n)->a[1] = PN_SRC(r); PN_TOUCH(n);
        l = PN_PUSH(PN_PUSH(PN_TUP(CS1(EXPR, PN_TUP(n))), CS2(MSG, PN_S(lhs, 0), PN_NIL)), kv); /* (a bare ASSIGN argument is a named one) */
        return CS1(EXPR, PN_TUP(CS2(MSG, PN_STR("p5nafill"), CS1(LIST, l))));
      }
    }
    if (PN_IS_PTR(lhs) && PN_VTYPE(lhs) == PN_TSOURCE && PN_PART(lhs) == AST_MSG && PN_S(lhs, 1) == PN_NIL && PN_IS_STR(PN_S(lhs, 0))
        && PN_STR_PTR(PN_S(lhs, 0))[0] == '$') {
      int t = p5_native_type(PN_STR_PTR(PN_S(lhs, 0)));
      if (p5_nat_call(PN_S(n, 1), "p5iwrap")) t = 0; /* my T $x; (p5iwrap(undef): stays undef) */
      if (t) {
        PN r = p5_nat_wrap(P, t == 'i' ? "p5nint" : t == 'u' ? "p5nuint" : t == 'n' ? "p5nnum" : "p5nstr", PN_S(n, 1), PN_NONE);
        PN_SRC(n)->a[1] = PN_SRC(r); PN_TOUCH(n);
      }
    }
    return n;
  }
  if (PN_PART(n) == AST_PLUS || PN_PART(n) == AST_MINUS || PN_PART(n) == AST_TIMES) {
    int a = p5_nat_int(PN_S(n, 0)), b = p5_nat_int(PN_S(n, 1));
    if (a && b && (a == 2 || b == 2)) return p5_nat_wrap(P, "p5iwrap", n, PN_NONE);
  }
  if (PN_PART(n) == AST_REM) {
    int a = p5_nat_int(PN_S(n, 0)), b = p5_nat_int(PN_S(n, 1));
    if (a && b && (a == 2 || b == 2)) return p5_nat_wrap(P, "p5imod", PN_S(n, 0), PN_S(n, 1));
  }
  return n;
}

static int p5_synfail(Potion *P, int line, const char *msg, const char *file, int eof) {
  if (p5_soft_parse && p5_soft_parse == p5_parse_depth) { p5_soft_failed = 1; return 1; } /* a module of use/require: p5_use_module drops it */
  return potion_send(P->lobby, potion_str(P, "p5synfail"), potion_str(P, msg), PN_NUM(line),
                     potion_str(P, file ? file : "-"), PN_NUM(eof)) == PN_TRUE;
}

/* the rest of a failed parse has a match `/` (after = ( , ! ~ or at its start) without a closing one: perl's lexer error */
static int p5_unterminated_rx(const char *s, long n) {
  long i;
  char prev = 0;
  for (i = 0; i < n && s[i]; i++) {
    if (s[i] == '/' && (prev == 0 || strchr("=(,!~", prev))) return memchr(s + i + 1, '/', (size_t)(n - i - 1)) == NULL;
    if (s[i] == '#' ) { while (i < n && s[i] && s[i] != '\n') i++; continue; }
    if (!isspace((unsigned char)s[i])) prev = s[i];
  }
  return 0;
}
%}

perl5 = vivstart -- repl-mark s:statements end-of-file
   { if (p5_repl) s = p5_local_blockend(P, G->lineno, P->line, s); s = p5_data_stmts(P, s);
     if (p5_valparse && !p5_repl && PN_IS_TUPLE(s) && PN_TUPLE_LEN(s) > 0) /* eval "(7)" / do FILE: a list value in scalar context is its last element */
       s = PN_S(p5_listret_last(P, G->lineno, P->line, potion_source(P, AST_BLOCK, s, PN_NIL, PN_NIL, G->lineno, P->line)), 0); p5_top_args(P, s); $$ = P->source = PN_AST(CODE, p5_viv_prologue(P, p5_end_append(P, p5_predeclare(P, s))));
     s = (PN)(G->buf+G->pos);
     if (yyleng && G->pos < G->limit) YY_ERROR("** Syntax error"); /* (yyleng is the last capture: `[]` alone left one) */
     else if (G->pos < G->limit && *(char*)s) YY_ERROR(p5_unterminated_rx((const char *)s, G->limit - G->pos) ? "Search pattern not terminated"
                                                         : "** Internal parser error: Couldn't parse all statements") /* an empty input (s/x//e) never fills buf */ }

# AST BLOCK captures lexicals
# Note that if/else blocks (mblock) do not capture lexicals
# block = '{' s:lineseq '}' { $$ = PN_AST(BLOCK, s) }

stmt-line = '' { $$ = PN_NUM(G->lineno) }
statements =
    l1:stmt-line s1:stmt    { s1 = p5_decl_mark(P, s1); $$ = s1 = p5_attr_flush(P, p5_native_walk(P, PN_IS_TUPLE(s1) ? p5_alias_stmts(P, PN_INT(l1), s1) : p5_with_loc(P, G->filename, PN_INT(l1), p5_alias_stmt(P, PN_INT(l1), p5_voidctx(P, s1))))) }
        (sep? l2:stmt-line s2:stmt { PN w; s2 = p5_decl_mark(P, s2); w = p5_attr_flush(P, p5_native_walk(P, PN_IS_TUPLE(s2) ? p5_alias_stmts(P, PN_INT(l2), s2) : p5_with_loc(P, G->filename, PN_INT(l2), p5_alias_stmt(P, PN_INT(l2), p5_voidctx(P, s2))))); PN_SIZE wi; for (wi = 0; wi < PN_TUPLE_LEN(w); wi++) s1 = PN_PUSH(s1, PN_TUPLE_AT(w, wi)); $$ = s1 } )* sep?
    | ''              { $$ = PN_NIL }
begin-mark = '' { p5_begin_start(); }
vivstart = '' { p5_viv_begin(P, G->filename); }

# __END__ / __DATA__: the rest of the file is the handle DATA
dataend = "CORE::"? ("__END__" | "__DATA__") !utfw [ \t]* '\r'? '\n'? < .* >
    { if (!p5_data_text) { p5_data_text = PN_NIL; potion_gc_root(P, &p5_data_text); }
      p5_data_text = PN_STRN(yytext, yyleng); $$ = PN_TUP0() }
stmt = dataend
    | ("my" !utfw - | "our" !utfw - | "state" !utfw -)? "extern" !utfw - "sub" !utfw - n:qid - es:extsig - ea:extattrs sep?   # cperl: extern sub NAME (Type $a, ..) :RET [:symbol("s")];
        { $$ = p5_extern_def(P, n, es, ea) }
    | v:method - '=' !('=' | '~' | '>') - e:eqs - sep?   # $o->x = v: the lvalue accessor $o->x(v)
        { PN lvr = p5_lvmeth_ok(P, v) ? p5_meth_lvalue(P, G->lineno, P->line, v, e) : PN_NIL;
          $$ = lvr != PN_NIL ? lvr : PN_AST2(ASSIGN, PN_AST(EXPR, v), e) }
    | STATE '$' n:gid - d:declattrs assign e:eqs - sep?
        { $$ = p5_state_decl(P, G->lineno, P->line, "$", n, p5_unparen(P, e)) }
    | STATE '$' n:gid - "++" - sep?   # state $x++: the p5inc magic, the value is the old one
        { PN decl = p5_state_decl(P, G->lineno, P->line, "$", n, PN_NIL);
          PN gv = PN_AST(MSG, p5_vn(P, "$", n));
          PN incr = PN_OP(AST_INC, gv, PN_NUM(1));
          $$ = PN_AST(EXPR, PN_TUP(PN_AST(BLOCK, PN_PUSH(PN_TUP(decl), incr)))) }
    | STATE '(' - '$' n:gid - ')' - "//=" - e:eqs - sep?   # state ($t) //= 3: undef until the first run sets it
        { PN decl = p5_state_decl(P, G->lineno, P->line, "$", n, PN_NIL);
          PN gv = PN_AST(MSG, p5_vn(P, "$", n));
          $$ = PN_AST(EXPR, PN_TUP(PN_AST(BLOCK, PN_PUSH(PN_TUP(decl), PN_AST2(ASSIGN, gv, p5_defor(P, G->lineno, P->line, PN_AST(MSG, p5_vn(P, "$", n)), e)))))) }
    | STATE '$' n:gid - d:declattrs sep?
        { $$ = p5_state_decl(P, G->lineno, P->line, "$", n, PN_NIL) }
    | STATE '@' n:gid - d:declattrs sep?
        { $$ = p5_state_decl(P, G->lineno, P->line, "@", n, PN_NIL) }
    | STATE '%' n:gid - d:declattrs sep?
        { $$ = p5_state_decl(P, G->lineno, P->line, "%", n, PN_NIL) }
    | pkgdecl
    | BEGIN begin-mark b:block  { if (p5_begin_end() || (p5_bg_deferred && p5_bg_unknown_call(P, b))) { p5_bg_deferred = 1; $$ = b; }
                                  else if (p5_bg_own_tie(P, b)) $$ = b;
                                  else { $$ = p5_begin_run(P, p5_end_line(G), P->line, b); } }
    | END b:block               { p5_end_add(P, b); $$ = PN_TUP0(); }
    | "CHECK" !utfw - b:block   { p5_check_add(P, b); $$ = PN_TUP0(); }
    | "INIT" !utfw - b:block    { p5_init_add(P, b); $$ = PN_TUP0(); }
    | lb:label s:stmt         { $$ = p5_label_stmt(P, G->lineno, P->line, lb, s) }
    | lb:label &(semi | '}') sep? { $$ = p5_label_stmt(P, G->lineno, P->line, lb, PN_TUP(PN_AST(LIST, PN_NIL))) }   # a label on an empty statement: `FOO: ;` / `_: }` (attrs.t); its value is the empty list
    | semi - sep? { $$ = PN_TUP0() }   # a bare ';' is an empty statement (perl allows it; re/pat.t)
    | "require" !utfw - < ( 'v' [0-9]+ ('.' [0-9_]+)* | [0-9]+ ('.' [0-9_]+)* ) > !utfw - &(semi | '}' | !.) sep?   # require 5.006 / v5.10 / 5.10.1
        { int dots = 0, di; for (di = 0; di < yyleng; di++) if (yytext[di] == '.') dots++;
          $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5requirever"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, PN_STRN(yytext, yyleng))),
                 PN_AST(VALUE, PN_NUM(yytext[0] == 'v' || dots > 1))))))) }
    | "CORE::"? "require" !utfw - ( ['] < [^']* > ['] | ["] < [^"$@]* > ["] ) - sep?   # "file$x.pm" interpolates: the run-time require call
        { $$ = p5_require(P, G->lineno, P->line, yytext, yyleng) }
    | "require" !utfw - "q" "q"? '(' < [^)]* > ')' - sep?
        { $$ = p5_require(P, G->lineno, P->line, yytext, yyleng) }
    | "CORE::"? "require" !utfw - m:modname - sep?  { $$ = p5_use_module(P, G->lineno, P->line, m, "", 0, 0) }   # Foo/Bar.pm from @INC, else it dies at run time
    | "CORE::require" !utfw - !['"] e:eqs - sep?   # CORE::require($file) inside a *CORE::GLOBAL::require override: the builtin
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5corerequire"), PN_AST(LIST, PN_TUP(e))))) }
    | SUB n:id - semi -       { $$ = PN_TUP0() }   # forward declaration
    | "..." - &(semi | '}' | !.)  sep?  # the yada yada statement: dies when run
        { $$ = PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("die"), PN_AST(LIST, PN_TUP(p5_str_value(P, PN_STR("Unimplemented")))))))) }
    | subdecl
    | ("my" | "state" | "our") !utfw - &SUB { p5_lexsub_next = 1; } s:subrout { $$ = s }   # a lexical sub: defined where it is
    | subrout
    | macrodecl
    | cclassdecl
    | classdecl
    | MULTI ("sub" !utfw -)? n:qid - list-start (!list-end .)* list-end - &(semi | !.)   # multi NAME (SIG); a declaration without a body
        { char mb[160]; snprintf(mb, sizeof mb, "Missing body for multi sub %s", PN_STR_PTR(n)); /* (a copy: GC strings move) */
          potion_syntax_error(P, PN_SRC(PN_AST(MSG, n)), "%s", mb); $$ = PN_NIL; }
    | MULTI ("sub" !utfw -)? n:qid { p5_set_cursub(n); p5_subnest_in(); } - l:p5-siglist b:lbblock   # multi [sub] NAME (SIG) BODY
        { $$ = p5_multi_def(P, G->lineno, P->line, n, l, b) }
    # use sql { STMTS }: run the SQL statements here (sqlite3; parameters :x / $x are the variables)
    | USE "sql" !utfw - b:syntax-block --
        { $$ = PN_AST2(MSG, PN_STR("__sqlrun"), PN_AST(VALUE, b)) }
    | USE "p6" - b:syntax-block --
        { $$ = PN_AST2(MSG, PN_p6, b) }
    | USE "v6" !utfw - b:syntax-block --
        { $$ = PN_AST2(MSG, PN_p6, b) }
    # use integer / no integer: a global flag read by the p5 number methods
    | USE "bytes" !utfw - &(semi | '}' | !.) sep?   { $$ = p5_hint_pragma(P, G->lineno, P->line, 8, 1) }
    | NO "bytes" !utfw - &(semi | '}' | !.) sep?   { $$ = p5_hint_pragma(P, G->lineno, P->line, 8, 0) }
    | USE "integer" !utfw - sep?   { $$ = p5_hint_pragma(P, G->lineno, P->line, 1, 1) }
    | NO "integer" !utfw - sep?    { $$ = p5_hint_pragma(P, G->lineno, P->line, 1, 0) }
    | USE "overload" !utfw - '(' - l:listexprs - ')' - sep?   # use overload (qw("" str 0+ num))
        { $$ = p5_use_overload(P, G->lineno, P->line, l) }
    | USE "overload" !utfw - l:listexprs - sep?
        { $$ = p5_use_overload(P, G->lineno, P->line, l) }
    | USE "attributes" !utfw - l:listexprs - sep?   # use attributes PKG, REF, ATTRS: applied in place (perl: at compile time)
        { char at[300]; snprintf(at, sizeof at, "%s line %ld", p5_cur_filename ? p5_cur_filename : "-", (long)G->lineno);
          $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5attrimport"), PN_AST(LIST, PN_PUSH(PN_TUP(PN_AST(VALUE, potion_str(P, at))),
                 PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(LIST, l)), PN_AST(MSG, PN_STR("clone"))))))))) }
    | USE "mro" !utfw - l:listexprs - sep?
        { $$ = p5_use_mro(P, G->lineno, P->line, l) }
    | USE ("parent" | "base") !utfw - l:listexprs - sep?
        { $$ = p5_use_parent(P, G->lineno, P->line, l) }
    # use lib LIST: directories for @INC, at parse time
    | USE "lib" !utfw - < (!semi utf8)* > sep?  { $$ = p5_use_lib(P, yytext, yyleng) }
    # 'use Foo::Bar LIST;': Foo/Bar.pm from @INC and its import, else a no-op (use threads: dies)
    # before the bare-`use` no-op below: the first matching alternative wins
    # use 5.006 / use v5.10 / use 5.010_001: the version check of require VERSION, at parse time
    | USE < ( 'v' [0-9]+ ('.' [0-9_]+)* | [0-9]+ ('.' [0-9_]+)* ) > !utfw - &(semi | '}' | !.) sep?
        { int dots = 0, di; for (di = 0; di < yyleng; di++) if (yytext[di] == '.') dots++;
          $$ = p5_begin_run(P, G->lineno, P->line, PN_AST(BLOCK, PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5requirever"),
                 PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, PN_STRN(yytext, yyleng))), PN_AST(VALUE, PN_NUM(yytext[0] == 'v' || dots > 1)))))))))) }
    | NO < ( 'v' [0-9]+ ('.' [0-9_]+)* | [0-9]+ ('.' [0-9_]+)* ) > !utfw - &(semi | '}' | !.) sep?   # no 6.0: dies on this perl or a later one
        { int dots = 0, di; for (di = 0; di < yyleng; di++) if (yytext[di] == '.') dots++;
          $$ = p5_begin_run(P, G->lineno, P->line, PN_AST(BLOCK, PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5noversion"),
                 PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, PN_STRN(yytext, yyleng))), PN_AST(VALUE, PN_NUM(yytext[0] == 'v' || dots > 1)))))))))) }
    | USE m:modname - < (!semi utf8)* > sep?  { $$ = p5_use_module(P, G->lineno, P->line, m, yytext, yyleng, 1) }
    | NO m:modname - (!semi utf8)* sep?   { $$ = p5_no_module(P, G->lineno, P->line, m) }
    | u:use &(- (semi | !.)) sep?  { $$ = PN_TUP0() }
    # 'use warnings { ... }' / 'no warnings { ... }': scoped pragma, the block runs
    | (USE|NO) modname - b:block   { $$ = b }
    | i:ifstmt                { $$ = PN_AST(EXPR, i) }
    | "do" !utfw - b:block WHILE e:ifnexpr sep?
      { $$ = p5_do_while(P, G->lineno, P->line, b, e) }
    | "do" !utfw - b:block UNTIL e:ifnexpr sep?
      { $$ = p5_do_while(P, G->lineno, P->line, b, PN_AST(NOT, PN_AST(EXPR, PN_TUPIF(e)))) }
    # our $x / @a / %h: a pure compile-time declaration (a plain lobby global), no runtime read
    | OUR { p5_in_our = 1; } l:listvar &(- (semi | '}' | !.)) sep?
        { p5_in_our = 0; $$ = p5_our_decl(P, l) }
    | OUR { p5_in_our = 1; } l:hashvar &(- (semi | '}' | !.)) sep?
        { p5_in_our = 0; $$ = p5_our_decl(P, l) }
    | OUR { p5_in_our = 1; } l:scalar &(- (semi | '}' | !.)) sep?   # our $x;  (in a sub: the global, see p5_our_decl)
        { p5_in_our = 0; $$ = p5_our_decl(P, l) }
    | OUR { p5_in_our = 1; } l:list &(- (semi | '}' | !.)) sep?   # our ($x, @a): each one declared
        { p5_in_our = 0; $$ = p5_our_list(P, l) }
    | OUR { p5_in_our = 1; } s:stmt                 { p5_in_our = 0; $$ = s }
    | LOCAL ssn:stashslice stk:stashkey - &(semi | '}' | !.) sep?   # local @Pkg::{NAMES};: the globs are gone until the block end
        { $$ = p5_stash_slice(P, G->lineno, P->line, ssn, stk, PN_NIL, 1) }
    | LOCAL '%' gid '::' - &(semi | '}' | !.) sep?   # local %Pkg::: the package is not hidden (the block sees its symbols)
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NIL))) }
    | LOCAL stn:stashname stk:stashkey - &(semi | '}' | !.) sep?    # local $Pkg::{name};
        { $$ = p5_stash_set(P, G->lineno, P->line, stn, stk, PN_NIL, 1, 0) }
    | LOCAL ssn:stashslice stk:stashkey assign r:listrhs - sep?   # local @Pkg::{qw(a b)} = (sub {..}, sub {..})
        { $$ = p5_stash_slice(P, G->lineno, P->line, ssn, stk, r, 1) }
    | "delete" !utfw - LOCAL ssn:stashslice stk:stashkey - &(semi | '}' | !.) sep?   # delete local @Pkg::{NAMES}: as local @Pkg::{NAMES}
        { $$ = p5_stash_slice(P, G->lineno, P->line, ssn, stk, PN_NIL, 1) }
    # local @a / %h [= LIST]: the statement is the normal list assignment, the saved name is its target
    | LOCAL &[@%] lv:global - assign LOCAL l2:list assign r:listrhs - sep?   # local @a = local (@b) = LIST
        { PN lw = PN_AST(LIST, PN_TUP(lv)); p5_local_note_list(P, lw); p5_local_note_list(P, l2);
          { PN in = p5_aasign(P, G->lineno, P->line, l2, r);
            PN out = p5_aasign(P, G->lineno, P->line, lw, l2);
            $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(in), out)); } }
    | LOCAL &[@%] lv:global - assign LOCAL l2:list assign e:eqs - sep?   # local @a = local (@b) = qw(..)
        { PN lw = PN_AST(LIST, PN_TUP(lv)); p5_local_note_list(P, lw); p5_local_note_list(P, l2);
          { PN in = p5_aasign(P, G->lineno, P->line, l2, PN_AST(LIST, PN_TUP(p5_listctx(P, e))));
            PN out = p5_aasign(P, G->lineno, P->line, lw, l2);
            $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(in), out)); } }
    | LOCAL &[@%] lv:hashvar - &(semi | '}' | !.) sep?
        { $$ = p5_local_agg(P, G->lineno, P->line, "%", lv) }
    | LOCAL &[@%] lv:listvar - &(semi | '}' | !.) sep?
        { $$ = p5_local_agg(P, G->lineno, P->line, "@", lv) }
    | LOCAL &[@%] s:stmt
        { p5_local_note_target(P, s); $$ = s }
    | LOCAL stn:stashname stk:stashkey assign &(SUB | '\\' '&') e:eqs - sep?   # local $Pkg::{name} = sub {..}: restored at the block end
        { $$ = p5_stash_set(P, G->lineno, P->line, stn, stk, e, 1, 1) }
    | LOCAL stn:stashname stk:stashkey assign e:eqs - sep?
        { $$ = p5_stash_set(P, G->lineno, P->line, stn, stk, e, 1, 0) }
      | LOCAL '(' - '*' n:qid - ')' - assign e:eqs - sep?          # local(*F) = @_;
        { $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_str_value(P, p5_qname(P, n)), PN_STR(""),
                 PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5firstel"), PN_AST(LIST, PN_TUP(p5_unparen(P, e))))))))) }   # the list's first element
    | LOCAL !('(' - '*') l:list - &(semi | '}' | !.) sep?   # local($a, @b); the variables are saved and undef (local(*F) is a glob)
        { p5_local_note_list(P, l); $$ = p5_aasign(P, G->lineno, P->line, l, PN_AST(LIST, PN_TUP0())) }
    | LOCAL l:list assign r:listrhs - sep?
        { p5_local_note_list(P, l); $$ = p5_aasign(P, G->lineno, P->line, l, r) }
    | LOCAL l:list assign LOCAL { p5_local_note_list(P, l); } l2:list assign r:listrhs - sep?   # local (@a) = local (@b) = LIST: the inner assignment first, both localizations saved before it
        { p5_local_note_list(P, l2);
          PN in = p5_aasign(P, G->lineno, P->line, l2, r);
          PN out = p5_aasign(P, G->lineno, P->line, l, l2);
          $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(in), out)) }
    | LOCAL l:list assign LOCAL { p5_local_note_list(P, l); } l2:list assign e:eqs - sep?
        { p5_local_note_list(P, l2);
          PN in = p5_aasign(P, G->lineno, P->line, l2, PN_AST(LIST, PN_TUP(p5_listctx(P, e))));
          PN out = p5_aasign(P, G->lineno, P->line, l, l2);
          $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(in), out)) }
    | LOCAL l:list assign e:eqs - sep?
        { p5_local_note_list(P, l); $$ = p5_aasign(P, G->lineno, P->line, l, PN_AST(LIST, PN_TUP(p5_listctx(P, e)))) }
    | LOCAL l:scalar assign e:eqs - IF c:ifnexpr sep?
        { p5_local_note_of(P, l); $$ = PN_OP(AST_AND, c, PN_AST2(ASSIGN, l, p5_each_scalar(P, G->lineno, P->line, p5_unparen(P, e)))) }
    | LOCAL l:scalar assign e:eqs - UNLESS c:ifnexpr sep?
        { p5_local_note_of(P, l); $$ = PN_OP(AST_AND, PN_AST(NOT, c), PN_AST2(ASSIGN, l, p5_each_scalar(P, G->lineno, P->line, p5_unparen(P, e)))) }
    | LOCAL l:scalar assign e:eqs - sep?
        { p5_local_note_of(P, l); $$ = PN_AST2(ASSIGN, l, p5_each_scalar(P, G->lineno, P->line, p5_unparen(P, e))) }
    | LOCAL '$' [1-9] [0-9]* !utfw - &(semi | '}' | !.) sep?   # local $1: the match variables are read from the last match
        { $$ = PN_AST(VALUE, PN_NIL) }
    | LOCAL l:scalar - sep?
        { p5_local_note_of(P, l); $$ = PN_AST2(ASSIGN, l, PN_AST(VALUE, PN_NIL)) }
    | LOCAL '*' < [@!/\\,;._] > - &(semi | '}' | !.) sep?   # local *@ / local *_: the scalar slot of a punctuation glob ($@) is saved and undef
        { PN punct_v = PN_AST(MSG, PN_STRCAT("$", yytext)); p5_local_note_of(P, punct_v); $$ = PN_AST2(ASSIGN, punct_v, PN_AST(VALUE, PN_NIL)) }
    | LOCAL '*' n:qid - &(semi | '}' | !.) sep?   # local *NAME;: the sub of the glob is saved, gone in the block and back at its end
        { p5_local_glob(P, n);
          $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5globundef"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, p5_qname(P, n))),
                 p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))))))) }
    # local $h{k} = v / local $a[i] = v: the element is saved and restored at the end of the
    # block (a key that did not exist is deleted again)
    | LOCAL l:hashel assign e:sets - sep?
        { p5_local_note(P, l); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, p5_unparen(P, e))) }
    | LOCAL l:listel assign e:sets - sep?
        { p5_local_note(P, l); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, p5_unparen(P, e))) }
    | LOCAL l:localelem - o:localop e:sets - sep?   # local $h{k} .= $x / ||= / += ..: localize the element (undef), then the assignment
        { $$ = p5_local_opassign(P, G->lineno, P->line, l, (int)PN_INT(o), p5_unparen(P, e)) }
    | LOCAL l:hashel - sep?
        { p5_local_note(P, l); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, PN_AST(VALUE, PN_NIL))) }
    | LOCAL l:listel - sep?
        { p5_local_note(P, l); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, PN_AST(VALUE, PN_NIL))) }
    # loop ... continue BLOCK: the block runs at the loop test (next jumps there)
    | "while" !utfw - list-start - r:readline - list-end b:block - "continue" !utfw - cb:block sep?
        { $$ = p5_while_rl_cont(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_")), r, b, cb) }
    | "while" !utfw - list-start - MY? v:scalar - assign - r:readline - list-end b:block - "continue" !utfw - cb:block sep?
        { $$ = p5_while_rl_cont(P, G->lineno, P->line, v, r, b, cb) }
    | "while" !utfw - c:list - b:block - "continue" !utfw - cb:block sep?
        { $$ = p5_while_cont(P, G->lineno, P->line, c, b, cb, 0) }
    | UNTIL c:list b:block - "continue" !utfw - cb:block sep?
        { $$ = p5_while_cont(P, G->lineno, P->line, c, b, cb, 1) }
    | (FOR | FOREACH) i:lexglobalf l:list b:block - "continue" !utfw - cb:block sep?
        { p5_formy_pop(); p5_for_cont_set(P, cb); $$ = p5_forlist(P, G->lineno, P->line, i, l, b) }
    | (FOR | FOREACH) l:list b:block - "continue" !utfw - cb:block sep?
        { p5_for_cont_set(P, cb); $$ = p5_forlist(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_")), l, b) }
    | "given" !utfw - local-mark l:list { memset(p5_lex_pend, 0, (size_t)p5_lex_n); } b:block sep?     # given (EXPR) BLOCK: a once-loop with $_ = EXPR (break/next leave it); a `my` in EXPR ends with it
      { $$ = PN_AST(BLOCK, p5_local_blockend(P, G->lineno, P->line, PN_TUP(p5_forlist(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_")), l, b)))) }
    | "when" !utfw - local-mark l:list { memset(p5_lex_pend, 0, (size_t)p5_lex_n); } b:block sep?      # when (EXPR) BLOCK: if ($_ ~~ EXPR) { BLOCK; next }; a `my` in EXPR is its own
      { $$ = PN_AST(BLOCK, p5_local_blockend(P, G->lineno, P->line, p5_when(P, G->lineno, P->line, l, b))) }
    | "default" !utfw - b:block sep?
      { $$ = p5_when(P, G->lineno, P->line, PN_NIL, b) }
    | cforstmt
    | (FOR | FOREACH) l:list b:block     # for (LIST) {...}: the loop variable is $_
      { $$ = p5_forlist(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_")), l, b) }
    | forlist
    | "while" !utfw - list-start - r:readline - list-end b:block sep?
        { $$ = p5_while_rl(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_")), r, b) }
    | "while" !utfw - list-start - c:mylassign - list-end b:block sep?
        { $$ = p5_special_stmt(P, G->lineno, PN_AST(MSG, PN_STR("while")), PN_AST(LIST, PN_TUP(c)), b) }
    | "while" !utfw - list-start - l:list assign e:eqs - list-end b:block sep?     # while (($k, $v) = each %h)
        { $$ = p5_special_stmt(P, G->lineno, PN_AST(MSG, PN_STR("while")),
                  PN_AST(LIST, PN_TUP(p5_while_assign_cond(P, G->lineno, P->line, l, e))), b) }
    | "while" !utfw - list-start - MY? v:scalar - assign - r:readline - list-end b:block sep?
        { $$ = p5_while_rl(P, G->lineno, P->line, v, r, b) }
    # 'while (...) {...}' is a complete statement: without this, a following
    # 'if (...)' on the next line was taken as its statement modifier.
    | m:special l:list b:block sep?
        { $$ = p5_special_stmt(P, G->lineno, m, p5_special_cond(P, G->lineno, P->line, m, l), b) }
    | UNTIL l:list b:block sep?      # until (COND) BLOCK: while (!COND) BLOCK
        { PN mm = PN_AST(MSG, PN_while);
          $$ = p5_special_stmt(P, G->lineno, mm, p5_until_cond(P, G->lineno, P->line, p5_special_cond(P, G->lineno, P->line, mm, l)), b) }
    | a:returnstmt IF e:ifnexpr sep?
      { $$ = PN_OP(AST_AND, e, a) }
    | a:returnstmt UNLESS e:ifnexpr sep?
      { $$ = PN_OP(AST_AND, PN_AST(NOT, e), a) }
    | returnstmt sep?
    | a:assigndecl WHILE e:ifnexpr sep?
      { $$ = p5_while_mod(P, G->lineno, P->line, e, a) }
    | a:assigndecl UNTIL e:ifnexpr sep?
      { $$ = p5_while_mod(P, G->lineno, P->line, PN_AST(NOT, PN_AST(EXPR, PN_TUPIF(e))), a) }
    | a:assigndecl (FOR | FOREACH) l:formod-list sep?
      { $$ = p5_forlist(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_")), l,
                        PN_AST(BLOCK, PN_TUP(a))) }
    | a:assigndecl IF e:ifnexpr sep?
      { $$ = PN_OP(AST_AND, e, a) }
    | a:assigndecl UNLESS e:ifnexpr sep?
      { $$ = PN_OP(AST_AND, PN_AST(NOT, e), a) }
    | a:assigndecl - ',' - b:sets WHILE e:ifnexpr sep?   # $a=1, $b=2 while COND
      { PN body = PN_AST(EXPR, PN_PUSH(PN_TUP(a), b));
        $$ = p5_while_mod(P, G->lineno, P->line, e, body) }
    | a:assigndecl - ',' - b:sets sep?    # $x = 1, "\n"; the comma operator after an assignment
      { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(a), b)) }
    | a:assigndecl - &(wordor | wordand) ( or (x:assigndecl | x:sets) { a = PN_OP(AST_OR, a, p5_unparen(P, x)) }
                               | and (x:assigndecl | x:sets) { a = PN_OP(AST_AND, a, p5_unparen(P, x)) } )+ sep? { $$ = a }   # $r = f() or $ok = 0;
    | assigndecl sep?
    | &{ p5_lb_bare_block_guard(G) } ( b:blockbody &{ p5_lb_unzero() } | &{ p5_lb_unzero_fail() } ) ( - "continue" !utfw - cb:block sep? { $$ = p5_bare_cont(P, G->lineno, P->line, b, cb) }
              | '' { $$ = p5_bare_block(P, G->lineno, P->line, b) } )
    | a:sets WHILE e:ifnexpr sep?
      { $$ = p5_while_mod(P, G->lineno, P->line, e, a) }
    # push (@a, $x), push (@b, 1) while COND: a comma statement with a modifier
    | a:sets comma - b:sets (comma - b2:sets { b = PN_PUSH(PN_IS_TUPLE(b) ? b : PN_TUP(b), b2) })*
      WHILE e:ifnexpr sep?
      { PN body = PN_AST(EXPR, PN_PUSH(PN_TUP(a), PN_IS_TUPLE(b) ? b : PN_TUP(b)));
        $$ = p5_while_mod(P, G->lineno, P->line, e, body) }
    # fail(""), last unless COND: the same with `if` / `unless`
    | a:sets comma - b:sets (comma - b2:sets { b = PN_PUSH(PN_IS_TUPLE(b) ? b : PN_TUP(b), b2) })*
      ( IF e:ifnexpr sep?
        { $$ = p5_comma_if(P, G->lineno, P->line, a, b, e, 0) }
      | UNLESS e:ifnexpr sep?
        { $$ = p5_comma_if(P, G->lineno, P->line, a, b, e, 1) } )
    | a:sets UNTIL e:ifnexpr sep?
      { $$ = p5_while_mod(P, G->lineno, P->line, PN_AST(NOT, PN_AST(EXPR, PN_TUPIF(e))), a) }
    | a:sets (FOR | FOREACH) l:formod-list sep?
      { $$ = p5_forlist(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_")), l,
                        PN_AST(BLOCK, PN_TUP(a))) }
    | a:sets IF e:ifnexpr sep?
      { $$ = PN_OP(AST_AND, e, a) }
    | a:sets UNLESS e:ifnexpr sep?   # STMT unless COND: COND || STMT, the value of a false-returning sub is COND (perl)
      { $$ = PN_OP(AST_OR, e, a) }
    | &{ p5_lb_depth > 0 } k:sets { $$ = k = PN_TUP(k) } ( - (comma | fatcomma) - b:sets { $$ = k = PN_PUSH(k, b) } )+ sep? &(- '}')   # { $_ => 1 } of map/grep/sort: the list is the value
        { $$ = p5_comma_note2(P, PN_AST(EXPR, PN_TUP(p5_list_items(P, G->lineno, P->line, k))), k) }
    | k:sets { $$ = k = PN_TUP(k) } ( - comma - b:sets { $$ = k = PN_PUSH(k, b) } )+ &(- '}')   # a, b: the comma list as the last statement of a bare block (p5_lb_zero kept the depth at 0)
        { $$ = p5_comma_note2(P, PN_AST(EXPR, PN_TUP(p5_list_items(P, G->lineno, P->line, k))), k) }
    | s:sets - &lowlist "and" !utfw -- k:sets { $$ = k = PN_TUP(k) } ( - comma - b:sets { $$ = k = PN_PUSH(k, b) } )+ sep?   # X and f(1), return;
        { $$ = PN_OP(AST_AND, p5_unparen(P, s), PN_AST(EXPR, k)) }
    | s:sets - &lowlist "or" !utfw -- k:sets { $$ = k = PN_TUP(k) } ( - comma - b:sets { $$ = k = PN_PUSH(k, b) } )+ sep?
        { $$ = PN_OP(AST_OR, p5_unparen(P, s), PN_AST(EXPR, k)) }
    | k:sets { $$ = k = PN_TUP(k) } ( - comma - b:sets { $$ = k = PN_PUSH(k, b) } )+ sep { $$ = PN_AST(EXPR, k) }   # a, b;: the comma operator at statement level
    | k:sets { $$ = k = PN_TUP(k) } ( - comma - b:sets { $$ = k = PN_PUSH(k, b) } )+ { $$ = PN_AST(EXPR, k) }   # a, b when 0: the list ends at a bareword, the command is the next statement
    | x:rangeonly sep?     { $$ = x }   # 3 .. 5; a range as a (void) statement (x is already an EXPR; an extra wrap crashes asmb)
    | e:sets - comma - &('}' | !.) { $$ = e }   # `f(),` as the last statement of a block
    | e:sets sep { $$ = p5_want_void(P, G->lineno, P->line, e) }   # `f();`: void context (only when the source mentions wantarray)
    | s:sets
        ( &lowassign or x:assigndecl { s = PN_OP(AST_OR, p5_unparen(P, s), x) }
        | &lowassign and x:assigndecl { s = PN_OP(AST_AND, p5_unparen(P, s), x) }
        | or x:sets           { s = PN_OP(AST_OR, p5_unparen(P, s), p5_unparen(P, x)) }
        | and x:sets          { s = PN_OP(AST_AND, p5_unparen(P, s), p5_unparen(P, x)) })* sep?
                              { $$ = s }
    | s:sets sep?             { $$ = s }
    | l:list sep?             { $$ = PN_AST(EXPR, l) }

# Perl's hash-subscript/fat-comma auto-quote rule: a bareword
# identifier immediately followed by '=>' is a string literal, not a
# function call -- tried before the generic eqs/sets item so
# '(a=>1, b=>2)' stores string keys "a"/"b", matching how hashel's
# bareword-key lookup ($h{a}) already auto-quotes the same way.
fatkey = i:id &(- fatcomma) { $$ = PN_AST(VALUE, i) }
       | '-' < [A-Za-z_] [A-Za-z0-9_]* > &(- fatcomma) { $$ = PN_AST(VALUE, PN_STRCAT("-", yytext)) }   # -X => .., -foo => ..: the string "-foo"

# 'my $x = EXPR' as an expression (e.g. '(my $x = f()) > 1')
myassign = MY i:global d:declattrs assign e:eqs -  { $$ = p5_asg_stmt(P, G->lineno, P->line, i, e, p5_mk_my_asg) }
mylassign = MY l:list d:declattrs assign r:cond-rhs -  { $$ = p5_aasign_count(P, G->lineno, P->line, l, r) }
cond-rhs = r:listrhs &(- ')') &(!("or" | "and") !utfw) { $$ = r }
         | e:eqs             { $$ = PN_AST(LIST, PN_TUP(e)) }
listitem = fatkey | mylassign | m:myassign { $$ = PN_AST(EXPR, PN_TUP(m)) } | myopassign | listasg | hashasgitem | rangeset   # f(my $z = 2): an assignment, not a named argument
# join(":", %h = LIST): the hash is assigned in place, the value is its pairs in the order of the first key (p5hassign)
hashasgitem = &(hashvar - '=' ![=~>]) h:hashvar - assign e:rangeset
          { PN u = e;
            while (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_EXPR && PN_IS_TUPLE(PN_S(u, 0)) && PN_TUPLE_LEN(PN_S(u, 0)) == 1) u = PN_TUPLE_AT(PN_S(u, 0), 0);
            if (PN_IS_PTR(u) && PN_VTYPE(u) == PN_TSOURCE && PN_PART(u) == AST_LIST) e = p5_flatten_multi(P, G->lineno, P->line, u); /* (1..3), (@a, 1) */
            $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST2(MSG, PN_STR("p5hassign"), PN_AST(LIST, PN_TUP(p5_listctx(P, e)))))) }
# map EXPR, (%h, $x) = LIST: a list assignment as an item; its value is the target list after the assignment
listasg = countasg
        | &(balparen - '=' ![=~>]) l:list - assign r:listrhs -
          { PN f = p5_flatten_multi(P, G->lineno, P->line, l);   /* the trailing p5aref (identity) makes it a list item that callers spread */
            $$ = PN_AST(EXPR, PN_PUSH(PN_PUSH(PN_TUP(p5_aasign(P, G->lineno, P->line, l, r)), PN_AST(EXPR, PN_TUP(f != l ? f : p5_flatten1(P, l)))), PN_AST(MSG, PN_STR("p5aref")))) }
# (() = EXPR), COND ? () = EXPR : 0: the number of elements
countasg = '(' - ')' - assign e:rangeonly -
          { $$ = p5_aasign_count(P, G->lineno, P->line, PN_AST(LIST, PN_TUP0()), PN_AST(LIST, PN_TUP(e))) }
         | '(' - ')' - assign e:eqs -
          { $$ = p5_aasign_count(P, G->lineno, P->line, PN_AST(LIST, PN_TUP0()), PN_AST(LIST, PN_TUP(e))) }
callitem = fatkey | rangeset
# a..b in list context: p5range(a, b) returns the tuple of integers
dots = "..." { $$ = PN_NUM(3) } | ".." !'.' { $$ = PN_NUM(2) }
empty-tuple = '' { $$ = PN_TUP0() }   # an accumulator variable for a rule
range = a:eqs - d:dots - b:eqs
          { $$ = p5_range_note(P, PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5range"),
                    PN_AST(LIST, PN_PUSH(PN_TUP(p5_unparen(P, a)), p5_unparen(P, b)))))), d) }

# a..b or any other term: parsed once (trying `range` and then `sets` parsed the term twice, exponential in the nesting of anonymous subs)
rangeonly = a:sets - d:dots - b:eqs
          { $$ = p5_range_note(P, PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5range"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_unparen(P, a)), p5_unparen(P, b)))))), d) }
rangeset = a:sets ( - d:dots - b:eqs
          { a = p5_range_note(P, PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5range"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_unparen(P, a)), p5_unparen(P, b)))))), d) } )? { $$ = a }

listexprs = e1:listitem      { $$ = e1 = PN_IS_TUPLE(e1) ? e1 : PN_TUP(e1) }
        ( - (comma|fatcomma) ( - (comma|fatcomma) )* - !((IF | UNLESS | WHILE | UNTIL | FOR | FOREACH) !"=>") e2:listitem   { $$ = e1 = PN_PUSH(e1, e2) } )*   # (1,,2), ('a', => 'b'); f 1, if C: a statement modifier
        ( - comma - )*   # trailing commas (and the space after them: `ok f(), "x", || diag`; unicore/UCD.pl ends a list with `,\n,`)
# listexprs + named args: $x=1 (i.e. assignment)
callexprs = e1:callitem      { $$ = e1 = PN_IS_TUPLE(e1) ? e1 : PN_TUP(e1) }
        ( - (comma|fatcomma) - e2:callitem   { $$ = e1 = PN_PUSH(e1, e2) } )*
        ( - comma )?   # trailing comma

BEGIN   = "BEGIN" space+
PACKAGE = "package" !utfw !':' -   # also `package # hide from PAUSE\n  Tie::RefHash::Nestable;`
USE     = "use" space+
NO      = "no" space+
SUB     = "sub" (space+ | &'{' | &'(')   # sub() { 0 }: a prototype may follow without a space
MACRO   = "macro" space+
IF      = "if" !utfw -
UNLESS  = "unless" !utfw -
WHILE   = "while" !utfw -
UNTIL   = "until" !utfw -
ELSIF   = "elsif" !utfw -
ELSE    = "else" !utfw -
# `my const [TYPE] $x`: the const word is accepted, not enforced (my const str $s = "s" left $s empty: the words
# were calls my(const(str(..))))
MY      = "my" !utfw space* ("const" !utfw space+)? ( &'(' { p5_in_my = 2; } | '' { p5_in_my = 1; p5_my_fresh = 1; } )   # see p5_vn: the session variables of p2 -d
MYFOR   = "my" !utfw space* { p5_in_my = 3; }
LOCAL   = "local" !utfw space*
localkw = "local" !utfw - { $$ = PN_TRUE } | '' { $$ = PN_NIL }   # an optional local (the value tells; `x:rule?` would keep a stale slot)
STATE   = "state" !utfw space*
OUR     = "our" !utfw space*
END     = "END" !utfw -
FOR     = "for" !utfw -
FOREACH = "foreach" !utfw -
RETURN  = "return" !utfw -

p5-siglist = list-start { p5_sigtypes_begin(P); } args2* list-end { $$ = PN_AST(LIST, P->source); P->source = PN_NIL; p5_sigtypes_end(P, $$); }
#TODO: store name globally
# sub f ($$;@) {...}: a prototype is only sigils, so it is parsed and ignored
p5proto = '(' < [$@%&*;\\ \t_+\[\]]* > ')' - { $$ = PN_STRN(yytext, yyleng) }   # the prototype text: prototype(\&f)
        | '(' [^)$@%\n]* ')' - { $$ = PN_NIL }   # an illegal prototype (`sub (x)`): perl warns and ignores it; no sigils, so no signature
# sub attributes (:lvalue, :method, :Name(args)) are parsed and ignored
subattrs = &{ p5_attr_scan(G, 0) } < ( &{ G->pos < p5_attr_end } . )* > { $$ = p5_attr_list(P, yytext, yyleng) }
# declaration attributes (my/our/state): `my $x :attr(args) ...`, the optional trailing
# bare ':' is the empty list of `my $x : = 0;` / `my $x : ;` (a `:=` without the space is
# the defassign token, so it stays a parse error, like perl's "Use of := for an empty
# attribute list is not allowed"). The names are dropped: MODIFY_VARIABLE is not run.
declattrs = &{ p5_attr_scan(G, 1) } < ( &{ G->pos < p5_attr_end } . )* >
            { $$ = p5_attr_list(P, yytext, yyleng); p5_attr_decl(P, G, G->lineno, P->line, thunk->begin, $$) }
# a forward declaration: sub name; / sub name($$);
subdecl = SUB n:qid - l:p5-siglist a:subattrs (';' - | &'}' | !.)   # sub NAME(SIG) :native [:RET] :symbol("s");
          { $$ = p5_extern_subdecl(P, G->lineno, P->line, n, l, a) }
      | SUB n:qid - ( p5proto )? a:subattrs (';' - | &'}' | !.) { p5_attr_sub(P, G->lineno, P->line, n, a); $$ = PN_TUP0() }
subrout = SUB n:qid { p5_set_cursub(n); p5_subnest_in(); } - pr:p5proto a:subattrs b:lbblock
          { p5_attr_sub(P, G->lineno, P->line, n, a); p5_proto_record(P, n, pr); $$ = p5_subnest_out(P, G->lineno, P->line, p5_sub_def(P, G->lineno, P->line, n, p5_cf_proto(P, G->lineno, P->line, p5_sub_proto(P, G->lineno, P->line, p5_cursub_named(P, G->lineno, P->line, b)))), 1) }
        | SUB n:qid { p5_set_cursub(n); p5_subnest_in(); } - l:p5-siglist a:subattrs b:lbblock
          { p5_attr_sub(P, G->lineno, P->line, n, a); $$ = p5_subnest_out(P, G->lineno, P->line, p5_sub_def(P, G->lineno, P->line, n, p5_cf_proto(P, G->lineno, P->line, p5_sig_proto(P, G->lineno, P->line, l, p5_cursub_named(P, G->lineno, P->line, b)))), 1) }
        | SUB n:qid { p5_set_cursub(n); p5_subnest_in(); } - a:subattrs b:lbblock
          { p5_attr_sub(P, G->lineno, P->line, n, a); $$ = p5_subnest_out(P, G->lineno, P->line, p5_sub_def(P, G->lineno, P->line, n, p5_cf_proto(P, G->lineno, P->line, p5_sub_proto(P, G->lineno, P->line, p5_cursub_named(P, G->lineno, P->line, b)))), 1) }
        | n:specialsub { p5_set_cursub(n); p5_subnest_in(); } - b:lbblock   # DESTROY { .. } / AUTOLOAD { .. }: sub DESTROY { .. }
          { $$ = p5_subnest_out(P, G->lineno, P->line, p5_sub_def(P, G->lineno, P->line, n, p5_cf_proto(P, G->lineno, P->line, p5_sub_proto(P, G->lineno, P->line, p5_cursub_named(P, G->lineno, P->line, b)))), 1) }
specialsub = < ( "DESTROY" | "AUTOLOAD" ) > !utfw &(- '{') { $$ = PN_STRN(yytext, yyleng) }
# macro NAME [:infix|:prefix|:postfix|:circumfix|:postcircumfix] [(sig)] BLOCK; NAME may be a
# quoted operator. The optional parts have explicit empty alternatives (stale greg slots).
macroname = !keyword m:qid { $$ = m }
          | ['] < [^']+ > ['] { $$ = PN_STRN(yytext, yyleng) }
macroattr = ':' < ( "postcircumfix" | "circumfix" | "infix" | "prefix" | "postfix" ) > !utfw -
              { $$ = PN_STRN(yytext, yyleng) }
          | ''  { $$ = PN_NIL }
macrosig = l:p5-siglist - { $$ = l }
         | ''             { $$ = PN_NIL }
macrodecl = MACRO n:macroname - a:macroattr l:macrosig b:block sep?
        { $$ = p5_macro_def(P, G->lineno, P->line, n, a, l, b) }
# quasi BLOCK [:COMPILING]: the code of the block as a closure; `STATEMENTS` inside is an unquote
# splice, replaced by the macro expander with the code that the statements evaluate to.
quasi = "quasi" !utfw - (':' "COMPILING" !utfw -)? &{ p5_qd(1) } b:block &{ p5_qd(-1) }
        { $$ = p5_quasi(P, G->lineno, P->line, b) }
unquote = '`' s:statements '`' -
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST3(MSG, PN_STR("p5unquote"), PN_NIL, PN_AST(BLOCK, s)))) }
# `use sql { STMTS }` as a value: a closure that runs the statements, its value is the last one's
# (an iterator of the rows of a query, else the number of changed rows); see syn/syntax-sql.y
sqlblock = USE "sql" !utfw - b:syntax-block
        { $$ = PN_AST2(MSG, PN_STR("__sql"), PN_AST(VALUE, b)) }
# no optional 'l:p5-siglist?' here: when the siglist is absent greg leaves
# the previous anonsub's stale 'l' in the slot (segfault in sig_compile).
anonsub = SUB { p5_subnest_in(); } p5proto a:subattrs b:lbblock
        { $$ = p5_attr_anonsub(P, G->lineno, P->line, p5_subnest_out(P, G->lineno, P->line, p5_cursub_anon(P, G->lineno, P->line, p5_cf_proto_anon(P, G->lineno, P->line, p5_sub_proto(P, G->lineno, P->line, b))), 0), a) }
        | SUB { p5_subnest_in(); } l:p5-siglist b:lbblock
        { $$ = p5_subnest_out(P, G->lineno, P->line, p5_cursub_anon(P, G->lineno, P->line, p5_cf_proto_anon(P, G->lineno, P->line, p5_sig_proto(P, G->lineno, P->line, l, b))), 0) }
        | SUB { p5_subnest_in(); } a:subattrs b:lbblock
        { $$ = p5_attr_anonsub(P, G->lineno, P->line, p5_subnest_out(P, G->lineno, P->line, p5_cursub_anon(P, G->lineno, P->line, p5_cf_proto_anon(P, G->lineno, P->line, p5_sub_proto(P, G->lineno, P->line, b))), 0), a) }
# so far no difference in global or lex assignment
#subrout = SUB n:id - l:p5-siglist? a:subattrlist? b:block
#lexsubrout = MY - SUB n:subname p:proto? a:subattrlist? b:subbody
#        { $$ = PN_AST2(ASSIGN, n, PN_AST2(PROTO, p, b)) }
#subattrlist = ':' -? arg-name

# TODO: parse-time sideeffs: require + import, in the compiler its too late
use = (u:USE|u:NO) v:version
        { p2_eval(P, PN_AST(BLOCK, PN_TUP(PN_AST2(MSG, PN_use, PN_AST(LIST, PN_PUSH(PN_TUP(u), v)))))) }
    | u:USE n:id - "p2"          { PN_SET_SYNTAX(P, MODE_P2) }
    | u:NO n:id - "p2"           { } # p5 is MODE_P2: no p2 has nothing to turn off
    | (u:USE|u:NO) n:id
        { p2_eval(P, PN_AST(BLOCK, PN_TUP(PN_AST2(MSG, PN_use, PN_AST(LIST, PN_PUSH(PN_TUP(u), n)))))) }
    | (u:USE|u:NO) n:id fatcomma l:atom
        { p2_eval(P, PN_AST(BLOCK, PN_TUP(PN_AST2(MSG, PN_use, PN_AST(LIST, PN_PUSH(u,PN_PUSH(PN_PUSH(PN_TUP(u),n),l))))))) }

labelname = < [A-Z_] [A-Z0-9_]* > !utfw { $$ = PN_STRN(yytext, yyleng) }
# a lower case label (`line: while (..)`, `last line;`): not a statement modifier word
lcname = labelname | lclabel
lclabel = !(("if" | "unless" | "while" | "until" | "for" | "foreach" | "and" | "or" | "xor" | "x") !utfw) < [a-z_] [a-z0-9_]* > !utfw { $$ = PN_STRN(yytext, yyleng) }
# unicode label: any identifier (IDFIRST + utfw*) excluding keyword false-positives
utf8label = !(("if" | "unless" | "while" | "until" | "for" | "foreach" | "and" | "or" | "xor" | "x") !utfw) < IDFIRST utfw* > !utfw { $$ = PN_STRN(yytext, yyleng) }
label = n:lcname - ':' !':' - { $$ = n }
      | n:utf8label - ':' !':' - &(("while" | "until" | "for" | "foreach" | '{') ) { $$ = n }
      | n:utf8label - ':' !':' - &([a-zA-Z$@%&\\{;]) { $$ = n }   # label: any statement
# last/next map to potion's break/continue; last LABEL / next LABEL carry the label
# as an argument and leave the enclosing loop labeled LABEL (core/compile.c).
loopctl = "last" !utfw - n:utf8label -  { $$ = p5_loopctl_label(P, G->lineno, P->line, PN_break, n) }
        | "next" !utfw - n:utf8label -  { $$ = p5_loopctl_label(P, G->lineno, P->line, PN_continue, n) }
        | "redo" !utfw - n:utf8label -  { $$ = p5_loopctl_label(P, G->lineno, P->line, PN_redo, n) }
        | "last" !utfw -                { $$ = PN_AST(MSG, PN_break) }
        | "next" !utfw -                { $$ = PN_AST(MSG, PN_continue) }
        | "redo" !utfw -                { $$ = PN_AST(MSG, PN_redo) }
modname = < utfw+ ('::' utfw+)* > - { $$ = PN_STRN(yytext, yyleng) }
pkgname = < utfw+ ('::' utfw+)* > ('::' !utfw)? -  { $$ = PN_STRN(yytext, yyleng) }   # package Bear::; is package Bear here
# perl 5.38 class feature: class NAME [VERSION] [:isa(PARENT)] { ... } or `class NAME;`
# up to the next class/package. Items: field, method, ADJUST, any other statement.
CLASS  = "class" space+
FIELD  = "field" space+
METHOD = "method" space+
classhead = CLASS n:qid - (version -)? ':' - "isa" !utfw - '(' - p:qid - (version -)? ')' -
              { p5_class_begin(n, p); $$ = PN_PUSH(PN_TUP(n), p) }
          | CLASS n:qid -  (version -)?
              { p5_class_begin(n, PN_NIL); $$ = PN_PUSH(PN_TUP(n), PN_NIL) }
classdecl = h:classhead - '{' - ci:classitems - '}' -
              { $$ = p5_class_end(P, G->lineno, P->line, h, ci) }
          | h:classhead - semi -- ci:classstmtitems
              { $$ = p5_class_end(P, G->lineno, P->line, h, ci) }
classitems = i1:classitem { $$ = i1 = PN_TUP(i1) }
               ( -- i2:classitem { $$ = i1 = PN_PUSH(i1, i2) } )* --
           | -- { $$ = PN_NIL }
classstmtitems = !CLASS !PACKAGE i1:classitem { $$ = i1 = PN_TUP(i1) }
               ( -- !CLASS !PACKAGE i2:classitem { $$ = i1 = PN_PUSH(i1, i2) } )* --
           | -- { $$ = PN_NIL }
classitem = fielddecl
          | METHOD n:qid - l:p5-siglist b:block
              { $$ = PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(PN_NUM(2)), n), l), b) }
          | METHOD n:qid - b:block
              { $$ = PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(PN_NUM(2)), n), PN_NIL), b) }
          | METHOD n:qid - semi    # forward declaration
              { $$ = PN_PUSH(PN_TUP(PN_NUM(4)), PN_TUP0()) }
          | "ADJUST" !utfw - b:block   { $$ = PN_PUSH(PN_TUP(PN_NUM(3)), b) }
          | s:stmt                 { $$ = PN_PUSH(PN_TUP(PN_NUM(4)), s) }
fieldattr = ':' - "param" !utfw - '(' - n:id - ')' -  { $$ = PN_PUSH(PN_TUP(PN_STR("param")), n) }
          | ':' - "param" !utfw -                     { $$ = PN_PUSH(PN_TUP(PN_STR("param")), PN_NIL) }
          | ':' - "reader" !utfw - '(' - n:id - ')' - { $$ = PN_PUSH(PN_TUP(PN_STR("reader")), n) }
          | ':' - "reader" !utfw -                    { $$ = PN_PUSH(PN_TUP(PN_STR("reader")), PN_NIL) }
fieldattrs = a:fieldattr { $$ = a = PN_TUP(a) } ( a2:fieldattr { $$ = a = PN_PUSH(a, a2) } )*
           | '' { $$ = PN_NIL }
fielddef-s = "//=" - e:eqs -   { $$ = PN_PUSH(PN_TUP(PN_NUM(2)), p5_unparen(P, e)) }
           | "||=" - e:eqs -   { $$ = PN_PUSH(PN_TUP(PN_NUM(3)), p5_unparen(P, e)) }
           | assign e:eqs -    { $$ = PN_PUSH(PN_TUP(PN_NUM(1)), p5_unparen(P, e)) }
           | '' { $$ = PN_PUSH(PN_TUP(PN_NUM(0)), PN_NIL) }
fielddef-l = assign r:list -   { PN f = p5_flatten_multi(P, G->lineno, P->line, r);
                                 $$ = PN_PUSH(PN_TUP(PN_NUM(1)), f != r ? f : p5_flatten1(P, r)) }
           | '' { $$ = PN_PUSH(PN_TUP(PN_NUM(0)), PN_NIL) }
fielddef-h = assign r:list -   { $$ = PN_PUSH(PN_TUP(PN_NUM(1)),
                                   PN_AST(EXPR, PN_PUSH(PN_TUP(p5_flatten1(P, r)), PN_AST(MSG, PN_STR("table"))))) }
           | '' { $$ = PN_PUSH(PN_TUP(PN_NUM(0)), PN_NIL) }
fielddecl = FIELD v:plainscalar a:fieldattrs d:fielddef-s &(- (semi | '}' | !.)) sep?
              { $$ = p5_class_field_item(P, v, a, (int)PN_INT(PN_TUPLE_AT(d, 0)), PN_TUPLE_AT(d, 1)) }
          | FIELD v:listvar a:fieldattrs d:fielddef-l &(- (semi | '}' | !.)) sep?
              { $$ = p5_class_field_item(P, v, a, (int)PN_INT(PN_TUPLE_AT(d, 0)), PN_TUPLE_AT(d, 1)) }
          | FIELD v:hashvar a:fieldattrs d:fielddef-h &(- (semi | '}' | !.)) sep?
              { $$ = p5_class_field_item(P, v, a, (int)PN_INT(PN_TUPLE_AT(d, 0)), PN_TUPLE_AT(d, 1)) }
# cperl classes and roles (p5_cclass_end): without `use feature 'class'`, which is perl 5.38's syntax (classdecl)
ROLE   = "role" space+
HAS    = "has" !utfw -
MULTI  = "multi" !utfw -
extsig = '(' < (!')' .)* > ')' { $$ = PN_STRN(yytext, yyleng) }
extattrs = < (!(';' | '\n' | '}') .)* > { $$ = PN_STRN(yytext, yyleng) }
cclassdecl = &{ !p5_class538 } CLASS n:qid - h:cclassheads '{' { p5_cclass_begin(P, n, 0); } - ci:cclassitems - '}' -
               { $$ = p5_cclass_end(P, G->lineno, P->line, n, h, ci) }
           | ROLE n:qid - h:cclassheads '{' { p5_cclass_begin(P, n, 1); } - ci:cclassitems - '}' -
               { $$ = p5_cclass_end(P, G->lineno, P->line, n, h, ci) }
cclassheads = h1:cclasshd { $$ = h1 = PN_TUP(h1) } ( h2:cclasshd { $$ = h1 = PN_PUSH(h1, h2) } )*
            | '' { $$ = PN_TUP0() }
cclasshd = "is" !utfw - "repr" !utfw - '(' - ['"]? < IDFIRST utfw* > ['"]? - ')' - { $$ = PN_PUSH(PN_TUP(PN_STR("repr")), PN_STRN(yytext, yyleng)) }
         | "is" !utfw - p:qid - { $$ = PN_PUSH(PN_TUP(PN_STR("is")), p) }
         | "does" !utfw - p:qid - { $$ = PN_PUSH(PN_TUP(PN_STR("does")), p) }
         | ':' - "repr" !utfw - '(' - ['"]? < IDFIRST utfw* > ['"]? - ')' - { $$ = PN_PUSH(PN_TUP(PN_STR("repr")), PN_STRN(yytext, yyleng)) }
         | ':' - < IDFIRST utfw* > - { $$ = PN_PUSH(PN_TUP(PN_STR(":")), PN_STRN(yytext, yyleng)) }
cclassitems = i1:cclassitem { $$ = i1 = PN_TUP(i1) } ( -- i2:cclassitem { $$ = i1 = PN_PUSH(i1, i2) } )* --
            | -- { $$ = PN_NIL }
cclassitem = HAS t:cfieldtype - v:cfieldvar - d:cfielddef sep? { $$ = p5_cfield_item(P, v, t, d) }
           | HAS v:cfieldvar - d:cfielddef sep?                 { $$ = p5_cfield_item(P, v, PN_NIL, d) }
           | MULTI METHOD n:id { p5_set_cursub(n); p5_subnest_in(); } - l:p5-siglist a:subattrs { p5_cursub_comb(a); } b:lbblock
               { $$ = p5_cmethod_item(P, G->lineno, P->line, n, l, a, b, 1) }
           | METHOD n:id { p5_set_cursub(n); p5_subnest_in(); } - l:p5-siglist a:subattrs { p5_cursub_comb(a); } b:lbblock
               { $$ = p5_cmethod_item(P, G->lineno, P->line, n, l, a, b, 0) }
           | MULTI? METHOD n:id { p5_set_cursub(n); p5_subnest_in(); } - a:subattrs { p5_cursub_comb(a); } b:lbblock
               { $$ = p5_cmethod_item(P, G->lineno, P->line, n, PN_NIL, a, b, 0) }
           | s:stmt { $$ = PN_PUSH(PN_TUP(PN_NUM(4)), s) }
cfieldtype = !'$' !'@' !'%' < IDFIRST utfw* ('::' IDFIRST utfw*)* > !utfw { $$ = PN_STRN(yytext, yyleng) }
cfieldvar = < [$@%] IDFIRST utfw* > { $$ = PN_STRN(yytext, yyleng) }
cfielddef = assign < cfieldtext > - { $$ = PN_PUSH(PN_TUP(PN_NIL), PN_STRN(yytext, yyleng)) }   # the text of the default, for new
          | '' { $$ = PN_NIL }
cfieldtext = ( cfieldbal | !(semi | '}') . )+
cfieldbal = '(' ( cfieldbal | cfieldq | !')' . )* ')' | '[' ( cfieldbal | cfieldq | !']' . )* ']' | '{' ( cfieldbal | cfieldq | !'}' . )* '}' | cfieldq
cfieldq = '"' ( '\\' . | !'"' . )* '"' | "'" ( '\\' . | !"'" . )* "'"
# version? leaves a stale slot when it does not match (greg gotcha); pkgver pins it to PN_NIL
pkgver = &(!(';' | '{' | '}')) < (!(';' | '{' | '}' | [ \t\r\n]) .)+ > - { $$ = p5_pkg_vercheck(P, PN_STRN(yytext, yyleng)) }   # package NAME VERSION: a strict version (perl's errors)
       | '' { $$ = PN_NIL }
pkgdecl = PACKAGE n:pkgname v:pkgver sep
          { p5_set_pkg(n); PN tup = PN_TUP(PN_AST2(MSG, PN_STR("p5pkg"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, n))))); if (v != PN_NIL) tup = PN_PUSH(tup, p5_pkg_version(P, G->lineno, P->line, n, v)); $$ = PN_AST(EXPR, tup) }
        | PACKAGE n:pkgname v:pkgver { p5_pkg_save(); p5_set_pkg(n); } b:block
          { p5_pkg_restore(); $$ = p5_pkg_block(P, G->lineno, P->line, n, b, v) }

# unless (COND) {...} [else {...}]: an if on the negated condition
ifstmt = UNLESS e:ifexpr s1:block ELSE s2:block
           { $$ = PN_PUSH(PN_TUP(PN_AST3(MSG, PN_if,
                    PN_AST(LIST, PN_TUP(PN_AST(NOT, e))), s1)),
                  PN_AST3(MSG, PN_else, PN_NIL, s2)) }
       | UNLESS e:ifexpr s:block         { $$ = PN_TUP(PN_OP(AST_OR, e, s)) }   # its value is COND when that is true
       | IF e:ifexpr s:block !"els"   { $$ = PN_TUP(PN_OP(AST_AND, e, s)) }
       | IF e:ifexpr s1:block         { $$ = e = PN_AST3(MSG, PN_if, PN_AST(LIST, PN_TUP(e)), s1) }
         (ELSIF e1:ifexpr f:block     { $$ = e = PN_PUSH(PN_TUPIF(e), PN_AST3(MSG, PN_elsif, PN_AST(LIST, PN_TUP(e1)), f)) } )*
         (ELSE s2:block               { $$ = PN_PUSH(PN_TUPIF(e), PN_AST3(MSG, PN_else, PN_NIL, s2)) } )?
ifexpr = list-start e:ifexpr0 - list-end { $$ = p5_cond(P, G->lineno, P->line, e) }
ifexpr0 = mylassign | myassign
        | l:list assign e:eqs &(- list-end)   # if (($k, $v) = each %h): the number of the right side's elements (Tie/RefHash.pm)
          { $$ = p5_aasign_count(P, G->lineno, P->line, l, PN_AST(LIST, PN_TUP(p5_listctx(P, e)))) }
        | rangeset   # a..b in a condition: the flip-flop (p5_cond)
# '(COND)' ends the condition only at the end of the statement: '(a || b) == 0' is one expression
ifnexpr = ifexpr &(- (semi | '}' | !. | ("if" | "unless" | "for" | "foreach" | "while" | "until") !utfw))
        | a:rangeset &(- (semi | '}' | !. | ("if" | "unless" | "for" | "foreach" | "while" | "until") !utfw)) { $$ = p5_cond(P, G->lineno, P->line, a) }
        | e:eqs { $$ = p5_cond(P, G->lineno, P->line, e) }

# the empty alternatives return NIL explicitly: an optional 'x:rule?' leaves
# the previous match's stale value in greg's slot when it does not match
# 'STMT for LIST;' list part: a parenthesized list, a range, or one expression
formod-list = a:listasg { $$ = PN_AST(LIST, PN_TUP(a)) }   # $_++ foreach ($x, %h) = LIST
            | l:list { $$ = l }
            | x:range { $$ = PN_AST(LIST, PN_TUP(x)) }
            | v:hashvar assign r:list   # $_++ foreach %h = LIST: the pairs after the assignment (copies: no aliasing into %h)
              { PN fm = p5_flatten_multi(P, G->lineno, P->line, r);
                PN asg = PN_AST2(ASSIGN, v, PN_AST(EXPR, PN_PUSH(PN_TUP(fm != r ? fm : p5_flatten1(P, r)), PN_AST(MSG, PN_STR("table")))));
                $$ = PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_PUSH(PN_PUSH(PN_TUP(PN_AST(EXPR, PN_TUP(asg))), p5_hash_pairs(P, v)), PN_AST(MSG, PN_STR("p5aref")))))) }
            | x1:eqs { $$ = x1 = PN_TUP(x1) } ( - comma - x2:eqs { $$ = x1 = PN_PUSH(x1, x2) } )+ { $$ = PN_AST(LIST, x1) }
            | x:eqs { $$ = PN_AST(LIST, PN_TUP(x)) }
cfor-init = assigndecl | sets | '' { $$ = PN_NIL }
cfor-cond = MY? l:list assign r:listrhs &(- semi) { $$ = p5_aasign_count(P, G->lineno, P->line, l, r) }
          | MY? l:list assign e:eqs &(- semi) { $$ = p5_aasign_count(P, G->lineno, P->line, l, PN_AST(LIST, PN_TUP(p5_listctx(P, e)))) }   # for (;($k, $v) = each %h;)
          | s:sets &(- semi) { $$ = s }
          | eqs | '' { $$ = PN_NIL }
cfor-step = sets | '' { $$ = PN_NIL }
cforstmt = (FOR | FOREACH) list-start - i:cfor-init - semi - c:cfor-cond - semi - s:cfor-step - list-end b:block
            { $$ = p5_cfor(P, G->lineno, P->line, i, c == PN_NIL ? PN_NIL : p5_cond(P, G->lineno, P->line, c), s, b) }   # the test is in scalar context, like while's (p5_while_cont): `for (; $k = each @a ;)` scalarizes the each
forlist = (FOR | FOREACH) i:lexglobalf l:list b:block
            { p5_formy_pop(); $$ = p5_forlist(P, G->lineno, P->line, i, l, b) }

returnstmt = RETURN !(("if" | "unless" | "for" | "foreach" | "while" | "until") !utfw) e:listexprs -
               { PN m = PN_AST(MSG, PN_return);
                 PN arg = p5_return_items(P, G->lineno, P->line, e);
                 if (PN_IS_TUPLE(arg) && PN_TUPLE_LEN(arg) == 1) {
                   arg = p5_unparen(P, PN_TUPLE_AT(arg, 0));
                   PN_SRC(m)->a[1] = PN_SRC(PN_AST(LIST, PN_TUP(arg)));
                 } else {
                   PN_SRC(m)->a[1] = PN_SRC(PN_AST(LIST, arg));
                 }
                 PN_TOUCH(m);
                 $$ = PN_AST(EXPR, PN_TUP(m)) }
           | "goto" !utfw - !'&' n:lcname - &(semi | '}' | !. | IF | UNLESS)   # goto LABEL: a jump to the labeled statement of the same sub (core/compile.c)
               { $$ = PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STRCAT("__goto_", PN_STR_PTR(n))))) }
           | "goto" !utfw - '&' !("next::" | "maybe::next::") i:qid - &(semi | '}' | !. | IF | UNLESS)   # goto &sub / &Pkg::sub: the sub is called with the current @_ and its value returned
               { PN m = PN_AST(MSG, PN_return), call = PN_PUSH(PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5subcode"),   /* the sub NAME of the package (a message would call it) */
                       PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))), p5_str_value(P, i))))))),
                     PN_AST2(MSG, PN_STR("p5callv"), PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("@_"))))))));
                 PN_SRC(m)->a[1] = PN_SRC(PN_AST(LIST, PN_TUP(PN_AST(EXPR, call)))); PN_TOUCH(m);
                 $$ = PN_AST(EXPR, PN_TUP(m)) }
           | "goto" !utfw - '&' s:plainscalar - &(semi | '}' | !. | IF | UNLESS)
               { PN m = PN_AST(MSG, PN_return), call = PN_PUSH(PN_TUP(p5_pkg[0] ? PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5subcode"),   /* goto &$name in a package: its sub */
                       PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, p5_pkg))), s))))) : s),
                     PN_AST2(MSG, PN_STR("p5callv"), PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("@_"))))))));
                 PN_SRC(m)->a[1] = PN_SRC(PN_AST(LIST, PN_TUP(PN_AST(EXPR, call)))); PN_TOUCH(m);
                 $$ = PN_AST(EXPR, PN_TUP(m)) }
           | RETURN -   # return;: the empty list (undef in scalar context)
               { PN m = PN_AST(MSG, PN_return);
                 PN_SRC(m)->a[1] = PN_SRC(PN_AST(LIST, PN_TUP(p5_listret_wrap(P, G->lineno, P->line, PN_AST(LIST, PN_NIL), 1)))); PN_TOUCH(m);
                 $$ = PN_AST(EXPR, PN_TUP(m)) }

assigndecl = a:assigndecl0 { $$ = p5_tie_aggr(P, G->lineno, P->line, p5_aref_assign(P, G->lineno, P->line, a)) }
assigndecl0 =
        # 'my @a;' / 'my %h;' start out as an empty array / hash, not undef
        # shaped arrays: my [Type] @a[N] has N elements (undef, 0 for int/Int/num/Num, "" for str/Str); my @a[] = LIST
        MY t:name - l:listvar '[' - c:shapen - ']' - declattrs &(- (semi | '}' | !.))
          { p5_native_decl(P, t, l); $$ = p5_shape_decl(P, G->lineno, P->line, l, c, t) }
      | MY l:listvar '[' - c:shapen - ']' - declattrs &(- (semi | '}' | !.))
          { p5_native_decl(P, PN_NIL, l); $$ = p5_shape_decl(P, G->lineno, P->line, l, c, PN_NIL) }
      | MY t:name - l:listvar '[' - ']' - declattrs - assign e:sets -
          { p5_native_decl(P, t, l); p5_lex_my = 1; $$ = p5_asg_stmt(P, G->lineno, P->line, l, p5_shape_rhs(P, G->lineno, P->line, e), p5_mk_scalar_asg) }
      | MY l:listvar '[' - ']' - declattrs - assign e:sets -   # my @a[] = LIST: the size of the list
          { p5_lex_my = 1; $$ = p5_asg_stmt(P, G->lineno, P->line, l, p5_shape_rhs(P, G->lineno, P->line, e), p5_mk_scalar_asg) }
      | MY t:name - l:listvar d:declattrs &(- (semi | '}' | !.))   # my int @a; (a native array), my Class @a;
          { p5_native_decl(P, t, l); $$ = p5_top_decl(P, l) ? PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NIL))) : PN_AST2(ASSIGN, l, PN_AST(LIST, PN_NIL)) }
      | MY l:listvar d:declattrs &(- (semi | '}' | !.))
          { $$ = p5_top_decl(P, l) ? PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NIL))) : PN_AST2(ASSIGN, l, PN_AST(LIST, PN_NIL)) }
      | MY l:hashvar d:declattrs &(- (semi | '}' | !.))
          { if (p5_top_decl(P, l)) $$ = PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NIL))); else $$ = PN_AST2(ASSIGN, l, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(LIST, PN_NIL)),
                                                         PN_AST(MSG, PN_STR("table"))))) }
      | MY l:scalar d:declattrs &(- (semi | '}' | !.))   # my $x :attr; a real variable (undef), so that closures and eval blocks capture it
          { $$ = PN_AST2(ASSIGN, l, PN_AST(VALUE, PN_NIL)) }
      | MY t:name - l:scalar d:declattrs &(- (semi | '}' | !.))   # my Class $x :attr; (Class's MODIFY_SCALAR_ATTRIBUTES); my int $x;
          { p5_native_decl(P, t, l); /* my int $x; is undef: p5iwrap(undef) keeps the conversion away */
            $$ = PN_AST2(ASSIGN, l, p5_native_type_of(P, l) ? p5_nat_wrap(P, "p5iwrap", PN_AST(VALUE, PN_NIL), PN_NONE) : PN_AST(VALUE, PN_NIL)) }
      | myopassign
      | MY l:list d:declattrs &(- (semi | '}' | !.))   # my ($a, @b) :attr; the arrays and hashes start out empty
          { PN s1 = PN_TUP0(); if (PN_IS_TUPLE(PN_S(l,0))) PN_TUPLE_EACH(PN_S(l,0), i, v, {   /* my (): no items */
              PN m = v;
              const char *nm;
              if (PN_PART(m) == AST_EXPR && PN_IS_TUPLE(PN_S(m,0)) && PN_TUPLE_LEN(PN_S(m,0)) == 1)
                m = PN_TUPLE_AT(PN_S(m,0), 0);
              nm = PN_PART(m) == AST_MSG && PN_IS_STR(PN_S(m,0)) ? PN_STR_PTR(PN_S(m,0)) : "";
              PN init = nm[0] == '@' ? PN_AST(LIST, PN_NIL)
                      : nm[0] == '%' ? PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(LIST, PN_NIL)), PN_AST(MSG, PN_STR("table"))))
                      : PN_AST(VALUE, PN_NIL);
              s1 = PN_PUSH(s1, PN_AST2(ASSIGN, v, init));
            }); $$ = PN_AST(EXPR, PN_TUPLE_LEN(s1) ? s1 : PN_TUP(PN_AST(VALUE, PN_NIL))) }
      | MY? l:listvar assign x:rangeonly -    # my @a = 1..3
          { $$ = PN_AST2(ASSIGN, l, x) }
      | p:slicepair assign x:rangeonly -    # @h{'a'..'z'} = 'A'..'Z'
          { $$ = p5_slice_op(P, G->lineno, P->line, PN_TUPLE_AT(p, 0), PN_TUPLE_AT(p, 1), x) }
      | MY? l:hashvar assign x:rangeonly -    # my %h = 1..4
          { $$ = p5_hash_store(P, G->lineno, P->line, l, PN_AST(EXPR, PN_PUSH(PN_TUP(x), PN_AST(MSG, PN_STR("p5table"))))) }
      | MY? l:scalar d:declattrs assign x:rangeonly -    # my $r = /a/ .. /b/: the flip-flop
          { $$ = PN_AST2(ASSIGN, l, p5_scalar_range(P, G->lineno, P->line, l, x)) }
      | MY? l:listvar assign r:list !(- '[') rep c:eqs   # my @a = (LIST) x N
          { $$ = PN_AST2(ASSIGN, l, PN_AST(EXPR, PN_PUSH(PN_TUP(p5_listlit_array(P, r)),
                   PN_AST2(MSG, PN_STR("p5lrepeat"), PN_AST(LIST, PN_TUP(c)))))) }
      | MY? l:listvar assign '(' - l2:listvar assign r2:list - ')' -   # @x = (@y = LIST): the assignment's value is @y
          { PN f = p5_flatten_multi(P, G->lineno, P->line, r2);
            PN inner = PN_AST2(ASSIGN, l2, f != r2 ? f : p5_flatten1(P, r2));
            $$ = PN_AST2(ASSIGN, l, PN_AST(EXPR, PN_PUSH(PN_TUP(inner), PN_AST(MSG, PN_STR("clone"))))) }
      | MY? l:listvar assign '(' - l2:listvar assign e2:eqs - ')' -   # @x = (@y = split(...))
          { $$ = PN_AST2(ASSIGN, l, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST2(ASSIGN, l2, e2)), PN_AST(MSG, PN_STR("clone"))))) }
      | p:slicepair assign r:list !(- [\[?])           # @a[1,2] = LIST; @h{qw(a b)} = LIST
          { PN f = p5_flatten_multi(P, G->lineno, P->line, r); PN rhs = f != r ? f : p5_flatten1(P, r);
            $$ = p5_slice_op(P, G->lineno, P->line, PN_TUPLE_AT(p, 0), PN_TUPLE_AT(p, 1), rhs) }
      | p:slicepair assign !'(' e:eqs -           # @a[1,2] = @b / = @a[2,1] / = f(): the list of the value
          { $$ = p5_slice_op(P, G->lineno, P->line, PN_TUPLE_AT(p, 0), PN_TUPLE_AT(p, 1),
                   PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5aslist"), PN_AST(LIST, PN_TUP(p5_listctx(P, e))))))) }
      | MY? l:listvar d:declattrs assign r:list !(- [\[?]) !(- ("||" | "&&" | "//"))       { PN f, rhs; p5_sub_global(PN_S(l, 0)); p5_list_assigns(P, PN_S(r, 0)); f = p5_flatten_multi(P, G->lineno, P->line, r); rhs = p5_copy_rhs(P, l, f != r ? f : p5_flatten1(P, r)); $$ = p5_isa_assign(P, G->lineno, P->line, l, rhs, PN_AST2(ASSIGN, l, rhs)) }   # not `@a = (COND) ? X : Y`; @a = (1, $x = 5): the item assigns
      | MY? l:hashvar d:declattrs assign r:list !(- [\[?])
          { PN m = PN_AST(MSG, PN_STR("p5table")), fm;
            p5_list_assigns(P, PN_S(r, 0));
            fm = p5_flatten_multi(P, G->lineno, P->line, r);
            PN call = PN_AST(EXPR, PN_PUSH(PN_TUP(fm != r ? fm : p5_flatten1(P, r)), m));
            $$ = p5_hash_store(P, G->lineno, P->line, l, call) }
      | MY? l:hashvar assign &('%' [$A-Za-z_{]) e:eqs !(- (comma | '?' | "||" | "//" | "&&" | "or" | "and"))   # %h = %other / %$ref: a copy of the hash (no "Reference found" warning)
          { $$ = p5_hash_store(P, G->lineno, P->line, l, PN_AST(EXPR, PN_PUSH(PN_TUPIF(e), PN_AST(MSG, PN_STR("p5hcopy"))))) }
      | MY? l:hashvar assign e:eqs      # %h = @_ / %h = f(): the list's pairs
          { $$ = p5_hash_store(P, G->lineno, P->line, l, PN_AST(EXPR, PN_PUSH(PN_TUPIF(p5_listctx(P, e)), PN_AST(MSG, PN_STR("p5table"))))) }   # %h = $s =~ /(\w)=(\d)/g: list context
      | MY t:name l:list assign r:list    # typed lists
          { PN s1 = PN_TUP0(); PN_TUPLE_EACH(PN_S(l,0), i, v, {
            PN_SRC(v)->a[2] = PN_SRC(t); PN_TOUCH(v);
            s1 = PN_PUSH(s1, PN_AST2(ASSIGN, v, potion_tuple_at(P,0,PN_S(r,0),PN_NUM(i))));
          }); $$ = PN_AST(EXPR, s1) }
      | MY? l:list ls:empty-tuple assign MY? l2:list { ls = PN_PUSH(PN_PUSH(ls, l), l2) }
          ( assign MY? l3:list &(- '=' !'~' !'=') { ls = PN_PUSH(ls, l3) } )+ assign r:listrhs   # my (%a) = my (%b) = my (%c) = LIST: right to left
          { PN_SIZE k = PN_TUPLE_LEN(ls) - 1;
            PN s1 = PN_TUP(p5_aasign(P, G->lineno, P->line, PN_TUPLE_AT(ls, k), r));
            while (k > 0) { s1 = PN_PUSH(s1, p5_aasign(P, G->lineno, P->line, PN_TUPLE_AT(ls, k - 1), PN_TUPLE_AT(ls, k))); k--; }
            $$ = PN_AST(EXPR, s1) }
      | MY? l:list assign MY? l2:list assign r:listrhs       # ($a, $b) = ($b, $a) = LIST: the inner assignment first
          { PN in = p5_aasign(P, G->lineno, P->line, l2, r);
            PN out = p5_aasign(P, G->lineno, P->line, l, l2);
            $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(in), out)) }
      | MY? l:list assign MY? l2:list assign r:eqs           # the right side may also be a plain expression (qw(..), a call, ...)
          { PN in = p5_aasign(P, G->lineno, P->line, l2, r);
            PN out = p5_aasign(P, G->lineno, P->line, l, l2);
            $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(in), out)) }
      | MY? l:list assign MY? l2:listvar assign r:listrhs   # @a = @b = LIST: a bare array as the middle lvalue
          { PN in = p5_aasign(P, G->lineno, P->line, l2, r);
            PN out = p5_aasign(P, G->lineno, P->line, l, l2);
            $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(in), out)) }
      | MY? l:list assign OUR { p5_in_our = 1 } l2:list assign r:listrhs  # our (@bim) = our (@bee) = LIST: a mid-chain our declaration
          { PN in = p5_aasign(P, G->lineno, P->line, l2, r);
            PN out = p5_aasign(P, G->lineno, P->line, l, l2);
            $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(in), out)) }
      | MY? l:list assign OUR { p5_in_our = 1 } l2:list assign r:eqs      # the right side may also be a plain expression (qw(..), a call, ...)
          { PN in = p5_aasign(P, G->lineno, P->line, l2, r);
            PN out = p5_aasign(P, G->lineno, P->line, l, l2);
            $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(in), out)) }
      | MY? l:list assign r:listrhs !(- '[') !(- ("=~" | "!~")) &(- (wordor | wordand))   # (($a) = (0)) or ..: the count is the condition
          { $$ = p5_aasign_count(P, G->lineno, P->line, l, r) }
      | MY? l:list assign r:listrhs !(- '[') !(- ("=~" | "!~" | "||" | "&&" | "//"))      # aasign (`@a = (1, 2) || 3` is an expression: the eqs alternative); `() = (EXPR) =~ /re/` is a match, the next alternative
          { $$ = p5_aasign(P, G->lineno, P->line, l, r) }
      | MY? l:list assign x:rangeonly -   # ($a, @b) = 1..10: the range is the list
          { $$ = p5_aasign(P, G->lineno, P->line, l, PN_AST(LIST, PN_TUP(p5_listctx(P, x)))) }
      | MY? l:list d:declattrs assign e:eqs -   # my ($a, $b) :attr = split ...; = f(); = "str"
          { $$ = p5_asg_stmt(P, G->lineno, P->line, l, e, p5_mk_list_asg) }
      | ('%' n:gid '::' | '%{' - n:gid '::' - '}') - assign '(' - ')' -   # %Pkg:: = ();
          { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5stashclear"), PN_AST(LIST, PN_TUP(p5_str_value(P, n)))))) }
      | ("local" !utfw -)? '*{' - n:gid '::' - '}' - assign e:eqs -
          { $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_str_value(P, PN_STRCAT(PN_STR_PTR(n), "::")), PN_STR(""), p5_unparen(P, e)))) }
      | ("local" !utfw -)? '*' n:gid '::' - assign e:eqs -       # *Left:: = *Right:: / "Right::" / \%Right::: a package alias
          { $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_str_value(P, PN_STRCAT(PN_STR_PTR(n), "::")), PN_STR(""), p5_unparen(P, e)))) }
      | lo:localkw '*' n:qid - assign '*' gs:qid !'{' -          # *a = *b: every slot (not *b{FORMAT})
          { if (lo != PN_NIL) p5_local_glob(P, n);
            $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_str_value(P, p5_qname(P, n)), PN_STR(""),
                   p5_glob_ast(P, G->lineno, P->line, p5_str_value(P, p5_qname(P, gs)), PN_STR(""))))) }
      | lo:localkw '*' n:qid - assign &(SUB | '\\' '&') e:eqs -   # *name = sub {..} / \&f: defines the sub
          { if (lo != PN_NIL) p5_local_glob(P, n);
            $$ = PN_AST(EXPR, PN_TUP(p5_sub_def(P, G->lineno, P->line, n, p5_unparen(P, e)))) }
      | lo:localkw '*' n:qid - assign &(plainscalar - assign !'=') e:sets -   # *name = $x = EXPR (Carp.pm): the value of the assignment
          { if (lo != PN_NIL) p5_local_glob(P, n);
            $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_str_value(P, p5_qname(P, n)), PN_STR(""), PN_AST(EXPR, PN_TUP(e))))) }
      | lo:localkw '*' n:qid - assign e:eqs -               # *name = \@a / \%h / \&f ... : sets that slot
          { if (lo != PN_NIL) p5_local_glob(P, n);
            $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_str_value(P, p5_qname(P, n)), PN_STR(""), p5_unparen(P, e)))) }
      | ("local" !utfw -)? '*{' - n:qid - '}' - assign '*' gs:qid -     # *{Pkg::name} = *other: bare qualified name
          { $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_str_value(P, p5_qname(P, n)), PN_STR(""),
                   p5_glob_ast(P, G->lineno, P->line, p5_str_value(P, p5_qname(P, gs)), PN_STR(""))))) }
      | ("local" !utfw -)? '*{' - n:qid - '}' - assign '*{' - gs:eqs - '}' -   # *{Pkg::name} = *{"name"}: bare qualified name
          { PN rhs = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5glob"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_unparen(P, gs)), p5_str_value(P, PN_STR("")))))));
            $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_str_value(P, p5_qname(P, n)), PN_STR(""), rhs))) }
      | ("local" !utfw -)? '*{' - n:qid - '}' - assign e:eqs -     # *{Pkg::name} = ...: bare qualified name
          { $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_str_value(P, p5_qname(P, n)), PN_STR(""), p5_unparen(P, e)))) }
      | ("local" !utfw -)? '*{' - gk:eqs - '}' - assign '*' gs:qid '::' -     # *{"Organ:::"} = *Organ::: the stash glob
          { $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_unparen(P, gk), potion_str(P, p5_pkg[0] ? p5_pkg : "main"),
                   p5_glob_ast(P, G->lineno, P->line, PN_STRCAT(PN_STR_PTR(gs), "::"), PN_STR(""))))) }
      | ("local" !utfw -)? '*{' - gk:eqs - '}' - assign '*' gs:qid -     # *{"name"} = *other
          { $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_unparen(P, gk), potion_str(P, p5_pkg[0] ? p5_pkg : "main"),
                   p5_glob_ast(P, G->lineno, P->line, p5_str_value(P, p5_qname(P, gs)), PN_STR(""))))) }
      | ("local" !utfw -)? '*{' - gk:eqs - '}' - assign '*{' - gs:eqs - '}' -   # *{"name"} = *{"name"}: glob aliasing
          { PN rhs = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5glob"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_unparen(P, gs)), p5_str_value(P, PN_STR("")))))));
            $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_unparen(P, gk), potion_str(P, p5_pkg[0] ? p5_pkg : "main"), rhs))) }
      | ("local" !utfw -)? '*{' - (';' -)? gk:eqs - '}' - assign e:eqs -     # *{"Pkg::name"} = ..., the name is computed
          { $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, p5_unparen(P, gk), potion_str(P, p5_pkg[0] ? p5_pkg : "main"), p5_unparen(P, e)))) }
      | ("local" !utfw -)? '*' gk:plainscalar - assign e:eqs -     # *$x = ..: $x holds a name or a glob
          { $$ = PN_AST(EXPR, PN_TUP(p5_globset_ast(P, G->lineno, P->line, gk, potion_str(P, p5_pkg[0] ? p5_pkg : "main"), p5_unparen(P, e)))) }
      | MY? l:scalar assign '*{' - gk:eqs - '}' - assign e:eqs -     # $r = *{"name"} = VALUE: $r gets VALUE, then the glob is set from it
          { PN lcopy = p5_ast_copy(P, l);
            $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, p5_unparen(P, e)))),
                   p5_globset_ast(P, G->lineno, P->line, p5_unparen(P, gk), potion_str(P, p5_pkg[0] ? p5_pkg : "main"), lcopy))) }
      | ("local" !utfw -)? stn:stashname stk:stashkey assign &(SUB | '\\' '&') e:eqs -   # $Pkg::{name} = sub {..}: defines the sub
          { $$ = p5_stash_set(P, G->lineno, P->line, stn, stk, e, 0, 1) }
      | ("local" !utfw -)? stn:stashname stk:stashkey assign e:eqs -   # ${Pkg::}{name} = CODE / *glob: the glob Pkg::name
          { $$ = p5_stash_set(P, G->lineno, P->line, stn, stk, e, 0, 0) }
      | ("local" !utfw -)? ssn:stashslice stk:stashkey assign r:listrhs -   # @Pkg::{qw(a b)} = LIST: the globs Pkg::a, Pkg::b
          { $$ = p5_stash_slice(P, G->lineno, P->line, ssn, stk, r, 0) }
      | '$#{' &(![0-9]) r:eqs - '}' - assign e:eqs   # $#{$r} = N: resize; $#{4} = N is the symbol table, not a reference
          { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(r), PN_AST2(MSG, PN_STR("p5setlast"),
                   PN_AST(LIST, PN_TUP(PN_OP(AST_PLUS, p5_unparen(P, e), PN_AST(VALUE, PN_NUM(1)))))))) }
      | '$#' r:plainscalar - assign e:eqs -
          { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(r), PN_AST2(MSG, PN_STR("p5setlast"),
                   PN_AST(LIST, PN_TUP(PN_OP(AST_PLUS, p5_unparen(P, e), PN_AST(VALUE, PN_NUM(1)))))))) }
      | "pos" !utfw - list-start - sv:plainscalar - list-end - assign e:eqs -
          { $$ = p5_pos_assign(P, G->lineno, P->line, sv, p5_unparen(P, e)) }
      | "pos" !utfw - sv:plainscalar - assign e:eqs -
          { $$ = p5_pos_assign(P, G->lineno, P->line, sv, p5_unparen(P, e)) }
      | "pos" !utfw - list-start - list-end - assign e:eqs -
          { $$ = p5_pos_assign(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_")), p5_unparen(P, e)) }
      | "pos" !utfw - assign e:eqs -
          { $$ = p5_pos_assign(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_")), p5_unparen(P, e)) }
      | "substr" !utfw - list-start - plainscalar - comma - eqs - comma - eqs - comma - eqs - list-end - assign !'=' eqs -   # 4 argument substr is no lvalue
          { YY_ERROR("** Can't modify substr in scalar assignment") }
      | "substr" !utfw - list-start - sv:plainscalar - comma - so:eqs - comma - sl:eqs - list-end - assign e:eqs -
          { $$ = p5_substr_set(P, G->lineno, P->line, sv, so, p5_unparen(P, sl), e) }
      | "substr" !utfw - list-start - sv:plainscalar - comma - so:eqs - list-end - assign e:eqs -
          { $$ = p5_substr_set(P, G->lineno, P->line, sv, so, PN_AST(VALUE, PN_NIL), e) }
      | "--" '$' '#' l:qid -  # --$#a: drop the last element
          { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", l))), PN_AST2(MSG, PN_STR("p5setlast"),
                   PN_AST(LIST, PN_TUP(PN_OP(AST_MINUS, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", l))), PN_AST(MSG, PN_STR("length")))), PN_AST(VALUE, PN_NUM(1)))))))) }
      | l:list - or assign s:sets -    # ("const", my $x) ||= 1: only the last item is the lvalue
          { $$ = p5_list_opassign(P, G->lineno, P->line, l, AST_OR, s) }
      | l:list - and assign s:sets -
          { $$ = p5_list_opassign(P, G->lineno, P->line, l, AST_AND, s) }
      | "++" '$' '#' l:qid -  # ++$#a: grow by one
          { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", l))), PN_AST2(MSG, PN_STR("p5setlast"),
                   PN_AST(LIST, PN_TUP(PN_OP(AST_PLUS, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", l))), PN_AST(MSG, PN_STR("length")))), PN_AST(VALUE, PN_NUM(1)))))))) }
      | '$' '#' l:qid - "--" -  # $#a--
          { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", l))), PN_AST2(MSG, PN_STR("p5setlast"),
                   PN_AST(LIST, PN_TUP(PN_OP(AST_MINUS, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", l))), PN_AST(MSG, PN_STR("length")))), PN_AST(VALUE, PN_NUM(1)))))))) }
      | '$' '#' l:qid - "++" -  # $#a++
          { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", l))), PN_AST2(MSG, PN_STR("p5setlast"),
                   PN_AST(LIST, PN_TUP(PN_OP(AST_PLUS, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", l))), PN_AST(MSG, PN_STR("length")))), PN_AST(VALUE, PN_NUM(1)))))))) }
      | '$' '#' l:qid - assign e:eqs -   # $#a = N: resize @a to N+1 elements
          { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", l))),
                   PN_AST2(MSG, PN_STR("p5setlast"),
                           PN_AST(LIST, PN_TUP(PN_OP(AST_PLUS, p5_unparen(P, e), PN_AST(VALUE, PN_NUM(1)))))))) }
      | c:elemchain assign &(elemchain assign) e:assigndecl -   # $h{a}{m} = $h{b}{m} = v: the inner store's value
          { $$ = p5_elem_chain(P, G->lineno, P->line, c, PN_AST(EXPR, PN_TUP(e))) }
      | c:elemchain assign e:eqs -  { $$ = p5_elem_chain(P, G->lineno, P->line, c, p5_unparen(P, e)) }
      | MY? lv:lexglobal assign '(' - ')' - assign r:cond-rhs -   # $n = () = LIST: the element count
          { $$ = PN_AST2(ASSIGN, lv, p5_aasign_count(P, G->lineno, P->line, PN_AST(LIST, PN_TUP0()), r)) }
      | MY? lv:lexglobal assign '(' - &('(' - !')') l:list - assign r:cond-rhs - ')' -   # $n = (($a, $b) = LIST): the count of the right side
          { $$ = PN_AST2(ASSIGN, lv, p5_aasign_count(P, G->lineno, P->line, l, r)) }
      | l:lexglobal d:declattrs assign e:sets -  { $$ = p5_asg_stmt(P, G->lineno, P->line, l, e, p5_mk_scalar_asg) }  # sets: $a = $b = 0, my $x :attr = 0
      | l:global assign r:list      { YY_ERROR("** Assignment error") } # @x = () nyi

# `my $x OP= v`: declare $x (undef), then run the compound assignment on it
myopassign = MY ( l:scalar | "(" - l:scalar - ")" ) d:declattrs - (
          or assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, PN_OP(AST_OR, u, s))) }
      | and assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, PN_OP(AST_AND, u, s))) }
      | plus assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, PN_OP(AST_PLUS, u, s))) }
      | minus assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, PN_OP(AST_MINUS, u, s))) }
      | times assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, PN_OP(AST_TIMES, u, s))) }
      | div assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, PN_OP(AST_DIV, u, s))) }
      | rem assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, PN_OP(AST_REM, u, s))) }
      | pow assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, PN_OP(AST_POW, u, s))) }
      | dot assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, p5_cat2(P, G->lineno, P->line, u, s))) }
      | "//" assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, p5_defor(P, G->lineno, P->line, u, s))) }
      | pipe assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, p5_bitop(P, G->lineno, P->line, "p5bor", u, s))) }
      | caret assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, p5_bitop(P, G->lineno, P->line, "p5bxor", u, s))) }
      | amp assign s:sets { PN u = PN_AST(VALUE, PN_NIL); $$ = p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, p5_bitop(P, G->lineno, P->line, "p5band", u, s))) } )

# right side of 'my (...) = ': a parenthesized list, or a lone array (@_, @a)
listrhs = l:list { p5_list_assigns(P, PN_S(l, 0)); $$ = l }   # my @a = (1, $x = 5): the item assigns
        | '@' '$' i:gid !('[' | '{') -   # @$ref: elements read as $ref->[i] by p5_list_elem (not a slice @$r{..} / @$r[..])
            { $$ = PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STRCAT("@$", PN_STR_PTR(i))))))) }
        | '@{' - '$' i:gid - '}' !('[' | '{') -
            { $$ = PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STRCAT("@$", PN_STR_PTR(i))))))) }
        | v:listvar !('[' | '{')  { $$ = PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_TUP(v)))) }   # not the start of a slice @a[..] / @h{..}

#TODO most of these stack-like assign-expr cases can probably go away
vecasg = "vec" !utfw - '(' - v:scalar - comma - o:eqs - comma - bb:eqs - ')' - assign ![=~>] - e:sets   # vec($x, OFF, BITS) = V: through \$x
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5vecset"), PN_AST(LIST, PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP(
                 p5_scalar_ref(P, G->lineno, P->line, v)), p5_unparen(P, o)), p5_unparen(P, bb)), p5_unparen(P, e)))))) }
sets = v:vecasg { $$ = v }
     | e:eqs
       ( assign '(' - &('(' - !')') l:list - assign r:cond-rhs - ')' - &(semi | ')' | ',' | '}' | !. | or | and)   # !($n = (($a, $b) = LIST)): the count of the right side
                             { e = PN_AST2(ASSIGN, e, p5_aasign_count(P, G->lineno, P->line, l, r)) }
       | assign '(' - ')' - assign r:cond-rhs &(- (semi | ')' | ',' | '}' | !. | or | and))   # ($n = () = LIST)
                             { e = PN_AST2(ASSIGN, e, p5_aasign_count(P, G->lineno, P->line, PN_AST(LIST, PN_TUP0()), r)) }
       | assign s:sets ( - d:dots - b:eqs { s = p5_range_note(P, PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5range"), PN_AST(LIST, PN_PUSH(PN_TUP(s), b))))), d) } )?
                             { e = PN_AST2(ASSIGN, e, p5_copy_rhs(P, e, p5_scalar_range(P, G->lineno, P->line, e, s))) }   # $x = a..b: the flip-flop
       | or assign s:sets    { e = PN_AST2(ASSIGN, e, PN_OP(AST_OR, e, s)) }
       | and assign s:sets   { e = PN_AST2(ASSIGN, e, PN_OP(AST_AND, e, s)) }
       | or RETURN !(("if" | "unless" | "for" | "foreach" | "while" | "until") !utfw) s:listexprs -
           { e = PN_AST2(OR, e, PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_return, PN_AST(LIST, s))))) }
       | and RETURN !(("if" | "unless" | "for" | "foreach" | "while" | "until") !utfw) s:listexprs -
           { e = PN_AST2(AND, e, PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_return, PN_AST(LIST, s))))) }
       | or RETURN -
           { e = PN_AST2(OR, e, PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_return)))) }
       | and RETURN -
           { e = PN_AST2(AND, e, PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_return)))) }
       | pipe assign s:sets  { e = PN_AST2(ASSIGN, e, p5_bitop(P, G->lineno, P->line, "p5bor", e, s)) }
       | caret assign s:sets { e = PN_AST2(ASSIGN, e, p5_bitop(P, G->lineno, P->line, "p5bxor", e, s)) }
       | amp assign s:sets   { e = PN_AST2(ASSIGN, e, p5_bitop(P, G->lineno, P->line, "p5band", e, s)) }
       | bitl assign s:sets  { e = PN_AST2(ASSIGN, e, PN_OP(AST_BITL, e, s)) }
       | bitr assign s:sets  { e = PN_AST2(ASSIGN, e, PN_OP(AST_BITR, e, s)) }
       | plus assign s:sets  { e = PN_AST2(ASSIGN, e, PN_OP(AST_PLUS, e, P5N(s))) }
       | minus assign s:sets { e = PN_AST2(ASSIGN, e, PN_OP(AST_MINUS, e, P5N(s))) }
       | times assign s:sets { e = PN_AST2(ASSIGN, e, PN_OP(AST_TIMES, e, P5N(s))) }
       | div assign s:sets   { e = PN_AST2(ASSIGN, e, PN_OP(AST_DIV, e, P5N(s))) }
       | rem assign s:sets   { e = PN_AST2(ASSIGN, e, PN_OP(AST_REM, e, P5N(s))) }
       | pow assign s:sets   { e = PN_AST2(ASSIGN, e, PN_OP(AST_POW, e, P5N(s))) }
       | dot assign s:rangeset { e = PN_AST2(ASSIGN, e, p5_cat2(P, G->lineno, P->line, e, p5_is_range(s) ? p5_flipflop(P, G->lineno, P->line, s) : P5N(s))) }   # $s .= @a: the count
       | repeq s:sets        { e = PN_AST2(ASSIGN, e, PN_AST(EXPR, PN_PUSH(PN_TUP(e), PN_AST2(MSG, PN_STR("repeat"), PN_AST(LIST, PN_TUP(s)))))) }
       | "//" assign s:sets  { e = PN_AST2(ASSIGN, e, p5_defor(P, G->lineno, P->line, e, s)) })?
       { p5_top_scalar(e); $$ = p5_fix_assign(P, G->lineno, P->line, e) }

eqterm = c:cmps
      ( numcmp x:cmps       { c = p5_bitop(P, G->lineno, P->line, "p5ncmp", P5N(c), P5N(x)) } # numify strings, use overload '<=>' 
      | strcmpop x:cmps     { c = p5_unparen(P, c); x = p5_unparen(P, x); c = p5_strcmp_ovl ? p5_strop_call(P, G->lineno, P->line, "cmp", c, x) : PN_OP(AST_CMP, p5_strval(P, G->lineno, P->line, c), p5_strval(P, G->lineno, P->line, x)) }
      | numeq x:cmps        { c = p5_opmacro(P, G->lineno, P->line, "==", c, x, p5_numeq(P, G->lineno, P->line, P5N(c), P5N(x))) }
      | streq x:cmps        { c = P5N(c); x = P5N(x); c = p5_strcmp_ovl ? p5_strop_call(P, G->lineno, P->line, "eq", c, x) : PN_OP(AST_EQ, p5_strval(P, G->lineno, P->line, c),
                                              p5_strval(P, G->lineno, P->line, x)) }
      | numneq x:cmps       { c = P5N(c); x = P5N(x); c = PN_AST(NOT, p5_numeq(P, G->lineno, P->line, c, x)) }
      | smartmatch x:cmps   { c = p5_opmacro(P, G->lineno, P->line, "~~", c, x, PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5smartmatch"), PN_AST(LIST, PN_PUSH(PN_TUP(c), x)))))) }
      | strneq x:cmps       { c = P5N(c); x = P5N(x); c = p5_strcmp_ovl ? p5_strop_call(P, G->lineno, P->line, "ne", c, x) : PN_OP(AST_NEQ, p5_strval(P, G->lineno, P->line, c),
                                               p5_strval(P, G->lineno, P->line, x)) }
      # `$s =~ s/x/y/g > 1`: =~ binds tighter than the relational operators; after a cmps operand they were
      # consumed by cmps already, so these only follow a binding
      | gte x:bitors        { c = PN_OP(AST_GTE, P5N(c), P5N(x)) }
      | gt x:bitors         { c = PN_OP(AST_GT, P5N(c), P5N(x)) }
      | lte x:bitors        { c = PN_OP(AST_LTE, P5N(c), P5N(x)) }
      | lt x:bitors         { c = PN_OP(AST_LT, P5N(c), P5N(x)) }
      | dot x:product       { c = p5_cat2(P, G->lineno, P->line, P5N(c), P5N(x)) }   # $m =~ s|::|/|gr . ".pm"
      | '=~' - x:rxs -      { c = p5_subst2(P, G->lineno, c, x) }
      | '=~' - x:rxt_sp -   { c = p5_tr(P, G->lineno, c, x) }
      | '=~' - x:regexp     { c = p5_matchval(P, G->lineno, P->line, c, x, 0) }
      # "a" =~ do { ...; qr/../ }: the value of the block is the pattern
      | '=~' - "do" !utfw - b:lbblock - { c = p5_matchval(P, G->lineno, P->line, c, PN_AST(EXPR, PN_TUP(PN_AST3(MSG, PN_STR("p5do"), PN_NIL, b))), 0) }
      | '=~' - x:hashel     { c = p5_matchval(P, G->lineno, P->line, c, x, 0) }   # $s =~ $h{re}: the element's value is the pattern
      | '=~' - x:listel     { c = p5_matchval(P, G->lineno, P->line, c, x, 0) }   # $s =~ $a[0] / $_[0]
      # $s =~ $t->[1]: an element behind a reference is the pattern (before x:scalar, which would stop at $t)
      | '=~' - x:elemchain - { c = p5_matchval(P, G->lineno, P->line, c, p5_elem_chain(P, G->lineno, P->line, x, PN_NIL), 0) }
      | '=~' - x:scalar     { c = p5_matchval(P, G->lineno, P->line, c, x, 0) }
      | '=~' - x:list       { c = p5_matchval(P, G->lineno, P->line, c, p5_unparen(P, PN_AST(EXPR, PN_S(x, 0))), 0) }
      | '=~' - x:str1       { c = p5_matchval(P, G->lineno, P->line, c, PN_AST(VALUE, x), 0) }
      | '=~' - x:str2       { c = p5_matchval(P, G->lineno, P->line, c, x, 0) }
      | '=~' - < [0-9]+ > !'.' -   { c = p5_matchval(P, G->lineno, P->line, c, PN_AST(VALUE, PN_STRN(yytext, yyleng)), 0) }   # $t =~ 12: the number is the pattern
      # $s =~ RX(): the value of a call is the pattern (after the regexp forms: m(..) s(..) qr(..) stay regexps)
      | '=~' - x:calllist   { c = p5_matchval(P, G->lineno, P->line, c, PN_AST(EXPR, x), 0) }
      | '!~' - x:rxt_sp -   { c = PN_AST(NOT, PN_AST(EXPR, PN_TUPIF(p5_tr(P, G->lineno, c, x)))) }   # $s !~ tr/a-z//c: true when nothing was counted
      | '!~' - x:rxs -      { c = PN_AST(NOT, PN_AST(EXPR, PN_TUPIF(p5_subst2(P, G->lineno, c, x)))) }
      | '!~' - x:scalar     { c = p5_matchval(P, G->lineno, P->line, c, x, 1) }
      | '!~' - x:str1       { c = p5_matchval(P, G->lineno, P->line, c, PN_AST(VALUE, x), 1) }
      | '!~' - x:str2       { c = p5_matchval(P, G->lineno, P->line, c, x, 1) }
      | '!~' - x:regexp     { c = p5_matchval(P, G->lineno, P->line, c, x, 1) }
      | '!~' - x:calllist   { c = p5_matchval(P, G->lineno, P->line, c, PN_AST(EXPR, x), 1) })*
      { $$ = c }

# && binds tighter than || // xor
andeqs = c:eqterm ( !lowassign !lowlist wordand !'=' x:eqterm { c = p5_wordop(PN_OP(AST_AND, p5_lop_left(P, G->lineno, P->line, c), p5_ffop(P, G->lineno, P->line, x))) }
                   | !lowassign !lowlist and !'=' x:eqterm { c = PN_OP(AST_AND, p5_lop_left(P, G->lineno, P->line, c), p5_ffop(P, G->lineno, P->line, x)) } )*
      { $$ = c }
# `X or $v = Y` / `X and $v = Y`: the word operators bind looser than =, the statement level `or` takes them
lowassign = ("or" | "and") !utfw -- MY? (global | balparen) - '=' ![=~>]
# `X and f(1), return;`: the word operators bind looser than the comma of a statement list
lowlist = ("or" | "and") !utfw -- eqterm (- ',' - eqterm)+ - (';' | '}')
eqs = &{ p5_bm_hit(G, 1) } | &{ p5_bm_begin(G, 1) } ( eqsraw &{ p5_bm_done(G, 1) } | &{ p5_bm_done(G, 0) } )
eqsraw = c:andeqs
      ( !lowassign !lowlist wordor !'=' x:andeqs   { c = p5_wordop(PN_OP(AST_OR, p5_lop_left(P, G->lineno, P->line, c), p5_ffop(P, G->lineno, P->line, x))) }
      | !lowassign !lowlist or !'=' x:andeqs       { c = PN_OP(AST_OR, p5_lop_left(P, G->lineno, P->line, c), p5_ffop(P, G->lineno, P->line, x)) }
      | "xor" !utfw &{ p5_nw_word_ok(G) } - x:andeqs { c = p5_bitop(P, G->lineno, P->line, "p5lxor", c, x) }
      | "//" !'=' - x:andeqs   { c = p5_defor(P, G->lineno, P->line, c, x) })*
      ( '?' - t:eqs - ':' - f:eqs -
        { if (p5_is_wantcond(c)) f = p5_scalar_branch(P, f);
          if (p5_is_nolist(t)) t = p5_listret_wrap(P, G->lineno, P->line, t, 1); /* `c ? () : x` splices to nothing in a list */
          if (p5_is_nolist(f)) f = p5_listret_wrap(P, G->lineno, P->line, f, 1);
          c = p5_cond(P, G->lineno, P->line, c); c = p5_unparen(P, c); c = PN_AST(EXPR, PN_PUSH(PN_TUP(
                PN_AST3(MSG, PN_if, c,
                             PN_AST(BLOCK, PN_TUP(PN_AST(EXPR, PN_TUPIF(p5_unparen(P, t))))))),
                PN_AST3(MSG, PN_else, PN_NIL,
                             PN_AST(BLOCK, PN_TUP(PN_AST(EXPR, PN_TUPIF(p5_unparen(P, f)))))))) }
      )?
      { $$ = c }


cmps = o:bitors
       ( gte x:bitors        { o = p5_opmacro(P, G->lineno, P->line, ">=", o, x, PN_OP(AST_GTE, P5N(o), P5N(x))) }
       | gt x:bitors         { o = p5_opmacro(P, G->lineno, P->line, ">", o, x, PN_OP(AST_GT, P5N(o), P5N(x))) }
       | lte x:bitors        { o = p5_opmacro(P, G->lineno, P->line, "<=", o, x, PN_OP(AST_LTE, P5N(o), P5N(x))) }
       | lt x:bitors         { o = p5_opmacro(P, G->lineno, P->line, "<", o, x, PN_OP(AST_LT, P5N(o), P5N(x))) }
       | strge x:bitors      { o = p5_strcmp(P, G->lineno, P->line, AST_GTE, o, x) }
       | strgt x:bitors      { o = p5_strcmp(P, G->lineno, P->line, AST_GT, o, x) }
       | strle x:bitors      { o = p5_strcmp(P, G->lineno, P->line, AST_LTE, o, x) }
       | strlt x:bitors      { o = p5_strcmp(P, G->lineno, P->line, AST_LT, o, x) }
       # OBJ isa Name: the class of OBJ or one of its parents is Name (lib/p5/p5class.c)
       | "isa" !utfw - n:qid - { o = PN_AST(EXPR, PN_PUSH(PN_TUP(o), PN_AST2(MSG, PN_STR("p5isa"),
                                   PN_AST(LIST, PN_TUP(PN_AST(VALUE, n)))))) })*
       { $$ = o }

bitors = a:bitand
         ( pipe x:bitand       { a = p5_bitop(P, G->lineno, P->line, "p5bor", a, x) }
         | caret x:bitand      { a = p5_bitop(P, G->lineno, P->line, "p5bxor", a, x) })*
         { $$ = a }

bitand = b:bitshift
         ( amp x:bitshift      { b = p5_bitop(P, G->lineno, P->line, "p5band", b, x) })*
         { $$ = b }

bitshift = s:sum
           ( bitl x:sum          { s = PN_OP(AST_BITL, s, x) }
           | bitr x:sum          { s = PN_OP(AST_BITR, s, x) })*
           { $$ = s }

sum = p:product
      ( plus x:product      { p = p5_opmacro(P, G->lineno, P->line, "+", p, x, PN_OP(AST_PLUS, P5N(p5_cat_operand(P, p)), P5N(x))) }
      | minus x:product     { p = p5_opmacro(P, G->lineno, P->line, "-", p, x, PN_OP(AST_MINUS, P5N(p5_cat_operand(P, p)), P5N(x))) }
      | dot x:product       { p = p5_opmacro(P, G->lineno, P->line, ".", p, x, p5_cat2(P, G->lineno, P->line, P5N(p), P5N(x))) }
      | - op:minfix - x:product { p = p5_mop_call(P, G->lineno, P->line, "infix", op, PN_PUSH(PN_TUP(p), x)) })*
      { $$ = p }
minfix = &{ p5_mop_mark(G) } < ( &. &{ p5_mop_step(G, 2) } . )+ > &{ p5_mop_done(G, 2) } { $$ = PN_STRN(yytext, yyleng) }
mprefix = &{ p5_mop_mark(G) } < ( &. &{ p5_mop_step(G, 0) } . )+ > &{ p5_mop_done(G, 0) } { $$ = PN_STRN(yytext, yyleng) }
mpostfix = &{ p5_mop_mark(G) } < ( &. &{ p5_mop_step(G, 1) } . )+ > &{ p5_mop_done(G, 1) } { $$ = PN_STRN(yytext, yyleng) }

# =~ binds tighter than * / % and + - . (perl's precedence): `0 + $f =~ s/!//` (Unicode/UCD.pm) is 0 + ($f =~ s/!//);
# the other right sides of =~ (an element, a call, a string, ..) are bound by eqterm
bindop = x:rxs - { $$ = x; p5_bind_kind = 1 } | x:rxt_sp - { $$ = x; p5_bind_kind = 2 } | x:regexp { $$ = x; p5_bind_kind = 3 }
powerb = e:power ( - '=~' - b:bindop { e = p5_bind_kind == 1 ? p5_subst2(P, G->lineno, e, b) : p5_bind_kind == 2 ? p5_tr(P, G->lineno, e, b)
                                         : p5_matchval(P, G->lineno, P->line, e, b, 0) }
                 | - '!~' - b:bindop { e = p5_bind_kind == 1 ? PN_AST(NOT, PN_AST(EXPR, PN_TUPIF(p5_subst2(P, G->lineno, e, b))))
                                         : p5_bind_kind == 2 ? PN_AST(NOT, PN_AST(EXPR, PN_TUPIF(p5_tr(P, G->lineno, e, b))))
                                         : p5_matchval(P, G->lineno, P->line, e, b, 1) } )?
         { $$ = e }
product = p:powerb
          ( times x:powerb          { p = p5_opmacro(P, G->lineno, P->line, "*", p, x, PN_OP(AST_TIMES, P5N(p), P5N(x))) }
          | div x:powerb            { p = p5_opmacro(P, G->lineno, P->line, "/", p, x, PN_OP(AST_DIV, P5N(p), P5N(x))) }
          | rep x:power             { int ll = p5_is_listlit(P, p); p = p5_listlit_array(P, p);
                                      p = PN_AST(EXPR, PN_PUSH(PN_TUP(p),
                                        PN_AST2(MSG, PN_STR(ll ? "p5lrepeat" : "repeat"), PN_AST(LIST, PN_TUP(P5N(p5_unparen(P, x))))))) }   # x (2): the count is a number
          | rem x:powerb            { p = PN_OP(AST_REM, P5N(p), P5N(x)) })*
          { $$ = p }

# ** binds tighter than unary minus and is right associative:
# -3**2 is -(3**2), 2**3**2 is 2**(3**2)
power = op:mprefix - e:power
        { $$ = p5_mop_call(P, G->lineno, P->line, "prefix", op, PN_TUP(e)) }
      | minus e:expr pow x:power
        { $$ = PN_OP(AST_MINUS, PN_AST(VALUE, PN_ZERO), PN_OP(AST_POW, e, x)) }
      | e:expr
        ( - op:mpostfix { e = p5_mop_call(P, G->lineno, P->line, "postfix", op, PN_TUP(e)) } )*
        ( pow x:power { e = PN_OP(AST_POW, e, x) })?
        { $$ = e }

# always a list
expr = e:sqlblock                { $$ = PN_AST(EXPR, PN_TUP(e)) }   # use sql { .. }: before the bareword call `use`
     | o:fhop - "STDERR" !utfw - l:listexprs
        { PN acc = p5_cat(P, G->lineno, P->line, l);
          $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(acc), PN_AST(MSG, o))) }
    | < ("say" | "print") > !utfw - &( (semi | '}' | FOR | FOREACH | IF | UNLESS | WHILE | UNTIL | !.))
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR("$_"))),
                                    PN_AST(MSG, PN_STR(yyleng == 3 ? "p5lsay" : "p5lprint")))) }  # bare say/print: $_
    # print STDOUT; / print STDERR; / print FH; : $_ to the handle (a bareword that names a sub is a call)
    | o:fhop - "STDOUT" !utfw - &(semi | '}' | !.)
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(p5_cat(P, G->lineno, P->line, PN_TUP(PN_AST(MSG, PN_STR("$_"))))),
                                    PN_AST(MSG, PN_STR(PN_STR_LEN(o) == 8 ? "p5osay" : "p5oprint")))) }
    | o:fhop - "STDERR" !utfw - &(semi | '}' | !.)
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(p5_cat(P, G->lineno, P->line, PN_TUP(PN_AST(MSG, PN_STR("$_"))))), PN_AST(MSG, o))) }
    | o:fhop - &( < [A-Z_] [A-Z0-9_]* > !utfw &{ !p5_is_subname(yytext, (long)strlen(yytext)) && !p5_is_presub(yytext, (long)strlen(yytext)) && !p5_noargsub(yytext, (long)strlen(yytext)) } )
        i:fhidup - &(semi | '}' | !.)
        { PN acc = p5_cat(P, G->lineno, P->line, PN_TUP(PN_AST(MSG, PN_STR("$_"))));
          $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, PN_STRCAT("*", PN_STR_PTR(i)))),
                 PN_AST2(MSG, PN_STR(PN_STR_LEN(o) == 8 ? "p5say" : "p5print"),
                              PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_TUPIF(acc))))))) }
    | o:fhop - "STDOUT" !utfw - l:listexprs   # an explicit STDOUT: not the handle of select(FH)
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(p5_cat(P, G->lineno, P->line, l)),
                                    PN_AST(MSG, PN_STR(PN_STR_LEN(o) == 8 ? "p5osay" : "p5oprint")))) }
    | o:fhop - h:fhprint - l:listexprs
        { PN acc = p5_cat(P, G->lineno, P->line, l);
          $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h),
                 PN_AST2(MSG, PN_STR(PN_STR_LEN(o) == 8 ? "p5say" : "p5print"),
                              PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_TUPIF(acc))))))) }
    | o:fhop - list-start - l:listexprs - list-end &(- (semi | comma | '}' | ')' | !. | IF | UNLESS | FOR | FOREACH | WHILE | UNTIL | or | and))
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(p5_cat(P, G->lineno, P->line, l)),
                                    PN_AST(MSG, PN_STR(PN_STR_LEN(o) == 8 ? "p5lsay" : "p5lprint")))) }
    | o:fhop !'(' - l:listexprs &(- (semi | '}' | ')' | !. | IF | UNLESS | FOR | FOREACH | WHILE | UNTIL))
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(p5_cat(P, G->lineno, P->line, l)),
                                    PN_AST(MSG, PN_STR(PN_STR_LEN(o) == 8 ? "p5lsay" : "p5lprint")))) }
    | "caller" !utfw - !'(' !"=>" !'->' !'::' &(semi | '}' | ')' | comma | !. | IF | UNLESS | "or" !utfw | "and" !utfw | "||" | "&&")   # bare caller: the call (a list for ($p, $f, $l) = caller)
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("caller"), PN_AST(LIST, PN_TUP0())))) }
    | "wantarray" !utfw - ( '(' - ')' - )?
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("$__wa")))) }
    | "times" !utfw - ( '(' - ')' - )?   # (user, system, child user, child system) CPU seconds
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5times"), PN_AST(LIST, PN_TUP0())))) }
    | < "time" > !utfw &{ p5_imported_kw(G) } - ('(' - ')' -)? !'=>'   # use Time::HiRes qw(time): the imported sub (the lobby's native time would answer its message)
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST2(MSG, PN_STR("p5subref"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, PN_STR(""))), p5_str_value(P, PN_STR("time")))))),
                 PN_AST2(MSG, PN_STR("p5callv"), PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST(LIST, PN_TUP0())))))))) }
    | < "time" > !utfw &{ !p5_imported_kw(G) } - !'(' !'=>'   # a term without arguments: `time - $start` is a subtraction
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("time"), PN_AST(LIST, PN_TUP0())))) }
    | "split" !utfw - &(semi | '}' | ')' | ']' | !.)
        { $$ = p5_call_padded(P, G->lineno, P->line, "split",
                 PN_PUSH(PN_TUP(potion_source(P, AST_VALUE, PN_STRN("\001", 1), PN_NIL, PN_NIL, G->lineno, P->line)),
                         PN_AST(MSG, PN_STR("$_")))) }
    # split /re/ => STR: the fat comma is a comma after a pattern (op/yadayada.t)
    | "split" !utfw - list-start - c:splitpat - (comma | "=>") - l:listexprs - list-end -
        { $$ = p5_call_padded(P, G->lineno, P->line, "split", p5_prepend(P, c, l)) }
    | "split" !utfw - list-start - c:splitpat - list-end -
        { $$ = p5_call_padded(P, G->lineno, P->line, "split", PN_PUSH(PN_TUP(c), PN_AST(MSG, PN_STR("$_")))) }
    | "split" !utfw - c:splitpat - &(semi | '}' | ')' | ']' | !.)
        { $$ = p5_call_padded(P, G->lineno, P->line, "split", PN_PUSH(PN_TUP(c), PN_AST(MSG, PN_STR("$_")))) }
    | "split" !utfw - c:splitpat - (comma | "=>") - l:listexprs
        { $$ = p5_call_padded(P, G->lineno, P->line, "split", p5_prepend(P, c, l)) }
    | "printf" !utfw - "STDERR" !utfw - l:listexprs  { $$ = p5_printf_fh(P, G->lineno, P->line, PN_NIL, "eprint", l) }
    | "printf" !utfw - "STDOUT" !utfw - l:listexprs  { $$ = p5_printf_fh(P, G->lineno, P->line, PN_NIL, "p5oprint", l) }
    | "printf" !utfw - h:fhprint - l:listexprs  { $$ = p5_printf_fh(P, G->lineno, P->line, h, "p5print", l) }
    | "printf" !utfw - list-start - "STDERR" !utfw - l:listexprs - list-end -  { $$ = p5_printf_fh(P, G->lineno, P->line, PN_NIL, "eprint", l) }   # printf(STDOUT "..", ..)
    | "printf" !utfw - list-start - "STDOUT" !utfw - l:listexprs - list-end -  { $$ = p5_printf_fh(P, G->lineno, P->line, PN_NIL, "p5oprint", l) }
    | "printf" !utfw - list-start - h:fhprint - l:listexprs - list-end -  { $$ = p5_printf_fh(P, G->lineno, P->line, h, "p5print", l) }
    | "printf" !utfw - list-start - l:listexprs - list-end -  { $$ = p5_printf(P, G->lineno, P->line, l) }
    | "printf" !utfw - l:listexprs                           { $$ = p5_printf(P, G->lineno, P->line, l) }
    | "open" !utfw - list-start - t:fhtarget - (comma | fatcomma) - l:listexprs - list-end -
        { $$ = p5_open(P, G->lineno, P->line, t, l) }
    | "open" !utfw - t:fhtarget - (comma | fatcomma) - &{ p5_nw_push(G) } ( l:listexprs &{ p5_nw_pop(1) } | &{ p5_nw_pop(0) } )   # open my $fh => "> file"; `open FH, F or die`: or ends the list
        { $$ = p5_open(P, G->lineno, P->line, t, l) }
    | "pipe" !utfw - ( list-start - r:fhtarget - comma - w:fhtarget - list-end | r:fhtarget - comma - w:fhtarget ) -   # pipe(R, W): both ends
        { $$ = p5_pipe_ast(P, G->lineno, P->line, r, w) }
    | "opendir" !utfw - list-start - t:fhtarget - comma - e:eqs - list-end -
        { $$ = potion_source(P, AST_ASSIGN, t, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("opendir"),
            potion_source(P, AST_LIST, PN_TUP(p5_unparen(P, e)), PN_NIL, PN_NIL, G->lineno, P->line), PN_NIL, G->lineno, P->line)), PN_NIL, PN_NIL, G->lineno, P->line), PN_NIL, G->lineno, P->line) }
    | "opendir" !utfw - t:fhtarget - comma - &{ p5_nw_push(G) } ( e:eqs &{ p5_nw_pop(1) } | &{ p5_nw_pop(0) } )
        { $$ = potion_source(P, AST_ASSIGN, t, potion_source(P, AST_EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("opendir"),
            potion_source(P, AST_LIST, PN_TUP(p5_unparen(P, e)), PN_NIL, PN_NIL, G->lineno, P->line), PN_NIL, G->lineno, P->line)), PN_NIL, PN_NIL, G->lineno, P->line), PN_NIL, G->lineno, P->line) }
    | "fileno" !utfw - list-start - "STDIN" !utfw - list-end -  { $$ = PN_AST(VALUE, PN_NUM(0)) }
    | "fileno" !utfw - list-start - "STDOUT" !utfw - list-end -  { $$ = PN_AST(VALUE, PN_NUM(1)) }
    | "fileno" !utfw - list-start - "STDERR" !utfw - list-end -  { $$ = PN_AST(VALUE, PN_NUM(2)) }
    | "fileno" !utfw - "STDIN" !utfw  { $$ = PN_AST(VALUE, PN_NUM(0)) }
    | "fileno" !utfw - "STDOUT" !utfw  { $$ = PN_AST(VALUE, PN_NUM(1)) }
    | "fileno" !utfw - "STDERR" !utfw  { $$ = PN_AST(VALUE, PN_NUM(2)) }
    # select(FH) / select FH: a bareword is a handle (select(STDOUT) was a call of a sub STDOUT)
    | "select" !utfw - list-start - h:selfh - list-end -
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("select"), PN_AST(LIST, PN_TUP(p5_named_fh(P, G->lineno, P->line, h)))))) }
    | "select" !utfw [ \t]+ h:selfh &(- (semi | '}' | !.))
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("select"), PN_AST(LIST, PN_TUP(p5_named_fh(P, G->lineno, P->line, h)))))) }
    | o:fhfn !utfw - list-start - h:fhval - list-end -
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, o, PN_AST(LIST, PN_TUP(h))))) }
    | o:fhfn !utfw - h:fhval !(- comma)
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, o, PN_AST(LIST, PN_TUP(h))))) }
    | "flock" !utfw - list-start - h:fhval - comma - n:eqs - list-end -
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("flock"), PN_AST(LIST, PN_PUSH(PN_TUP(h), p5_unparen(P, n)))))) }
    | "flock" !utfw - h:fhval - comma - n:eqs
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("flock"), PN_AST(LIST, PN_PUSH(PN_TUP(h), p5_unparen(P, n)))))) }
    | "truncate" !utfw - list-start - h:fhval - comma - n:eqs - list-end -
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("truncate"), PN_AST(LIST, PN_PUSH(PN_TUP(h), p5_unparen(P, n)))))) }
    | "truncate" !utfw - h:fhval - comma - n:eqs
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("truncate"), PN_AST(LIST, PN_PUSH(PN_TUP(h), p5_unparen(P, n)))))) }
    | o:dirop !utfw - list-start - h:fhval - list-end -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, o))) }
    | o:dirop !utfw - h:fhval !(- comma)
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, o))) }
    | "close" !utfw - list-start - h:fhval - list-end -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, PN_STR("p5close")))) }
    | "close" !utfw - h:fhval   # close FH, 'x': a named unary operator, the comma ends its operand
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, PN_STR("p5close")))) }
    # binmode(FH [, LAYER]): bytes, or the characters of a :utf8 layer; true if FH is open
    | "binmode" !utfw - list-start - h:fhval - comma - l:eqs - list-end -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST2(MSG, PN_STR("p5binmode"), PN_AST(LIST, PN_TUP(l))))) }
    | "binmode" !utfw - h:fhval - comma - l:eqs
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST2(MSG, PN_STR("p5binmode"), PN_AST(LIST, PN_TUP(l))))) }
    | "binmode" !utfw - list-start - h:fhval - list-end -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, PN_STR("p5binmode")))) }
    | "binmode" !utfw - h:fhval !(- comma)
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, PN_STR("p5binmode")))) }
    | ("read" | "sysread") !utfw - list-start - h:fhval - comma - MY? v:scalar - comma - n:eqs - comma - o:eqs - list-end -   # read(FH, my $buf, N)
        { $$ = p5_read_ast(P, G->lineno, P->line, h, v, n, o) }
    | ("read" | "sysread") !utfw - list-start - h:fhval - comma - MY? v:scalar - comma - n:eqs - list-end -
        { $$ = p5_read_ast(P, G->lineno, P->line, h, v, n, PN_NIL) }
    # read FH, $buf, LEN [, OFFSET] without parentheses (LEN and OFFSET are terms: `read F, $_, 1 and ..`)
    | ("read" | "sysread") !utfw - !'(' h:fhval - comma - MY? v:scalar - comma - n:bitshift - comma - o:bitshift -
        { $$ = p5_read_ast(P, G->lineno, P->line, h, v, n, o) }
    | ("read" | "sysread") !utfw - !'(' h:fhval - comma - MY? v:scalar - comma - n:bitshift -
        { $$ = p5_read_ast(P, G->lineno, P->line, h, v, n, PN_NIL) }
    | "syswrite" !utfw - !'(' h:fhval - comma - &{ p5_nw_push(G) } ( l:listexprs &{ p5_nw_pop(1) } | &{ p5_nw_pop(0) } )   # syswrite FH, $buf [, LEN [, OFFSET]]
        { $$ = p5_syswrite_ast(P, G->lineno, P->line, h, l) }
    | "syswrite" !utfw - list-start - h:fhval - comma - d:eqs - comma - n:eqs - comma - o:eqs - list-end -   # syswrite(FH, $buf, LEN, OFFSET)
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST2(MSG, PN_STR("p5syswrite"), PN_AST(LIST, PN_PUSH(PN_PUSH(PN_TUP(p5_unparen(P, d)), p5_unparen(P, n)), p5_unparen(P, o)))))) }
    | "syswrite" !utfw - list-start - h:fhval - comma - d:eqs - comma - n:eqs - list-end -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST2(MSG, PN_STR("p5syswrite"), PN_AST(LIST, PN_PUSH(PN_PUSH(PN_TUP(p5_unparen(P, d)), p5_unparen(P, n)), PN_AST(VALUE, PN_NIL)))))) }
    | "syswrite" !utfw - list-start - h:fhval - comma - d:eqs - list-end -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST2(MSG, PN_STR("p5syswrite"), PN_AST(LIST, PN_PUSH(PN_PUSH(PN_TUP(p5_unparen(P, d)), PN_AST(VALUE, PN_NIL)), PN_AST(VALUE, PN_NIL)))))) }
    | "sysseek" !utfw - !'(' h:fhval - comma - p:bitshift - comma - w:bitshift -   # sysseek FH, POS, WHENCE
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST2(MSG, PN_STR("p5sysseek"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_unparen(P, p)), p5_unparen(P, w)))))) }
    | "seek" !utfw - !'(' h:fhval - comma - p:bitshift - comma - w:bitshift -   # seek FH, POS, WHENCE (`seek $fh, 0, 0 or die`)
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST2(MSG, PN_STR("p5seek"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_unparen(P, p)), p5_unparen(P, w)))))) }
    | "sysseek" !utfw - list-start - h:fhval - comma - p:eqs - comma - w:eqs - list-end -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST2(MSG, PN_STR("p5sysseek"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_unparen(P, p)), p5_unparen(P, w)))))) }
    | "seek" !utfw - list-start - h:fhval - comma - p:eqs - comma - w:eqs - list-end -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST2(MSG, PN_STR("p5seek"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_unparen(P, p)), p5_unparen(P, w)))))) }
    | "tell" !utfw - !'(' h:fhval -   # tell FH / tell $fh
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, PN_STR("p5tell")))) }
    | "tell" !utfw - list-start - h:fhval - list-end -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, PN_STR("p5tell")))) }
    | "write" !utfw - list-start - h:fhval - list-end -    { $$ = p5_write_ast(P, G->lineno, P->line, h) }
    | "write" !utfw - list-start - list-end -              { $$ = p5_write_ast(P, G->lineno, P->line, PN_NIL) }
    | "write" !utfw - i:fhidup -                           { $$ = p5_write_ast(P, G->lineno, P->line, PN_AST(MSG, PN_STRCAT("*", PN_STR_PTR(i)))) }
    | "write" !utfw - i:fhid - &(semi | '}' | !. | ("if" | "unless" | "or" | "and") !utfw)   # write ff;
        { $$ = p5_write_ast(P, G->lineno, P->line, PN_AST(MSG, PN_STRCAT("*", PN_STR_PTR(i)))) }
    | "write" !utfw - !('=>' | '(')                        { $$ = p5_write_ast(P, G->lineno, P->line, PN_NIL) }
    | "formline" !utfw - list-start - p:eqs - comma - l:listexprs - list-end -   { $$ = p5_formline_ast(P, G->lineno, P->line, p5_unparen(P, p), l) }
    | "formline" !utfw - list-start - p:eqs - list-end -   { $$ = p5_formline_ast(P, G->lineno, P->line, p5_unparen(P, p), PN_NIL) }
    | "formline" !utfw - p:eqs - comma - l:listexprs      { $$ = p5_formline_ast(P, G->lineno, P->line, p5_unparen(P, p), l) }
    | "formline" !utfw - p:eqs &(- (semi | '}' | !.))     { $$ = p5_formline_ast(P, G->lineno, P->line, p5_unparen(P, p), PN_NIL) }
    | "eof" !utfw - list-start - h:fhval - list-end -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, PN_STR("p5eof")))) }
    | "eof" !utfw - h:fhname           # eof FH, ...: a bareword handle takes no list
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, PN_STR("p5eof")))) }
    | "eof" !utfw - h:fhval !(- comma)
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, PN_STR("p5eof")))) }
    | "eof" !utfw - '(' - ')' - !'=>'   # eof(): the end of the last <> file
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5argveof"), PN_AST(LIST, PN_TUP(PN_AST(MSG, PN_STR("@ARGV"))))))) }
    | "eof" !utfw - !'=>'   # no handle: the last one read
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5eofl"), PN_AST(LIST, PN_TUP0())))) }
    | r:readline            { $$ = r }
    | "scalar" !utfw - list-start - MY? l:listvar assign e2:eqs - list-end -   # scalar(my @x = LIST): the count
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST2(ASSIGN, l, e2)), PN_AST(MSG, PN_STR("length")))) }
    | "scalar" !utfw - "reverse" !utfw - list-start - x:eqs - comma - l:listexprs - list-end -      # scalar reverse(A, B): the concatenation reversed
        { PN cat = p5_cat(P, G->lineno, P->line, p5_prepend(P, x, l));
          $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(cat), PN_AST(MSG, PN_STR("p5sreverse")))) }
    | "scalar" !utfw - "reverse" !utfw - list-start - list-end -      # scalar reverse(): $_ reversed
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR("$_"))), PN_AST(MSG, PN_STR("p5sreverse")))) }
    | "scalar" !utfw - "reverse" !utfw - list-start - x:eqs - list-end -      # scalar reverse(STR)
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(p5_unparen(P, x)), PN_AST(MSG, PN_STR("p5sreverse")))) }
    | "scalar" !utfw - list-start - "reverse" !utfw - list-start - x:eqs - comma - l:listexprs - list-end - list-end -
        { PN cat = p5_cat(P, G->lineno, P->line, p5_prepend(P, x, l));
          $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(cat), PN_AST(MSG, PN_STR("p5sreverse")))) }
    | "scalar" !utfw - list-start - "reverse" !utfw - list-start - list-end - list-end -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR("$_"))), PN_AST(MSG, PN_STR("p5sreverse")))) }
    | "scalar" !utfw - list-start - "reverse" !utfw - x:eqs - list-end -      # scalar(reverse STR): string reverse
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(p5_unparen(P, x)), PN_AST(MSG, PN_STR("p5sreverse")))) }
    | "scalar" !utfw - "reverse" !utfw - !list-start x:eqs      # scalar reverse STR: string reverse
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(p5_unparen(P, x)), PN_AST(MSG, PN_STR("p5sreverse")))) }
    | "scalar" !utfw - list-start - &(hashvar - '=' ![=~>]) h:hashvar - assign e:eqs - list-end -   # scalar(%h = LIST): the count of LIST
        { $$ = p5_aasign_scalar(P, G->lineno, P->line, PN_AST(LIST, PN_TUP(h)), PN_AST(LIST, PN_TUP(e))) }
    | "scalar" !utfw - list-start - MY? l:list assign r:listrhs - list-end -   # scalar(($x, %h) = LIST): the count of LIST
        { $$ = p5_aasign_scalar(P, G->lineno, P->line, l, r) }
    | "scalar" !utfw - list-start - MY? l:list assign e:eqs - list-end -   # scalar(($x) = f()): the count of the list
        { $$ = p5_aasign_scalar(P, G->lineno, P->line, l, PN_AST(LIST, PN_TUP(e))) }
    | "scalar" !utfw - list-start - e:eqs - list-end -
        { $$ = p5_scalar_of(P, G->lineno, P->line, e) }
    | "scalar" !utfw - e:eqs
        { $$ = p5_scalar_of(P, G->lineno, P->line, e) }
    | "map" !utfw - list-start - h:anonhash - comma - l:listexprs - list-end -   # map({a => $_}, LIST): {..} before a comma is a hash
        { $$ = p5_listop(P, G->lineno, P->line, "p5map", PN_AST(BLOCK, PN_TUP(h)), l) }
    | "map" !utfw - h:anonhash - comma - l:listexprs
        { $$ = p5_listop(P, G->lineno, P->line, "p5map", PN_AST(BLOCK, PN_TUP(h)), l) }
    | "map" !utfw - b:lbblock l:listexprs
        { $$ = p5_listop(P, G->lineno, P->line, "p5map", b, l) }
    | "grep" !utfw - b:lbblock l:listexprs
        { $$ = p5_listop(P, G->lineno, P->line, "p5grep", b, l) }
    | "map" !utfw - list-start - b:lbblock - comma? - l:listexprs - list-end -
        { $$ = p5_listop(P, G->lineno, P->line, "p5map", b, l) }
    | "grep" !utfw - list-start - b:lbblock - comma? - l:listexprs - list-end -
        { $$ = p5_listop(P, G->lineno, P->line, "p5grep", b, l) }
    # map EXPR, LIST / grep EXPR, LIST: the expression is the block
    | "map" !utfw - list-start - e:eqs - comma - l:listexprs - list-end -
        { $$ = p5_listop(P, G->lineno, P->line, "p5map", PN_AST(BLOCK, PN_TUP(e)), l) }
    | "map" !utfw - e:eqs - comma - l:listexprs
        { $$ = p5_listop(P, G->lineno, P->line, "p5map", PN_AST(BLOCK, PN_TUP(e)), l) }
    | "grep" !utfw - list-start - e:eqs - comma - l:listexprs - list-end -
        { $$ = p5_listop(P, G->lineno, P->line, "p5grep", PN_AST(BLOCK, PN_TUP(e)), l) }
    | "grep" !utfw - e:eqs - comma - l:listexprs
        { $$ = p5_listop(P, G->lineno, P->line, "p5grep", PN_AST(BLOCK, PN_TUP(e)), l) }
    | "reverse" !utfw - !'(' r:range !(- comma)    # reverse 1..3: the range is the list
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(r), PN_AST(MSG, PN_STR("reverse")))) }
    | "reverse" !utfw - list-start - r1:callitem - (comma | fatcomma) - l:listexprs - list-end -   # reverse(a => 1): a hash backwards
        { PN items = potion_source(P, AST_LIST, p5_prepend(P, r1, l), PN_NIL, PN_NIL, G->lineno, P->line);
          PN f = p5_flatten_multi(P, G->lineno, P->line, items);
          $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(f), PN_AST(MSG, PN_STR("reverse")))) }
    | "reverse" !utfw - !'(' r1:callitem - (comma | fatcomma) - l:listexprs
        { PN items = potion_source(P, AST_LIST, p5_prepend(P, r1, l), PN_NIL, PN_NIL, G->lineno, P->line);
          PN f = p5_flatten_multi(P, G->lineno, P->line, items);
          $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(f), PN_AST(MSG, PN_STR("reverse")))) }
    | "join" !utfw - list-start - s1:eqs - (comma | "=>") - l:listexprs - list-end -   # join('' => @a)
        { $$ = p5_join_node(P, G->lineno, P->line, s1, l) }
    | "join" !utfw - s1:eqs - (comma | "=>") - l:listexprs
        { $$ = p5_join_node(P, G->lineno, P->line, s1, l) }
    | "pack" !utfw - list-start - s1:eqs - comma - l:listexprs - list-end -
        { $$ = p5_pack_node(P, G->lineno, P->line, s1, l) }
    | "pack" !utfw - list-start - s1:eqs - list-end -
        { $$ = p5_pack_node(P, G->lineno, P->line, s1, PN_TUP0()) }
    | "pack" !utfw - s1:eqs - comma - l:listexprs
        { $$ = p5_pack_node(P, G->lineno, P->line, s1, l) }
    | "pack" !utfw - !list-start s1:eqs !(- comma)    # pack "N": no values
        { $$ = p5_pack_node(P, G->lineno, P->line, s1, PN_TUP0()) }
    | "unpack" !utfw - !list-start s1:eqs !(- comma)    # unpack "N": of $_
        { $$ = p5_unpack_node(P, G->lineno, P->line, s1, PN_TUP(PN_AST(MSG, PN_STR("$_")))) }
    | "unpack" !utfw - list-start - s1:eqs - comma - l:listexprs - list-end -
        { $$ = p5_unpack_node(P, G->lineno, P->line, s1, l) }
    | "unpack" !utfw - s1:eqs - comma - l:listexprs
        { $$ = p5_unpack_node(P, G->lineno, P->line, s1, l) }
    | "sort" !utfw - b:lbblock l:listexprs
        { $$ = p5_listop(P, G->lineno, P->line, "p5sort", b, l) }
    # sort SUBNAME LIST / sort $subref LIST: the comparator reads $a and $b
    | "sort" !utfw - n:sortsub - l:listexprs
        { $$ = p5_listop(P, G->lineno, P->line, "p5sort", p5_sort_by(P, G->lineno, P->line, n), l) }
    | "sort" !utfw - list-start - b:lbblock l:listexprs - list-end -   # sort( { .. } LIST )
        { $$ = p5_listop(P, G->lineno, P->line, "p5sort", b, l) }
    | "sort" !utfw - list-start - n:sortsub - l:listexprs - list-end -   # sort( NAME LIST )
        { $$ = p5_listop(P, G->lineno, P->line, "p5sort", p5_sort_by(P, G->lineno, P->line, n), l) }
    | "sort" !utfw - list-start - '$' v:gid - !',' l:listexprs - list-end -
        { $$ = p5_listop(P, G->lineno, P->line, "p5sort",
                 PN_AST(BLOCK, PN_TUP(p5_callv_node(P, G->lineno, P->line, PN_AST(MSG, p5_vn(P, "$", v)), p5_sort_ab(P)))), l) }
    | "sort" !utfw - '$' v:gid - !',' l:listexprs
        { $$ = p5_listop(P, G->lineno, P->line, "p5sort",
                 PN_AST(BLOCK, PN_TUP(p5_callv_node(P, G->lineno, P->line, PN_AST(MSG, p5_vn(P, "$", v)), p5_sort_ab(P)))), l) }
    | "sort" !utfw - list-start - l:listexprs - list-end -
        { $$ = p5_listop(P, G->lineno, P->line, "p5sort", PN_NIL, l) }
    | "sort" !utfw - l:listexprs
        { $$ = p5_listop(P, G->lineno, P->line, "p5sort", PN_NIL, l) }
    | "do" !utfw - b:lbblock   { $$ = p5_do_block(P, G->lineno, P->line, b) }
    | "pos" !utfw - list-start - s:plainscalar - list-end -   { $$ = p5_pos(P, G->lineno, P->line, s) }
    | "pos" !utfw - s:plainscalar                            { $$ = p5_pos(P, G->lineno, P->line, s) }
    | "pos" !utfw - list-start - list-end -                  { $$ = p5_pos(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_"))) }
    | "pos" !utfw - &(',' | ')' | ';' | '}' | '=' !'>' | '?' | ':' | !.)  { $$ = p5_pos(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_"))) }   # bare pos: $_
    | "utf8::encode" !utfw - list-start - s:plainscalar - list-end -   { $$ = p5_utf8_inplace(P, G->lineno, P->line, s, 0) }
    | "utf8::decode" !utfw - list-start - s:plainscalar - list-end -   { $$ = p5_utf8_inplace(P, G->lineno, P->line, s, 1) }
    | "chop" !utfw - '(' - ')' -   { $$ = p5_chop(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_"))) }
    | "chop" !utfw - &(semi | '}' | FOR | FOREACH | IF | UNLESS | WHILE | UNTIL | !.)
        { $$ = p5_chop(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_"))) }
    | "chop" !utfw - '(' - MY? s:plainscalar - assign e:eqs - ')' -   { $$ = p5_chomp_assign(P, G->lineno, P->line, s, p5_unparen(P, e), "p5chop") }   # chop(my $x = EXPR)
    | "chop" !utfw - '(' - e:elemlike - ')' -   { $$ = p5_chomp_elem(P, G->lineno, P->line, e, 0) }
    | "chop" !utfw - e:elemlike                 { $$ = p5_chomp_elem(P, G->lineno, P->line, e, 0) }
    | "chop" !utfw - '(' - l:listvar - ')' -   { $$ = p5_chop(P, G->lineno, P->line, l) }
    | "chop" !utfw - l:listvar !'[' !'{' -   { $$ = p5_chop(P, G->lineno, P->line, l) }   # chop @lines
    | "chop" !utfw - '(' - s:plainscalar - comma - l:listexprs - ')' -   { $$ = p5_chop_list(P, G->lineno, P->line, s, l, 0) }   # chop($a, $b): each one
    | "chop" !utfw - '(' - s:plainscalar ')' -   { $$ = p5_chop(P, G->lineno, P->line, s) }
    | "chop" !utfw - s:plainscalar               { $$ = p5_chop(P, G->lineno, P->line, s) }
    | "chop" !utfw - '(' - p:slicepair ')' -     { $$ = p5_chop_slice(P, G->lineno, P->line, p, 0) }   # chop(@a[0, 1]): each element
    | "chop" !utfw - '(' - e:callitem - ')' -    { $$ = p5_chop_expr(P, G->lineno, P->line, e, 0) }   # chop($x .= "c")
    | "chomp" !utfw - '(' - ')' -   { $$ = p5_chomp(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_"))) }
    | "chomp" !utfw - &(semi | '}' | FOR | FOREACH | IF | UNLESS | WHILE | UNTIL | !.)
        { $$ = p5_chomp(P, G->lineno, P->line, PN_AST(MSG, PN_STR("$_"))) }
    | "chomp" !utfw - '(' - MY? s:plainscalar - assign e:eqs - ')' -   { $$ = p5_chomp_assign(P, G->lineno, P->line, s, p5_unparen(P, e), "p5chomp") }
    | "chomp" !utfw - '(' - MY? l:listvar - assign e:eqs - ')' -   # chomp(my @l = <FH>): the list assignment, then each element
        { $$ = PN_AST(BLOCK, PN_PUSH(PN_TUP(p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, l, p5_unparen(P, e)))),
                 PN_AST(EXPR, PN_TUP(p5_chomp(P, G->lineno, P->line, PN_AST(MSG, PN_S(l, 0))))))) }
    | "chomp" !utfw - '(' - e:elemlike - ')' -   { $$ = p5_chomp_elem(P, G->lineno, P->line, e, 1) }
    | "chomp" !utfw - e:elemlike                 { $$ = p5_chomp_elem(P, G->lineno, P->line, e, 1) }
    | "chomp" !utfw - '(' - l:listvar - ')' -   { $$ = p5_chomp(P, G->lineno, P->line, l) }
    | "chomp" !utfw - l:listvar !'[' !'{' -   { $$ = p5_chomp(P, G->lineno, P->line, l) }   # chomp @lines
    | "chomp" !utfw - '(' - s:plainscalar - comma - l:listexprs - ')' -   { $$ = p5_chop_list(P, G->lineno, P->line, s, l, 1) }
    | "chomp" !utfw - '(' - s:plainscalar ')' -   { $$ = p5_chomp(P, G->lineno, P->line, s) }
    | "chomp" !utfw - s:plainscalar               { $$ = p5_chomp(P, G->lineno, P->line, s) }
    | "chomp" !utfw - '(' - p:slicepair ')' -     { $$ = p5_chop_slice(P, G->lineno, P->line, p, 1) }   # chomp(@h{qw(a b)})
    | "chomp" !utfw - '(' - e:callitem - ')' -    { $$ = p5_chop_expr(P, G->lineno, P->line, e, 1) }   # chomp($x .= "\n")
    | e:blockeval              { $$ = e }
    | e:stringeval             { $$ = e }
    | c:elemchain !(- '->' - ('(' | [A-Za-z_$] | '@*' | '%*' | '@[' | '@{')) !'(' !(- (pplus | mminus))    { $$ = p5_elem_chain(P, G->lineno, P->line, c, PN_NIL) }
    | c:p5exists       { $$ = PN_AST(EXPR, c) }
    | c:p5push         { $$ = c }
    | d:p5delslice     { $$ = PN_AST(EXPR, d) }
    | c:p5splice       { $$ = c }
    | "substr" !utfw - list-start - sv:plainscalar - comma - so:eqs - comma - sl:eqs - comma - sr:eqs - list-end -
        { $$ = p5_substr4(P, G->lineno, P->line, sv, so, p5_unparen(P, sl), sr) }
    # substr($x = "ab", OFF, LEN, R): the assignment first, then the 4 argument substr of $x
    | "substr" !utfw - list-start - sv:plainscalar - assign !'=' - av:eqs - comma - so:eqs - comma - sl:eqs - comma - sr:eqs - list-end -
        { PN asg = PN_AST(EXPR, PN_TUP(PN_AST2(ASSIGN, sv, p5_unparen(P, av))));
          $$ = PN_AST(EXPR, PN_TUP(PN_AST(BLOCK, PN_PUSH(PN_TUP(asg), p5_substr4(P, G->lineno, P->line, sv, so, p5_unparen(P, sl), sr))))) }
    | c:p5delete       { $$ = PN_AST(EXPR, c) }
    | c:p5tie !(- "->") { $$ = c }   # tied(@a)->m(..) is a method call (methlhs)
    | c:p5coderef       { $$ = PN_AST(EXPR, c) }
    | c:loopctl         { $$ = PN_AST(EXPR, PN_TUP(c)) }
    | c:method  	        { $$ = PN_AST(EXPR, c) }
    # $v = if (C) {..} elsif (D) {..} else {..}: the whole chain is the value (special below took only the
    # if part and dropped the rest)
    | &(("if" | "unless") !utfw) i:ifstmt  { $$ = PN_AST(EXPR, i) }
    | m:special l:list b:block  { PN_SRC(m)->a[1] = PN_SRC(l); PN_TOUCH(m);
            PN_SRC(m)->a[2] = PN_SRC(b); PN_TOUCH(m);
            $$ = PN_AST(EXPR, PN_TUP(m)) }
    | e:q                   { $$ = PN_AST(EXPR, PN_TUPIF(e)) }
    | e:qrexp               { $$ = PN_AST(EXPR, PN_TUPIF(e)) }
    | x:rxs_ns -            { $$ = p5_subst2(P, G->lineno, PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("$_")))), x) }
    | x:rxt -               { $$ = p5_tr(P, G->lineno, PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("$_")))), x) }
    # a bare /pattern/ matches $_ (m/s here take no space: `-s \*F` is a filetest)
    | x:regexp_ns           { $$ = p5_matchval(P, G->lineno, P->line,
                                  PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("$_")))), x, 0) }
    | e:qq                  { $$ = PN_AST(EXPR, PN_TUPIF(e)) }
    | e:qx                  { $$ = PN_AST(EXPR, PN_TUPIF(e)) }
    | e:bq                  { $$ = PN_AST(EXPR, PN_TUPIF(e)) }
    | e:qw '[' - i:listexprs - ']' -      # qw(a b c)[1,2]: a slice of the words
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(EXPR, PN_TUPIF(e))), p5_sliceof(P, G->lineno, P->line, i))) }
    | e:qw                  { $$ = PN_AST(EXPR, PN_TUPIF(e)) }
    # undef $Foo::{key} / undef $::{"key"}: assign undef to a symbol-table element
    | "undef" !utfw - '$' h:gid - '::' - '{' - k:id - '}' -
        { PN chain = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", PN_STRCAT(PN_STR_PTR(h), "::")))),
                             PN_AST(LIST, PN_TUP(PN_AST(VALUE, k))));
          $$ = PN_AST(EXPR, PN_TUP(p5_elem_op(P, G->lineno, P->line, chain, "put", PN_AST(VALUE, PN_NIL)))) }
    | "undef" !utfw - '$' - '::' - '{' - k:value - '}' -
        { PN chain = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", PN_STR("::")))),
                             PN_AST(LIST, PN_TUP(k)));
          $$ = PN_AST(EXPR, PN_TUP(p5_elem_op(P, G->lineno, P->line, chain, "put", PN_AST(VALUE, PN_NIL)))) }
    # undef $h{k} / undef $a[i] / undef $r->{k}: the element is set to undef (it stays)
    | "undef" !utfw - &('$' gid - ('{' | '[' | '->')) e:elemlike - &(semi | '}' | ')' | ',' | !.)
        { $$ = PN_AST(EXPR, PN_TUP(PN_PART(e) == AST_MSG ? p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, e, PN_AST(VALUE, PN_NIL)))
                                                          : p5_elem_store(P, G->lineno, P->line, e, PN_AST(VALUE, PN_NIL)))) }
    # undef $x: assign undef to the scalar (undef alone is the value)
    | "undef" !utfw - x:scalar
        { $$ = PN_AST(EXPR, PN_TUP(p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, x, PN_AST(VALUE, PN_NIL))))) }
    | "undef" !utfw - l:listvar &(- (semi | '}' | ')' | !.))
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(ASSIGN, l, PN_AST(LIST, PN_NIL)))) }
    | "undef" !utfw - '%' n:gid '::' &(- (semi | '}' | ')' | !.)) -   # undef %Pkg::: its subs and its @ISA are gone
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5stashclear"), PN_AST(LIST, PN_TUP(p5_str_value(P, n)))))) }
    | "undef" !utfw - l:hashvar &(- (semi | '}' | ')' | !.))
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(ASSIGN, l, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(LIST, PN_NIL)), PN_AST(MSG, PN_STR("table"))))))) }
    # undef *NAME / undef *{"NAME"}: the glob's sub is removed (p5globundef)
    | "undef" !utfw - '&' n:qid -   # undef &NAME: the sub is undefined (calls die "Undefined subroutine")
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5subundef"), PN_AST(LIST, PN_TUP(p5_str_value(P, p5_qname(P, n))))))) }
    | "undef" !utfw - ('*' n:gid '::' !'{' | ('*{' | '%{') - n:gid '::' - '}') -   # undef *Pkg::, undef %{Pkg::}
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5stashclear"), PN_AST(LIST, PN_TUP(p5_str_value(P, n)))))) }
    | "undef" !utfw - '*' n:qid !'{' -
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5globundef"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, p5_qname(P, n))),
                 p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))))))) }
    | "undef" !utfw - '*{' - e:eqs - '}' -
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5globundef"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_unparen(P, e)),
                 p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))))))) }
    # a bare undef is the value (not a call that would take `// 2` as its argument)
    | "undef" !utfw - !'$' !'@' !'%' !'(' !'\\'
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NIL))) }
    # reset / reset 'X': clears the m?pat? one-time match states (all, or those
    # whose pattern begins with the argument)
    | "reset" !utfw - e:bitshift &( - (semi | '}' | ')' | !.))
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5reset"),
              PN_AST(LIST, PN_TUP(e))))) }
    | "reset" !utfw - &( - (semi | '}' | ')' | !.))
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5reset"),
              PN_AST(LIST, PN_TUP(PN_AST(VALUE, PN_NIL)))))) }
    # -e FILE -f -d -r -w -x -s -z ...: file tests, named unary operators (FILE: a string, a variable, (expr) or _)
    | '-' o:ftletter !utfw - '_' !utfw -
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5ftest"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, o)), p5_str_value(P, PN_STR("_"))))))) }
    | '-' o:ftletter !utfw - &('-' ftletter !utfw) e:bitshift      # -f -e $file: stacked, -e $file && -f _
        { $$ = PN_OP(AST_AND, e, PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5ftest"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, o)), p5_str_value(P, PN_STR("_")))))))) }
    | '-' o:ftletter !utfw - &(["'$(]) e:bitshift
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5ftest"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, o)), PN_AST(EXPR, PN_TUPIF(e))))))) }
    # -T FH / -t STDIN: an uppercase bareword is the file handle *FH (p5ftest falls back to a file of that name)
    | '-' o:ftletter !utfw - h:fhidup !(- ('(' | '->' | '::' | '=>')) -
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5ftest"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, o)), p5_str_value(P, h)))))) }
    # bare -f / -e / -d ...: no argument, the file is $_ (the default variable). The negative
    # lookaheads exclude the argument forms above (underscore, stacked, quoted/paren/var), a
    # bareword, a typeglob (*F / *F{IO}) and a glob reference (\*F); anything else (a comma, ;,
    # ), } or an operator) means the filetest stands alone.
    | '-' o:ftletter !utfw - !'_' !("-" ftletter) !('"' | "'" | '(' | '$') !IDFIRST !'*' !'\\'
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5ftest"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, o)), PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("$_"))))))))) }
    # -f *F / -f \*F / -f *F{IO}: a filetest on the filehandle (the IO slot) of the glob
    | '-' o:ftletter !utfw - ('\\' )? '*' n:qid ('{' - sl:id - '}')?
        { PN io = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5globslot"),
                  PN_AST(LIST, PN_PUSH(PN_PUSH(PN_TUP(p5_str_value(P, p5_qname(P, n))), p5_str_value(P, PN_STR(""))), p5_str_value(P, PN_STR("IO"))))))) ;
          $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5ftest"),
                  PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, o)), io))))); }
    # defined EXPR / defined(EXPR): a named unary operator, true unless undef
    | "defined" !utfw - list-start '&' dn:qid list-end -
        { $$ = PN_AST(EXPR, PN_TUP(p5_sub_exists(P, G->lineno, P->line, p5_qname(P, dn)))) }
    | "defined" !utfw - '&' dn:qid -
        { $$ = PN_AST(EXPR, PN_TUP(p5_sub_exists(P, G->lineno, P->line, p5_qname(P, dn)))) }
    | "defined" !utfw - (list-start '&' ( '{' - e:eqs - '}' | e:plainscalar ) - list-end | '&' ( '{' - e:eqs - '}' | e:plainscalar )) - !'('
        { $$ = PN_OP(AST_NEQ, PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5subref"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))), p5_unparen(P, e)))))),
                     PN_AST(VALUE, PN_NIL)) }   # defined &{"name"} / defined &$ref: the sub exists, it is not called
    | "defined" !utfw - '*{' - e:eqs - '}' !(- ('{' | '[')) -   # defined *{$name}: a symbol of the name exists
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5globexists"), PN_AST(LIST, PN_TUP(p5_unparen(P, e)))))) }
    | "defined" !utfw - list-start e:myassign list-end -    # defined(my $x = EXPR): eqs would read `my` as a function name
        { e = p5_defined_arg(P, G->lineno, P->line, e);
          $$ = PN_OP(AST_NEQ, e, PN_AST(VALUE, PN_NIL)) }
    | "defined" !utfw - list-start e:eqs list-end -
        { e = p5_defined_arg(P, G->lineno, P->line, e);
          $$ = PN_OP(AST_NEQ, p5_is_ternary(e) ? p5_cond(P, G->lineno, P->line, e) : e, PN_AST(VALUE, PN_NIL)) }
    | "defined" !utfw - e:bitshift
        { e = p5_defined_arg(P, G->lineno, P->line, e);
          $$ = PN_OP(AST_NEQ, e, PN_AST(VALUE, PN_NIL)) }
    | "defined" !utfw - &( '}' | ';' | ')' | ',' | '?' | "&&" | "||" | ("and" | "or" | "if" | "unless") !utfw | !. )   # grep { defined } LIST: defined($_)
        { $$ = PN_OP(AST_NEQ, PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("$_")))), PN_AST(VALUE, PN_NIL)) }
    | '*' n:qid '{' - sl:id - '}'      # *name{CODE}, *name{ARRAY}, ...: a slot of the glob
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5globslot"), PN_AST(LIST, PN_PUSH(PN_PUSH(PN_TUP(p5_str_value(P, p5_qname(P, n))), p5_str_value(P, PN_STR(""))), p5_str_value(P, sl)))))) }
    | '*{' - e:eqs - '}' '{' - sl:id - '}' -   # *{$fh}{IO}, *{"name"}{CODE}: a slot of the glob whose name (or handle) is computed
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5globslot"), PN_AST(LIST, PN_PUSH(PN_PUSH(PN_TUP(p5_unparen(P, e)), p5_str_value(P, PN_STR(""))), p5_str_value(P, sl)))))) }
    | '*{' - e:eqs - '}' '{' - k:eqs - '}' -   # *{$sym}{ref $r}: a computed slot name
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5globslot"), PN_AST(LIST, PN_PUSH(PN_PUSH(PN_TUP(p5_unparen(P, e)), p5_str_value(P, PN_STR(""))), p5_unparen(P, k)))))) }
    | '*{' - e:eqs - '}' - !(assign)   # *{"name"}: the glob object of a computed name (assignments to it are handled by assigndecl)
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5glob"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_unparen(P, e)), p5_str_value(P, PN_STR(""))))))) }
    | '*' s:plainscalar '{' - sl:id - '}' -   # *$sym{IO}, *$_{CODE}: the slot of the glob whose name (or handle) is in $s
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5globslot"), PN_AST(LIST, PN_PUSH(PN_PUSH(PN_TUP(s), p5_str_value(P, PN_STR(""))), p5_str_value(P, sl)))))) }
    | '*' s:plainscalar !'{' !(assign)   # *$ref / *$name: the glob of a computed name (or handle)
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5glob"), PN_AST(LIST, PN_PUSH(PN_TUP(s), p5_str_value(P, PN_STR(""))))))) }
    # A && (($x, $y) = LIST) && B, (($x) = LIST) ? .. : ..: the number of the right side's elements
    | '(' - &'(' &(balparen - '=' ![=~>]) l:list - assign r:cond-rhs - ')' - &("&&" | "||" | '?')
        { $$ = p5_aasign_count(P, G->lineno, P->line, l, r) }
    # (LIST)[INDEXES]: a list slice; one plain index is the element itself
    | &(balparen - '[') l:list - '[' - i:listexprs - ']' -
        { $$ = p5_list_slice(P, G->lineno, P->line, l, i) }
    # f(args)->{k}->(ARGS) / f()->[0]->(): call the code reference an element of the call's value holds
    | c:calllist - k:elemstep1 { $$ = k = PN_PUSH(PN_TUP(PN_AST(EXPR, c)), k) }
        ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )* arrow l:list -
        { $$ = p5_callv_node(P, G->lineno, P->line, p5_elem_chain(P, G->lineno, P->line, k, PN_NIL), l) }
    | c:calllist - k:elemstep1 { $$ = k = PN_PUSH(PN_TUP(PN_AST(EXPR, c)), k) }
        ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
        { $$ = p5_elem_chain(P, G->lineno, P->line, k, PN_NIL) }
    # f(args)->m(..)->n: methods and calls on the value of a function call (keys(%h)->length)
    | c:calllist - st:methstep { $$ = c = p5_meth_step(P, PN_TUPIF(c), st) }
        ( - st2:methstep { $$ = c = p5_meth_step(P, c, st2) } )*
        { $$ = PN_AST(EXPR, c) }
    | c:calllist		{ $$ = PN_AST(EXPR, c) }
    | &(("shift" | "pop") !utfw - "//") u:p5unary { $$ = p5_bare_unary(P, G->lineno, P->line, u) }   # shift // 7: `//` is the defined-or operator, no operand
    # named unary operator without parens binds tighter than comparison:
    # 'ord "A" == 65' is '(ord "A") == 65'
    # a named unary operator takes exactly one argument: 'int "4x", "\n"' ends at the comma
    | &( < [A-Za-z_] [A-Za-z0-9_:]* > &{ p5_unarysub(yytext, (long)strlen(yytext)) } ) c:call !'(' !'=>' !(("if" | "unless" | "while" | "until" | "for" | "foreach" | "and" | "or" | "xor" | "x" | "cmp" | "eq" | "ne" | "lt" | "gt" | "le" | "ge") !utfw) e:bitshift   # a sub with the prototype ($)
        { $$ = p5_unary_call(P, G->lineno, P->line, c, e) }
    | u:p5nunary e:bitshift
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(e), u)) }
    | n:randop !'(' !(("if" | "unless" | "while" | "until" | "for" | "foreach" | "and" | "or" | "xor" | "x" | "cmp" | "eq" | "ne" | "lt" | "gt" | "le" | "ge") !utfw) &[-+$@%0-9.a-zA-Z_] e:bitshift
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, n, PN_AST(LIST, PN_TUP(e))))) }   # rand 10, 1..5: a named unary operator, the comma ends its operand
    | &(("keys" | "values" | "each") !utfw - [%@$]) u:p5unary e:bitshift    # keys %h, "\n": the comma ends the operand
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(e), u)) }
    | &(("keys" | "values" | "each") !utfw - [A-Za-z_]) u:p5unary e:bitshift    # keys CONST_HASH, 3 / keys hash_sub, 3: a constant or sub returning a hashref is the operand, the comma ends it
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(e), u)) }
    | u:p5unary !(("if" | "unless" | "while" | "until" | "for" | "foreach" | "and" | "or" | "xor" | "x" | "cmp" | "eq" | "ne" | "lt" | "gt" | "le" | "ge") !utfw) e:bitshift !(- (comma|fatcomma))   # `$x = shift if @_`: if is the modifier, no operand
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUPIF(e), u)) }
    # bare 'shift' / 'pop' operate on @_, bare each/keys/values die, the other named unary operators on $_
    | u:p5unary
        { $$ = p5_bare_unary(P, G->lineno, P->line, u) }
    | u:p5nunary
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR("$_"))), u)) }
    # indirect object syntax: `method $obj (ARGS)`, `method Class "a", "b"`, `new Foo` (p5_indir_ok). A $obj receiver
    # needs ( or ) after it: `diag $x;` / `ok $x, "name"` of a sub the parser has not seen (test.pl) is a call
    | &( &[a-z_\200-\377] < IDFIRST utfw* > !utfw &{ p5_indir_ok(G, yytext) } ) n:id [ \t]+ r:indirrecv - l:list
        { $$ = p5_indirect(P, G->lineno, P->line, n, r, l) }
    | &( &[a-z_\200-\377] < IDFIRST utfw* > !utfw &{ p5_indir_ok(G, yytext) } ) n:id [ \t]+ r:indirrecv - &(['"] | [0-9]) l:listexprs   # a literal right after $obj is no call argument
        { $$ = p5_indirect(P, G->lineno, P->line, n, r, PN_AST(LIST, l)) }
    | &( &[a-z_\200-\377] < IDFIRST utfw* > !utfw &{ p5_indir_ok(G, yytext) } ) n:id [ \t]+ r:indirclass [ \t]+ &[$@] l:listexprs   # new Foo $x, $y
        { $$ = p5_indirect(P, G->lineno, P->line, n, r, PN_AST(LIST, l)) }
    | &( &[a-z_\200-\377] < IDFIRST utfw* > !utfw &{ p5_indir_ok(G, yytext) } ) n:id [ \t]+ r:indirclass - &(',' | ')' | semi | '}' | !.)
        { $$ = p5_indirect(P, G->lineno, P->line, n, r, PN_NIL) }
    | &( &[a-z_\200-\377] < IDFIRST utfw* > !utfw &{ p5_indir_ok(G, yytext) } ) n:id [ \t]+ r:indirrecv - &')'
        { $$ = p5_indirect(P, G->lineno, P->line, n, r, PN_NIL) }
    # name BLOCK LIST for a sub with a (&...) prototype
    | &( < [A-Za-z_] [A-Za-z0-9_]* > &{ p5_blocksub(yytext, (long)strlen(yytext)) } ) c:call - b:block - l:listexprs
        { $$ = p5_block_call(P, G->lineno, P->line, c, b, l) }
    | &( < [A-Za-z_] [A-Za-z0-9_]* > &{ p5_blocksub(yytext, (long)strlen(yytext)) } ) c:call - b:block
        { $$ = p5_block_call(P, G->lineno, P->line, c, b, PN_NIL) }
    # the first argument of a bare call may not be a statement modifier keyword: `die if 0` is the
    # modifier of the bare call, not a call of the sub if; without the guard 'if 0' was taken as
    # the argument (if is no keyword here, a bare call of a sub named if)
    # a sub with an empty prototype (a constant) takes no arguments: `A + B` is a sum
    | &( < [A-Za-z_] [A-Za-z0-9_]* > &{ p5_noargsub(yytext, (long)strlen(yytext)) } ) c:call	{ $$ = p5_bare_call(P, G->lineno, P->line, c) }
    | c:call !(("if" | "unless" | "while" | "until" | "for" | "foreach") !utfw) - &{ p5_nw_push(G) } ( l:listexprs &{ p5_nw_pop(1) } | &{ p5_nw_pop(0) } ) 	{ PN fm = PN_TUPLE_AT(c, 0);
            PN la = p5_proto_ctx(P, G->lineno, P->line, fm, l); /* the $ slots of a prototype: scalar context */
            int mc = PN_S(fm, 1) == PN_NIL && p5_macro_call(P, G->lineno, P->line, fm, p5_unparen_args(P, la)); /* NAME args: a macro call without parens */
            PN sc = mc ? PN_NIL : p5_spread_call(P, G->lineno, P->line, fm, p5_unparen_args(P, la));
            if (mc) $$ = PN_AST(EXPR, c);
            else if (sc != PN_NIL) $$ = PN_AST(EXPR, sc);
            else { PN_SRC(fm)->a[1] = PN_SRC(PN_AST(LIST, p5_pad_args(P, fm, la))); PN_TOUCH(fm);
              $$ = PN_AST(EXPR, c); } }
            ( arrow l2:list - { $$ = p5_callv_node(P, G->lineno, P->line, $$, l2) } )*   # f(1)->(2)
    | e:opexpr			{ $$ = e }
    | e:pkgword			{ $$ = PN_AST(EXPR, PN_TUP(e)) }
    | c:call			{ $$ = p5_bare_call(P, G->lineno, P->line, c) }
    | e:eatom

eatom = e:atom                  { $$ = PN_AST(EXPR, PN_TUPIF(e)) }

opexpr = c:countasg { $$ = c }   # COND ? () = EXPR : 0
    | '\\' - b:plainscalar !'[' !'{' !arrow  { $$ = p5_scalar_ref(P, G->lineno, P->line, b) }
    | '\\' '&' &"UNIVERSAL::" i:qid -   # \&UNIVERSAL::isa: a native, the sub registry has it (a bare MSG would call it)
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5subref"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, PN_STR("main"))), p5_str_value(P, i)))))) }
    | '\\' '&' i:qid - !'('  { $$ = p5_code_ref(P, G->lineno, P->line, i) }   # \&f: the sub itself (of the package; an XSUB: the registry's); \&f(..) is a reference to the call's value
    | '\\' '&' s:plainscalar - !'(' !'{' !'['   # \&$name: the sub a name in a scalar refers to (Carp.pm: \&$_ foreach @EXPORT)
        { $$ = PN_AST(EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5subref"), potion_source(P, AST_LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))), s), PN_NIL, PN_NIL, G->lineno, P->line), PN_NIL, G->lineno, P->line))) }
    | '\\' '&' '{' - e:eqs - '}' - { $$ = PN_AST(EXPR, PN_TUP(potion_source(P, AST_MSG, PN_STR("p5subref"), potion_source(P, AST_LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))), PN_AST(EXPR, PN_TUP(e))), PN_NIL, PN_NIL, G->lineno, P->line), PN_NIL, G->lineno, P->line))) }   # \&{"name"}: the sub a computed name refers tokage)
    | '\\' - MY ( l:listvar | l:hashvar )   # \my @a / \my %h: the new (empty) aggregate, which the assignment returns
        { $$ = p5_my_ref(P, l) }
    | '\\' - MY s:plainscalar   # \my $x (open(my $fh, '>', \my $buf)): declare $x, then the aliasing reference
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST(BLOCK, PN_PUSH(PN_TUP(PN_AST2(ASSIGN, s, PN_AST(VALUE, PN_NIL))), p5_scalar_ref(P, G->lineno, P->line, PN_AST(EXPR, PN_TUP(s))))))) }
    | '\\' - '(' - e:eqs - ')' -   # \(EXPR): a reference to the one value (\($x) aliases $x)
        { $$ = p5_paren_ref(P, G->lineno, P->line, e) }
    | '\\' - &'\\' e:expr		{ $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5mkvref"), PN_AST(LIST, PN_TUP(e))))) }   # \\$x: a reference to the reference
    | '\\' - e:expr		{ $$ = p5_ref_of(P, G->lineno, P->line, e) }  # \@a, \%h, \&f: the object itself (wrapped: not a count); \"str" / \f(): a reference to a copy of the value
    | "not" !utfw - e:eqs	{ $$ = PN_AST(NOT, p5_cond(P, G->lineno, P->line, e)) }   # low precedence: not $a eq $b
    | not e:expr		{ $$ = PN_AST(NOT, p5_cond(P, G->lineno, P->line, e)) }
    | bitnot e:expr		{ $$ = PN_AST(WAVY, e) }
    | '+' !'+' - e:expr		{ $$ = e }  # unary plus
    | !"--" !('-' ([1-9.] | '0' ![0-9xXbB_])) minus e:expr		{ $$ = p5_neg_ast(P, G->lineno, P->line, e) }  # -7 is one literal token
    | k:incop e:elemlike     { $$ = p5_elem_incdec(P, G->lineno, P->line, e, (int)PN_INT(k), 1) }
    | k:incop MY &('$' gid - "->") e:elemlike   # ++my $x->{foo}: a fresh $x, vivified by the store
        { $$ = p5_my_incdec(P, G->lineno, P->line, e, (int)PN_INT(k)) }
    | e:elemlike k:incop     { $$ = p5_elem_incdec(P, G->lineno, P->line, e, (int)PN_INT(k), 0) }
    | mminus e:mvalue		{ PN ti = p5_tied_incdec(P, G->lineno, P->line, e, -1, 0); $$ = ti != PN_NIL ? ti : PN_AST(EXPR, PN_TUP(PN_AST2(ASSIGN, e, PN_OP(AST_MINUS, e, PN_AST(VALUE, PN_NUM(1)))))) }   # an EXPR: a bare ASSIGN among list items is a key => value pair
    | pplus OUR - e:mvalue { p5_in_our = 0; $$ = p5_pinc(P, G->lineno, P->line, e) }   # ++our $count in an overload sub
    | mminus OUR - e:mvalue { p5_in_our = 0; $$ = PN_AST(EXPR, PN_TUP(PN_AST2(ASSIGN, e, PN_OP(AST_MINUS, e, PN_AST(VALUE, PN_NUM(1)))))) }
    | pplus e:mvalue		{ PN ti = p5_tied_incdec(P, G->lineno, P->line, e, 1, 0); $$ = ti != PN_NIL ? ti : p5_pinc(P, G->lineno, P->line, e) }   # ++e: the p5inc magic (e = e.p5inc())
    | pplus '(' - a:sets - ')'   # ++($x = "99"): assign, then increment the variable
        { $$ = p5_preinc_assign(P, G->lineno, P->line, a) }
    | "++" - STATE '$' n:gid - sep?   # ++state $x: declare the state var (init once) and increment it
        { PN decl = p5_state_decl(P, G->lineno, P->line, "$", n, PN_NIL);
          PN gv = PN_AST(MSG, p5_vn(P, "$", n));
          PN incr = PN_AST2(ASSIGN, gv, p5_pinc_send(P, G->lineno, P->line, gv));
          $$ = PN_AST(EXPR, PN_TUP(PN_AST(BLOCK, PN_PUSH(PN_TUP(decl), incr)))) }
    | '${' - ie:eqs - '}' pplus !'[' !'{' { PN dd = p5_deref(P, G->lineno, P->line, ie); $$ = PN_OP(AST_MINUS, p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, dd, PN_OP(AST_PLUS, dd, PN_AST(VALUE, PN_NUM(1))))), PN_AST(VALUE, PN_NUM(1))) }
    | '${' - ie:eqs - '}' mminus !'[' !'{' { PN dd = p5_deref(P, G->lineno, P->line, ie); $$ = PN_OP(AST_PLUS, p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, dd, PN_OP(AST_MINUS, dd, PN_AST(VALUE, PN_NUM(1))))), PN_AST(VALUE, PN_NUM(1))) }
    | d:dscalar pplus !'[' { $$ = PN_OP(AST_MINUS, p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, d, PN_OP(AST_PLUS, d, PN_AST(VALUE, PN_NUM(1))))), PN_AST(VALUE, PN_NUM(1))) }
    | d:dscalar mminus !'[' { $$ = PN_OP(AST_PLUS, p5_fix_assign(P, G->lineno, P->line, PN_AST2(ASSIGN, d, PN_OP(AST_MINUS, d, PN_AST(VALUE, PN_NUM(1))))), PN_AST(VALUE, PN_NUM(1))) }
    | e:mvalue (pplus		{ PN ti = p5_tied_incdec(P, G->lineno, P->line, e, 1, 1); $$ = ti != PN_NIL ? ti : p5_sess_var(e) ? PN_OP(AST_MINUS, PN_AST2(ASSIGN, e, PN_OP(AST_PLUS, e, PN_AST(VALUE, PN_NUM(1)))), PN_AST(VALUE, PN_NUM(1))) : PN_OP(AST_INC, e, PN_NUM(1)) }
             | mminus		{ PN ti = p5_tied_incdec(P, G->lineno, P->line, e, -1, 1); $$ = ti != PN_NIL ? ti : p5_sess_var(e) ? PN_OP(AST_PLUS, PN_AST2(ASSIGN, e, PN_OP(AST_MINUS, e, PN_AST(VALUE, PN_NUM(1)))), PN_AST(VALUE, PN_NUM(1))) : PN_OP(AST_INC, e, PN_NUM(-1)) }) {}

atom = e:quasi | e:unquote | e:anonhash | e:value | e:plist | e:anonsub | e:qw

special = < ( "foreach"|"for"|"while"|"class"|"if"|"elseif" ) > - { $$ = PN_AST(MSG, PN_STRN(yytext, yyleng)) }

#FIXME methods and indirect methods:
#   chr 101  => (expr (value (101), msg ("chr")))
#   chr(101,1) => (expr (value (101), msg ("chr") list (value 1)))
#   print chr 101 => (expr (value (101), msg ("chr"), msg ("print")))
#   obj->meth(args) => (expr (msg obj), msg (meth) list (expr args))
#TODO: if (cond) {block} => expr (if, cond, block)
# callexprs allows assignment for named args
# p5 builtins that are 0-arg methods on their argument's type, not
# lobby functions: the paren form must self-chain like the bareword
# form (length $s == $s.length), otherwise calllist builds a bare
# PN_TUP(msg) sent to the lobby and silently returns undef. Whitelisted
# per name so user-defined subs called as foo(5) keep lobby semantics.
calllist = &(("shift" | "pop") !utfw) u:p5unary - list-start - list-end -   # shift(): @_ (@ARGV outside of a sub)
           { $$ = PN_TUP(p5_bare_unary(P, G->lineno, P->line, u)) }
         | u:p5nunary - list-start - list-end -   # length(): the function of $_
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR("$_"))), u) }
         | u:p5unary - list-start e:callitem - list-end -
           { $$ = PN_PUSH(PN_TUPIF(e), u) }
         | &'&' m:name - &ampbinop   # &name eq 3: a call without arguments, the operator is not one
           { p5_qualify_call(P, m); PN_SRC(m)->a[1] = PN_SRC(PN_AST(LIST, PN_NIL)); PN_TOUCH(m); $$ = PN_TUP(m) }
         | m:name - list-start - list-end
           { p5_qualify_call(P, m); p5_autoload_call(P, m); $$ = PN_TUP(p5_empty_call(P, G->lineno, P->line, m)) }
         | m:name - l:list -
           { PN sc = (p5_qualify_call(P, m), p5_autoload_call(P, m), PN_NIL), tm = p5_toomany(P, G->lineno, P->line, m, PN_S(l, 0));   /* f(1) for sub f (): a die */
             PN pa = tm != PN_NIL ? PN_S(l, 0) : p5_proto_ctx(P, G->lineno, P->line, m, p5_call_assigns(P, m, PN_S(l, 0)));   /* f($x = 5): an assignment argument, no named one */
             if (pa != PN_S(l, 0)) { PN_SRC(l)->a[0] = PN_SRC(pa); PN_TOUCH(l); }
             int mc = tm != PN_NIL ? 0 : p5_macro_call(P, G->lineno, P->line, m, p5_unparen_args(P, PN_S(l, 0)));
             if (!mc && tm == PN_NIL) sc = p5_spread_call(P, G->lineno, P->line, m, p5_unparen_args(P, PN_S(l, 0)));
             if (tm != PN_NIL) $$ = PN_TUP(tm);
             else if (mc) $$ = PN_TUP(m);
             else if (sc != PN_NIL) $$ = sc;
             else { PN_SRC(m)->a[1] = PN_SRC(PN_AST(LIST, p5_pad_args(P, m, PN_S(l, 0)))); PN_TOUCH(m); $$ = PN_TUP(m); } }
         | m:name - list-start l:callexprs list-end -
           { PN sc = (p5_qualify_call(P, m), p5_autoload_call(P, m), PN_NIL), tm = p5_toomany(P, G->lineno, P->line, m, l);   /* f(1) for sub f (): a die */
             PN la = tm != PN_NIL ? l : p5_proto_ctx(P, G->lineno, P->line, m, p5_call_assigns(P, m, l));
             int mc = tm != PN_NIL ? 0 : p5_macro_call(P, G->lineno, P->line, m, p5_unparen_args(P, la));
             if (!mc && tm == PN_NIL) sc = p5_spread_call(P, G->lineno, P->line, m, p5_unparen_args(P, la));
             if (tm != PN_NIL) $$ = PN_TUP(tm);
             else if (mc) $$ = PN_TUP(m);
             else if (sc != PN_NIL) $$ = sc;
             else { PN_SRC(m)->a[1] = PN_SRC(PN_AST(LIST, p5_pad_args(P, m, la))); PN_TOUCH(m); $$ = PN_TUP(m); } }
         # a constant (a sub with an empty prototype) without parentheses: CONST, CONST->[1], CONST->{k}
         | &( < [A-Za-z_] [A-Za-z0-9_]* > &{ p5_noargsub(yytext, (long)strlen(yytext)) } ) m:name -
           { PN cw = p5_compile_word(P, G->lineno, P->line, m);
             if (cw != PN_NIL) $$ = PN_TUP(cw);
             else { p5_qualify_call(P, m); PN_SRC(m)->a[1] = PN_SRC(PN_AST(LIST, PN_NIL)); PN_TOUCH(m); $$ = PN_TUP(m); } }
# perl's two evals: entertry (eval BLOCK, caught die) and entereval (eval EXPR, parsed at run time).
# EXPR is a named unary operand: `eval "a", "b"` is (eval "a"), "b".
blockeval  = "eval" !utfw - b:block   { $$ = PN_AST(EXPR, PN_TUP(PN_AST3(MSG, PN_STR("p5eval"), PN_NIL, p5_eval_frame(P, G->lineno, P->line, b)))) }
stringeval = "eval" !utfw - '(' - e:eqs - ')' - { $$ = p5_evalstr_ast(P, G->lineno, P->line, e) }   # eval(EXPR) is a call: no operator after it is part of the argument
           | "eval" !utfw - !'{' v:plainscalar - '=~' - x:regexp   # eval $s =~ /re/: =~ binds tighter than the named unary
             { $$ = p5_evalstr_ast(P, G->lineno, P->line, p5_matchval(P, G->lineno, P->line, v, x, 0)) }
           | "eval" !utfw - !'{' e:bitshift { $$ = p5_evalstr_ast(P, G->lineno, P->line, p5_unparen(P, e)) }
call = m:name - { $$ = PN_TUP(p5_qualify_call(P, m)) }
# $r->[i] / $h->{k} / $r->[0]{k}: tuple [base, key1, key2, ...]
# the base is a plain scalar or an element: $r->[0], $a[0]->[1], $h{k}->{j}
elemel = b:listel { $$ = b } | b:hashel { $$ = b }
elemchain = b:scalar k:elemstep1 { $$ = k = PN_PUSH(PN_TUP(b), k) }
            ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
          | '${' - ( '(' - ')' - ',' - )* b:eqs - '}' k:elemkey { $$ = k = PN_PUSH(PN_TUP(p5_deref_ref(P, b)), k) }   # ${$ref[1]}[0]: an element of the array the block returns (${ (), $r }: the empty list items are nothing)
            ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
          # $a[0]{k} / $h{a}{b} / $a[0]->[1]: after an element the arrow between subscripts is
          # optional (one parse of the element, a second alternative on the base is exponential)
          | b:elemel k:elemstep { $$ = k = PN_PUSH(PN_TUP(b), k) }
            ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
          # [1,2]->[1] / {a=>1}->{a}: the element of an anonymous constructor
          | b:anonhash k:elemstep1 { $$ = k = PN_PUSH(PN_TUP(b), k) }
            ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
          | b:listref k:elemstep1 { $$ = k = PN_PUSH(PN_TUP(b), k) }
            ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
          # $$r[0] / ${$r}{k}: the element of the container REF points to ($r->[0])
          | '$' b:plainscalar k:elemkey { $$ = k = PN_PUSH(PN_TUP(b), k) }
            ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
          | '${' - b:plainscalar - '}' k:elemkey { $$ = k = PN_PUSH(PN_TUP(b), k) }
            ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
          # (COND ? $a : $b)->[0] / (f())->{k}: the element of the container a parenthesized expression yields
          | '(' - b:eqs - ')' - k:elemstep1 { $$ = k = PN_PUSH(PN_TUP(b), k) }
            ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
          # (map {..} @x)[0]->{a} / (LIST)[N]->[M]: a key of the element a list slice yields
          | &(balparen - '[') l:list - '[' - i:listexprs - ']' - k:elemstep { $$ = k = PN_PUSH(PN_TUP(p5_list_slice(P, G->lineno, P->line, l, i)), k) }   # the arrow between subscripts is optional
            ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
          # tied($s)->[0] = v: the element of the tie object
          | &("tied" !utfw) b:p5tie - k:elemstep1 { $$ = k = PN_PUSH(PN_TUP(b), k) }
            ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
          # shift->[0] / pop->{k}: an element of the reference shifted off @_
          | &(("shift" | "pop") !utfw - "->" - [\[{]) u:p5unary k:elemstep1 { $$ = k = PN_PUSH(PN_TUP(PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR("@_"))), u))), k) }
            ( k2:elemstep { $$ = k = PN_PUSH(k, k2) } )*
dscalar = '$' b:plainscalar { $$ = p5_deref(P, G->lineno, P->line, b) }
        | '$' d:dscalar { $$ = p5_deref(P, G->lineno, P->line, d) }
        | '$' '${' - e:eqs - '}' - !'[' !'{' { $$ = p5_deref(P, G->lineno, P->line, p5_deref(P, G->lineno, P->line, e)) }   # $${ $r }: ${ ${ $r } }
plainscalar = < '$' i:gid > - { $$ = PN_AST(MSG, p5_vn(P, "$", i)) }
elemstep1 = arrow k:elemkey { $$ = k }
elemstep = arrow? k:elemkey { $$ = k }
elemkey = '[' - i:eqs - ']' -  { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(i), PN_AST(MSG, PN_STR("p5ixmark")))) }
        | '{' - k:id - '}' -   { $$ = PN_AST(VALUE, k) }
        | '{' - k:eqs - '}' -  { $$ = k }
anonhash = !('{' - '{') '{' - s:listexprs - '}' -  { $$ = p5_anonhash(P, G->lineno, P->line, s) }
         | '{' - '}' -                { $$ = p5_anonhash(P, G->lineno, P->line, PN_NIL) }

# $cb->(args): call the closure in $cb. Same shape as a call of a local
# (MSG "$cb" with an arg LIST), which compile.c turns into
# getlocal/self/args/call.
p5coderef = k:p5coderef0 { $$ = k }
            ( arrow? l2:list - { $$ = k = PN_TUP(p5_callv_node(P, G->lineno, P->line, PN_AST(EXPR, k), l2)); }   # $f->()(2): the arrow is optional between subscripts
            | arrow kk:elemkey { $$ = k = PN_TUP(p5_elem_chain(P, G->lineno, P->line, PN_PUSH(PN_TUP(PN_AST(EXPR, k)), kk), PN_NIL)); } )*   # sub {..}->()->[3]
p5coderef0 = s:scalar arrow l:list -
            { if (PN_PART(s) == AST_MSG && p5_call_args(P, G->lineno, P->line, l) == l) { PN_SRC(s)->a[1] = PN_SRC(l); PN_TOUCH(s); $$ = PN_TUP(s); }
              else $$ = PN_TUP(p5_callv_node(P, G->lineno, P->line, s, l)) }
          | s:hashel (arrow | &'(') l:list -     # $h{cb}->(..) / $h{cb}(..)
            { $$ = PN_TUP(p5_callv_node(P, G->lineno, P->line, PN_AST(EXPR, PN_TUP(s)), l)); }
          | s:listel (arrow | &'(') l:list -
            { $$ = PN_TUP(p5_callv_node(P, G->lineno, P->line, PN_AST(EXPR, PN_TUP(s)), l)); }
          # &$c(ARGS) / &{$c}(ARGS) / &$c: call the code reference
          | '&' s:plainscalar l:list -
            { $$ = PN_TUP(p5_callv_node(P, G->lineno, P->line, PN_AST(EXPR, PN_TUP(s)), l)) }   # p5callv: a code ref, or a string naming a sub
          | '&{' - s:plainscalar - '}' - l:list -
            { $$ = PN_TUP(p5_callv_node(P, G->lineno, P->line, PN_AST(EXPR, PN_TUP(s)), l)) }
          | '&{' - e:eqs - '}' - l:list -
            { $$ = PN_TUP(p5_callv_node(P, G->lineno, P->line, e, l)) }
          | '&{' - e:eqs - '}' - &(semi | '}' | !. | ')' | ',')       # &{$c}; / is(&{$c}, ..): calls with the current @_
            { $$ = PN_PUSH(PN_TUP(e), PN_AST2(MSG, PN_STR("p5callv"), PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("@_")))))))) }
          | s:anonsub - arrow l:list -     # sub { ... }->(ARGS)
            { $$ = PN_TUP(p5_callv_node(P, G->lineno, P->line, s, l)) }
          | c:elemchain - ('->' -)? l:list -
            { $$ = PN_TUP(p5_callv_node(P, G->lineno, P->line, p5_elem_chain(P, G->lineno, P->line, c, PN_NIL), l)) }
          | &(balparen - '[') l:list - '[' - i:listexprs - ']' - arrow? - ca:list -   # (sub {..})[0](ARGS) / ->(ARGS): call the element of a list slice
            { $$ = PN_TUP(p5_callv_node(P, G->lineno, P->line, p5_list_slice(P, G->lineno, P->line, l, i), ca)) }
          | '&' i:id - !'(' &(semi | '}' | !. | ')')       # &name; calls name with the current @_
            { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, i)),
                     PN_AST2(MSG, PN_STR("p5callv"),
                       PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("@_")))))))) }
          | '&' !("next::" | "maybe::next::" | "SUPER::") i:qid - !'(' &(semi | '}' | !. | ')')       # &Carp::croak; (File/Path.pm): the sub of the registry with the current @_
            { $$ = PN_PUSH(PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5subcode"),
                     PN_AST(LIST, PN_PUSH(PN_TUP(p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main"))), p5_str_value(P, i))))))),
                     PN_AST2(MSG, PN_STR("p5callv"), PN_AST(LIST, PN_TUP(PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("@_"))))))))
            }
          | '&' s:plainscalar - &(semi | '}' | !. | ')' | ',')
            { PN_SRC(s)->a[1] = PN_SRC(PN_AST(LIST, PN_NIL)); PN_TOUCH(s); $$ = PN_TUP(s) }
ampbinop = ("eq" | "ne" | "lt" | "gt" | "le" | "ge" | "cmp" | "x") !utfw | [.=!<>+*/?|^~] | '-' ![a-zA-Z]   # an operator after &name: no argument list
# exists $h{k} / exists $h->{k}: table "exists" method
p5exists = "exists" !utfw - '(' - x:p5existsx - ')' - { $$ = x }   # exists($h{k}): the same forms in parentheses
         | "exists" !utfw - x:p5existsx { $$ = x }
p5existsx = '&' sn:qid -
           { $$ = PN_TUP(p5_sub_exists(P, G->lineno, P->line, p5_qname(P, sn))) }
         | c:elemchain
           { $$ = PN_TUP(p5_elem_op(P, G->lineno, P->line, c, "p5exists", PN_NIL)) }
         | '$' h:gid - '[' - i:eqs - ']' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", h))),
                          PN_AST2(MSG, PN_STR("p5exists"), PN_AST(LIST, PN_TUP(p5_index(P, i))))) }
         | '$' h:id - '{' - k:value - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", h))),
                          PN_AST2(MSG, PN_STR("exists"), PN_AST(LIST, PN_TUP(k)))) }
         | '$' h:id - '{' - k:id - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", h))),
                          PN_AST2(MSG, PN_STR("exists"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k))))) }
         | stn:stashname stk:stashkey   # exists $Foo::{name}: a glob of the name with a sub, or a package variable
           { $$ = PN_TUP(PN_AST2(MSG, PN_STR("p5globexists"), PN_AST(LIST, PN_TUP(p5_stash_name(P, G->lineno, P->line, stn, stk))))) }
         | '$' h:gid - '::' - '{' - k:value - '}' -   # exists $Foo::{key}
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", PN_STRCAT(PN_STR_PTR(h), "::")))),
                          PN_AST2(MSG, PN_STR("exists"), PN_AST(LIST, PN_TUP(k)))) }
         | '$' h:gid - '::' - '{' - k:id - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", PN_STRCAT(PN_STR_PTR(h), "::")))),
                          PN_AST2(MSG, PN_STR("exists"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k))))) }
         | '$' - '::' - '{' - k:value - '}' -         # exists $::{"key"}
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", PN_STR("::")))),
                          PN_AST2(MSG, PN_STR("exists"), PN_AST(LIST, PN_TUP(k)))) }
         | '$' - '::' - '{' - k:id - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", PN_STR("::")))),
                          PN_AST2(MSG, PN_STR("exists"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k))))) }
         | '$^H' '{' - k:value - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR("%^H"))), PN_AST2(MSG, PN_STR("exists"), PN_AST(LIST, PN_TUP(k)))) }
         | '$^H' '{' - k:id - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR("%^H"))), PN_AST2(MSG, PN_STR("exists"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k))))) }
# push/unshift @a, LIST: one push/unshift send per item, chained
pushop = < ("push" | "unshift") > !utfw - { $$ = PN_STRN(yytext, yyleng) }
p5push = o:pushop list-start - a:listvar - list-end -
           { $$ = p5_push(P, G->lineno, P->line, o, a, PN_TUP0()) }
       | o:pushop list-start - a:listvar - (comma | fatcomma) - l:listexprs - list-end -
           { $$ = p5_push(P, G->lineno, P->line, o, a, l) }
       | o:pushop a:listvar - (comma | fatcomma) - l:listexprs   # push @a => LIST: => is a comma here
           { $$ = p5_push(P, G->lineno, P->line, o, a, l) }
       | o:pushop a:listvar - &(semi | ')' | '}' | !.)   # push @a;: no elements, a tied array still gets PUSH
           { $$ = p5_push(P, G->lineno, P->line, o, a, PN_TUP0()) }
       | o:pushop list-start - r:plainscalar - list-end -   # push($aref): perl 5.14-5.22 autoderef (like splice)
           { $$ = p5_push(P, G->lineno, P->line, o, PN_AST(EXPR, PN_PUSH(PN_TUP(r), PN_AST(MSG, PN_STR("p5aref")))), PN_TUP0()) }
       | o:pushop list-start - r:plainscalar - (comma | fatcomma) - l:listexprs - list-end -
           { $$ = p5_push(P, G->lineno, P->line, o, PN_AST(EXPR, PN_PUSH(PN_TUP(r), PN_AST(MSG, PN_STR("p5aref")))), l) }
# splice(@a, OFF [, LEN [, LIST]]): in place, the value is the removed elements
splice-rest = comma - l:eqs - comma - r:listexprs { $$ = PN_PUSH(PN_PUSH(PN_TUP(p5_unparen(P, l)), PN_AST(EXPR, PN_TUP(PN_AST(LIST, r)))), PN_NIL) }
            | comma - l:eqs { $$ = PN_PUSH(PN_PUSH(PN_TUP(p5_unparen(P, l)), PN_AST(VALUE, PN_NIL)), PN_AST(VALUE, PN_NIL)) }
            | '' { $$ = PN_PUSH(PN_PUSH(PN_TUP(PN_AST(VALUE, PN_NIL)), PN_AST(VALUE, PN_NIL)), PN_AST(VALUE, PN_NIL)) }
p5splice = "splice" !utfw - list-start - a:listvar - comma - o:eqs - t:splice-rest list-end -
           { $$ = p5_splice_ast(P, G->lineno, P->line, a, o, t) }
         | "splice" !utfw - a:listvar - comma - o:eqs - t:splice-rest
           { $$ = p5_splice_ast(P, G->lineno, P->line, a, o, t) }
         | "splice" !utfw - list-start - a:plainscalar - comma - o:eqs - t:splice-rest list-end -   # splice($aref, ..): perl 5.14-5.22 autoderef
           { $$ = p5_splice_ast(P, G->lineno, P->line, a, o, t) }
         | "splice" !utfw - list-start - a:listvar - list-end -
           { $$ = p5_splice_ast(P, G->lineno, P->line, a, PN_AST(VALUE, PN_ZERO), PN_PUSH(PN_PUSH(PN_TUP(PN_AST(VALUE, PN_NIL)), PN_AST(VALUE, PN_NIL)), PN_AST(VALUE, PN_NIL))) }
         | "splice" !utfw - a:listvar - &(semi | '}' | !. | ')')
           { $$ = p5_splice_ast(P, G->lineno, P->line, a, PN_AST(VALUE, PN_ZERO), PN_PUSH(PN_PUSH(PN_TUP(PN_AST(VALUE, PN_NIL)), PN_AST(VALUE, PN_NIL)), PN_AST(VALUE, PN_NIL))) }
p5delslice = "delete" !utfw - LOCAL p:slicepair   # delete local @h{LIST} / @a[LIST]: every element localized, then deleted
           { PN so;
             p5_local_note_item(P, p5_slice(P, G->lineno, P->line, PN_TUPLE_AT(p, 0), PN_TUPLE_AT(p, 1)));
             so = p5_slice_op(P, G->lineno, P->line, PN_TUPLE_AT(p, 0), PN_TUPLE_AT(p, 1), PN_NIL);
             { PN items = PN_S(so, 0), msg = PN_TUPLE_AT(items, PN_TUPLE_LEN(items) - 1);
               PN_SRC(msg)->a[0] = PN_SRC(PN_STR("p5slicedel")); PN_TOUCH(msg); }
             $$ = PN_TUP(so) }
         | "delete" !utfw - p:slicepair
           { PN so = p5_slice_op(P, G->lineno, P->line, PN_TUPLE_AT(p, 0), PN_TUPLE_AT(p, 1), PN_NIL);
             PN items = PN_S(so, 0), msg = PN_TUPLE_AT(items, PN_TUPLE_LEN(items) - 1);
             PN_SRC(msg)->a[0] = PN_SRC(PN_STR("p5slicedel")); PN_TOUCH(msg);
             $$ = PN_TUP(so) }
# delete $h{key}: send "delete" (removes key, returns the old value) to %h
# tie VAR, CLASS, LIST / tied VAR / untie VAR: the variable holds a Tie object (lib/p5/p5tie.c)
# tie %$r / @{$r}: the reference variable itself holds the tie object (p5_tie_kind gives the kind, the name is not tracked)
tvar = < '$' i:gid > -  { p5_tie_kind = 0; $$ = PN_AST(MSG, p5_vn(P, "$", i)) }
     | '%' '$' i:gid - { p5_tie_kind = '%'; $$ = PN_AST(MSG, p5_vn(P, "$", i)) }
     | '%{' - '$' i:gid - '}' - { p5_tie_kind = '%'; $$ = PN_AST(MSG, p5_vn(P, "$", i)) }
     | '@' '$' i:gid - { p5_tie_kind = '@'; $$ = PN_AST(MSG, p5_vn(P, "$", i)) }
     | '@{' - '$' i:gid - '}' - { p5_tie_kind = '@'; $$ = PN_AST(MSG, p5_vn(P, "$", i)) }
     | v:listvar { p5_tie_kind = 0; $$ = v }
     | v:hashvar { p5_tie_kind = 0; $$ = v }
     | '(' - v:tvar ')' - { $$ = v }   # tie my($x), ..
tiedel = v:listel { $$ = v } | v:hashel { $$ = v }   # tied $a[0] / tied $h{k}: the element has no tie of its own, so undef
p5tie = "tie" !utfw - '(' - MY? v:tvar - (comma | fatcomma) - (cls:fatkey - fatcomma | cls:eqs - comma) - a:listexprs - ')' -
        { $$ = p5_tie_ast(P, G->lineno, P->line, v, cls, a) }
      | "tie" !utfw - '(' - MY? v:tvar - (comma | fatcomma) - cls:eqs - ')' -
        { $$ = p5_tie_ast(P, G->lineno, P->line, v, cls, PN_NIL) }
      | "tie" !utfw - MY? v:tvar - (comma | fatcomma) - (cls:fatkey - fatcomma | cls:eqs - comma) - a:listexprs
        { $$ = p5_tie_ast(P, G->lineno, P->line, v, cls, a) }
      | "tie" !utfw - MY? v:tvar - (comma | fatcomma) - (cls:fatkey - fatcomma | cls:eqs)
        { $$ = p5_tie_ast(P, G->lineno, P->line, v, cls, PN_NIL) }
      | "tied" !utfw - v:tiedel
        { $$ = p5_fcall(P, G->lineno, P->line, "p5tobj", PN_TUP(v)) }
      | "tied" !utfw - '(' - v:tvar - ')' -
        { $$ = p5_fcall(P, G->lineno, P->line, "p5tobj", PN_TUP(v)) }
      | "tied" !utfw - v:tvar
        { $$ = p5_fcall(P, G->lineno, P->line, "p5tobj", PN_TUP(v)) }
      | "untie" !utfw - '(' - v:tvar - ')' -
        { $$ = p5_untie_ast(P, G->lineno, P->line, v) }
      | "untie" !utfw - v:tvar
        { $$ = p5_untie_ast(P, G->lineno, P->line, v) }
p5delete = "delete" !utfw - LOCAL l:localelem   # delete local $h{k} / $a[i]: saved at the block start, restored at its end
           { p5_local_note(P, l); $$ = p5_delete_local(P, l) }
         | "delete" !utfw - stn:stashname stk:stashkey   # delete $Pkg::{name}: the glob (its sub) is gone
           { $$ = PN_TUP(PN_AST2(MSG, PN_STR("p5globundef"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_stash_name(P, G->lineno, P->line, stn, stk)), p5_str_value(P, PN_STR("")))))) }
         | "delete" !utfw - c:elemchain
           { $$ = PN_TUP(p5_elem_op(P, G->lineno, P->line, c, "p5delete", PN_NIL)) }
         | "delete" !utfw - '$' h:gid - '[' - i:eqs - ']' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", h))),
                          PN_AST2(MSG, PN_STR("p5delete"), PN_AST(LIST, PN_TUP(p5_index(P, i))))) }
         | "delete" !utfw - '$' h:id - '{' - k:value - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", h))),
                          PN_AST2(MSG, PN_STR("delete"), PN_AST(LIST, PN_TUP(k)))) }
         | "delete" !utfw - '$' h:id - '{' - k:id - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", h))),
                          PN_AST2(MSG, PN_STR("delete"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k))))) }
         | "delete" !utfw - '$' h:gid - '::' - '{' - k:value - '}' -   # delete $Foo::{key}
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", PN_STRCAT(PN_STR_PTR(h), "::")))),
                          PN_AST2(MSG, PN_STR("delete"), PN_AST(LIST, PN_TUP(k)))) }
         | "delete" !utfw - '$' h:gid - '::' - '{' - k:id - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", PN_STRCAT(PN_STR_PTR(h), "::")))),
                          PN_AST2(MSG, PN_STR("delete"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k))))) }
         | "delete" !utfw - '$' - '::' - '{' - k:value - '}' -         # delete $::{"key"}
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", PN_STR("::")))),
                          PN_AST2(MSG, PN_STR("delete"), PN_AST(LIST, PN_TUP(k)))) }
         | "delete" !utfw - '$' - '::' - '{' - k:id - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "%", PN_STR("::")))),
                          PN_AST2(MSG, PN_STR("delete"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k))))) }
         | "delete" !utfw - '$^H' '{' - k:value - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR("%^H"))), PN_AST2(MSG, PN_STR("delete"), PN_AST(LIST, PN_TUP(k)))) }
         | "delete" !utfw - '$^H' '{' - k:id - '}' -
           { $$ = PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR("%^H"))), PN_AST2(MSG, PN_STR("delete"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k))))) }
# obj->m1(args)->m2->m3(args): one send per step. Name->new(k => v) of a known
# class is the constructor call Name(args) (p5_class_new).
# postfix dereference: $r->@*, $h->%*, $r->$#*, $r->@[LIST], $h->@{LIST}
methstep = arrow '@*' -             { $$ = PN_AST(MSG, PN_STR("p5aref")) }
       | arrow '%*' -               { $$ = PN_AST(MSG, PN_STR("p5href")) }
       | arrow '$#*' -              { $$ = PN_AST(MSG, PN_STR("p5lastidx")) }
       | arrow '@[' - l:listexprs - ']' -  { $$ = p5_sliceof(P, G->lineno, P->line, l) }
       | arrow '@{' - l:listexprs - '}' -  { $$ = p5_sliceof(P, G->lineno, P->line, l) }
       | arrow '$' n:gid - l:list -      # $o->$name(args): the method name (or code) is in $name
         { $$ = PN_AST3(MSG, PN_STR("p5dyn"), l, PN_AST(MSG, p5_vn(P, "$", n))) }
       | arrow '$' n:gid -
         { $$ = PN_AST3(MSG, PN_STR("p5dyn"), PN_NIL, PN_AST(MSG, p5_vn(P, "$", n))) }
       | arrow '${' - e:eqs - '}' - l:list -   # $o->${ \"name" }(args): the method name a reference points to
         { $$ = PN_AST3(MSG, PN_STR("p5dyn"), l, p5_deref(P, G->lineno, P->line, e)) }
       | arrow '${' - e:eqs - '}' -
         { $$ = PN_AST3(MSG, PN_STR("p5dyn"), PN_NIL, p5_deref(P, G->lineno, P->line, e)) }
       | arrow l:list -                     # $o->m(1)->(2): call the code a method returned
         { $$ = PN_AST2(MSG, PN_STR("p5callstep"), l) }
       | arrow m:name - l:list -
         { PN_SRC(m)->a[1] = PN_SRC(l); PN_TOUCH(m); $$ = m }
       | arrow m:name -
         { $$ = m }
method = v:methlhs - st:methstep
         { PN nw = p5_class_new(P, G->lineno, P->line, v, st);
           $$ = v = nw != PN_NIL ? PN_TUP(nw) : p5_meth_step(P, PN_TUPIF(p5_meth_recv(P, v)), st) }
         ( - st2:methstep { $$ = v = p5_meth_step(P, v, st2) } )*

name = "CORE::" < ("fc" | "lcfirst" | "ucfirst" | "lc" | "uc") > !utfw - { $$ = PN_AST(MSG, PN_STRN(yytext, yyleng)) }   # CORE::fc(..): the builtin
     | "main::" !':' m:qid - !'::' { $$ = PN_AST(MSG, m) }   # main::f(..): main-package subs are registered unqualified
    # do subname(..) / do $subref(..) are syntax errors since perl 5.20 (no call of `do`: the parse fails); do CORE() is a do FILE
    | !keyword !('v' [0-9]+ ('.' [0-9] | !utfw !(- '=>'))) !("do" !utfw - !(("CORE" | "qq" | "qw" | "qx" | "qr" | "q" | "m" | "s" | "tr" | "y") !utfw) '$'? IDFIRST utfw* ('::' utfw+)* - '(') m:qid -      { $$ = PN_AST(MSG, m) }   # v5.10: a v-string, not the call v5 .10
    | "::" !':' m:qid -     { $$ = PN_AST(MSG, m) }  # ::name is main::name; main-package subs are registered unqualified, so the plain name (a current-package sub of the same name, if any, still wins via p5_qualify_call)
     # &foo(...) / &foo: a call of the sub foo (subs are defined without the sigil)
     | '&' "main::" !':' m:qid -  { $$ = p5_amp_note(P, PN_AST(MSG, m)) }
     | !keyword '&' m:qid -  { $$ = p5_amp_note(P, PN_AST(MSG, m)) }
     | '&' < '::' IDFIRST utfw* ('::' utfw+)* > -   # &::is(...): ::name is a sub of the main package,
       { $$ = PN_AST(MSG, PN_STRN(yytext + 2, yyleng - 2)) }   # registered under its plain name
     | !keyword m:funcvar - { $$ = PN_AST(MSG, m) }

#listref-items = i1:listref-item     { $$ = i1 = PN_TUP(i1) }
#            (sep i2:listref-item { $$ = i1 = PN_PUSH(i1, i2) })*
#             sep?
#           | ''               { $$ = PN_NIL }
#
# TODO: unquoted lists
#listref-item = m:msg t:list v:loose { $$ = PN_AST3(LICK, m, v, t) }
#          | m:msg t:list { $$ = PN_AST3(LICK, m, PN_NIL, t) }
#          | m:msg v:loose t:list { $$ = PN_AST3(LICK, m, v, t) }
#          | m:msg v:loose { $$ = PN_AST2(LICK, m, v) }
#          | m:msg         { $$ = PN_AST(LICK, m) }

hash-item = k:value - (fatcomma|comma) v:atom { $$ = PN_AST2(ASSIGN, k, v) }
          | k:unquoted - fatcomma v:atom      { $$ = PN_AST2(ASSIGN, PN_AST(VALUE, k), v) }
hash-items = i1:hash-item      { $$ = i1 = PN_TUP(i1) }
            (sep i2:hash-item  { $$ = i1 = PN_PUSH(i1, i2) })*
             sep?
           | ''                { $$ = PN_NIL }

#loose = value
#      | v:unquoted { $$ = PN_AST(VALUE, v) }
#
# anonymous sub, w or w/o proto (aka list)
#sub = SUB n:arg-name - t:list? b:block       { $$ = PN_AST2(ASSIGN, n, PN_AST2(PROTO, t, b)) }
# the print/say verb of 'print STDERR ...' as the message to send: eprint / eprintln
fhop = "print" !utfw { $$ = PN_STR("eprint") } | "say" !utfw { $$ = PN_STR("eprintln") }
# file handles: a bareword FH is the lobby global "*FH", a lexical one is a scalar
splitpat = x:regexp - { p5_re_g = 0; $$ = x }
         | e:eqs - { $$ = p5_split_awk(P, G->lineno, P->line, e) }
fhid = < IDFIRST utfw* ('::' IDFIRST utfw*)* > !utfw !'::' { $$ = PN_STRN(yytext, yyleng) }   # FH, foo::bar
fhname = i:fhid - { $$ = PN_AST(MSG, PN_STRCAT("*", PN_STR_PTR(i))) }
selfh = !("undef" !utfw) < IDFIRST utfw* ('::' IDFIRST utfw*)* > !utfw !(- ('(' | '->' | '::'))
        { PN nm = PN_STRN(yytext, yyleng); $$ = PN_AST(MSG, PN_STRCAT("*", PN_STR_PTR(nm))) }
fhval = fhname | scalar
fhfn = "fileno" { $$ = PN_STR("fileno") } | "getc" { $$ = PN_STR("getc") }
dirop = "readdir" { $$ = PN_STR("p5readdir") } | "closedir" { $$ = PN_STR("p5closedir") } | "rewinddir" { $$ = PN_STR("p5rewinddir") }
fhtarget = i:listel &(- (comma | fatcomma)) { $$ = i } | i:hashel &(- (comma | fatcomma)) { $$ = i }   # open($fh[0], ..) / open($h{k}, ..)
         | MY i:scalar { $$ = i } | OUR { p5_in_our = 1; } i:scalar { p5_in_our = 0; $$ = i } | i:scalar { $$ = p5_symfh_note(P, i) }
         | LOCAL i:scalar { p5_local_note_of(P, i); $$ = i }   # open(local $f, ..): the global, restored at the block end
         | &( < IDFIRST utfw* ('::' IDFIRST utfw*)* > &{ p5_fh_note(yytext) } ) fhname
         | ['"] < [A-Za-z0-9_]+ ('::' [A-Za-z0-9_]+)* > ['"] - &comma   # open "12", ..: a string names the handle
           { $$ = PN_AST(MSG, PN_STRCAT("*", PN_STR_PTR(PN_STRN(yytext, yyleng)))) }
# the handle of 'print FH LIST': a bareword, {$fh}, or a scalar followed by the list
fhidup = < [A-Z_] [A-Z0-9_]* > !utfw { $$ = PN_STRN(yytext, yyleng) }
fhprint = i:fhidup &(space+ ([\"'$@\\(] | !(("if" | "unless" | "for" | "foreach" | "while" | "until" | "and" | "or" | "xor" | "x" | "eq" | "ne" | "lt" | "gt" | "le" | "ge" | "cmp") !utfw) [a-zA-Z_]))
            { $$ = PN_AST(MSG, PN_STRCAT("*", PN_STR_PTR(i))) }
        | i:fhid &{ p5_fh_known(yytext) } &(space+ [\"']) { $$ = PN_AST(MSG, PN_STRCAT("*", PN_STR_PTR(i))) }
        | '{' - s:scalar - '}' - { $$ = s }
        | s:scalar &([\"'$@\\] | &{ G->pos > 0 && isspace((unsigned char)G->buf[G->pos - 1]) } !(("if" | "unless" | "for" | "foreach" | "while" | "until" | "and" | "or" | "xor" | "x" | "eq" | "ne" | "lt" | "gt" | "le" | "ge" | "cmp" | "isa") !utfw) [a-zA-Z_]) { $$ = s }   # print $fh uc($x), pack(..): a word after the variable
readline = '<>' - { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5argvread"), PN_AST(LIST, PN_TUP(PN_AST(MSG, PN_STR("@ARGV"))))))) }
        | '<' h:fhval '>' -
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, PN_STR("p5readline")))) }
        | "readline" !utfw - ( list-start - h:rlarg - list-end | h:rlarg ) -   # readline(FH) / readline(*FH) / readline($fh)
        { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(h), PN_AST(MSG, PN_STR("p5readline")))) }
        | '<' < [-A-Za-z0-9_./~*?\[\]{}, ]+ > '>' &{ p5_globchars(yytext) } -   # <*.c> / <op/*> / <a b>: a file glob
        { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("glob"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, PN_STRN(yytext, yyleng))))))) }
rlarg = '*' i:fhid - { $$ = PN_AST(MSG, PN_STRCAT("*", PN_STR_PTR(i))) }
      | i:fhidup - &(list-end | sep | '}' | ')' | ';') { $$ = PN_AST(MSG, PN_STRCAT("*", PN_STR_PTR(i))) }
      | e:eqs { $$ = e }
local-mark = '' { p5_local_blockstart(P); }
repl-mark = '' { if (p5_repl) p5_local_blockstart(P); }   # the input of p2 -d is one scope: `local` is restored at its end
# `{ ... }` bodies of if/while/sub/do/eval/...: a block, never an anonymous hash, so a list may end it without a semicolon
block = &{ p5_bm_hit(G, 0) } | &{ p5_bm_begin(G, 0) } ( blockraw &{ p5_bm_done(G, 1) } | &{ p5_bm_done(G, 0) } )
blockraw = &{ p5_lb(1) } ( b:blockbody &{ p5_lb(-1) } { $$ = b } | &{ p5_lb_fail() } )
lbblock = b:block { $$ = b }
# the body alone: a bare `{` at the start of a statement is a block or an anonymous hash (perl guesses), so no flag
blockbody = block-start local-mark pkg-mark s:statements - block-end
        { p5_pkg_restore(); $$ = PN_AST(BLOCK, p5_local_blockend(P, G->lineno, P->line, s)) }
pkg-mark = '' { p5_pkg_save(); }   # `{ package Foo; .. }`: the package ends with the block (the subs after it are main's again)
# raw balanced-brace capture for use p6 { ... }; does not parse content.
# syntax-block-inner recurses without touching G->begin/G->end so the
# outer < > capture is not corrupted by inner braces.
syntax-block = '{' < syntax-block-inner > '}'
    { $$ = PN_STRN(yytext, yyleng) }
syntax-block-inner = (syntax-block-braced | !'}' .)*
syntax-block-braced = '{' syntax-block-inner '}'
list = list-start s:listexprs - list-end      { $$ = PN_AST(LIST, s) }
     | list-start list-end                    { $$ = PN_AST(LIST, PN_NIL) }
# a parenthesized term: a bare assignment item is an assignment, not a named argument (call arguments use `list`)
plist = list-start s:listexprs - list-end     { $$ = PN_AST(LIST, p5_list_assigns(P, s)) }
      | list-start list-end                   { $$ = PN_AST(LIST, PN_NIL) }
# [ ... ] is the list sent 'clone' (a fresh array): the extra EXPR keeps
# p5_unparen / p5_flatten1 from treating a one-element [x] as plain (x)
listref = listref-start s:listexprs - listref-end
          { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(p5_list_items(P, G->lineno, P->line, s)), PN_AST(MSG, PN_STR("clone")))) }
     | listref-start listref-end
          { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(LIST, PN_NIL)), PN_AST(MSG, PN_STR("clone")))) }
hash = hash-start h:hash-items - hash-end     { $$ = PN_AST(LIST, h) }
     | hash-start hash-end                    { $$ = PN_AST(LIST, PN_NIL) }

#path = '/' < utfw+ > - { $$ = PN_STRN(yytext, yyleng) }
#path    = < utfw+ > -  { $$ = PN_STRN(yytext, yyleng) }
#msg = < utfw+ > -   	{ $$ = PN_STRN(yytext, yyleng) }

mvalue = i:immed - { $$ = PN_AST(VALUE, i) }
      | "__PACKAGE__" !utfw - { $$ = p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main")) }
      | '&' "CORE::__SUB__" !utfw - { $$ = PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_STR("p5cursub")))) }
       | global

balparen = '(' ( !'(' !')' . | balparen )* ')'   # a cheap scan, no semantics
methlhs = &(listref - "->") b:listref   { $$ = b }   # [1,2]->clone: the anonymous list is the receiver
        | &("tied" !utfw) b:p5tie - &"->" { $$ = b }   # tied(@a)->method(..): the tie object is the receiver
        | &(anonhash - "->") b:anonhash  { $$ = b }   # {a=>1}->clone
        | &(elemchain - "->" - ([A-Za-z_$] | '@*' | '%*' | '@[' | '@{')) c:elemchain   # $r->{a}->m / $r->[0]->m: the element is the receiver
          { $$ = p5_elem_chain(P, G->lineno, P->line, c, PN_NIL) }
        | global
        | &(("shift" | "pop") !utfw - "->") u:p5unary { $$ = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR("@_"))), u)) }   # shift->method
        | &(balparen - "->") l:list { $$ = p5_unparen(P, PN_AST(EXPR, PN_TUP(l))) }   # (shift)->method
        | "__PACKAGE__" !utfw - { $$ = p5_str_value(P, potion_str(P, p5_pkg[0] ? p5_pkg : "main")) }
        | pkgword
        | &["'] v:value &arrow { $$ = v }   # 'Class'->method, "Class"->method
        | name
# Foo::Bar:: is the string "Foo::Bar" (a package name that cannot be mistaken for a sub call)
pkgword = !keyword < IDFIRST utfw* ('::' IDFIRST utfw*)* > '::' ![A-Za-z_0-9:] -  { $$ = p5_str_value(P, PN_STRN(yytext, yyleng)) }

vstring = < ( 'v' [0-9]+ ('.' [0-9_]+)+ | [0-9]+ '.' [0-9]+ ('.' [0-9]+)+ ) > !utfw !'.'   # v5.10.1 / 5.10.1: a v-string, one character per number (v1.2_3: underscores are ignored)
          { $$ = PN_AST(VALUE, p5_vstring(P, yytext, yyleng)) }
        | < 'v' [0-9]+ > !utfw !('.' [0-9]) !(- '=>')   # v65: one character
          { $$ = PN_AST(VALUE, p5_vstring(P, yytext, yyleng)) }
value = e:vstring - { $$ = e }
      | v:vecasg { $$ = v }
      | RETURN &(semi | '}' | ')' | !.) { $$ = PN_AST(EXPR, PN_TUP(PN_AST(MSG, PN_return))) }   # f(1), return;: a bare return as the last list item
      | STATE '$' n:gid - assign ![=~>] - e:eqs   # my $x = state $y = 42: the state variable is the value
        { PN decl = p5_state_decl(P, G->lineno, P->line, "$", n, p5_unparen(P, e));
          $$ = PN_AST(EXPR, PN_TUP(PN_AST(BLOCK, PN_PUSH(PN_TUP(decl), PN_AST(MSG, p5_vn(P, "$", n)))))) }
      | MY &'$' s:scalar !(- '=' ![=~>])   # (my $k, my $p) = LIST, f(my $x): the declared variable as a list item
          { p5_in_my = 0; $$ = p5_my_term(P, s) }
      | MY &'$' s:scalar - '=' ![=~>] - e:eqs   # my $x = my $y = 3, f(my $x = 2): the assignment as a term
          { p5_in_my = 0; $$ = PN_AST(EXPR, PN_TUP(PN_AST2(ASSIGN, s, p5_unparen(P, e)))) }
      | MY &'@' s:listvar !(- '=' ![=~>]) { p5_in_my = 0; $$ = p5_top_decl(P, s) ? s : PN_AST(EXPR, PN_TUP(PN_AST2(ASSIGN, s, PN_AST(LIST, PN_NIL)))) }   # my @raw, @upgraded; (an empty array)
      | MY &'%' s:hashvar !(- '=' ![=~>]) { p5_in_my = 0; $$ = p5_top_decl(P, s) ? s : PN_AST(EXPR, PN_TUP(PN_AST2(ASSIGN, s, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(LIST, PN_NIL)), PN_AST(MSG, PN_STR("table"))))))) }
      | i:immed - { $$ = PN_AST(VALUE, i) }
      | e:str2 -   { $$ = e }
      | e:pkgword  { $$ = e }
      | e:qq -     { $$ = e }
      | e:qx -     { $$ = e }
      | e:bq -     { $$ = e }
      | global
      | listref
      | hash
immed = undef { $$ = PN_NIL }
#      | true  { $$ = PN_TRUE }
#      | false { $$ = PN_FALSE }
      | bin   { long cn; const char *c = p5_num_clean(yytext, yyleng, &cn); $$ = p5_int_lit(P, c, cn, 2) }
      | oct   { long cn; const char *c = p5_num_clean(yytext, yyleng, &cn); $$ = p5_int_lit(P, c, cn, 8) }
      | hex   { long cn; const char *c = p5_num_clean(yytext, yyleng, &cn); $$ = p5_int_lit(P, c, cn, 16) }
      | dec   { long cn; const char *c = p5_num_clean(yytext, yyleng, &cn);
                $$ = ($$ == YY_TDEC) ? potion_strtod(P, (char *)c, cn) : p5_int_lit(P, c, cn, 10) }
      | dec_wo_zero { long cn; const char *c = p5_num_clean(yytext, yyleng, &cn); $$ = potion_strtod(P, (char *)c, cn) }
      | str1

shapen = < [0-9]+ > { $$ = PN_NUM(atol(yytext)) }
lexglobal = MY t:name i:global { p5_native_decl(P, t, i); PN_SRC(i)->a[2] = PN_SRC(t); PN_TOUCH(i); p5_lex_my = 1; $$ = i }
          | MY i:global        { p5_lex_my = 1; $$ = i }
          | OUR i:global       { p5_lex_my = 0; $$ = i }   # for our $i (..): the package variable
          | i:global           { p5_lex_my = 0; $$ = i }
# the variable of a foreach: `for my $i` is always a lexical, also at the top level of a p2 -d input (p5_vn)
lexglobalf = MYFOR t:name i:global { PN_SRC(i)->a[2] = PN_SRC(t); PN_TOUCH(i); p5_formy_push(1); p5_in_my = 0; $$ = p5_for_my(P, i) }
          | MYFOR i:global     { p5_formy_push(1); p5_in_my = 0; $$ = p5_for_my(P, i) }   # the body's $x is no declaration
          | OUR i:global       { p5_formy_push(0); $$ = i }
          | i:global           { p5_formy_push(0); $$ = i }

global  = scalar | slice | listvar | hashvar | listel | hashel | funcvar | globvar
# @a[LIST], @h{LIST}, @$r[LIST]: (indices).p5slice(container)
slice   = p:slicepair { $$ = p5_slice(P, G->lineno, P->line, PN_TUPLE_AT(p, 0), PN_TUPLE_AT(p, 1)) }
# the (container name, index list) of a slice
slicepair = '@' i:gid - '[' - l:listexprs - ']' -
            { $$ = PN_PUSH(PN_TUP(p5_vn(P, "@", i)), l) }
        | '@' '$' i:gid - '[' - l:listexprs - ']' -
            { $$ = PN_PUSH(PN_TUP(p5_vn(P, "$", i)), l) }
        | '@' i:gid - '{' - l:listexprs - '}' -
            { $$ = PN_PUSH(PN_TUP(p5_vn(P, "%", i)), l) }
        | '@' '$' i:gid - '{' - l:listexprs - '}' -
            { $$ = PN_PUSH(PN_TUP(p5_vn(P, "$", i)), l) }
        | '@{' - '$' i:gid - '}' - '[' - l:listexprs - ']' -
            { $$ = PN_PUSH(PN_TUP(p5_vn(P, "$", i)), l) }
        | '@{' - '$' i:gid - '}' - '{' - l:listexprs - '}' -
            { $$ = PN_PUSH(PN_TUP(p5_vn(P, "$", i)), l) }
        | '@{' - &'$' e:eqs - '}' - '[' - l:listexprs - ']' -   # @{$h->{list}}[1, 2]: the container is an expression (p5_slice_op)
            { $$ = PN_PUSH(PN_TUP(e), l) }
        | '@{' - &'$' e:eqs - '}' - '{' - l:listexprs - '}' -
            { $$ = PN_PUSH(PN_TUP(e), l) }
# special scalar vars
specialcaratscalar = < '^' [A-Z] >
specialscalar = < '$' ( [[@%!"$()0<>&`'+|/,.;?\\\]~=] | ':' !':' | '-' | specialcaratscalar | '^' ) > # " ($: is the format line break set, not $::x)
  { $$ = PN_STRN(yytext, yyleng) }  # without it 'i:specialscalar' read a stale slot
# send the value a msg, every global is a closure (see name)
# the symbol table hash of a package: $Pkg::{k}, $::{k}, ${Pkg::}{k} (the package name, "" for main)
# the invocant of an indirect method call: $obj or a class name
indirrecv = s:plainscalar !(- ('->' | '[' | '{' | '=')) { $$ = s }
          | indirclass
indirclass = !(("STDIN" | "STDOUT" | "STDERR") !utfw) < ( [A-Z] [A-Z0-9_]* [a-z] [A-Za-z0-9_]* | &[\200-\377] IDFIRST utfw* ) ('::' IDFIRST utfw*)* > !'::' !utfw !(- ('->' | '=>'))   # Alice, not the constant IPC_PRIVATE
            { $$ = p5_str_value(P, PN_STRN(yytext, yyleng)) }
dbrace = '${' | '$' [ \t]+ '{'   # ${ / $ {: perl allows space between the sigil and the block
stashname = '${' - < ( IDFIRST utfw* ( '::' IDFIRST utfw* )* )? > '::' - '}' - { $$ = PN_STRN(yytext, yyleng) }
          | '$' < ( IDFIRST utfw* ( '::' IDFIRST utfw* )* )? > '::' &'{' { $$ = PN_STRN(yytext, yyleng) }
stashslice = '@{' - < ( IDFIRST utfw* ( '::' IDFIRST utfw* )* )? > '::' - '}' - { $$ = PN_STRN(yytext, yyleng) }
           | '@' < ( IDFIRST utfw* ( '::' IDFIRST utfw* )* )? > '::' &'{' { $$ = PN_STRN(yytext, yyleng) }
stashkey = '{' - k:id - '}' - { $$ = PN_AST(VALUE, k) }
         | '{' - k:eqs - '}' - { $$ = p5_unparen(P, k) }
scalar  = s:stashname k:stashkey !(assign)   # $Pkg::{name} / ${Pkg::}{name}: the glob of Pkg::name
          { $$ = PN_AST(EXPR, PN_TUP(PN_AST2(MSG, PN_STR("p5glob"), PN_AST(LIST, PN_PUSH(PN_TUP(p5_stash_name(P, G->lineno, P->line, s, k)), p5_str_value(P, PN_STR(""))))))) }
	| < '$' [1-9] [0-9]* > - !'[' !'{'     # $N: group N of the last match
	  { $$ = PN_AST2(MSG, PN_STR("@^M"),
	                 PN_AST(LIST, PN_TUP(PN_AST(VALUE, PN_NUM(PN_ATOI(yytext + 1, yyleng - 1, 10)))))) }
	| < '$' i:gid > - !'[' !'{'
	  { $$ = p5_sread(P, G->lineno, P->line, p5_vn(P, "$", i)) }
	# `$ i`: perl allows blanks between the sigil and the name
	| '$' [ \t]+ i:gid - !'[' !'{'
	  { $$ = p5_sread(P, G->lineno, P->line, p5_vn(P, "$", i)) }
	# ${^NAME}: a special variable with a long name (${^UTF8CACHE}, ${^OPEN}), a plain global here
	| ( '${^' | '$' [ \t]+ '{^' ) < [A-Z_] [A-Za-z0-9_]* > '}' - !'[' !'{'   # $ {^XY}, ${^Quixote}: the space is allowed
	  { if (!strcmp(yytext, "GLOBAL_PHASE")) { p5_end_root(P); p5_phase_used = 1; }
	    $$ = PN_AST(MSG, p5_caret_var(P, yytext)) }
	# $$r / ${$r}: the scalar a reference points to
	| d:dscalar !'[' !'{' { $$ = d }
	| < dbrace - i:gid - '}' > - !'[' !'{'     # ${name} / $ {name}: the scalar $name
	  { $$ = p5_sread(P, G->lineno, P->line, p5_vn(P, "$", i)) }
	| dbrace - b:plainscalar - '}' - !'[' !'{' { $$ = p5_deref(P, G->lineno, P->line, b) }
	| dbrace - e:eqs - '}' - !'[' !'{' { $$ = p5_deref(P, G->lineno, P->line, e) }   # ${ EXPR }: the scalar a reference points to
	| i:specialscalar - !'[' !'{'
	  { if (PN_STR_PTR(i)[0] == '^') i = PN_STRCAT("$", PN_STR_PTR(i)); /* the nested capture of specialcaratscalar replaced yytext */
	    $$ = !strcmp(PN_STR_PTR(i), "$^H") ? p5_hints_read(P, G->lineno, P->line) : PN_AST(MSG, i) }
	# $#$r / $#{$r}: last index of the array REF points to
	| '$#$' i:gid -
	  { $$ = PN_OP(AST_MINUS, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "$", i))), PN_AST(MSG, PN_STR("length")))),
	               PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NUM(1))))) }
	| '$#{' - '$' i:gid - '}' -
	  { $$ = PN_OP(AST_MINUS, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "$", i))), PN_AST(MSG, PN_STR("length")))),
	               PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NUM(1))))) }
	| '$#{' - '[]' '}' -   # $#{ [] }: last index of an empty array; always -1 (building the EXPR(TUP0) form trips a register bug)
	  { $$ = PN_AST(VALUE, PN_NUM(-1)) }
	| '$#{' - ![0-9] r:eqs - '}' -   # $#{ $s->{values} }: last index of the array an expression refers to
	  { $$ = PN_OP(AST_MINUS, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(EXPR, PN_TUP(r))), PN_AST(MSG, PN_STR("p5alen")))),
	               PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NUM(1))))) }
	# $#+ / $#-: last index of the @+ / @- match offset arrays
	| '$#' ( '+' | '-' ) -
	  { $$ = PN_OP(AST_MINUS,
                   PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, PN_STR(yytext[0] == '+' ? "@+" : "@-"))),
	                                       PN_AST(MSG, PN_STR("length")))),
	               PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NUM(1))))) }
	# size of array
	| < '$' '#' l:qid >  -
	  { $$ = PN_OP(AST_MINUS, 
                   PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", l))),
	                                       PN_AST(MSG, PN_STR("length")))),
                   PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NUM(1))))) }
listvar = < '@' i:gid > - { PN vn = p5_vn(P, "@", i); p5_see(PN_STR_PTR(vn), PN_STR_LEN(vn)); $$ = PN_AST(MSG, vn); }
        | < '@' i:digitname > -   # @4 and friends: purely numeric global array names (Bug #37350)
          { PN vn = p5_vn(P, "@", i); p5_see(PN_STR_PTR(vn), PN_STR_LEN(vn)); $$ = PN_AST(MSG, vn); }
        # @+ / @-: the match offset arrays of the last match
        | '@' ( '+' | '-' ) - { $$ = PN_AST(MSG, PN_STR(yytext[0] == '-' ? "@-" : "@+")) }
        # @? and other punctuation arrays perl knows (always empty here): `! @?` (re/subst.t)
        | '@?' - { p5_see("@?", 2); $$ = PN_AST(MSG, PN_STR("@?")) }
        # @$r / @{$r}: arrays are tuples, so the reference already is the array
        | '@' '$' i:gid - { $$ = p5_aref(P, G->lineno, P->line, PN_AST(MSG, p5_vn(P, "$", i))) }
        | '@{' - '$' i:gid - '}' - { $$ = p5_aref(P, G->lineno, P->line, PN_AST(MSG, p5_vn(P, "$", i))) }
        # @{ *glob }: the array slot of the glob
        | '@{' - g:globvar - '}' - { PN name = PN_S(g, 0); $$ = PN_AST(MSG, PN_STRCAT("@", PN_STR_PTR(name) + 1)) }
        # @{ EXPR }: arrays are tuples, the reference already is the array
        | '@{' - (';' -)? e:eqs - '}' - { $$ = p5_aref(P, G->lineno, P->line, e) }   # @{; EXPR}: a block that starts with an empty statement
hashvar = '%+' - { $$ = PN_AST(MSG, PN_STR("%+")) }
        | '%-' !( [0-9=] | '-' ) - { $$ = PN_AST(MSG, PN_STR("%-")) }   # %-: all the groups of each name
        | '%^H' !utfw - { $$ = PN_AST(MSG, PN_STR("%^H")) }
        | '%' < ("ENV" | "Config" | "INC" | "SIG") > !utfw - { p5_env_touch(P); $$ = PN_AST(MSG, PN_STRCAT("%", yytext)) }
        | '%' i:gid '::' !(- '=' ![=~>]) -   # %Pkg::: the names of the package => their globs
          { $$ = p5_stash_ast(P, G->lineno, P->line, PN_STRCAT(PN_STR_PTR(i), "::")) }
        | '%{' - i:gid '::' - '}' !(- '=' ![=~>]) - { $$ = p5_stash_ast(P, G->lineno, P->line, PN_STRCAT(PN_STR_PTR(i), "::")) }
        | '%' '::' !(- '=' ![=~>]) !IDFIRST - { $$ = p5_stash_ast(P, G->lineno, P->line, PN_STR("::")) }
        | < '%' i:gid '::' > - { PN vn = p5_vn(P, "%", PN_STRCAT(PN_STR_PTR(i), "::")); p5_see(PN_STR_PTR(vn), PN_STR_LEN(vn)); $$ = PN_AST(MSG, vn); }
        | '%{' - i:gid '::' - '}' - { PN vn = p5_vn(P, "%", PN_STRCAT(PN_STR_PTR(i), "::")); p5_see(PN_STR_PTR(vn), PN_STR_LEN(vn)); $$ = PN_AST(MSG, vn); }   # %{Pkg::}: the same as %Pkg::
        | < '%' '::' > - { PN vn = p5_vn(P, "%", PN_STR("::")); p5_see(PN_STR_PTR(vn), PN_STR_LEN(vn)); $$ = PN_AST(MSG, vn); }
        | < '%' i:gid > - { PN vn = p5_vn(P, "%", i); p5_see(PN_STR_PTR(vn), PN_STR_LEN(vn)); $$ = PN_AST(MSG, vn); }
        | < '%' i:digitname > -   # %4: numeric global hash name
          { PN vn = p5_vn(P, "%", i); p5_see(PN_STR_PTR(vn), PN_STR_LEN(vn)); $$ = PN_AST(MSG, vn); }
        | '%' '$' i:gid - { $$ = PN_AST(MSG, p5_vn(P, "$", i)) }
        | '%{' - '$' i:gid - '}' - { $$ = PN_AST(MSG, p5_vn(P, "$", i)) }
        | '%{' - e:eqs - '}' - { $$ = e }
funcvar = < '&' i:id > - { $$ = PN_AST(MSG, PN_STRCAT("&", PN_STR_PTR(i))) }
globvar = < '*' i:gid '::' > - { PN nm = PN_STRCAT(PN_STR_PTR(i), "::"); $$ = p5_glob_ast(P, G->lineno, P->line, nm, PN_STR("")); }
        | < '*' i:gid > - { $$ = p5_glob_ast(P, G->lineno, P->line, i, PN_STR("")); }
        | < '*' i:id > - { $$ = p5_glob_ast(P, G->lineno, P->line, i, PN_STR("")); }
        | < '*' i:digitname > - { $$ = p5_glob_ast(P, G->lineno, P->line, i, PN_STR("")); }   # *1: the glob of $1
        | '**' &(- (semi | ',' | ')' | '}' | '{' | !.)) - { $$ = p5_glob_ast(P, G->lineno, P->line, PN_STR("*"), PN_STR("")); }   # **: the glob named "*" (only where no operand follows: a ** b is a power)
listel  = < '$-' '[' - i:eqs - ']' > -          # $-[N], $+[N]: where group N of the last match started / ended
          { $$ = PN_AST2(MSG, PN_STR("@-"), PN_AST(LIST, PN_TUP(p5_index(P, i)))) }
        | < '$+' '[' - i:eqs - ']' > -
          { $$ = PN_AST2(MSG, PN_STR("@+"), PN_AST(LIST, PN_TUP(p5_index(P, i)))) }
        # a space before the bracket is fine too
        | '$-' - '[' - i:eqs - ']' -
          { $$ = PN_AST2(MSG, PN_STR("@-"), PN_AST(LIST, PN_TUP(p5_index(P, i)))) }
        | '$+' - '[' - i:eqs - ']' -
          { $$ = PN_AST2(MSG, PN_STR("@+"), PN_AST(LIST, PN_TUP(p5_index(P, i)))) }
        | < '$' l:gid - '[' - i:eqs - ']' > -
	  { $$ = p5_tel(P, G->lineno, P->line, p5_vn(P, "@", l), PN_AST(LIST, PN_TUP(p5_index(P, i)))) }
        | < '$' l:digitname - '[' - i:eqs - ']' > -   # $4[8]: element of the numeric array @4
          { $$ = p5_tel(P, G->lineno, P->line, p5_vn(P, "@", l), PN_AST(LIST, PN_TUP(p5_index(P, i)))) }
	# ?? used as $#[0] in base/lex.t
	| < '$' '#' - '[' - i:value - ']' >  -
	  { $$ = PN_AST2(MSG, PN_STR("@_"), PN_AST(LIST, PN_TUP(i))) }
hashel  = < '$+' '{' - k:id - '}' > -          # $+{name}: the named group of the last match
          { $$ = PN_AST2(MSG, PN_STR("%+"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k)))) }
        | < '$#' '{' - k:digitname - '}' > -    # $#{4}: the symbol-table element for the numeric name "4"
          { $$ = p5_tel(P, G->lineno, P->line, PN_STR("%::"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k)))) }
        | < '$+' '{' - k:eqs - '}' > -
          { $$ = PN_AST2(MSG, PN_STR("%+"), PN_AST(LIST, PN_TUP(k))) }
        | < '$-' [ \t]* '{' - k:id - '}' > -     # $-{name} / $- {name}: the array of all the groups named name
          { $$ = PN_AST2(MSG, PN_STR("%-"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k)))) }
        | < '$-' [ \t]* '{' - k:eqs - '}' > -
          { $$ = PN_AST2(MSG, PN_STR("%-"), PN_AST(LIST, PN_TUP(k))) }
        | < '$!' '{' - k:id - '}' > -          # $!{ENOENT}: is $! that error
          { $$ = PN_AST2(MSG, PN_STR("p5errnoname"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k)))) }
        | < '$^H' '{' - k:id - '}' > -          # $^H{name}: the hints hash %^H, a plain global hash here
          { $$ = p5_tel(P, G->lineno, P->line, PN_STR("%^H"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k)))) }
        | < '$^H' '{' - k:eqs - '}' > -
          { $$ = p5_tel(P, G->lineno, P->line, PN_STR("%^H"), PN_AST(LIST, PN_TUP(k))) }
        | < '$' h:gid - '{' - k:eqs - comma - ks:listexprs - '}' > -      # $h{$a, $b}: the key is join($;, LIST)
          { PN items = PN_PUSH(PN_TUP(p5_unparen(P, k)), PN_NIL), key;
            PN_SIZE ki;
            items = PN_TUP(p5_unparen(P, k));
            for (ki = 0; ki < PN_TUPLE_LEN(ks); ki++) items = PN_PUSH(items, p5_unparen(P, PN_TUPLE_AT(ks, ki)));
            key = PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(LIST, items)), PN_AST2(MSG, PN_STR("p5joins"),
                    PN_AST(LIST, PN_TUP(PN_AST(MSG, PN_STR("$;"))))))); 
            $$ = p5_tel(P, G->lineno, P->line, p5_vn(P, "%", h), PN_AST(LIST, PN_TUP(key))) }
        | < '$' h:gid - '::' - '{' - k:id - '}' > -          # $Foo::{key}: package symbol-table element
          { $$ = p5_tel(P, G->lineno, P->line, p5_vn(P, "%", PN_STRCAT(PN_STR_PTR(h), "::")), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k)))) }
        | < '$' h:gid - '::' - '{' - k:eqs - '}' > -
          { $$ = p5_tel(P, G->lineno, P->line, p5_vn(P, "%", PN_STRCAT(PN_STR_PTR(h), "::")), PN_AST(LIST, PN_TUP(k))) }
        | < '$' - '::' - '{' - k:id - '}' > -                 # $::{"key"}: the main package's symbol table
          { $$ = p5_tel(P, G->lineno, P->line, p5_vn(P, "%", PN_STR("::")), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k)))) }
        | < '$' - '::' - '{' - k:eqs - '}' > -
          { $$ = p5_tel(P, G->lineno, P->line, p5_vn(P, "%", PN_STR("::")), PN_AST(LIST, PN_TUP(k))) }
        | < '$' h:gid - '{' - k:id - '}' > -
          { $$ = p5_tel(P, G->lineno, P->line, p5_vn(P, "%", h), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k)))) }
        | < '$' h:gid - '{' - k:eqs - '}' > -
          { $$ = p5_tel(P, G->lineno, P->line, p5_vn(P, "%", h), PN_AST(LIST, PN_TUP(k))) }
        | < '$' h:digitname - '{' - k:eqs - '}' > -   # $4{a}: element of the numeric hash %4
          { $$ = p5_tel(P, G->lineno, P->line, p5_vn(P, "%", h), PN_AST(LIST, PN_TUP(k))) }

# `my $x : shared = 0;` / `my $x :unique;`: the variable attributes of core perl are accepted and ignored
varattr = - ':' ![:] - ("shared" | "unique") !utfw -
semi = varattr? ';' { p5_in_my = 0; }
comma = ','
fatcomma = "=>" -
arrow = "->" -
block-start = '{' -
block-end = semi? - '}' -
list-start = '(' -
list-end = ')' -
listref-start = '[' -
listref-end = ']' -
hash-start = '{' -
hash-end = '}' -
bitnot = '~' -
assign = varattr? '=' !'~' - { p5_in_my = 0; }
defassign = ":=" --
# one parse of an element for ++/--: elemchain, a hash or an array element
elemlike = c:elemchain { $$ = p5_elem_chain(P, G->lineno, P->line, c, PN_NIL) } | h:hashel { $$ = h } | h:listel { $$ = h }
incop = pplus { $$ = PN_NUM(1) } | mminus { $$ = PN_NUM(-1) }
pplus = "++" -
mminus = "--" -
minus = '-' -
plus = '+' -
dot = '.' !'.' -
localelem = v:hashel { $$ = v } | v:listel { $$ = v }
localop = dot assign { $$ = PN_NUM(1) } | or assign { $$ = PN_NUM(2) } | plus assign { $$ = PN_NUM(3) } | minus assign { $$ = PN_NUM(4) }
        | "//" assign { $$ = PN_NUM(5) } | and assign { $$ = PN_NUM(6) } | times assign { $$ = PN_NUM(7) }
# repetition: 'x' as a word (not x=>, x=, or a longer identifier)
rep = 'x' !IDFIRST !'=' !fatcomma -
# $s x= N
repeq = 'x' !IDFIRST '=' !('=' | '~') -
times = '*' -
div = '/' !'/' -
rem = '%' -
pow = "**" -
bitl = "<<" -
bitr = ">>" -
amp = '&' -
caret = '^' -
pipe = '|' -
lt = '<' -
lte = "<=" -
gt = '>' -
gte = ">=" -
numneq = "!=" --
streq  = "eq" !utfw --
strlt = "lt" !utfw --
strgt = "gt" !utfw --
strle = "le" !utfw --
strge = "ge" !utfw --
numeq  = "==" --
strneq = "ne" !utfw --
numcmp = "<=>" --
smartmatch = "~~" --
strcmpop = "cmp" !utfw --
randop = < ("rand" | "srand") > !utfw - { $$ = PN_STRN(yytext, yyleng) }
p5nunary = <( "length" | "ord" | "abs" | "chr" | "ucfirst" | "lcfirst" | "lc" | "uc" | "ref" | "int" | "sqrt" | "sin" | "cos" | "exp" | "log" | "hex" | "oct" | "sleep" | "quotemeta" )> !utfw &{ !p5_imported_kw(G) } - { $$ = PN_AST(MSG, PN_STRN(yytext, yyleng)) }
# the comparator name of 'sort NAME LIST': a bareword that is no builtin, followed by the list
sortsub = !"CORE::" !(("keys" | "values" | "map" | "grep" | "reverse" | "sort" | "split" | "qw" | "my" | "do" | "uniq" | "each"
            | "lc" | "uc" | "scalar" | "join" | "sprintf" | "shift" | "pop" | "splice" | "glob" | "readdir" | "ucfirst" | "pack" | "unpack"
            | "lcfirst" | "sub" | "values" | "delete" | "exists" | "defined" | "ref" | "length" | "abs" | "int" | "hex" | "oct") !utfw)
          i:fhid !'(' - !','   # sort(f(1)) sorts what f returns, sort f (1) sorts (1) by f
          { $$ = i }
        | '::' i:fhid !'(' - !','   # sort ::name LIST: a sub of main
          { $$ = i }
p5unary = <( "length" | "ord" | "abs" | "chr" | "shift" | "pop" | "keys" | "values" | "each" | "int" | "sqrt" | "sin" | "cos" | "exp" | "log" | "hex" | "oct" | "sleep" | "ucfirst" | "lcfirst" | "lc" | "uc" | "reverse" | "ref" )> !utfw &{ !p5_imported_kw(G) } - { $$ = PN_AST(MSG, (yyleng == 4 && !strncmp(yytext, "each", 4)) ? PN_STR("p5each") : PN_STRN(yytext, yyleng)) }
and = ("&&" | "and" !utfw &{ p5_nw_word_ok(G) }) --   # `f LIST and X`: the word operators end the argument list of a call without parens
or = ("||" | "or" !utfw &{ p5_nw_word_ok(G) }) --
wordand = "and" !utfw &{ p5_nw_word_ok(G) } --   # the word forms bind looser than =: `$x = 0 or f()` is ($x = 0) or f() (p5_wordop)
wordor = "or" !utfw &{ p5_nw_word_ok(G) } --
not = ("!" | "not" !utfw) --
# only compiler specific keywords
keyword = (("and" | "or" | "not" | "sub" | "return" | "quasi") !utfw)
        | "state" !utfw &(- '$' IDFIRST utfw* - '=' ![=~>])   # my $x = state $y = 42: a declaration (value), no call of a sub "state"
        | "my" !utfw &(- [$@%] [A-Za-z_] [A-Za-z_0-9]* - [,)])   # (my $k, my $p) = .., my @raw, @up;: the declared variable is a list item (value)
        | "my" !utfw &(- '$' [A-Za-z_] [A-Za-z_0-9]* - '=' ![=~>])   # $x = my $y = 3: an assignment term

ftletter = < [edfrwxoRWXOszlpSbcugktTBMAC] > { $$ = PN_STRN(yytext, yyleng) }

undef = "undef" !utfw
#true = "true" !utfw
#false = "false" !utfw
hexl = [0-9A-Fa-f]
# a '_' may lead the digits (0x_1234, 0b_101), perl treats it as a digit separator
hex = '0' [xX] < ('_')* hexl (hexl | '_')* >
bin = '0' [bB] < ('_')* [01] [01_]* >
oct = '0' [oO] < ('_')* [0-7] [0-7_]* >   # 0o17 (perl 5.34)
    | '0' < [0-7_] [0-7_]* > ![0-9.eE]
# TODO allow _
dec = < !('-' '0' [0-9xXbB_]) '-'? ('0' | [1-9][0-9_]* )
        ('.' [0-9] [0-9_]* { $$ = YY_TDEC } | '.' ![.0-9A-Za-z_=] { $$ = YY_TDEC })?
        ([eE] [-+]? [0-9]+ { $$ = YY_TDEC })? >
dec_wo_zero = < '-'? '.' [0-9] [0-9_]* ([eE] [-+]? [0-9]+)? >   # .5, .1234567E-101
version = 'v'? < ('0' | [1-9][0-9]*) ('.' [0-9]+ { $$ = YY_TDEC })? >
          { $$ = ($$ == YY_TDEC) ? PN_STRN(yytext, yyleng)
                                 : PN_NUM(PN_ATOI(yytext, yyleng, 10)) }

# ---- delimited regex forms: m{..} m!..! qr|..| s{..}{..} s!..!..! tr/../../ y/../../ ----
rxb_d0 = < ('\\' . | !'/' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d0 = '/' a:rxb_d0 '/' { $$ = a }
rxs_d0 = '/' a:rxb_d0 '/' b:rxb_d0 '/' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d1 = < ('\\' . | !'!' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d1 = '!' a:rxb_d1 '!' { $$ = a }
rxs_d1 = '!' a:rxb_d1 '!' b:rxb_d1 '!' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d2 = < ('\\' . | !'|' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d2 = '|' a:rxb_d2 '|' { $$ = a }
rxs_d2 = '|' a:rxb_d2 '|' b:rxb_d2 '|' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d3 = < ('\\' . | !'#' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d3 = '#' a:rxb_d3 '#' { $$ = a }
rxs_d3 = '#' a:rxb_d3 '#' b:rxb_d3 '#' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d4 = < ('\\' . | !'~' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d4 = '~' a:rxb_d4 '~' { $$ = a }
rxs_d4 = '~' a:rxb_d4 '~' b:rxb_d4 '~' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d5 = < ('\\' . | !'^' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d5 = '^' a:rxb_d5 '^' { $$ = a }
rxs_d5 = '^' a:rxb_d5 '^' b:rxb_d5 '^' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d6 = < ('\\' . | !'%' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d6 = '%' a:rxb_d6 '%' { $$ = a }
rxs_d6 = '%' a:rxb_d6 '%' b:rxb_d6 '%' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d7 = < ('\\' . | !'@' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d7 = '@' a:rxb_d7 '@' { $$ = a }
rxs_d7 = '@' a:rxb_d7 '@' b:rxb_d7 '@' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d8 = < ('\\' . | !':' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d8 = ':' a:rxb_d8 ':' { $$ = a }
rxs_d8 = ':' a:rxb_d8 ':' b:rxb_d8 ':' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d9 = < ('\\' . | !';' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d9 = ';' a:rxb_d9 ';' { $$ = a }
rxs_d9 = ';' a:rxb_d9 ';' b:rxb_d9 ';' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d10 = < ('\\' . | !'"' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d10 = '"' a:rxb_d10 '"' { $$ = a }
rxs_d10 = '"' a:rxb_d10 '"' b:rxb_d10 '"' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d11 = < ('\\' . | !['] .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d11 = ['] a:rxb_d11 ['] { $$ = a; p5_rx_sq = 1; }   # m'PAT': no interpolation
rxs_d11 = ['] a:rxb_d11 ['] b:rxb_d11 ['] { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d12 = < ('\\' . | !',' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d12 = ',' a:rxb_d12 ',' { $$ = a }
rxs_d12 = ',' a:rxb_d12 ',' b:rxb_d12 ',' { $$ = PN_PUSH(PN_TUP(a), b) }
# backslash delimiter: content is literal (no escape sequences)
rxb_d13 = < (!'\\' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d13 = '\\' a:rxb_d13 '\\' { $$ = a }
rxs_d13 = '\\' a:rxb_d13 '\\' b:rxb_d13 '\\' { $$ = PN_PUSH(PN_TUP(a), b) }
# single quote delimiter: content is literal (no escape sequences)
rxb_d14 = < (!'\'' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d14 = '\'' a:rxb_d14 '\'' { $$ = a; p5_rx_sq = 1; }
# = delimiter: qr=pat= / m=pat= (op/qr.t)
rxb_d15 = < ('\\' . | !'=' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d15 = '=' - a:rxb_d15 '=' { $$ = a }
# + and - delimiters: m+pat+ / qr-pat- / s+a+b+ (re/reg_eval_scope.t)
rxb_d16 = < ('\\' . | !'+' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d16 = '+' a:rxb_d16 '+' { $$ = a }
rxs_d16 = '+' a:rxb_d16 '+' b:rxb_d16 '+' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_d17 = < ('\\' . | !'-' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_d17 = '-' a:rxb_d17 '-' { $$ = a }
rxs_d17 = '-' a:rxb_d17 '-' b:rxb_d17 '-' { $$ = PN_PUSH(PN_TUP(a), b) }
rxb_q = < ('\\' . | !'?' .)* > { $$ = PN_STRN(yytext, yyleng) }
rxm_q = '?' a:rxb_q '?' { $$ = a }
rxn_p0 = ( '\\' . | '[' ( '\\' . | '^' | !']' . )* ']' | '{' rxn_p0 '}' | !'{' !'}' !'[' . )*   # a [..] class may hold the delimiters unbalanced (re/pat.t: qr { (?> [^{}]+ | ...) })
rxb_p0 = < rxn_p0 > { $$ = PN_STRN(yytext, yyleng) }
rxm_p0 = '{' a:rxb_p0 '}' { $$ = a }
rxs_p0 = '{' a:rxb_p0 '}' - '{' b:rxb_p0 '}' { $$ = PN_PUSH(PN_TUP(a), b) }
rxn_p1 = ( '\\' . | '[' rxn_p1 ']' | !'[' !']' . )*
rxb_p1 = < rxn_p1 > { $$ = PN_STRN(yytext, yyleng) }
rxm_p1 = '[' a:rxb_p1 ']' { $$ = a }
rxs_p1 = '[' a:rxb_p1 ']' - '[' b:rxb_p1 ']' { $$ = PN_PUSH(PN_TUP(a), b) }
rxn_p2 = ( '\\' . | '(' rxn_p2 ')' | !'(' !')' . )*
rxb_p2 = < rxn_p2 > { $$ = PN_STRN(yytext, yyleng) }
rxm_p2 = '(' a:rxb_p2 ')' { $$ = a }
rxs_p2 = '(' a:rxb_p2 ')' - '(' b:rxb_p2 ')' { $$ = PN_PUSH(PN_TUP(a), b) }
rxn_p3 = ( '\\' . | '<' rxn_p3 '>' | !'<' !'>' . )*
rxb_p3 = < rxn_p3 > { $$ = PN_STRN(yytext, yyleng) }
rxm_p3 = '<' a:rxb_p3 '>' { $$ = a }
rxs_p3 = '<' a:rxb_p3 '>' - '<' b:rxb_p3 '>' { $$ = PN_PUSH(PN_TUP(a), b) }
rxmbody = rxm_d0 | rxm_d1 | rxm_d2 | rxm_d3 | rxm_d4 | rxm_d5 | rxm_d6 | rxm_d7 | rxm_d8 | rxm_d9 | rxm_d10 | rxm_d11 | rxm_d12 | rxm_d13 | rxm_d14 | rxm_d15 | rxm_d16 | rxm_d17 | rxm_p0 | rxm_p1 | rxm_p2 | rxm_p3
rxsbody = rxs_d0 | rxs_d1 | rxs_d2 | rxs_d3 | rxs_d4 | rxs_d5 | rxs_d6 | rxs_d7 | rxs_d8 | rxs_d9 | rxs_d10 | rxs_d11 | rxs_d12 | rxs_d13 | rxs_d16 | rxs_d17 | rxs_p0 | rxs_p1 | rxs_p2 | rxs_p3 | rxs_pb
# s<PAT>'REPL' / s{PAT}/REPL/: a bracketed pattern may be followed by a replacement in other delimiters;
# in '..' it is not interpolated (perl)
rxs_pb = ( a:rxm_p0 | a:rxm_p1 | a:rxm_p2 | a:rxm_p3 ) -
         ( "'" < ( '\\' . | [^'] )* > "'" { $$ = PN_PUSH(PN_TUP(a), p5_sq_repl(P, yytext, yyleng)) }
         | b:rxmbody { $$ = PN_PUSH(PN_TUP(a), b) } )
rxflags = < [imsxgcuadop]* > { $$ = PN_STRN(yytext, yyleng) }
rxsflags = < [gimsxeroup]* > { $$ = PN_STRN(yytext, yyleng) }
rxtflags = < [cdsr]* > { $$ = PN_STRN(yytext, yyleng) }
# m/PAT/ etc. also takes a space before the delimiter ('m /pat/' is a regex, not a call).
# rxkwsp is spaces/tabs only: greg's '-' would also swallow a '#' comment and break m#PAT#.
rxkwsp = ( ' ' | '\t' )*
rxm = "m" rxkwsp !utfw a:rxmbody f:rxflags { $$ = p5_re_lit(P, G->lineno, a, f) }
    | "m" [ \t]+ a:rxm_an f:rxflags { $$ = p5_re_lit(P, G->lineno, a, f) }   # m 0PAT0: after a blank any word character delimits
    | "m" rxkwsp !utfw q:rxm_q f:rxflags { $$ = p5_re_once(P, G->lineno, q, f) }
rxm_an = d:rxad a:rxb_an &{ p5_rxad_at(G) } [A-Za-z0-9_] { $$ = p5_rxad_body(P, d, a) }   # \0 in m 0..0 is the character 0, not NUL
rxad = &{ p5_rxad_open(G) } < [A-Za-z0-9_] > { $$ = PN_STRN(yytext, yyleng) }
rxb_an = < ('\\' . | &{ !p5_rxad_at(G) } .)* > { $$ = PN_STRN(yytext, yyleng) }
rxqr = "qr" rxkwsp !utfw a:rxmbody f:rxflags { $$ = p5_qr_value(P, G->lineno, a, f) }
# s/PAT/REPL/flags and tr/FROM/TO/flags: (pattern, replacement, flags)
rxs = "s" rxkwsp !utfw a:rxsbody f:rxsflags { $$ = PN_PUSH(a, f) }
# tr/y take no space between keyword and delimiter as a bare expression; after =~ / !~ they may
# (`$f =~ tr /dDfF//`, perl accepts it there: rxt_sp)
rxt = ("tr" | "y") !utfw a:rxsbody f:rxtflags { $$ = PN_PUSH(a, f) }
rxt_sp = ("tr" | "y") !utfw rxkwsp a:rxsbody f:rxtflags { $$ = PN_PUSH(a, f) }
# The BARE expression forms of m/s must NOT take a space: '-m \*F' / '-s \*F' are
# filetests (a '-' precedes the letter, so `minus` in `power` eats the '-' and the
# operand `m \*F` would otherwise match `m` + space + a backslash-delimited body,
# consuming a huge span and failing the parse — op/stat.t regressed on this).
# qr has no filetest collision, so bare qr keeps the space form (re/pat.t: `qr { ... }`).
rxm_ns = "m" !utfw a:rxmbody f:rxflags { $$ = p5_re_lit(P, G->lineno, a, f) }
    | "m" !utfw q:rxm_q f:rxflags { $$ = p5_re_once(P, G->lineno, q, f) }
rxs_ns = "s" !utfw a:rxsbody f:rxsflags { $$ = PN_PUSH(a, f) }
# qr/PAT/flags: the (?flags)PAT string; usable as the rhs of =~
qrexp = x:rxqr - { p5_re_g = 0; $$ = x }
regexp = x:rxm - { $$ = x }
        | x:rxqr - { $$ = x }
       | < '/' ('\\' . | [^/\r\n])* '/' [imsxgcuadop]* > -
         { $$ = p5_regexp(P, G->lineno, yytext, yyleng); }
       | < '/' ('\\' . | [^/])* '/' [imsgcuadop]* 'x' [imsxgcuadop]* > -
         { $$ = p5_regexp(P, G->lineno, yytext, yyleng); }
regexp_ns = x:rxm_ns - { $$ = x }
           | x:rxqr - { $$ = x }
          | < '/' ('\\' . | [^/\r\n])* '/' [imsxgcuadop]* > -
            { $$ = p5_regexp(P, G->lineno, yytext, yyleng); }
          | < '/' ('\\' . | [^/])* '/' [imsgcuadop]* 'x' [imsxgcuadop]* > -
            { $$ = p5_regexp(P, G->lineno, yytext, yyleng); }

q1 = [']   # ' emacs highlight problems
c1 = < (!q1 !esc utf8)+ > { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng) }
c1b = esc { P->pbuf = potion_asm_write(P, P->pbuf, "\\", 1) }
str1 = q1 { P->pbuf = potion_asm_clear(P, P->pbuf) }
       < (esc q1 { P->pbuf = potion_asm_write(P, P->pbuf, "'", 1) }
         | esc esc { P->pbuf = potion_asm_write(P, P->pbuf, "\\", 1) }
         | c1b | c1)* >
       q1 { $$ = potion_bytes_string(P, PN_NIL, (PN)P->pbuf) }

esc         = '\\'
escn        = esc 'n' { P->pbuf = potion_asm_write(P, P->pbuf, "\n", 1) }
escb        = esc 'b' { P->pbuf = potion_asm_write(P, P->pbuf, "\b", 1) }
escf        = esc 'f' { P->pbuf = potion_asm_write(P, P->pbuf, "\f", 1) }
escr        = esc 'r' { P->pbuf = potion_asm_write(P, P->pbuf, "\r", 1) }
esct        = esc 't' { P->pbuf = potion_asm_write(P, P->pbuf, "\t", 1) }
escu        = esc 'u' < hexl hexl hexl hexl > { p5_put_cp(P, PN_ATOI(yytext, yyleng, 16)) }
# \x41 \x{263a} \N{U+263A} \033 \0 \101 \e \a \cA: a code point, UTF-8 encoded like the strings are
escx        = esc 'x' '{' < (!'}' utf8)* > '}'  { p5_put_numbrace(P, yytext, yyleng, 16) }
            | esc 'o{' < (!'}' utf8)* > '}'     { p5_put_numbrace(P, yytext, yyleng, 8) }
            | esc 'x' < hexl hexl? >     { p5_put_cp(P, PN_ATOI(yytext, yyleng, 16)) }
            | esc 'x' !hexl              { p5_put_cp(P, 0) }
            | esc 'N{' < [A-Z] [-A-Za-z0-9 ():]* > &{ p5_charname_known(yytext) } '}' { p5_put_name(P, yytext, yyleng) }   # \N{LATIN SMALL LETTER A}
            | esc 'N{U+' < hexl+ > '}'   { p5_put_cp(P, PN_ATOI(yytext, yyleng, 16)) }
            | esc < ( '0' [0-7]? [0-7]? | [1-7] [0-7]? [0-7]? ) > { { unsigned long o = 0; int oi; for (oi = 0; oi < yyleng; oi++) o = o * 8 + (yytext[oi] - '0'); p5_put_cp(P, o); } }
            | esc 'e'                    { p5_put_cp(P, 27) }
            | esc 'a'                    { p5_put_cp(P, 7) }
            | esc 'c' '\\' '\\'          { p5_put_cp(P, 28) }
            | esc 'c' < [@A-Za-z\[\\\]^_?] > { p5_put_cp(P, yytext[0] == '?' ? 127 : (toupper((unsigned char)yytext[0]) ^ 64)) }
# \Q \U \L \E: a marker piece, p5_dq_join wraps the pieces up to the \E in quotemeta/uc/lc
escm = esc < [QULEFul] > {
  char mk[2] = { 1, yytext[0] };
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, PN_STRN(mk, 2)));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
escc = esc < utf8 > { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng) }

q2 = ["]
e2 = '\\' ["] { P->pbuf = potion_asm_write(P, P->pbuf, "\"", 1) }
c2 = < (!q2 !esc !(('$' (IDFIRST | '::' IDFIRST | '$' IDFIRST | '{^' [A-Z_] | '{$' IDFIRST | '{' IDFIRST | '{' [1-9] | '{' [ \t]* '\\' | [ \t]+ '{' ('^' [A-Z_] | IDFIRST) | [1-9] | '0' ![0-9] | '&' | '@' | '!' | '?' | '^' [A-Z] | ',' | ';' | '.' | '/' | '`' | ['] | '$' !'{' | '+' | '-' '[' | '#' (IDFIRST | '$' IDFIRST | '{'))) | ('@' (IDFIRST | '$' IDFIRST | '{[' | '{$' | '{' IDFIRST (!'}' utfw)* '}' | '{' [-+] '}' | [-+] ![\[{]))) utf8)+ > { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng) }
# "$a[1]" / "$a[$i]" / "$h{key}" / "$h{$k}": subscripted interpolation,
# same AST as the listel/hashel code rules but without their trailing
# whitespace skipping (which would eat literal spaces in the string).
dqel = '$' n:dqid '[' { p5_dq_flush(P); } - i:mvalue - ']' {
  P->dqpieces = PN_PUSH(P->dqpieces, p5_tel(P, G->lineno, P->line, p5_vn(P, "@", n), PN_AST(LIST, PN_TUP(i))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
     | '$' n:dqid '{' - k:id - '}' {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, p5_tel(P, G->lineno, P->line, p5_vn(P, "%", n), PN_AST(LIST, PN_TUP(PN_AST(VALUE, k)))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
     # the text before an element is a piece first (p5_dq_flush): a 'key' string literal uses P->pbuf
     | '$' n:dqid '{' { p5_dq_flush(P); } - k:mvalue - '}' {
  P->dqpieces = PN_PUSH(P->dqpieces, p5_tel(P, G->lineno, P->line, p5_vn(P, "%", n), PN_AST(LIST, PN_TUP(k))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
     # "$h{lc $1}" / "$l{my $a || $1}": any expression as the key
     | '$' n:dqid '{' { p5_dq_flush(P); } - k:eqs - '}' {
  P->dqpieces = PN_PUSH(P->dqpieces, p5_tel(P, G->lineno, P->line, p5_vn(P, "%", n), PN_AST(LIST, PN_TUP(k))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
     | '${' n:dqid '{' - k:dqkeyin - '}' '}' {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, p5_tel(P, G->lineno, P->line, p5_vn(P, "%", n), PN_AST(LIST, PN_TUP(k))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
     | '${' n:dqid '[' - i:dqidx - ']' '}' {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, p5_tel(P, G->lineno, P->line, p5_vn(P, "@", n), PN_AST(LIST, PN_TUP(i))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "${foo{$bar}}" / "${ary[0]}": the element $foo{$bar} / $ary[0]
# "$r->{k}", "$r->[0]", "$r->{a}{b}[1]", "$h{a}{b}", "$a[0][1]": element chains in a string
# (no whitespace skipping, a literal space after the } stays)
dqkey = '[' i:eqs ']' { $$ = i }
      | '{' k:id '}' { $$ = PN_AST(VALUE, k) }
      | '{' k:eqs '}' { $$ = k }
# "$$d{list}[0]" / "${$d}{k}": elements of the container the reference $d points to ($d->{list}[0])
dqrefchain = ( '$$' n:dqid | '${$' n:dqid '}' ) { p5_dq_flush(P); } k:dqkey { $$ = k = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "$", n))), k) }
          ( '->'? k2:dqkey { $$ = k = PN_PUSH(k, k2) } )*
          { P->dqpieces = PN_PUSH(P->dqpieces, p5_elem_chain(P, G->lineno, P->line, k, PN_NIL));
            P->pbuf = potion_asm_clear(P, P->pbuf); }
# "$@->{code}" / "$@->[0]": an element of the exception reference
dqerr = '$@' '->' { p5_dq_flush(P); } k:dqkey { $$ = k = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "$", PN_STR("@")))), k) }
          ( '->'? k2:dqkey { $$ = k = PN_PUSH(k, k2) } )*
          { P->dqpieces = PN_PUSH(P->dqpieces, p5_elem_chain(P, G->lineno, P->line, k, PN_NIL));
            P->pbuf = potion_asm_clear(P, P->pbuf); }
dqchain = '$' n:dqid '->' { p5_dq_flush(P); } k:dqkey { $$ = k = PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "$", n))), k) }
          ( '->'? k2:dqkey { $$ = k = PN_PUSH(k, k2) } )*
          { P->dqpieces = PN_PUSH(P->dqpieces, p5_elem_chain(P, G->lineno, P->line, k, PN_NIL));
            P->pbuf = potion_asm_clear(P, P->pbuf); }
        | '$' n:dqid '{' { p5_dq_flush(P); } k0:dqkeyin '}' k:dqkey2 { $$ = k = PN_PUSH(PN_TUP(PN_AST2(MSG, p5_vn(P, "%", n), PN_AST(LIST, PN_TUP(k0)))), k) }
          ( '->'? k2:dqkey { $$ = k = PN_PUSH(k, k2) } )*
          { P->dqpieces = PN_PUSH(P->dqpieces, p5_elem_chain(P, G->lineno, P->line, k, PN_NIL));
            P->pbuf = potion_asm_clear(P, P->pbuf); }
        | '$' n:dqid '[' { p5_dq_flush(P); } k0:dqidx ']' k:dqkey2 { $$ = k = PN_PUSH(PN_TUP(PN_AST2(MSG, p5_vn(P, "@", n), PN_AST(LIST, PN_TUP(k0)))), k) }
          ( '->'? k2:dqkey { $$ = k = PN_PUSH(k, k2) } )*
          { P->dqpieces = PN_PUSH(P->dqpieces, p5_elem_chain(P, G->lineno, P->line, k, PN_NIL));
            P->pbuf = potion_asm_clear(P, P->pbuf); }
dqkeyin = k:id { $$ = PN_AST(VALUE, k) } | k:eqs { $$ = k }
dqidx = i:eqs { $$ = i }
dqkey2 = '->'? k:dqkey { $$ = k }
dqvar = dqcaret | dqerr | dqrefchain | dqchain | dqslice | dqexpr2 | dqexpr3s | dqexpr3 | dqexpr4 | dqel | dqmatch | dqmatchb | dqmvar | dqlastref | dqlastref2 | dqlastexpr | dqexpr | dqlastidx | dqderef3 | dqderef2 | dqderef | dqspecial | dqbrace | dqscalar | dqarray2 | dqarray | dqmarr
# "$#a": last index; "@a": the elements joined with a space
dqlastidx = '$#' n:dqid {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_OP(AST_MINUS,
      PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", n))), PN_AST(MSG, PN_STR("length")))),
      PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NUM(1))))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "$#$r", "$#{$r}": last index of the array REF points to
dqlastref = '$#$' n:dqid {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_OP(AST_MINUS,
      PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "$", n))), PN_AST(MSG, PN_STR("length")))),
      PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NUM(1))))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
dqlastref2 = '$#{$' n:dqid '}' {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_OP(AST_MINUS,
      PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "$", n))), PN_AST(MSG, PN_STR("length")))),
      PN_AST(EXPR, PN_TUP(PN_AST(VALUE, PN_NUM(1))))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "@a[1,2]", "@h{'a','b'}": the slice joined with a space
dqslice = p:dqslicepair {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(EXPR, PN_PUSH(PN_TUP(p5_slice(P, G->lineno, P->line, PN_TUPLE_AT(p, 0), PN_TUPLE_AT(p, 1))),
      PN_AST2(MSG, PN_STR("p5joins"), PN_AST(LIST, PN_TUP(p5_listsep(P)))))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# the text before is flushed first: a 'k' literal of the list is built in P->pbuf
dqslicepair = '@' n:dqid '[' { p5_dq_flush(P); } l:listexprs - ']' { $$ = PN_PUSH(PN_TUP(p5_vn(P, "@", n)), l) }
            | '@' n:dqid '{' { p5_dq_flush(P); } l:listexprs - '}' { $$ = PN_PUSH(PN_TUP(p5_vn(P, "%", n)), l) }
            | ( '@{$' n:dqid '}' | '@$' n:dqid ) '[' { p5_dq_flush(P); } l:listexprs - ']' { $$ = PN_PUSH(PN_TUP(p5_vn(P, "$", n)), l) }   # "@{$r}[1..2]"
            | ( '@{$' n:dqid '}' | '@$' n:dqid ) '{' { p5_dq_flush(P); } l:listexprs - '}' { $$ = PN_PUSH(PN_TUP(p5_vn(P, "$", n)), l) }
# "@{x}" is "@x"
dqarray = ( '@{' n:dqid '}' | '@' n:dqid ) {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "@", n))),
      PN_AST2(MSG, PN_STR("p5joins"), PN_AST(LIST, PN_TUP(p5_listsep(P)))))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "@-" / "@+": the offsets of the last match
dqmarr = ( '@' < [-+] > ![\[{] | '@{' < [-+] > '}' ) {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, PN_STRCAT("@", yytext))),
      PN_AST2(MSG, PN_STR("p5joins"), PN_AST(LIST, PN_TUP(p5_listsep(P)))))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
dqarray2 = '@$' n:dqid {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(EXPR, PN_PUSH(PN_TUP(PN_AST(MSG, p5_vn(P, "$", n))),
      PN_AST2(MSG, PN_STR("p5joins"), PN_AST(LIST, PN_TUP(p5_listsep(P)))))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "$+{name}", "$-[0]", "$+[1]": the named group / group offsets of the last match
dqmvar = '$+{' k:dqkeyin '}' {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST2(MSG, PN_STR("%+"), PN_AST(LIST, PN_TUP(k))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
       | '$-[' i:dqidx ']' {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST2(MSG, PN_STR("@-"), PN_AST(LIST, PN_TUP(i))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
       | '$+[' i:dqidx ']' {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST2(MSG, PN_STR("@+"), PN_AST(LIST, PN_TUP(i))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
dqmatch = '$' < ( [1-9] [0-9]* | '&' | '@' | '!' | '?' | '+' ![{\[] ) > {
  PN nm = PN_STRN(yytext, yyleng);
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces,
    (yytext[0] >= '1' && yytext[0] <= '9')
      ? PN_AST2(MSG, PN_STR("@^M"),
                PN_AST(LIST, PN_TUP(PN_AST(VALUE, PN_NUM(PN_ATOI(yytext, yyleng, 10))))))
      : PN_AST(MSG, p5_vn(P, "$", nm)));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "${1}": the capture, braced
dqmatchb = '${' < [1-9] [0-9]* > '}' {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST2(MSG, PN_STR("@^M"), PN_AST(LIST, PN_TUP(PN_AST(VALUE, PN_NUM(PN_ATOI(yytext, yyleng, 10)))))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
dqderef = '$$' < IDFIRST utfw* > {
  PN nm = PN_STRN(yytext, yyleng);
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, p5_deref(P, G->lineno, P->line, PN_AST(MSG, p5_vn(P, "$", nm))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "@{[ EXPR ]}": the list of EXPR joined by a space (the text up to the first ]} is parsed as code)
dqexpr = '@{[' < ( !']}' . )* > ']}' {
  PN saved = P->dqpieces, lit, code, first = PN_NIL;
  char *buf = (char *)malloc(yyleng + 24);
  int bn;
  for (bn = 0; bn < yyleng; bn++) if (yytext[bn] == '\n') G->lineno++; /* the lines of the expression (no end_of_line there) */
  if (!buf) potion_allocation_error();
  lit = PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf));
  bn = snprintf(buf, yyleng + 24, "join(' ', %.*s);", (int)yyleng, yytext);
  P->dqpieces = PN_PUSH(P->dqpieces, lit);
  saved = P->dqpieces;
  code = p2_parse(P, PN_STRN(buf, bn), "<@{[]}>");
  free(buf);
  P->dqpieces = saved;
  if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)) && PN_TUPLE_LEN(PN_S(code, 0)) > 0)
    first = PN_TUPLE_AT(PN_S(code, 0), 0);
  P->dqpieces = PN_PUSH(P->dqpieces, first != PN_NIL ? first : PN_AST(VALUE, PN_STR("")));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "@{func($x)}": a function call inside the braces (no nested braces)
dqexpr2 = '@{' &(IDFIRST (!'}' !'(' .)* '(') < ( !'}' . )* > '}' {
  PN saved = P->dqpieces, lit, code, first = PN_NIL;
  char *buf = (char *)malloc(yyleng + 24);
  int bn;
  if (!buf) potion_allocation_error();
  lit = PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf));
  bn = snprintf(buf, yyleng + 24, "join(' ', @{%.*s});", (int)yyleng, yytext);
  P->dqpieces = PN_PUSH(P->dqpieces, lit);
  saved = P->dqpieces;
  code = p2_parse(P, PN_STRN(buf, bn), "<@{[]}>");
  free(buf);
  P->dqpieces = saved;
  if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)) && PN_TUPLE_LEN(PN_S(code, 0)) > 0)
    first = PN_TUPLE_AT(PN_S(code, 0), 0);
  P->dqpieces = PN_PUSH(P->dqpieces, first != PN_NIL ? first : PN_AST(VALUE, PN_STR("")));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "@{$r}" / "@{$h{k}}" / "@{$r->{list}}": the array a reference expression yields, joined by a space (nested braces balance)
# "@{$h->{list}}[1, 2]" / "@{$r}{qw(a b)}": a slice of the array or hash an expression yields, joined with a space
dqexpr3s = < '@{' &'$' syntax-block-inner '}' ( '[' ( !']' . )* ']' | '{' ( !'}' . )* '}' ) > {
  PN saved, lit, code, first = PN_NIL;
  char *buf = (char *)malloc(yyleng + 24);
  int bn;
  if (!buf) potion_allocation_error();
  lit = PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf));
  bn = snprintf(buf, yyleng + 24, "join(' ', %.*s);", (int)yyleng, yytext);
  P->dqpieces = PN_PUSH(P->dqpieces, lit);
  saved = P->dqpieces;
  code = p2_parse(P, PN_STRN(buf, bn), "<@{[]}>");
  free(buf);
  P->dqpieces = saved;
  if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)) && PN_TUPLE_LEN(PN_S(code, 0)) > 0)
    first = PN_TUPLE_AT(PN_S(code, 0), 0);
  P->dqpieces = PN_PUSH(P->dqpieces, first != PN_NIL ? first : PN_AST(VALUE, PN_STR("")));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "$#{$h->{list}}": the last index of the array an expression yields
dqlastexpr = < '$#{' syntax-block-inner '}' > {
  PN saved, lit, code, first = PN_NIL;
  char *buf = (char *)malloc(yyleng + 8);
  int bn;
  if (!buf) potion_allocation_error();
  lit = PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf));
  bn = snprintf(buf, yyleng + 8, "%.*s;", (int)yyleng, yytext);
  P->dqpieces = PN_PUSH(P->dqpieces, lit);
  saved = P->dqpieces;
  code = p2_parse(P, PN_STRN(buf, bn), "<@{[]}>");
  free(buf);
  P->dqpieces = saved;
  if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)) && PN_TUPLE_LEN(PN_S(code, 0)) > 0)
    first = PN_TUPLE_AT(PN_S(code, 0), 0);
  P->dqpieces = PN_PUSH(P->dqpieces, first != PN_NIL ? first : PN_AST(VALUE, PN_STR("")));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
dqexpr3 = '@{' &'$' < syntax-block-inner > '}' {
  PN saved = P->dqpieces, lit, code, first = PN_NIL;
  char *buf = (char *)malloc(yyleng + 24);
  int bn;
  if (!buf) potion_allocation_error();
  lit = PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf));
  bn = snprintf(buf, yyleng + 24, "join(' ', @{%.*s});", (int)yyleng, yytext);
  P->dqpieces = PN_PUSH(P->dqpieces, lit);
  saved = P->dqpieces;
  code = p2_parse(P, PN_STRN(buf, bn), "<@{[]}>");
  free(buf);
  P->dqpieces = saved;
  if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)) && PN_TUPLE_LEN(PN_S(code, 0)) > 0)
    first = PN_TUPLE_AT(PN_S(code, 0), 0);
  P->dqpieces = PN_PUSH(P->dqpieces, first != PN_NIL ? first : PN_AST(VALUE, PN_STR("")));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "${\ EXPR}": the scalar a reference expression yields (nested braces balance)
dqexpr4 = '${' - '\\' < syntax-block-inner > '}' {
  PN lit, code, first = PN_NIL;
  char *buf = (char *)malloc(yyleng + 24);
  int bn;
  if (!buf) potion_allocation_error();
  lit = PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf));
  bn = snprintf(buf, yyleng + 24, "${\\ %.*s};", (int)yyleng, yytext);
  P->dqpieces = PN_PUSH(P->dqpieces, lit);
  lit = P->dqpieces;
  code = p2_parse(P, PN_STRN(buf, bn), "<@{[]}>");
  free(buf);
  P->dqpieces = lit;
  if (PN_IS_PTR(code) && potion_ptr_type(code) == PN_TSOURCE && PN_IS_TUPLE(PN_S(code, 0)) && PN_TUPLE_LEN(PN_S(code, 0)) > 0)
    first = PN_TUPLE_AT(PN_S(code, 0), 0);
  P->dqpieces = PN_PUSH(P->dqpieces, first != PN_NIL ? first : PN_AST(VALUE, PN_STR("")));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "${$_[0]}" / "${$a[1]}": the scalar a reference element points to
dqderef3 = '${$' n3:dqid '[' - i3:mvalue - ']' '}' {
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, p5_deref(P, G->lineno, P->line, PN_AST2(MSG, p5_vn(P, "@", n3), PN_AST(LIST, PN_TUP(i3)))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
dqderef2 = '${$' < IDFIRST utfw* > '}' {
  PN nm = PN_STRN(yytext, yyleng);
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, p5_deref(P, G->lineno, P->line, PN_AST(MSG, p5_vn(P, "$", nm))));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# special variables that interpolate: caret names, comma, semicolon (not dot and bracket: a regex may end in them)
dqspecial = '$' < ( '^' [A-Z] | ',' | ';' | '.' | '/' | '`' | ['] | '$' !'{' | '0' ![0-9] ) > {
  PN nm = PN_STRCAT("$", yytext);
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(MSG, nm));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
# "${name}": the scalar $name
# "${^NAME}": a special variable with a long name
dqcaret = ( '${^' | '$' [ \t]+ '{^' ) < [A-Z_] [A-Za-z0-9_]* > '}' {
  PN nm = p5_caret_var(P, yytext);
  if (!strcmp(yytext, "GLOBAL_PHASE")) { p5_end_root(P); p5_phase_used = 1; }
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(MSG, nm));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
dqbrace = ( '${' | '$' [ \t]+ '{' ) < IDFIRST utfw* ('::' utfw+)* > '}' {
  PN nm = PN_STRN(yytext, yyleng);
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(MSG, p5_vn(P, "$", nm)));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
dqscalar = '$' < ( '::' IDFIRST utfw* | IDFIRST utfw* ) ('::' utfw+)* > {
  PN nm = PN_STRN(yytext, yyleng);
  P->dqpieces = PN_PUSH(P->dqpieces, PN_AST(VALUE, potion_bytes_string(P, PN_NIL, (PN)P->pbuf)));
  P->dqpieces = PN_PUSH(P->dqpieces, p5_sread(P, G->lineno, P->line, p5_vn(P, "$", nm)));
  P->pbuf = potion_asm_clear(P, P->pbuf);
}
str2 = q2 { P->pbuf = potion_asm_clear(P, P->pbuf); P->dqpieces = PN_TUP0(); }
       < (e2 | escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | c2)* >
       q2 { $$ = p5_dq_finish(P, G->lineno); }

# q// and balanced paired-delimiter variants. The capture remains raw so
# p5_q_string can preserve non-delimiter backslashes and suppress interpolation.
q = "q" !utfw - (
      '/' < q-slash-item* > '/'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x2f, 0x2f); }
    | '(' < q-paren-item* > ')'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x28, 0x29); }
    | '!' < q-bang-item* > '!'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x21, 0x21); }
    | '|' < q-bar-item* > '|'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x7c, 0x7c); }
    | '[' < q-square-item* > ']'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x5b, 0x5d); }
    | '{' < q-brace-item* > '}'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x7b, 0x7d); }
    | q-angle-open < q-angle-item* > q-angle-close
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x3c, 0x3e); }
    | ',' < q-comma-item* > ','
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x2c, 0x2c); }
    | "'" < q-quote-item* > "'"
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x27, 0x27); }
    | '"' < q-dquote-item* > '"'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x22, 0x22); }
    | '~' < q-tilde-item* > '~'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x7e, 0x7e); }
    | '^' < q-caret-item* > '^'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x5e, 0x5e); }
    | ';' < q-semi-item* > ';'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x3b, 0x3b); }
    | ':' < q-colon-item* > ':'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x3a, 0x3a); }
    | '@' < q-at-item* > '@'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x40, 0x40); }
    | '+' < q-plus-item* > '+'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x2b, 0x2b); }
    | '%' < q-pct-item* > '%'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x25, 0x25); }
    | '*' < q-star-item* > '*'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x2a, 0x2a); }
    | '#' < q-hash-item* > '#'
        { $$ = p5_q_string(P, G->lineno, yytext, yyleng, 0x23, 0x23); }
    ) -

q-comma-item = esc utf8 | !',' utf8
q-quote-item = esc utf8 | !"'" utf8
q-dquote-item = esc utf8 | !'"' utf8
q-tilde-item = esc utf8 | !'~' utf8
q-caret-item = esc utf8 | !'^' utf8
q-semi-item = esc utf8 | !';' utf8
q-colon-item = esc utf8 | !':' utf8
q-at-item = esc utf8 | !'@' utf8
q-plus-item = esc utf8 | !'+' utf8
q-pct-item = esc utf8 | !'%' utf8
q-star-item = esc utf8 | !'*' utf8
q-hash-item = esc utf8 | !'#' utf8
q-slash-item = esc utf8 | !'/' utf8
q-bang-item = esc utf8 | !'!' utf8
q-bar-item = esc utf8 | !'|' utf8
q-paren-item = esc utf8 | '(' q-paren-item* ')' | !')' utf8
q-square-item = esc utf8 | '[' q-square-item* ']' | !']' utf8
q-brace-item = esc utf8 | '{' q-brace-item* '}' | !'}' utf8
q-angle-open = '<'
q-angle-close = '>'
q-angle-item = esc utf8
             | q-angle-open q-angle-item* q-angle-close
             | !q-angle-close utf8

# qq// and paired-delimiter variants. Paired forms recurse so nested
# delimiters remain part of the value instead of terminating it early.
qq = "qq" !utfw - (
       '!' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-bang-c)*
       '!' { $$ = p5_dq_finish(P, G->lineno); }
     |        '/' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-slash-c)*
       '/' { $$ = p5_dq_finish(P, G->lineno); }
     | '(' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-paren-nested | qq-paren-c)*
       ')' { $$ = p5_dq_finish(P, G->lineno); }
     | '[' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-square-nested | qq-square-c)*
       ']' { $$ = p5_dq_finish(P, G->lineno); }
     | '{' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-brace-nested | qq-brace-c)*
       '}' { $$ = p5_dq_finish(P, G->lineno); }
     | "'" { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-quote-c)*
       "'" { $$ = p5_dq_finish(P, G->lineno); }
     | '|' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-bar-c)*
       '|' { $$ = p5_dq_finish(P, G->lineno); }
     | '"' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-dquote-c)*
       '"' { $$ = p5_dq_finish(P, G->lineno); }
     | '~' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-tilde-c)*
       '~' { $$ = p5_dq_finish(P, G->lineno); }
     | '^' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-caret-c)*
       '^' { $$ = p5_dq_finish(P, G->lineno); }
     | '<' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-angle-nested | qq-angle-c)*
       '>' { $$ = p5_dq_finish(P, G->lineno); }
     | &{ p5_qgd_open(G) } xutf8 { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-gen-c)*
       qq-gen-close { $$ = p5_dq_finish(P, G->lineno); }
     ) -


qx = "qx" !utfw - (
       '!' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-bang-c)*
       '!' { $$ = p5_readpipe_node(P, p5_dq_finish(P, G->lineno)); }
     |        '/' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-slash-c)*
       '/' { $$ = p5_readpipe_node(P, p5_dq_finish(P, G->lineno)); }
     | '(' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-paren-nested | qq-paren-c)*
       ')' { $$ = p5_readpipe_node(P, p5_dq_finish(P, G->lineno)); }
     | '[' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-square-nested | qq-square-c)*
       ']' { $$ = p5_readpipe_node(P, p5_dq_finish(P, G->lineno)); }
     | '{' { p5_dq_start(P); }
         (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-brace-nested | qq-brace-c)*
       '}' { $$ = p5_readpipe_node(P, p5_dq_finish(P, G->lineno)); }
     ) -


# `command`: readpipe of the interpolated text
bq = &{ p5_qd(0) } '`' { p5_dq_start(P); }
       (escn | escb | escf | escr | esct | escm | escu | escx | escc | '\\`' { P->pbuf = potion_asm_write(P, P->pbuf, "`", 1); } | dqvar | bq-c)*
     '`' { $$ = p5_readpipe_node(P, p5_dq_finish(P, G->lineno)); } -
bq-c = < (!'`' !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
       { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }

# $/ $, $; $. $^W in a q-string: the end of a run of characters, the variable is interpolated (dqspecial)
dqsp = '$' ( [,;./] | '^' [A-Z] )
dqspnos = '$' ( [,;.] | '^' [A-Z] )
qq-quote-c = < (!"'" !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
             { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }
qq-bar-c = < (!'|' !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
             { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }
qq-dquote-c = < (!'"' !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
             { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }
qq-tilde-c = < (!'~' !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
             { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }
qq-caret-c = < (!'^' !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
             { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }
qq-angle-c = < (!'<' !'>' !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
             { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }
qq-angle-nested = '<' { P->pbuf = potion_asm_write(P, P->pbuf, "<", 1); }
                   (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-angle-nested | qq-angle-c)*
                 '>' { P->pbuf = potion_asm_write(P, P->pbuf, ">", 1); }

xutf8 = [\300-\376] [\200-\277]+
qq-gen-close = &{ p5_qgd_at(G) } xutf8
qq-gen-c = < (!qq-gen-close !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) (utf8 | xutf8))+ >
             { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }
qq-bang-c = < (!'!' !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
            { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }
qq-slash-c = < (!'/' !esc !dqspnos !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
             { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }

qq-paren-c = < (!'(' !')' !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
             { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }
qq-paren-nested = '(' { P->pbuf = potion_asm_write(P, P->pbuf, "(", 1); }
                   (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-paren-nested | qq-paren-c)*
                 ')' { P->pbuf = potion_asm_write(P, P->pbuf, ")", 1); }

qq-square-c = < (!'[' !']' !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
              { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }
qq-square-nested = '[' { P->pbuf = potion_asm_write(P, P->pbuf, "[", 1); }
                    (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-square-nested | qq-square-c)*
                  ']' { P->pbuf = potion_asm_write(P, P->pbuf, "]", 1); }

qq-brace-c = < (!'{' !'}' !esc !dqsp !('$' IDFIRST) !('${$' IDFIRST) !('$#' (IDFIRST | '$' | '{')) utf8)+ >
             { P->pbuf = potion_asm_write(P, P->pbuf, yytext, yyleng); }
qq-brace-nested = '{' { P->pbuf = potion_asm_write(P, P->pbuf, "\x7b", 1); }
                   (escn | escb | escf | escr | esct | escm | escu | escx | escc | dqvar | qq-brace-nested | qq-brace-c)*
                 '}' { P->pbuf = potion_asm_write(P, P->pbuf, "\x7d", 1); }


# qw(word list) literal, whitespace-separated words between any
# matching delimiter pair; !utfw keeps 'qwx(...)' a normal call.
# Bracket pairs nest (qw( a (b) )), a backslash escapes the next character.
qwa_inner = ( '\\' . | '<' qwa_inner '>' | !'<' !'>' . )*
qwp_inner = ( '\\' . | '(' qwp_inner ')' | !'(' !')' . )*
qwb_inner = ( '\\' . | '[' qwb_inner ']' | !'[' !']' . )*
qwc_inner = ( '\\' . | '{' qwc_inner '}' | !'{' !'}' . )*
qw = "qw" !utfw - ( < '(' qwp_inner > ')' | < '[' qwb_inner > ']' | < '{' qwc_inner > '}' | < '<' qwa_inner > '>' | < '/' ( '\\' . | [^/] )* > '/' | < '!' ( '\\' . | [^!] )* > '!' | < '|' ( '\\' . | [^|] )* > '|' | < ',' ( '\\' . | [^,] )* > ',' ) - { $$ = p5_qw_words(P, G->lineno, yytext, yyleng); }

unq-char = '{' unq-char+ '}'
         | '[' unq-char+ ']'
         | '(' unq-char+ ')'
         | !'#' !',' !'=>' !'{' !'[' !'(' !'}' !']' !')' utf8
unq-sep = sep !'#' !',' !'=>' !'{' !'[' !'('
unquoted = < (!unq-sep !listref-end unq-char)+ > { $$ = PN_STRN(yytext, yyleng) }

# lexer rules which are only printed with -DP, not with -Dp:
- = (pod | space | comment)*
-- = (pod | space | comment | semi)*
sep = semi (pod | space | comment | semi)*
# POD block: a line starting with =word up to a line starting with =cut
# (or EOF). The leading newline is part of the rule, so '=' in column 0 right
# after a newline only, or at the start of the input (File/Basename.pm starts with =head1).
pod = (end-of-line | &{ G->pos == 0 }) '=' [a-zA-Z]
      (!(end-of-line '=cut') (end-of-line | utf8))*
      (end-of-line '=cut' (!end-of-line utf8)*)?
comment	= &{ G->pos == 0 || G->buf[G->pos - 1] == '\n' } '#' [ \t]* "line" [ \t]+ < [0-9]+ > [ \t]* { p5_line_directive(G, yytext, NULL, 0) }
          ( '"' < [^"\n]+ > '"' { p5_line_directive(G, NULL, yytext, yyleng) } | < [^ \t\r\n]+ > { p5_line_directive(G, NULL, yytext, yyleng) } )? [ \t]* &end-of-line   # #line 3 "file": perl's line directive
        | '#' (!end-of-line utf8)*
# PSXSPC
# \240 U+A0 NO-BREAK SPACE
# \205 U+85 NEL
space = ' ' | '\f' | '\v' | '\t' | '\205' | '\240' | end-of-line
end-of-line = ( '\r\n' | '\n' | '\r' )
  { ++G->lineno; P->line = yylastline(G, thunk->begin); }
end-of-file = !'\0'
dqid = < IDFIRST utfw* ('::' utfw+)* > { $$ = PN_STRN(yytext, yyleng) }
id = < IDFIRST utfw* > { $$ = p5_uni_warn(P, yytext, yyleng) }
# Foo::bar function name: package namespaces are not modelled, it is one flat name
qid = < IDFIRST utfw* ('::' IDFIRST utfw*)* > !'::::' { $$ = p5_idname(P, G->filename, G->lineno, yytext, yyleng) }
    | a:qid0 c:qcolons b:qid0 { PN ab = PN_STRCAT(PN_STR_PTR(a), PN_STR_PTR(c)); $$ = PN_STRCAT(PN_STR_PTR(ab), PN_STR_PTR(b)) }   # Bear::::baz: baz of package Bear:: (package Bear here); foo::::::bar
qcolons = < '::::' ('::')* > { $$ = PN_STRN(yytext + 2, yyleng - 2) }
qid0 = < IDFIRST utfw* ('::' IDFIRST utfw*)* > { $$ = p5_idname(P, G->filename, G->lineno, yytext, yyleng) }
# package-qualified variable name: $::x, $Foo::Bar::x
gid = < '::'? IDFIRST utfw* ('::' utfw+)* > { $$ = p5_idname(P, G->filename, G->lineno, yytext, yyleng) }
# purely numeric variable name (@4, $4[0], %4: perl's global numeric names)
digitname = < [0-9]+ > { $$ = PN_STRN(yytext, yyleng) }
# isWORDCHAR && IDFIRST, no numbers
IDFIRST = [A-Za-z_]
     | ( [\300-\337] [\200-\277] | [\340-\357] [\200-\277] [\200-\277] | [\360-\364] [\200-\277] [\200-\277] [\200-\277] ) &{ yy_uni(G, 1) }
# isWORDCHAR? \w and [:word:]
utfw = [A-Za-z0-9_]
     | ( [\300-\337] [\200-\277] | [\340-\357] [\200-\277] [\200-\277] | [\360-\364] [\200-\277] [\200-\277] [\200-\277] ) &{ yy_uni(G, 0) }
# isWORDCHAR && XID_Continue
#IDCONT = [A-Za-z0-9_ ():\240-]
#     | '\304' [\250-\277]
#     | [\305-\337] [\200-\277]
#     | [\340-\357] [\200-\277] [\200-\277]
#     | [\360-\364] [\200-\277] [\200-\277] [\200-\277]
#IDPRINT = [\40-\176]
#     | [\302-\337] [\200-\277]
#     | [\340-\357] [\200-\277] [\200-\277]
#     | [\360-\364] [\200-\277] [\200-\277] [\200-\277]

utf8 = [\t\40-\176]
     | [\302-\337] [\200-\277]
     | [\340-\357] [\200-\277] [\200-\277]
     | [\360-\364] [\200-\277] [\200-\277] [\200-\277]
     | end-of-line
     | [\001-\010\013\014\016-\037\177]   # control characters (perl takes any byte)
     | &{ G->pos < G->limit && G->buf[G->pos] == 0 } .   # a NUL: 'Perl\0Rules' (greg classes cannot hold \0)
     | [\200-\377]                         # a byte that is no UTF-8 sequence (latin-1 source text)

# for potion_sig, used in the runtime initialization
sig = args+ end-of-file
args = arg-list (arg-sep arg-list)*
arg-list = arg-set (optional arg-set)?
         | optional arg-set
arg-set = arg (comma - arg)*

arg-name = < utfw+ > - { $$ = PN_STRN(yytext, yyleng) }
arg-modifier = < ('-' | '\\' | '*' ) >  { $$ = PN_NUM(yytext[0]); }
# for FFIs, map to potion and C types. See potion_type_char()
arg-type = < [NBIDS&oTaubnsFPlkftxrcdm] > - { $$ = PN_NUM(yytext[0]) }
arg = m:arg-modifier n:arg-name assign t:arg-type
                        { SRC_TPL3(n,t,m) }
    | m:arg-modifier n:arg-name
                        { SRC_TPL3(n,PN_ZERO,m) }
    | n:arg-name assign t:arg-type
                        { SRC_TPL2(n,t) }
    | n:arg-name defassign d:value     # x:=0, optional
                        { SRC_TPL3(n, PN_NUM(':'), PN_S(d,0)) }
    # single types without name (N,o) as for FFIs forbidden, use (dummy=N) instead
    # | assign t:arg-type { SRC_TPL2(PN_STR(""),t) }
    | n:arg-name        { SRC_TPL1(n) }
optional = '|' -        { SRC_TPL1(PN_NUM('|')) }
arg-sep = '.' -         { SRC_TPL1(PN_NUM('.')) } #x,y... ignore rest

# p5 sigs. used by the seperate p2_sig, already in compiled 3-tuple format
sig_p5 = args2* end-of-file
args2 = arg2-list (arg2-yada)*
YADA = "..."
arg2-yada = YADA -  { SRC_TPL1(PN_NUM('.')) }
arg2-list = arg2-set (optional arg2-set)?
          | optional arg2-set
arg2-set = arg2 (comma - arg2)*

arg2-sigil = < [$@%] >          { $$ = PN_STRN(yytext, yyleng) }
arg2-name = s:arg2-sigil i:id - { p5_decl_note(s, i); $$ = potion_str_add(P, 0, s, i) }
# types are classes
arg2-type = !'$' i:id space+  { p5_sigtype_last = i; $$ = p5_sig_class(P, i); if (!$$) yyerror(G,"Invalid signature type") }
arg2 = !arg2-sigil t:arg2-type m:arg-modifier n:arg2-name { SRC_TPL3(n,t,m); p5_sigtype_note(P, 1) }
     | !arg2-sigil t:arg2-type n:arg2-name '?' -	{ SRC_TPL3(n,PN_NUM(':'), PN_NIL); p5_sigtype_note(P, 1) }   # Int $y?: optional
     | !arg2-sigil t:arg2-type n:arg2-name 		{ SRC_TPL2(n,t); p5_sigtype_note(P, 1) }
     | m:arg-modifier n:arg2-name 		 	{ SRC_TPL3(n,PN_ZERO,m); p5_sigtype_note(P, 0) }
     | n:arg2-name '?' -				{ SRC_TPL3(n,PN_NUM(':'), PN_NIL); p5_sigtype_note(P, 0) }
     | n:arg2-name - assign d:value			{ SRC_TPL3(n,PN_NUM(':'), PN_S(d,0)); p5_sigtype_note(P, 0) }
     | n:arg2-name					{ SRC_TPL1(n); p5_sigtype_note(P, 0) }


%%

/* a name with non-ASCII characters: the TR39 checks (mixed scripts, confusables) only warn */
static PN p5_uni_warn_at(Potion *P, const char *file, long line, const char *name, int len) {
  int i;
  for (i = 0; i < len; i++)
    if ((unsigned char)name[i] >= 0x80) {
      const char *msg = potion_uni_ident_check(name, len);
      if (msg) fprintf(stderr, "%s:%ld: Warning: %s: %.*s\n", file ? file : "-", line, msg, len, name);
      break;
    }
  return PN_STRN((char *)name, len);
}
/* The user operators of p5 macros are matched character by character, so that the rules consume input
 * (a rule that can match the empty string made `power` "possibly left recursive") and so that the input
 * buffer is refilled as needed: mark() remembers the start, step() accepts a next character that keeps
 * the text a prefix of an operator of KIND, done() says the text is exactly an operator (a word operator must
 * not continue as an identifier). */
static int p5_mop_start;
static int p5_mop_mark(GREG *G) { p5_mop_start = G->pos; return 1; }
static int p5_mop_step(GREG *G, int kind) {
  const char *t = G->buf + p5_mop_start;
  int n = G->pos - p5_mop_start + 1, i;
  for (i = 0; i < p5_mops_n; i++)
    if (p5_mops[i].kind == kind && (int)strlen(p5_mops[i].text) >= n && !strncmp(p5_mops[i].text, t, n)) return 1;
  return 0;
}
static int p5_mop_done(GREG *G, int kind) {
  const char *t = G->buf + p5_mop_start;
  int n = G->pos - p5_mop_start, i;
  for (i = 0; i < p5_mops_n; i++) {
    if (p5_mops[i].kind != kind || (int)strlen(p5_mops[i].text) != n || strncmp(p5_mops[i].text, t, n)) continue;
    if ((isalpha((unsigned char)p5_mops[i].text[0]) || p5_mops[i].text[0] == '_') && G->pos < G->limit &&
        (isalnum((unsigned char)G->buf[G->pos]) || G->buf[G->pos] == '_')) continue;
    return 1;
  }
  return 0;
}
/* A bare `{` at the start of a statement is a block or an anonymous hash (perl guesses on the
 * first element: a bareword not followed by `=>` is a block, anything else is a hashref).
 * Declines the block path (returns 0) when the first element is a hashref, so it falls back to
 * the `s:sets`/`anonhash` path.  A statement-leading `{ 'x', 'y' }` (comma-only even list,
 * non-bareword first element) used to commit to the block path and yield an ARRAY instead of
 * a HASH (roast5 comp/term.t 15/19). */
static int p5_lb_not_hashref(GREG *G) {
  const char *p = G->buf + G->pos, *end = G->buf + G->limit;
  if (p >= end) return 1;
  const char *start = p + 1;
  p++;   /* skip the '{' */
  int depth = 1, first = 1;
  unsigned char fc = 0;
  const char *fc_end = 0;
  while (p < end && depth > 0) {
    unsigned char c = (unsigned char)*p;
    if (c == '#' && (p == start || p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n' || p[-1] == '\r')) {
      while (p < end && *p != '\n' && *p != '\r') p++;
      continue;
    }
    if (first && c != ' ' && c != '\t' && c != '\n' && c != '\r') {
      fc = c; first = 0;
      if (isalpha(c) || c == '_') { fc_end = p; while (fc_end < end && (isalnum((unsigned char)*fc_end) || *fc_end == '_')) fc_end++; }
      else if (c >= '0' && c <= '9') { fc_end = p; while (fc_end < end && (isalnum((unsigned char)*fc_end) || *fc_end == '.' || *fc_end == '_')) fc_end++; }
      else if (c == '\'' || c == '"') { char q = c; const char *e = p + 1; while (e < end && *e != q) { if (*e == '\\') e++; e++; } fc_end = (e < end ? e + 1 : p + 1); }
    }
    if (c == '\'' || c == '"') { char q = c; p++; while (p < end && *p != q) { if (*p == '\\') p++; p++; } p++; continue; }
    if (c == '{') depth++;
    else if (c == '}') depth--;
    else if (c == ';' && depth == 1) return 1;   /* a top-level `;`: it is a block, not a hash */
    p++;
  }
  /* no top-level `;`: a scoped first element (bareword, number, or string) is a hashref only when it
   * is a list element (followed by `,` or `=>`, with or without a space); a single element is a
   * block, as in perl. A first element we do not scope ($/@/%, `(`, ...) stays a hashref (the old
   * conservative guess). */
  if (fc && fc_end) { const char *q = fc_end;
    if (q < end && (*q == ',' || *q == '=')) return 0;   /* a,b / a=>1 / 1,2 / "a","b": a hash key (no space) */
    while (q < end && (*q == ' ' || *q == '\t')) q++;
    if (q < end && *q == ',') return 0;                 /* a , b / 'x' , 'y' / 1 , 2: a comma list */
    if (q + 1 < end && *q == '=' && q[1] == '>') return 0;   /* a => 1: a hash key */
    return 1;   /* a single element not followed by `=>`/`,`: a block */
  }
  if (fc == '{') return 1;   /* a nested brace: a block (a hashref can't start with `{`) */
  if (fc) return 0;   /* unscoped non-bareword first element, no `;`: a hashref */
  return 1;   /* empty: a block */
}
/* Combine p5_lb_zero() with the hashref peek: save the depth, set it to 0, and decline the
 * block path (restoring the depth) when the brace body is an anonymous hash. */
static int p5_lb_bare_block_guard(GREG *G) {
  if (p5_lb_sp < 64) p5_lb_saved[p5_lb_sp++] = p5_lb_depth;
  p5_lb_depth = 0;
  if (!p5_lb_not_hashref(G)) { if (p5_lb_sp > 0) p5_lb_depth = p5_lb_saved[--p5_lb_sp]; return 0; }
  return 1;
}
/* the UTF-8 character just matched ends at the input position: is it an XID_Start/XID_Continue
 * identifier character (core/unicode.c)? Looks back, never refills the input buffer. */
static int yy_uni(GREG *G, int first) {
  long q = G->pos, n;
  while (q > 0 && G->pos - q < 4 && ((unsigned char)G->buf[q - 1] & 0xC0) == 0x80) q--;
  if (q <= 0 || (unsigned char)G->buf[q - 1] < 0xC0) return 0;
  q--;
  n = G->pos - q;
  return potion_uni_ident_len(G->buf + q, n, first) == n;
}

/* The patterns of the tree predicates are built on their first use, and building allocates:
 * do it before the parse starts, so that no predicate triggers a gc while a caller holds a raw
 * PN_STR_PTR (a gc moves strings) */
static void p5_init_patterns(Potion *P) {
  static int done;
  if (done) return;
  done = 1;
  p5_undef_target(P, PN_NIL); p5_unparen(P, PN_NIL); p5_cond(P, 0, PN_NIL, PN_NIL);
  p5_arrayish(P, PN_NIL); p5_is_elem(P, PN_NIL); p5_is_cat(P, PN_NIL); p5_is_listlit(P, PN_NIL);
  p5_is_unq(P, PN_NIL); p5_is_hints_read(P, PN_NIL); p5_is_subdef(P, PN_NIL);
  p5_is_field_ref(P, PN_NIL, PN_NIL); p5_slurpy_sigil(P, PN_NIL); p5_list_call(P, PN_NIL, 0);
  p5_top_args(P, PN_NIL);
}

/* eval "STRING" with a syntax error longjmps out of the parse: free the greg state */
static void p5_parse_abort(void *G) {
  p5_parse_depth--;
  YY_NAME(parse_free)((GREG *)G);
}

/* does the source use the pos function: the word pos (not a method, hash key or longer name) */
static int p5_mentions_pos(const char *c) {
  const char *p = c;
  while ((p = strstr(p, "pos"))) {
    int before = p == c ? ' ' : (unsigned char)p[-1], after = (unsigned char)p[3];
    int wb = before == '_' || before == '$' || before == '@' || before == '%' || before == '>' || before == ':' || before == '&' || (before >= '0' && before <= '9') ||
             (before >= 'a' && before <= 'z') || (before >= 'A' && before <= 'Z');
    int wa = after == '_' || (after >= '0' && after <= '9') || (after >= 'a' && after <= 'z') || (after >= 'A' && after <= 'Z');
    if (!wb && !wa) return 1;
    p += 3;
  }
  return 0;
}
PN p2_parse(Potion *P, PN code, char *filename) {
  GREG *G = YY_NAME(parse_new)(P);
  int dofile = 0; /* a run-time require / do FILE: never the program itself (a compiled .tc program parses no main source) */
  p5_init_patterns(P);
  if (filename && !strcmp(filename, "<eval>")) { /* the file of a run-time require / do FILE (p5_dofile): its own name */
    PN dk = potion_str(P, "$P5::DOFILE");
    PN dv = potion_bind(P, P->lobby, dk) == PN_NIL ? PN_NIL : potion_send(P->lobby, dk);
    if (PN_IS_STR(dv) && PN_STR_LEN(dv)) {
      filename = strdup(PN_STR_PTR(dv)); /* kept: the positions of the file's code name it */
      if (!filename) potion_allocation_error();
      dofile = 1;
      potion_define_global(P, dk, PN_NIL); /* once: an eval STRING in the file is an eval again */
    }
  }
  int oldyypos = P->yypos;
  PN oldinput = P->input;
  PN oldsource = P->source;
  struct PNParseRoot root;
  if ((PN_IS_STR(code) || (PN_IS_PTR(code) && PN_TYPE(code) == PN_TBYTES)) && PN_STR_LEN(code) >= 3 &&
      !memcmp(PN_STR_PTR(code), "\xEF\xBB\xBF", 3)) /* a UTF-8 byte order mark: the source is UTF-8, as with use utf8 */
    code = potion_str2(P, PN_STR_PTR(code) + 3, PN_STR_LEN(code) - 3);
  else if ((PN_IS_STR(code) || (PN_IS_PTR(code) && PN_TYPE(code) == PN_TBYTES)) && filename && filename[0] != '<' && filename[0] != '(' && strcmp(filename, "-"))
    code = potion_send(P->lobby, PN_STR("p5srcchars"), code); /* lib/p5/p5file.c */
  if ((PN_IS_STR(code) || (PN_IS_PTR(code) && PN_TYPE(code) == PN_TBYTES)) && filename &&
      filename[0] != '<' && filename[0] != '(' && memchr(PN_STR_PTR(code), '\r', PN_STR_LEN(code))) {
    /* a source file with CRLF line ends: perl's lexer drops the CR before each LF (no PERL_STRICT_CR),
       so heredocs and strings spanning lines get "\n" (a Windows checkout with core.autocrlf);
       eval strings keep their CRs */
    const char *s = PN_STR_PTR(code);
    long n = PN_STR_LEN(code), i, j = 0;
    char *b = malloc(n + 1);
    if (!b) potion_allocation_error();
    for (i = 0; i < n; i++) if (!(s[i] == '\r' && i + 1 < n && s[i + 1] == '\n')) b[j++] = s[i];
    code = potion_str2(P, b, j);
    free(b);
  }
  code = p5_expand_formats(P, code);
  code = p5_expand_heredocs(P, code);
  code = p5_expand_constants(P, code);
  code = p5_expand_lvsubs(P, code);
  code = p5_expand_core(P, code);
  P->yypos = 0;
  P->input = code;
  P->source = PN_NIL;
  P->pbuf = potion_asm_new(P);
  p5_prescan_subs(P, PN_STR_PTR(code), PN_STR_LEN(code));
  /* a required file or eval string parses while the actions of the outer parse run: the flags of the outer source come back after it */
  int old_ofs = p5_ofs_used, old_want = p5_want_used, old_caller = p5_caller_used, old_isadyn = p5_isa_dyn, old_pos = p5_pos_used, old_lsep = p5_lsep_used;
  int old_repl = p5_repl, old_in_my = p5_in_my, old_rdecl_n = p5_rdecl_n, old_goto = p5_goto_used; long old_cursub_line = p5_cursub_line;
  const char *old_evlex = p5_evlex;
  char *own_evlex = NULL;
  int old_lex_n = p5_lex_n;
  p5_repl = 0; p5_in_my = 0;
  if (!(filename && filename[0] == '<' && strcmp(filename, "<eval>") && p5_parse_depth > 0))
    p5_lex_n = 0; /* an eval string or a required file sees no lexicals of the parse that runs it: an eval string gets the
                     variables of its site at run time (p5_evlex) */
  int old_evalparse = p5_evalparse;
  p5_evalparse = filename && !strcmp(filename, "<eval>");
  int old_valparse = p5_valparse;
  p5_valparse = p5_evalparse || dofile;
  if (filename && !strcmp(filename, "<eval>")) { /* the loop of p2 -d sets $P2::repl: see p5_vn */
    PN fk = potion_str(P, "$P2::repl"), rv = potion_bind(P, P->lobby, fk) == PN_NIL ? PN_NIL : potion_send(P->lobby, fk);
    p5_repl = PN_IS_INT(rv) && PN_INT(rv) != 0;
    fk = potion_str(P, "$P2::evlex"); /* the site lexicals of an eval STRING (p5_evalstr) */
    rv = potion_bind(P, P->lobby, fk) == PN_NIL ? PN_NIL : potion_send(P->lobby, fk);
    p5_evlex = own_evlex = PN_IS_STR(rv) && PN_STR_LEN(rv) ? strdup(PN_STR_PTR(rv)) : NULL;
  } else if (filename && filename[0] == '<' && p5_parse_depth > 0) {
    p5_repl = old_repl; /* "<@{[]}>", "<s///>": the expression of a string or a replacement, inside the input being parsed */
  } else p5_evlex = NULL; /* a required file */
  p5_ofs_used = strstr(PN_STR_PTR(code), "$,") != NULL;
  p5_want_used = strstr(PN_STR_PTR(code), "wantarray") != NULL;
  p5_caller_used = strstr(PN_STR_PTR(code), "caller") != NULL;
  int old_mainparse = p5_mainparse;
  p5_mainparse = p5_parse_depth == 0 && filename && filename[0] != '<' && !p5_main_done && !dofile; /* the program itself: not an eval string, a snippet, a required file */
  if (p5_mainparse) { p5_eval_used = strstr(PN_STR_PTR(code), "eval") != NULL; p5_mainvars_n = 0; }
  p5_isa_dyn = strstr(PN_STR_PTR(code), "ISA") && (strstr(PN_STR_PTR(code), "local @") || strstr(PN_STR_PTR(code), "local *") || strstr(PN_STR_PTR(code), "$#") ||
                                                   strstr(PN_STR_PTR(code), "ISA[") || strstr(PN_STR_PTR(code), "ISA,") || strstr(PN_STR_PTR(code), "ISA)") || strstr(PN_STR_PTR(code), "undef") ||
                                                   strstr(PN_STR_PTR(code), "push")); /* push @Pkg::ISA, .. */
  p5_pos_used = p5_mentions_pos(PN_STR_PTR(code));
  p5_lsep_used = strstr(PN_STR_PTR(code), "$\"") != NULL;
  p5_goto_used = strstr(PN_STR_PTR(code), "goto") != NULL;
  p5_cursub_line = p5_cursub_feature(PN_STR_PTR(code));
  { /* perl 5.38's class syntax when the source enables the feature (an eval STRING keeps it), else cperl's */
    const char *c = PN_STR_PTR(code);
    int f = strstr(c, "feature") && (strstr(c, "'class'") || strstr(c, "\"class\"") || strstr(c, "qw(class") || strstr(c, " class)") || strstr(c, " class "));
    if (f || p5_parse_depth == 0) p5_class538 = f;
  }
  { /* $` and $' cost a copy of the subject per match: published only once a source mentions them */
    static int first = 1;
    const char *c = PN_STR_PTR(code);
    if (first && p5_mainparse) { potion_regex_prepost = 0; first = 0; } /* the program's own source decides: a compiled program
                                                                          (no parse of it) keeps them, an eval string only adds */
    if (strstr(c, "$`") || strstr(c, "$'") || strstr(c, "${`}") || strstr(c, "${'}") || strstr(c, "PREMATCH") || strstr(c, "POSTMATCH"))
      potion_regex_prepost = 1;
  }
  p5_prescan_macros(PN_STR_PTR(code), PN_STR_LEN(code));
#ifdef DEBUG
  yydebug = P->flags;
#endif

  G->filename = filename;
  const char *old_cur_filename = p5_cur_filename;
  p5_cur_filename = filename;
  root.ss = &G->ss; root.vals = &G->vals; root.nvals = &G->valslen;
  root.prev = P->parse_roots;
  root.abort = p5_parse_abort; root.parse = G;
  P->parse_roots = &root;
  P->fileno = PN_PUT(pn_filenames, PN_STR(filename));
  p5_parse_depth++;
  p5_bm_reset(G);
  volatile PN old_attrs = p5_attr_pending; /* a nested parse (require, eval STRING at parse time) has its own queue of attribute calls */
  if (old_attrs) p5_attr_pending = PN_TUP0();
  if (!YY_NAME(parse)(G)) {
    YY_ERROR("** Syntax error");
    if (!p5_soft_failed) fprintf(stderr, "%s", PN_STR_PTR(code));
  }
  p5_parse_depth--;
  if (old_attrs) p5_attr_pending = old_attrs;
  if (p5_mainparse) p5_main_done = 1;
  p5_cur_filename = old_cur_filename;
  P->parse_roots = root.prev;
  p5_bm_reset(NULL);
  YY_NAME(parse_free)(G);
  p5_ofs_used = old_ofs; p5_want_used = old_want; p5_caller_used = old_caller || p5_caller_used; /* a module using caller (Carp) needs the frames of the code after its use */ p5_isa_dyn = old_isadyn; p5_pos_used = old_pos; p5_lsep_used = old_lsep; p5_cursub_line = old_cursub_line; p5_goto_used = old_goto;
  p5_repl = old_repl; p5_in_my = old_in_my; p5_rdecl_n = old_rdecl_n; p5_mainparse = old_mainparse;
  p5_evlex = old_evlex; free(own_evlex); p5_lex_n = old_lex_n; p5_evalparse = old_evalparse; p5_valparse = old_valparse;

  code = P->source;
  P->source = oldsource;
  P->yypos = oldyypos;
  P->input = oldinput;
  return code;
}

// duplicate but still needed to compile internal methods
PN potion_sig(Potion *P, char *fmt) {
  PN out = PN_NIL;
  if (fmt == NULL) return PN_NIL;
  if (fmt[0] == '\0') return PN_FALSE;

  GREG *G = YY_NAME(parse_new)(P);
  int oldyypos = P->yypos;
  PN oldinput = P->input;
  PN oldsource = P->source;
  struct PNParseRoot root;
  P->yypos = 0;
  P->input = potion_byte_str(P, fmt);
  P->source = out = PN_TUP0();
  P->pbuf = NULL;
  /* the greg value stack holds young strings (arg names) between actions: root it like p2_parse does,
   * else a GC in the middle of the parse frees them and the next action pushes a stale pointer
   * into the sig tuple (crash in the mark of a later GC, P2_GCSTRESS=1..20) */
  root.ss = &G->ss; root.vals = &G->vals; root.nvals = &G->valslen;
  root.prev = P->parse_roots;
  root.abort = p5_parse_abort; root.parse = G;
  P->parse_roots = &root;
#ifdef DEBUG
  yydebug = P->flags;
#endif

  if (!YY_NAME(parse_from)(G, yy_sig))
    YY_ERROR("** Signature syntax error");
  P->parse_roots = root.prev;
  YY_NAME(parse_free)(G);

  out = P->source;
  P->source = oldsource;
  P->yypos = oldyypos;
  P->input = oldinput;
  return out;
}

PN p2_sig(Potion *P, char *fmt) {
  PN out = PN_NIL;
  if (fmt == NULL) return PN_NIL; // no signature, arg check off
  if (fmt[0] == '\0') return PN_FALSE; // empty signature, no args

  GREG *G = YY_NAME(parse_new)(P);
  int oldyypos = P->yypos;
  PN oldinput = P->input;
  PN oldsource = P->source;
  struct PNParseRoot root;
  P->yypos = 0;
  P->input = potion_byte_str(P, fmt);
  P->source = out = PN_TUP0();
  P->pbuf = NULL;
  root.ss = &G->ss; root.vals = &G->vals; root.nvals = &G->valslen;
  root.prev = P->parse_roots;
  root.abort = p5_parse_abort; root.parse = G;
  P->parse_roots = &root;
#ifdef DEBUG
  yydebug = P->flags;
#endif

  if (!YY_NAME(parse_from)(G, yy_sig_p5))
    YY_ERROR("** Signature syntax error");
  P->parse_roots = root.prev;
  YY_NAME(parse_free)(G);

  out = P->source;
  P->source = oldsource;
  P->yypos = oldyypos;
  P->input = oldinput;
  return out;
}

int potion_sig_find(Potion *P, PN cl, PN name)
{
  PN_SIZE idx = 0;
  PN sig;
  if (PN_TYPE(cl) == PN_TVTABLE) /* calling a class: its ctor holds the sig */
    cl = ((struct PNVtable *)cl)->ctor;
  else if (!PN_IS_CLOSURE(cl))
    cl = potion_obj_get_call(P, cl);

  if (!PN_IS_CLOSURE(cl))
    return -1;

  sig = PN_CLOSURE(cl)->sig;
  if (!PN_IS_TUPLE(sig))
    return -1;

  /* sig entries: name, name type, name ':' default, or name 0 modifier.
   * Names from other front ends (p6) are not interned: compare content. */
  {
    PN_SIZE i, n = PN_TUPLE_LEN(sig);
    for (i = 0; i < n; i++) {
      PN v = PN_TUPLE_AT(sig, i);
      if (!PN_IS_STR(v)) continue;
      if (v == name ||
          (PN_IS_STR(name) && PN_STR_LEN(v) == PN_STR_LEN(name)
           && !memcmp(PN_STR_PTR(v), PN_STR_PTR(name), PN_STR_LEN(name))))
        return idx;
      idx++;
      if (i + 2 < n && PN_TUPLE_AT(sig, i + 1) == PN_NUM(':'))
        i += 2; /* skip the default value, it may be a string */
    }
  }

  return -1;
}

/** look back in the line for the prev. \n and back forth for the next \n
  */
static PN yylastline(struct _GREG *G, int pos) {
  char *c, *nl, *s = G->buf;
  int i, l;
  for (i=pos-1; i>=0 && (*(s+i) != 10); i--);
  if (i) nl = s+i+1; else nl = s;
  c = strchr(nl, 10);
  l = c ? c - nl : s + pos - nl;
  return l ? potion_byte_str2(G->data, nl, l) : PN_NIL;
}

/* qq with any non-ASCII delimiter (perl takes one (extended) UTF-8 character): the opening one is recorded by a
 * predicate, the closing one is the same byte sequence */
static char p5_qgd[8];
static int p5_qgdn;
static int p5_qgd_open(struct _GREG *G) {
  int n = 1;
  unsigned char c;
  if (G->pos >= G->limit) return 0;
  c = (unsigned char)G->buf[G->pos];
  if (c < 0xc0) return 0;
  while (n < 7 && G->pos + n < G->limit && ((unsigned char)G->buf[G->pos + n] & 0xc0) == 0x80) n++;
  memcpy(p5_qgd, G->buf + G->pos, n); p5_qgdn = n;
  return 1;
}
static int p5_qgd_at(struct _GREG *G) {
  return p5_qgdn && G->pos + p5_qgdn <= G->limit && !memcmp(G->buf + G->pos, p5_qgd, p5_qgdn);
}
/* m 0PAT0: the alphanumeric delimiter of a match (after a blank), recorded by a predicate */
static char p5_rxad;
static int p5_rxad_open(struct _GREG *G) {
  if (G->pos >= G->limit) return 0;
  p5_rxad = G->buf[G->pos];
  return 1;
}
static int p5_rxad_at(struct _GREG *G) { return G->pos < G->limit && G->buf[G->pos] == p5_rxad; }
static int p5_attr_scan(struct _GREG *G, int decl) {
  Potion *P = G->data;
  const char *b = G->buf;
  int n = G->limit, i = G->pos, any = 0;
  while (i < n && isspace((unsigned char)b[i])) i++;
  if (i >= n || b[i] != ':' || (i + 1 < n && b[i + 1] == ':')) { p5_attr_end = G->pos; return 1; }
  if (decl && i + 1 < n && b[i + 1] == '=') { YY_ERROR("** Use of := for an empty attribute list is not allowed"); return 0; }
  i++;
  for (;;) {
    while (i < n && isspace((unsigned char)b[i])) i++;
    if (i >= n || !(isalpha((unsigned char)b[i]) || b[i] == '_' || ((unsigned char)b[i] & 0x80))) break;
    while (i < n && p5_attr_idch((unsigned char)b[i])) i++;
    any = 1;
    if (i < n && b[i] == '(') { /* a parameter: balanced parentheses, a backslash escapes */
      int d = 0;
      for (; i < n; i++) {
        if (b[i] == '\\' && i + 1 < n) { i++; continue; }
        if (b[i] == '(') d++;
        else if (b[i] == ')' && --d == 0) { i++; break; }
      }
      if (d > 0) { YY_ERROR("** Unterminated attribute parameter in attribute list"); return 0; }
    }
    while (i < n && isspace((unsigned char)b[i])) i++;
    if (i < n && b[i] == ':' && !(i + 1 < n && b[i + 1] == ':')) i++; /* the separator: ':' or white space */
  }
  if (i < n) {
    int ok = strchr(decl ? ";=)},]" : ";{}()", b[i]) != NULL;
    if (!ok && decl) { /* my $x :shared ||= 1: an op-assignment */
      int j = i;
      while (j < n && strchr("|&/+-*.^%<>x", b[j])) j++;
      ok = j > i && j < n && b[j] == '=';
    }
    if (!ok) {
      char m[96];
      if (!any || !isprint((unsigned char)b[i])) snprintf(m, sizeof m, "** Syntax error");
      else snprintf(m, sizeof m, "** Invalid separator character '%c' in attribute list", b[i]);
      YY_ERROR(m);
      return 0;
    }
  }
  p5_attr_end = i;
  return 1;
}
static void p5_attr_decl(Potion *P, struct _GREG *G, long lineno, PN line, int begin, PN attrs) {
  const char *b = G->buf;
  int j = begin - 1, k, e, w;
  char tpkg[64];
  const char *pkg = NULL;
  if (attrs == PN_NIL) return;
  while (j > 0 && isspace((unsigned char)b[j])) j--;
  if (b[j] == ')') { /* my ($a, @b, %c) */
    int d = 0;
    e = j;
    for (; j > 0; j--) { if (b[j] == ')') d++; else if (b[j] == '(' && --d == 0) break; }
  } else {
    e = -1;
    while (j > 0 && (p5_attr_idch((unsigned char)b[j]) || b[j] == ':')) j--;
  }
  /* my Class $x :attr: Class's MODIFY_<TYPE>_ATTRIBUTES */
  k = j - 1;
  while (k > 0 && isspace((unsigned char)b[k])) k--;
  w = k;
  while (k >= 0 && (p5_attr_idch((unsigned char)b[k]) || b[k] == ':')) k--;
  if (w > k && w - k < (int)sizeof tpkg) {
    memcpy(tpkg, b + k + 1, w - k); tpkg[w - k] = 0;
    if (strcmp(tpkg, "my") && strcmp(tpkg, "our") && strcmp(tpkg, "state") && strcmp(tpkg, "local") && isupper((unsigned char)tpkg[0])) pkg = tpkg;
  }
  if (e >= 0) {
    for (k = j; k < e; k++)
      if ((b[k] == '$' || b[k] == '@' || b[k] == '%') && k + 1 < e && (p5_attr_idch((unsigned char)b[k + 1]) || b[k + 1] == ':'))
        p5_attr_queue(P, p5_attr_call(P, lineno, line, "p5attrvar", potion_source(P, AST_VALUE,
          PN_STR(b[k] == '$' ? "SCALAR" : b[k] == '@' ? "ARRAY" : "HASH"), PN_NIL, PN_NIL, lineno, line), attrs, pkg));
    return;
  }
  p5_attr_queue(P, p5_attr_call(P, lineno, line, "p5attrvar", potion_source(P, AST_VALUE,
    PN_STR(b[j] == '@' ? "ARRAY" : b[j] == '%' ? "HASH" : "SCALAR"), PN_NIL, PN_NIL, lineno, line), attrs, pkg));
}
/* indirect object syntax `method $obj (ARGS)` / `new Class ARGS`: NAME is no sub the parser knows, no
   builtin and no native of the lobby */
static int p5_indir_ok(struct _GREG *G, const char *nm) {
  static const char *const kw[] = { "print", "printf", "say", "return", "my", "our", "local", "state", "if", "unless",
    "while", "until", "for", "foreach", "and", "or", "not", "xor", "x", "eq", "ne", "lt", "gt", "le", "ge", "cmp",
    "sort", "map", "grep", "keys", "values", "each", "delete", "exists", "defined", "undef", "ref", "scalar", "push",
    "pop", "shift", "unshift", "splice", "join", "split", "sprintf", "open", "close", "die", "warn", "eval", "do",
    "sub", "package", "use", "no", "require", "bless", "lc", "uc", "lcfirst", "ucfirst", "length", "chomp", "chop",
    "chr", "ord", "goto", "last", "next", "redo", "dump", "exec", "system", "q", "qq", "qw", "qr", "qx", "m", "s",
    "tr", "y", "else", "elsif", "given", "when", "default", "tie", "untie", "tied", "format", "write", "select",
    "binmode", "seek", "read", "sysread", "syswrite", "eof", "wantarray", "caller", "exit", "glob", "stat", "lstat",
    "unlink", "local", "pos", "reverse", "readline", "fileno", "opendir", "readdir", "closedir", "chdir", "mkdir",
    "rmdir", "chmod", "kill", "utime", "rename", "pack", "unpack", "substr", "index", "rindex", "prototype", "lock",
    "study", "reset", "sleep", "time", "abs", "int", "sqrt", "hex", "oct", NULL };
  Potion *P = G->data;
  long n = (long)strlen(nm);
  int i;
  if (p5_is_subname(nm, n) || p5_is_presub(nm, n) || p5_noargsub(nm, n) || p5_blocksub(nm, n)) return 0;
  for (i = 0; kw[i]; i++) if (!strcmp(nm, kw[i])) return 0;
  return potion_bind(P, P->lobby, potion_str(P, nm)) == PN_NIL;
}

/* Packrat memo of the `block` and `eqs` rules. greg backtracks without memoization and a `{ }` body or an
 * expression is tried by many alternatives at the same position (stmt `do BLOCK while`, the expression
 * alternatives, ...): nested `do { do { .. } }` / `sub { sub { .. } }` blocks were reparsed ~20 times per level
 * (op/do.t took 18s to parse), nested `[[..]]` / `{a=>{..}}` / `((..))` ~5 times. A rule result only depends on
 * the position and the parse-time depth counters (the actions are deferred thunks), so a successful parse
 * records its thunk segment and end position, and the next attempt at the same position replays them; a
 * failure is recorded too. The memo belongs to one GREG between commits.
 * A new parse-time state that a predicate inside these rules reads must become part of the key (lb, qd). */
typedef struct { int id, pos, lb, qd, ok, end, begin, tend, n; yythunk *th; } p5_bm_entry;
static p5_bm_entry *p5_bm_tab;
static int p5_bm_cap, p5_bm_cnt, p5_bm_off;
/* `f LIST and X`: and / or / xor end the arguments of a call without parentheses (perl's list operator
 * precedence), except inside brackets of the list. The stack holds the start of each such argument list;
 * whether a word operator is taken depends on it, so its top is a part of the memo key (p5_bm_qd). */
static int p5_nw_stack[256];
static int p5_nw_sp;
static int p5_nw_push(struct _GREG *G) { if (p5_nw_sp < 256) p5_nw_stack[p5_nw_sp] = G->pos; p5_nw_sp++; return 1; }
static int p5_nw_pop(int ok) { if (p5_nw_sp > 0) p5_nw_sp--; return ok; }
static int p5_nw_word_ok(struct _GREG *G) {
  int start, depth = 0, i;
  const char *b = G->buf;
  if (p5_nw_sp == 0 || p5_nw_sp > 256) return 1;
  start = p5_nw_stack[p5_nw_sp - 1];
  for (i = start; i < G->pos; i++) {
    char c = b[i];
    if (c == '\\') { i++; continue; }
    if (c == '\'' || c == '"') { char q = c; i++; while (i < G->pos && b[i] != q) { if (b[i] == '\\') i++; i++; } continue; }
    if (c == '(' || c == '[' || c == '{') depth++;
    else if (c == ')' || c == ']' || c == '}') depth--;
  }
  return depth > 0;
}
static int p5_bm_qd(void) { return p5_quasi_depth | (p5_nw_sp > 0 && p5_nw_sp <= 256 ? (p5_nw_stack[p5_nw_sp - 1] + 1) << 8 : 0); }
static struct _GREG *p5_bm_owner;
static struct { int id, pos, thunkpos, lb, qd; } p5_bm_stack[4096];
static int p5_bm_sp;
static void p5_bm_reset(struct _GREG *G) {
  int i;
  for (i = 0; i < p5_bm_cap; i++) free(p5_bm_tab[i].th);
  free(p5_bm_tab);
  p5_bm_tab = NULL; p5_bm_cap = p5_bm_cnt = p5_bm_sp = 0;
  p5_bm_owner = G; p5_bm_off = G ? G->offset : 0;
}
static unsigned p5_bm_hash(int id, int pos, int lb, int qd) {
  return ((unsigned)pos * 2654435761u) ^ (unsigned)id * 0x9e3779b9u ^ (unsigned)lb * 40503u ^ (unsigned)qd * 977u;
}
#define P5_BM_USED(e) ((e).th || (e).n < 0)
static p5_bm_entry *p5_bm_find(struct _GREG *G, int id, int pos, int lb, int qd) {
  unsigned i;
  if (G != p5_bm_owner || G->offset != p5_bm_off) p5_bm_reset(G);
  if (!p5_bm_cap) return NULL;
  for (i = p5_bm_hash(id, pos, lb, qd) & (p5_bm_cap - 1); P5_BM_USED(p5_bm_tab[i]); i = (i + 1) & (p5_bm_cap - 1))
    if (p5_bm_tab[i].pos == pos && p5_bm_tab[i].id == id && p5_bm_tab[i].lb == lb && p5_bm_tab[i].qd == qd)
      return &p5_bm_tab[i];
  return NULL;
}
static void p5_bm_store(p5_bm_entry e) {
  unsigned i;
  if (2 * (p5_bm_cnt + 1) > p5_bm_cap) { /* grow: rehash */
    p5_bm_entry *old = p5_bm_tab;
    int oc = p5_bm_cap, j;
    p5_bm_cap = oc ? 2 * oc : 64;
    p5_bm_tab = calloc(p5_bm_cap, sizeof(p5_bm_entry));
    p5_bm_cnt = 0;
    for (j = 0; j < oc; j++) if (P5_BM_USED(old[j])) p5_bm_store(old[j]);
    free(old);
  }
  for (i = p5_bm_hash(e.id, e.pos, e.lb, e.qd) & (p5_bm_cap - 1); P5_BM_USED(p5_bm_tab[i]); i = (i + 1) & (p5_bm_cap - 1)) ;
  p5_bm_tab[i] = e; p5_bm_cnt++;
}
/* a recorded success at this position: replay its thunks */
static int p5_bm_hit(struct _GREG *G, int id) {
  int i;
  p5_bm_entry *e = p5_bm_find(G, id, G->pos, p5_lb_depth, p5_bm_qd());
  if (!e || !e->ok) return 0;
  for (i = 0; i < e->n; i++)
    yyDo(G, e->th[i].action, e->th[i].begin, e->th[i].end, e->th[i].name);
  G->pos = e->end; G->begin = e->begin; G->end = e->tend;
  return 1;
}
/* start a real parse, unless a result is recorded here (a success was taken by p5_bm_hit) */
static int p5_bm_begin(struct _GREG *G, int id) {
  if (p5_bm_find(G, id, G->pos, p5_lb_depth, p5_bm_qd())) return 0;
  if (p5_bm_sp >= (int)(sizeof(p5_bm_stack) / sizeof(p5_bm_stack[0]))) { p5_bm_sp++; return 1; } /* too deep: no record */
  p5_bm_stack[p5_bm_sp].id = id; p5_bm_stack[p5_bm_sp].pos = G->pos; p5_bm_stack[p5_bm_sp].thunkpos = G->thunkpos;
  p5_bm_stack[p5_bm_sp].lb = p5_lb_depth; p5_bm_stack[p5_bm_sp].qd = p5_bm_qd();
  p5_bm_sp++;
  return 1;
}
static int p5_bm_done(struct _GREG *G, int ok) {
  p5_bm_entry e;
  int sp;
  if (G != p5_bm_owner || p5_bm_sp == 0) return ok;
  sp = --p5_bm_sp;
  if (sp >= (int)(sizeof(p5_bm_stack) / sizeof(p5_bm_stack[0]))) return ok;
  e.id = p5_bm_stack[sp].id; e.pos = p5_bm_stack[sp].pos; e.lb = p5_bm_stack[sp].lb; e.qd = p5_bm_stack[sp].qd;
  e.ok = ok; e.end = G->pos; e.begin = G->begin; e.tend = G->end; e.th = NULL;
  e.n = ok ? G->thunkpos - p5_bm_stack[sp].thunkpos : -1; /* n < 0 without th: a recorded failure or an empty success */
  if (e.n > 0) {
    e.th = malloc(e.n * sizeof(yythunk));
    memcpy(e.th, G->thunks + p5_bm_stack[sp].thunkpos, e.n * sizeof(yythunk));
  } else e.n = -1;
  p5_bm_store(e);
  return ok;
}


/* does the text of <...> look like a file glob (a wildcard, a path or a brace) and not a handle name */
static int p5_globchars(const char *s) { return strpbrk(s, "*?[/.~{ ") != NULL; }   /* <a b>: a list of words is a glob too, never a handle */
