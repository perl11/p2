/**\file lib/p5/p5pack.c
  p5 pack/unpack, after perl's pp_pack.c.
  pack(TPL, LIST)  -> LIST.p5pack(TPL)   (the flattened list is the receiver)
  unpack(TPL, STR) -> STR.p5unpack(TPL)

  Strings: a PNBytes is a string of bytes (perl's string without the UTF-8 flag), a PNString is UTF-8. pack gives
  a PNBytes when the result has bytes >= 0x80, and a PNString when a template that starts with U, a U0 or a W beyond
  255 made it a character string (perl's UTF-8 flag). unpack takes the bytes of a PNString as they are, unless the
  template has a W or a U: then it is a string of characters.

  (c) 2026 perl11.com */
#include "p5.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <float.h>
#include <stdarg.h>

enum { PK_NOLEN, PK_NUM, PK_STAR };
#define PK_BANG  1
#define PK_LE    2
#define PK_BE    4
#define PK_MAXLEVEL 100
#define PK_BANGTYPES "sSiIlLxXnNvV@."
#define PK_ENDTYPES  "sSiIlLqQjJfFdDpP("

struct pksym {            /* the template being parsed and its current item */
  const char *p, *end;    /* the rest of the template */
  const char *gb, *ge;    /* the text of a group ( .. ) */
  int code, mod, how, slash;
  long len;
  int level, inherit;     /* the nesting depth, the byte order of the group around */
};
struct pkgrp { struct pkgrp *up; size_t beg; }; /* the start of each open group */
struct pk {
  Potion *P;
  char *tpl, *b, *tmp;    /* malloc'ed: a collection moves strings */
  size_t n, cap;
  int dou, utf8;          /* the string is UTF-8 / its characters are the units (else the bytes of the encoding) */
  const char *op;
  PN vals, out;
  long vi, nv;
  int one;                /* unpack in scalar context: the first value is enough */
  int strin;              /* unpack: the data is a PNString */
};
/* the last strings pack "p" took the address of: perl's pointers are valid while the scalar lives */
#define PK_PTRS 1024
static char *pk_ptrs[PK_PTRS];
static int pk_ptrn;

static void pk_free(struct pk *k) { free(k->tpl); free(k->b); free(k->tmp); k->tpl = k->b = k->tmp = NULL; }
static void pk_die(struct pk *k, const char *fmt, ...) {
  char m[256];
  va_list a;
  va_start(a, fmt); vsnprintf(m, sizeof m, fmt, a); va_end(a);
  pk_free(k);
  { Potion *P = k->P; PN msg = potion_str(P, m); potion_send(msg, PN_STR("die")); }
}

/* ---- the template ---- */
static const char *pk_group_end(struct pk *k, const char *p, const char *end, char ender) {
  while (p < end) {
    char c = *p++;
    if (c == ender) return p - 1;
    if (c == '#') { while (p < end && *p != '\n') p++; }
    else if (c == '(') p = pk_group_end(k, p, end, ')') + 1;
    else if (c == '[') p = pk_group_end(k, p, end, ']') + 1;
  }
  pk_die(k, "No group ending character '%c' found in template", ender);
  return end;
}
static const char *pk_num(struct pk *k, const char *p, const char *end, long *n) {
  long v = 0;
  while (p < end && isdigit((unsigned char)*p)) {
    v = v * 10 + (*p++ - '0');
    if (v >= 0x7FFFFFFF) pk_die(k, "pack/unpack repeat count overflow");
  }
  *n = v;
  return p;
}
static int pk_size(int code, int mod) { /* the bytes of one value of a fixed width type, else 0 */
  switch (code) {
  case 'c': case 'C': case 'W': case 'U': return 1;
  case 's': case 'S': case 'n': case 'v': return 2;
  case 'i': case 'I': case 'N': case 'V': case 'f': return 4;
  case 'l': case 'L': return mod & PK_BANG ? (int)sizeof(long) : 4;
  case 'q': case 'Q': case 'j': case 'J': case 'd': case 'F': return 8;
  case 'D': return (int)sizeof(long double);
  case 'p': case 'P': return (int)sizeof(void *);
  }
  return 0;
}
static int pk_next(struct pk *k, struct pksym *s);
static long pk_measure(struct pk *k, struct pksym *s) { /* the length of [template] */
  long total = 0;
  while (pk_next(k, s)) {
    long len = 0, size;
    if (s->how == PK_STAR) pk_die(k, "Within []-length '*' not allowed in %s", k->op);
    len = s->len;
    size = pk_size(s->code, s->mod);
    if (!size) switch (s->code) {
      case '(': { struct pksym g = *s; g.p = s->gb; g.end = s->ge; g.level++; size = pk_measure(k, &g); break; }
      case 'X':
        if (s->mod & PK_BANG) { size = -1; len = len ? total % len : 0; }
        else { size = -1; if (total < len) pk_die(k, "'X' outside of string in %s", k->op); }
        break;
      case 'x':
        if (s->mod & PK_BANG) { len = len && total % len ? len - total % len : 0; }
        size = 1; break;
      case 'A': case 'Z': case 'a': size = 1; break;
      case 'B': case 'b': len = (len + 7) / 8; size = 1; break;
      case 'H': case 'h': len = (len + 1) / 2; size = 1; break;
      default: pk_die(k, "Within []-length '%c' not allowed in %s", s->code, k->op); size = 0;
    }
    if (s->code == 'P') len = 1;
    total += len * size;
  }
  return total;
}
static int pk_next(struct pk *k, struct pksym *s) { /* the next item: 0 at the end */
  const char *p = s->p, *end = s->end;
  s->slash = 0;
  for (; p < end; p++) {
    if (isspace((unsigned char)*p)) continue;
    if (*p == '#') { while (p < end && *p != '\n') p++; if (p >= end) break; continue; }
    if (*p == ',') continue; /* (perl warns) */
    break;
  }
  if (p >= end) { s->p = p; return 0; }
  s->code = (unsigned char)*p++;
  s->mod = 0;
  if (s->code == '(') {
    if (isdigit((unsigned char)*p) || *p == '*' || *p == '[') pk_die(k, "()-group starts with a count in %s", k->op);
    s->gb = p;
    s->ge = pk_group_end(k, p, end, ')');
    p = s->ge + 1;
    if (s->level >= PK_MAXLEVEL) pk_die(k, "Too deeply nested ()-groups in %s", k->op);
  }
  while (p < end && (*p == '!' || *p == '<' || *p == '>')) {
    const char *ok = *p == '!' ? PK_BANGTYPES : PK_ENDTYPES;
    int m = *p == '!' ? PK_BANG : *p == '<' ? PK_LE : PK_BE;
    if (!strchr(ok, s->code)) pk_die(k, "'%c' allowed only after types %s in %s", *p, ok, k->op);
    if ((m | s->mod) & PK_LE && (m | s->mod) & PK_BE) pk_die(k, "Can't use both '<' and '>' after type '%c' in %s", s->code, k->op);
    s->mod |= m; p++;
  }
  if (s->inherit && strchr(PK_ENDTYPES, s->code)) {
    if ((s->mod & (PK_LE | PK_BE)) && (s->mod & (PK_LE | PK_BE)) != s->inherit)
      pk_die(k, "Can't use '%c' in a group with different byte-order in %s", s->mod & PK_LE ? '<' : '>', k->op);
    s->mod |= s->inherit;
  }
  s->how = PK_NOLEN; s->len = 1;
  if (p < end) {
    if (isdigit((unsigned char)*p)) { p = pk_num(k, p, end, &s->len); s->how = PK_NUM; }
    else if (*p == '*') { p++; s->how = PK_STAR; s->len = 0; }
    else if (*p == '[') {
      const char *q = ++p;
      p = pk_group_end(k, p, end, ']');
      if (isdigit((unsigned char)*q)) {
        q = pk_num(k, q, end, &s->len);
        if (q != p) pk_die(k, "Malformed integer in [] in %s", k->op);
      } else {
        struct pksym m = *s;
        m.p = q; m.end = p;
        s->len = pk_measure(k, &m);
      }
      p++;
      s->how = PK_NUM;
    }
    /* a / after the count: the item is the length of the next one */
    { const char *q = p;
      for (; q < end; q++) {
        if (isspace((unsigned char)*q)) continue;
        if (*q == '#') { while (q < end && *q != '\n') q++; if (q >= end) break; continue; }
        if (*q == '/') {
          s->slash = 1; q++; p = q;
          if (q < end && (isdigit((unsigned char)*q) || *q == '*' || *q == '[')) pk_die(k, "'/' does not take a repeat count in %s", k->op);
        }
        break;
      } }
  }
  s->p = p;
  return 1;
}
static int pk_first(struct pksym s) { /* the first letter of the template */
  const char *p = s.p;
  while (p < s.end) {
    if (*p == '#') { while (p < s.end && *p != '\n') p++; }
    else if (!isspace((unsigned char)*p)) return *p;
    if (p < s.end) p++;
  }
  return 0;
}
static int pk_need_utf8(struct pksym s) { /* U first, or U0 */
  const char *p = s.p;
  int first = 1;
  for (; p < s.end; p++) {
    if (*p == '#') { while (p < s.end && *p != '\n') p++; if (p >= s.end) break; }
    else if (*p == 'U') { if (first || (p + 1 < s.end && p[1] == '0')) return 1; first = 0; }
    else first = 0;
  }
  return 0;
}

/* ---- strings ---- */
static int pk_seq(unsigned char c) { return c < 0xC0 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : c < 0xF8 ? 4 : c < 0xFC ? 5 : c < 0xFE ? 6 : 7; }
static size_t pk_enc(unsigned long long u, unsigned char *o) { /* (perl's extended UTF-8) */
  int n = u < 0x80 ? 1 : u < 0x800 ? 2 : u < 0x10000 ? 3 : u < 0x200000 ? 4 : u < 0x4000000 ? 5 : u < 0x80000000ULL ? 6 : 7, i;
  if (n == 1) { o[0] = (unsigned char)u; return 1; }
  for (i = n - 1; i > 0; i--) { o[i] = 0x80 | (u & 0x3F); u >>= 6; }
  o[0] = (unsigned char)((n == 7 ? 0xFE : (0xFF00 >> n) & 0xFF) | (n == 7 ? 0 : u));
  return (size_t)n;
}
static unsigned long long pk_dec(const unsigned char *s, size_t n, size_t *used) {
  int l = pk_seq(*s), i;
  unsigned long long u;
  if (l == 1) { *used = 1; return *s; }
  u = l >= 7 ? 0 : *s & (0x7F >> l);
  for (i = 1; i < l && (size_t)i < n && (s[i] & 0xC0) == 0x80; i++) u = (u << 6) | (s[i] & 0x3F);
  *used = (size_t)i;
  return i < l ? *s : u;
}
static int pk_valid(const char *s, size_t n) { /* 0 ASCII, 1 UTF-8, -1 neither */
  size_t i = 0;
  int hi = 0;
  while (i < n) {
    unsigned char c = (unsigned char)s[i];
    int l, j;
    if (c < 0x80) { i++; continue; }
    hi = 1; l = pk_seq(c);
    if (l == 1 || i + l > n) return -1;
    for (j = 1; j < l; j++) if (((unsigned char)s[i + j] & 0xC0) != 0x80) return -1;
    i += l;
  }
  return hi;
}
static PN pk_str(Potion *P, const char *s, size_t n, int chars) { /* a byte or character string */
  int v = chars ? 0 : pk_valid(s, n);
  return v ? potion_byte_str2(P, s, n) : potion_str2(P, s, n);
}

/* ---- pack: the output ---- */
static void pk_room(struct pk *k, size_t x) {
  if (k->n + x + 1 > k->cap) {
    size_t c = k->cap ? k->cap : 64;
    while (k->n + x + 1 > c) c *= 2;
    k->b = realloc(k->b, c);
    if (!k->b) potion_allocation_error();
    k->cap = c;
  }
}
static void pk_raw(struct pk *k, const void *p, size_t n) { pk_room(k, n); memcpy(k->b + k->n, p, n); k->n += n; }
static void pk_bytes(struct pk *k, const void *p, size_t n) { /* N bytes, each a character of a character string */
  const unsigned char *s = p;
  size_t i;
  if (!k->utf8) { pk_raw(k, p, n); return; }
  pk_room(k, 2 * n);
  for (i = 0; i < n; i++) k->n += pk_enc(s[i], (unsigned char *)k->b + k->n);
}
static void pk_fill(struct pk *k, int c, long n) { if (n > 0) { pk_room(k, n); memset(k->b + k->n, c, n); k->n += n; } }
static void pk_upgrade(struct pk *k, struct pkgrp *g) { /* the bytes packed so far become characters */
  unsigned char *o;
  size_t i, j = 0;
  struct pkgrp *x;
  if (k->dou) return;
  o = malloc(2 * k->n + 64);
  if (!o) potion_allocation_error();
  for (i = 0; i <= k->n; i++) {
    for (x = g; x; x = x->up) if (x->beg == i) x->beg = j | ((size_t)1 << 62); /* (marked: not converted twice) */
    if (i < k->n) j += pk_enc((unsigned char)k->b[i], o + j);
  }
  for (x = g; x; x = x->up) x->beg &= ~((size_t)1 << 62);
  free(k->b); k->b = (char *)o; k->cap = 2 * k->n + 64; k->n = j; k->dou = 1;
}
static size_t pk_hop(const char *b, size_t at, size_t end, long n) { while (n-- > 0 && at < end) at += pk_seq((unsigned char)b[at]); return at > end ? end : at; }
static size_t pk_chars(const char *b, size_t at, size_t end) { size_t n = 0; while (at < end) { at += pk_seq((unsigned char)b[at]); n++; } return n; }

static int pk_big_endian(void) { static const union { int i; char c[sizeof(int)]; } u = { 1 }; return u.c[0] == 0; }
static void pk_order(unsigned char *t, int n, int mod) { /* native <-> the order MOD asks for */
  int i;
  if (!(mod & (PK_LE | PK_BE)) || !!(mod & PK_BE) == pk_big_endian()) return;
  for (i = 0; i < n / 2; i++) { unsigned char c = t[i]; t[i] = t[n - 1 - i]; t[n - 1 - i] = c; }
}
static PN pk_tonum(struct pk *k, PN v, int code) {
  double d;
  if (!PN_IS_INT(v)) v = p5_tonum(k->P, v);
  if (PN_IS_DBL(v) && !strchr("fFdD", code)) {
    d = PN_DBL(v);
    if (isnan(d) || isinf(d)) pk_die(k, "Cannot pack %s with '%c'", isnan(d) ? "NaN" : d > 0 ? "Inf" : "-Inf", code);
  }
  return v;
}
static uint64_t pk_u64(PN v) {
  uint64_t u;
  double d;
  if (PN_IS_INT(v)) return (uint64_t)PN_INT(v);
  if (PN_IS_BIG(v)) return potion_big_to_u64(v, &u) ? u : UINT64_MAX;
  d = PN_IS_DBL(v) ? PN_DBL(v) : 0;
  return d >= 18446744073709551615.0 ? UINT64_MAX : d >= 9223372036854775808.0 ? (uint64_t)d : d <= -9223372036854775808.0 ? (uint64_t)INT64_MIN : (uint64_t)(int64_t)d;
}
static double pk_dbl(PN v) {
  if (PN_IS_INT(v)) return (double)PN_INT(v);
  if (PN_IS_BIG(v)) return PN_DBL(v);
  return PN_IS_DBL(v) ? PN_DBL(v) : 0;
}
static PN pk_bytesof(struct pk *k, PN v) { return PN_IS_PTR(v) && PN_TYPE(v) == PN_TBYTES ? potion_fwd(v) : p5_tostr(k->P, v); }

/* w: a BER compressed integer of any size */
static void pk_ber(struct pk *k, PN v) {
  unsigned char t[32];
  char *d;
  size_t n, i;
  int neg = 0;
  if (PN_IS_STR(v) || (PN_IS_PTR(v) && !PN_IS_NUM(v) && !PN_IS_BIG(v))) {
    v = pk_bytesof(k, v);
    n = PN_STR_LEN(v);
    { const char *s = PN_STR_PTR(v);
      for (i = 0; i < n && isdigit((unsigned char)s[i]); i++) ;
      if (i < n || n < 19) { /* a short or a non-decimal string: its number */
        PN x = p5_tonum(k->P, v);
        if (i < n && n >= 19 && !(PN_IS_INT(x) && PN_INT(x) < 0)) pk_die(k, "Can only compress unsigned integers in pack");
        v = x;
      } }
  }
  if (PN_IS_DBL(v)) {
    double x = PN_DBL(v);
    if (isinf(x) || isnan(x)) pk_die(k, "Cannot compress integer in pack");
    if (x < 0) neg = x <= -1;
    else if (x >= 18446744073709551616.0) { /* the exact digits */
      n = (size_t)snprintf(NULL, 0, "%.0f", floor(x));
      d = k->tmp = malloc(n + 1);
      if (!d) potion_allocation_error();
      snprintf(d, n + 1, "%.0f", floor(x));
      goto digits;
    }
  } else if (PN_IS_INT(v)) neg = PN_INT(v) < 0;
  else if (PN_IS_BIG(v)) neg = PN_DBL(v) < 0;
  if (neg) pk_die(k, "Cannot compress negative numbers in pack");
  if (!PN_IS_STR(v)) {
    uint64_t u = pk_u64(v);
    i = sizeof t;
    do { i--; t[i] = (unsigned char)((u & 0x7F) | (i < sizeof t - 1 ? 0x80 : 0)); u >>= 7; } while (u);
    pk_bytes(k, t + i, sizeof t - i);
    return;
  }
  n = PN_STR_LEN(v);
  d = k->tmp = malloc(n + 1);
  if (!d) potion_allocation_error();
  memcpy(d, PN_STR_PTR(v), n + 1);
digits: /* divide the decimal digits by 128 until nothing is left */
  { unsigned char *o = malloc(n + 2);
    size_t at = n + 1, beg = 0;
    if (!o) potion_allocation_error();
    while (beg < n && at) {
      int rem = 0;
      for (i = beg; i < n; i++) { int x = rem * 10 + d[i] - '0'; d[i] = (char)('0' + x / 128); rem = x % 128; }
      while (beg < n && d[beg] == '0') beg++;
      at--; o[at] = (unsigned char)(rem | (at < n ? 0x80 : 0));
    }
    pk_bytes(k, o + at, n + 1 - at);
    free(o); free(k->tmp); k->tmp = NULL; }
}
static char pk_uuc(int v) { return v ? (char)(' ' + v) : '`'; }

static PN pk_take(struct pk *k, PN *lencode) {
  PN v;
  if (*lencode != PN_P5NOARG) { v = *lencode; *lencode = PN_P5NOARG; return v; }
  return k->vi < k->nv ? PN_TUPLE_AT(k->vals, k->vi++) : PN_P5NOARG;
}
#define PK_VAL() (v = pk_take(k, &lencode), v == PN_P5NOARG ? potion_str(k->P, "") : v)
static void pk_pack(struct pk *k, struct pksym *s, struct pkgrp *grp) {
  PN v, lencode = PN_P5NOARG;
  int top = s->level == 0, found;
  if (top && pk_first(*s) == 'U') { pk_upgrade(k, grp); k->utf8 = 0; }
  found = pk_next(k, s);
  while (found) {
    struct pksym look = *s;
    int code = s->code, mod = s->mod, how = s->how, lfound, i;
    long len = s->len, items = k->nv - k->vi;
    lfound = pk_next(k, &look);
    if (s->slash) { /* the item is the count of the next one */
      long count;
      if (!lfound) pk_die(k, "Code missing after '/' in pack");
      if (strchr("aAZ", look.code)) {
        if (look.how == PK_NUM) count = look.len;
        else {
          count = 0;
          if (items > 0) {
            PN x = pk_bytesof(k, PN_TUPLE_AT(k->vals, k->vi));
            count = PN_TYPE(x) == PN_TBYTES || pk_valid(PN_STR_PTR(x), PN_STR_LEN(x)) < 0 || !k->utf8 ? (long)PN_STR_LEN(x) : (long)pk_chars(PN_STR_PTR(x), 0, PN_STR_LEN(x));
          }
          if (look.code == 'Z') count++;
        }
      } else count = look.how == PK_NUM && look.len < items ? look.len : items;
      look.how = PK_NUM; look.len = count;
      lencode = PN_NUM(count);
    }
    if (how == PK_STAR) len = strchr("@Xxu", code) ? 0 : items;
    switch (code) {
    case '%': pk_die(k, "'%%' may not be used in pack"); break;
    case '.': case '@': {
      size_t from, to;
      int chars = k->utf8 && !(mod & PK_BANG);
      if (code == '@') { from = grp ? grp->beg : 0; }
      else {
        if (how == PK_STAR) from = 0;
        else if (len == 0) from = k->n;
        else { struct pkgrp *g = grp; while (--len && g) g = g->up; from = g ? g->beg : 0; }
        v = pk_tonum(k, PK_VAL(), '.');
        len = (long)(int64_t)pk_u64(v);
      }
      if (len >= 0) {
        if (chars) {
          size_t have = pk_chars(k->b, from, k->n);
          if ((long)have >= len) to = pk_hop(k->b, from, k->n, len);
          else { pk_fill(k, 0, len - (long)have); to = k->n; }
        } else { to = from + (size_t)len; if (to > k->n) pk_fill(k, 0, (long)(to - k->n)); }
      } else {
        to = from;
        if (chars) { while (len < 0 && to > 0) { to--; while (to > 0 && ((unsigned char)k->b[to] & 0xC0) == 0x80) to--; len++; } }
        else if ((size_t)-len <= to) { to -= (size_t)-len; len = 0; }
        if (len < 0) pk_die(k, "'%c' outside of string in pack", code);
      }
      k->n = to;
      break; }
    case '(': {
      struct pksym g = *s;
      struct pkgrp me;
      int utf8 = k->utf8;
      me.up = grp;
      g.level++; g.inherit = mod & (PK_LE | PK_BE);
      if (how == PK_STAR && lencode == PN_P5NOARG) len = items ? items : 0;
      while (len-- > 0) {
        struct pksym h = g;
        h.p = s->gb; h.end = s->ge;
        me.beg = k->n;
        k->utf8 = utf8;
        i = k->dou;
        pk_pack(k, &h, &me);
        if (!i && k->dou) utf8 = k->utf8; /* a W made it a character string */
        if (how == PK_STAR && k->vi >= k->nv) break;
      }
      break; }
    case 'X':
      if (mod & PK_BANG) {
        if (!len) break;
        len = (long)((k->utf8 ? pk_chars(k->b, 0, k->n) : k->n) % (size_t)len);
      }
      if (k->utf8) {
        while (len-- > 0) {
          if (!k->n) pk_die(k, "'X' outside of string in pack");
          k->n--; while (k->n && ((unsigned char)k->b[k->n] & 0xC0) == 0x80) k->n--;
        }
      } else { if ((long)k->n < len) pk_die(k, "'X' outside of string in pack"); k->n -= (size_t)len; }
      break;
    case 'x':
      if (mod & PK_BANG) {
        long at;
        if (!len) break;
        at = (long)((k->utf8 ? pk_chars(k->b, 0, k->n) : k->n) % (size_t)len);
        len = at ? len - at : 0;
      }
      pk_fill(k, 0, len);
      break;
    case 'A': case 'Z': case 'a': {
      PN x = pk_bytesof(k, PK_VAL());
      const char *c = PN_STR_PTR(x);
      size_t fl = PN_STR_LEN(x), fc;
      int fu = PN_TYPE(x) != PN_TBYTES && pk_valid(c, fl) >= 0; /* characters */
      if (k->utf8 && fu) {
        fc = pk_chars(c, 0, fl);
        if (how == PK_STAR) len = (long)fc + (code == 'Z');
        if ((long)fc > len) fc = (size_t)len;
        if (code == 'Z' && len && (long)fc == len) fc--;
        pk_raw(k, c, pk_hop(c, 0, fl, (long)fc));
      } else {
        fc = fl;
        if (how == PK_STAR) len = (long)fc + (code == 'Z');
        if ((long)fc > len) fc = (size_t)len;
        if (code == 'Z' && len && (long)fc == len) fc--;
        pk_bytes(k, c, fc);
      }
      pk_fill(k, code == 'A' ? ' ' : 0, len - (long)fc);
      break; }
    case 'B': case 'b': case 'H': case 'h': {
      PN x = pk_bytesof(k, PK_VAL());
      const char *c = PN_STR_PTR(x);
      size_t fl = PN_STR_LEN(x), j;
      int per = code == 'B' || code == 'b' ? 8 : 2, bits = 0;
      long bytes;
      if (how == PK_STAR) len = (long)fl;
      bytes = (len + per - 1) / per;
      if ((long)fl > len) fl = (size_t)len;
      for (j = 0; j < fl; j++) {
        int ch = (unsigned char)c[j], at = (int)(j % per);
        unsigned char o;
        if (per == 8) bits |= (ch & 1) << (code == 'B' ? 7 - at : at);
        else bits |= ((isalpha(ch) ? ch + 9 : ch) & 15) << (code == 'H' ? 4 - 4 * at : 4 * at);
        if (at == per - 1 || j + 1 == fl) { o = (unsigned char)bits; pk_bytes(k, &o, 1); bits = 0; bytes--; }
      }
      pk_fill(k, 0, bytes);
      break; }
    case 'u': {
      PN x = pk_bytesof(k, PK_VAL());
      size_t fl = PN_STR_LEN(x), at = 0;
      if (len <= 2) len = 45; else len = len / 3 * 3;
      if (len >= 63) len = 63;
      while (at < fl) {
        unsigned char t[3];
        char o[90];
        size_t todo = fl - at > (size_t)len ? (size_t)len : fl - at, j;
        int q = 0;
        o[q++] = pk_uuc((int)todo);
        for (j = 0; j < todo; j += 3) {
          for (i = 0; i < 3; i++) t[i] = j + i < todo ? (unsigned char)PN_STR_PTR(x)[at + j + i] : 0;
          o[q++] = pk_uuc(t[0] >> 2); o[q++] = pk_uuc((t[0] & 3) << 4 | t[1] >> 4);
          o[q++] = pk_uuc((t[1] & 15) << 2 | t[2] >> 6); o[q++] = pk_uuc(t[2] & 63);
        }
        o[q++] = '\n';
        pk_raw(k, o, (size_t)q);
        at += todo;
      }
      break; }
    case 'P': len = 1; /* FALLTHROUGH */
    case 'p':
      while (len-- > 0) {
        unsigned char t[sizeof(char *)];
        char *c = NULL;
        v = PK_VAL();
        if (v != PN_NIL) {
          PN x = pk_bytesof(k, v);
          c = malloc(PN_STR_LEN(x) + 1);
          if (!c) potion_allocation_error();
          memcpy(c, PN_STR_PTR(x), PN_STR_LEN(x)); c[PN_STR_LEN(x)] = 0;
          free(pk_ptrs[pk_ptrn]); pk_ptrs[pk_ptrn] = c; pk_ptrn = (pk_ptrn + 1) % PK_PTRS;
        }
        memcpy(t, &c, sizeof c); pk_order(t, sizeof c, mod);
        pk_bytes(k, t, sizeof c);
      }
      break;
    case 'U': case 'C': case 'W':
      if (len == 0 && how != PK_STAR && code != 'W') { /* U0, C0: the mode */
        if (code == 'U') { pk_upgrade(k, grp); k->utf8 = 0; } else k->utf8 = k->dou;
        break;
      }
      while (len-- > 0) {
        uint64_t u = pk_u64(pk_tonum(k, PK_VAL(), code));
        unsigned char t[16];
        size_t n = 1;
        if (code == 'C') { t[0] = (unsigned char)u; pk_bytes(k, t, 1); }
        else if (code == 'U') { n = pk_enc(u, t); pk_bytes(k, t, n); }
        else if (k->utf8) { n = pk_enc(u, t); pk_raw(k, t, n); }
        else if (u < 0x100 || k->dou) { t[0] = (unsigned char)u; pk_raw(k, t, 1); }
        else { pk_upgrade(k, grp); k->utf8 = 1; n = pk_enc(u, t); pk_raw(k, t, n); }
      }
      break;
    case 'w':
      while (len-- > 0) pk_ber(k, PK_VAL());
      break;
    case 'f': case 'd': case 'F': case 'D':
      while (len-- > 0) {
        unsigned char t[sizeof(long double)];
        double d = pk_dbl(pk_tonum(k, PK_VAL(), code));
        int n = pk_size(code, mod);
        memset(t, 0, sizeof t);
        if (code == 'f') { float f = (float)d; memcpy(t, &f, 4); }
        else if (code == 'D') { long double l = d; memcpy(t, &l, sizeof l > 10 && LDBL_MANT_DIG == 64 ? 10 : sizeof l); }
        else memcpy(t, &d, 8);
        pk_order(t, n, mod);
        pk_bytes(k, t, (size_t)n);
      }
      break;
    default: {
      int n = pk_size(code, mod), be = code == 'n' || code == 'N' || (mod & PK_BE) || (pk_big_endian() && !(mod & PK_LE) && !strchr("vV", code));
      if (!n) pk_die(k, "Invalid type '%c' in pack", code);
      while (len-- > 0) {
        uint64_t u = pk_u64(pk_tonum(k, PK_VAL(), code));
        unsigned char t[8];
        for (i = 0; i < n; i++) t[be ? n - 1 - i : i] = (unsigned char)(u >> (8 * i));
        pk_bytes(k, t, (size_t)n);
      } }
    }
    *s = look; found = lfound;
  }
}
static PN p5pack(Potion *P, PN cl, PN self, PN tpl) {
  struct pk k;
  struct pksym s;
  PN r;
  memset(&k, 0, sizeof k); memset(&s, 0, sizeof s);
  k.P = P; k.op = "pack";
  k.vals = PN_IS_TUPLE(self) ? self : PN_TUP(self);
  k.nv = (long)PN_TUPLE_LEN(k.vals);
  tpl = pk_bytesof(&k, tpl);
  k.tpl = malloc(PN_STR_LEN(tpl) + 1);
  if (!k.tpl) potion_allocation_error();
  memcpy(k.tpl, PN_STR_PTR(tpl), PN_STR_LEN(tpl)); k.tpl[PN_STR_LEN(tpl)] = 0;
  s.p = k.tpl; s.end = k.tpl + PN_STR_LEN(tpl);
  pk_room(&k, 0);
  pk_pack(&k, &s, NULL);
  r = pk_str(P, k.b, k.n, k.dou);
  pk_free(&k);
  return r;
}

/* ---- unpack ---- */
static int pk_get(struct pk *k, size_t *s, size_t end, unsigned char *t, int n) { /* N bytes, each from a character of a character string */
  int i;
  if (!k->utf8) { if (*s + n > end) return 0; memcpy(t, k->b + *s, n); *s += n; return 1; }
  for (i = 0; i < n; i++) {
    size_t u;
    if (*s >= end) return 0;
    t[i] = (unsigned char)pk_dec((unsigned char *)k->b + *s, end - *s, &u);
    *s += u;
  }
  return 1;
}
#define PK_PUSH(x) do { Potion *P = k->P; PN x_ = (x); k->out = PN_PUSH(k->out, x_); } while (0)
static PN pk_sub(struct pk *k, size_t at, size_t n) { /* a part of the data */
  return pk_str(k->P, k->b + at, n, k->utf8 || (k->strin && pk_valid(k->b + at, n) >= 0));
}
static int pk_uu(unsigned char c) { return c >= ' ' && c < 'a'; }
static size_t pk_unpack(struct pk *k, struct pksym *s, size_t at, size_t end, struct pkgrp *grp) {
  size_t start = PN_TUPLE_LEN(k->out);
  int checksum = 0;
  uint64_t cuv = 0;
  double cdbl = 0;
  while (pk_next(k, s)) {
    int code = s->code, mod = s->mod, how = s->how, size, explicit = 1, i;
    long len = s->len;
    if (k->one && PN_TUPLE_LEN(k->out) == start + 1 && code != '/') break;
    if (how == PK_STAR) len = (long)(end - at);
  redo:
    size = pk_size(code, mod);
    if (size > 1 || (size && code != 'U')) { /* the values the data has */
      long have = (long)((k->utf8 ? pk_chars(k->b, at, end) : end - at) / (size_t)size);
      if (len > have && code != 'P') len = have;
    }
    switch (code) {
    case '%': checksum = how == PK_NOLEN ? 16 : (int)len; cuv = 0; cdbl = 0; continue;
    case '(': {
      struct pksym g = *s;
      struct pkgrp me;
      int utf8 = k->utf8, one = k->one;
      g.level++; g.inherit = mod & (PK_LE | PK_BE);
      me.up = grp;
      while (len-- > 0) {
        struct pksym h = g;
        h.p = s->gb; h.end = s->ge;
        me.beg = at;
        k->utf8 = utf8;
        at = pk_unpack(k, &h, at, end, &me);
        if (at == end && how == PK_STAR) break; /* no way to continue */
        if (k->one && PN_TUPLE_LEN(k->out) > start) break;
      }
      k->one = one;
      break; }
    case '.': {
      size_t from;
      if (how == PK_STAR) from = 0;
      else if (len <= 0) from = at;
      else { struct pkgrp *g = grp; while (--len && g) g = g->up; from = g ? g->beg : 0; }
      if (from <= at) PK_PUSH(PN_NUM(k->utf8 && !(mod & PK_BANG) ? (long)pk_chars(k->b, from, at) : (long)(at - from)));
      else PK_PUSH(PN_NUM(-(k->utf8 && !(mod & PK_BANG) ? (long)pk_chars(k->b, at, from) : (long)(from - at))));
      break; }
    case '@':
      at = grp ? grp->beg : 0;
      if (how == PK_STAR) len = 0;
      if (k->utf8 && !(mod & PK_BANG)) {
        if ((long)pk_chars(k->b, at, end) < len) pk_die(k, "'@' outside of string in unpack");
        at = pk_hop(k->b, at, end, len);
      } else { if ((long)(end - at) < len) pk_die(k, "'@' outside of string in unpack"); at += (size_t)len; }
      break;
    case 'X':
      if (mod & PK_BANG) {
        if (!len) break;
        len = (long)((k->utf8 ? pk_chars(k->b, 0, at) : at) % (size_t)len);
      } else if (how == PK_STAR) len = 0;
      if (k->utf8) {
        while (len-- > 0) {
          if (!at) pk_die(k, "'X' outside of string in unpack");
          at--; while (at && ((unsigned char)k->b[at] & 0xC0) == 0x80) at--;
        }
      } else { if (len > (long)at) pk_die(k, "'X' outside of string in unpack"); at -= (size_t)len; }
      break;
    case 'x':
      if (mod & PK_BANG) {
        long a;
        if (!len) break;
        a = (long)((k->utf8 ? pk_chars(k->b, 0, at) : at) % (size_t)len);
        len = a ? len - a : 0;
      }
      if (k->utf8) {
        if (how != PK_STAR && (long)pk_chars(k->b, at, end) < len) pk_die(k, "'x' outside of string in unpack");
        at = pk_hop(k->b, at, end, len);
      } else { if (len > (long)(end - at)) pk_die(k, "'x' outside of string in unpack"); at += (size_t)len; }
      break;
    case '/': pk_die(k, "'/' must follow a numeric type in unpack"); break;
    case 'A': case 'Z': case 'a': {
      size_t to, e;
      if (checksum) { code = 'C'; goto redo; }
      to = k->utf8 ? pk_hop(k->b, at, end, len) : len > (long)(end - at) ? end : at + (size_t)len;
      e = to;
      if (code == 'Z') {
        for (e = at; e < to && k->b[e]; e++) ;
        if (how == PK_STAR) to = e < to ? e + 1 : to; /* Z* takes the NUL, not what is behind it */
      } else if (code == 'A')
        while (e > at && (!k->b[e - 1] || isspace((unsigned char)k->b[e - 1]))) e--;
      PK_PUSH(pk_sub(k, at, e - at));
      at = to;
      break; }
    case 'B': case 'b': case 'H': case 'h': {
      int per = code == 'B' || code == 'b' ? 8 : 2, bits = 0;
      long have = (long)(k->utf8 ? pk_chars(k->b, at, end) : end - at) * per, j;
      char *o;
      if (how == PK_STAR || len > have) len = have;
      if (!checksum) { o = k->tmp = malloc((size_t)len + 1); if (!o) potion_allocation_error(); } else o = NULL;
      for (j = 0; j < len; j++) {
        int a = (int)(j % per), d;
        unsigned char c;
        if (!a) { pk_get(k, &at, end, &c, 1); bits = c; }
        d = per == 8 ? (bits >> (code == 'B' ? 7 - a : a)) & 1 : (bits >> (code == 'H' ? 4 - 4 * a : 4 * a)) & 15;
        if (o) o[j] = "0123456789abcdef"[d]; else cuv += (uint64_t)(per == 8 ? d : 0);
      }
      if (o) { PK_PUSH(potion_str2(k->P, o, (size_t)len)); free(k->tmp); k->tmp = NULL; }
      break; }
    case 'u': {
      unsigned char *o = (unsigned char *)(k->tmp = malloc((end - at) * 3 / 4 + 8));
      const unsigned char *b = (const unsigned char *)k->b;
      size_t n = 0;
      if (!o) potion_allocation_error();
      while (at < end && b[at] != ' ' && pk_uu(b[at])) {
        long l = (b[at++] - ' ') & 63;
        while (l > 0 && at < end) {
          unsigned q[4];
          unsigned char h[3];
          for (i = 0; i < 4; i++) q[i] = at < end && pk_uu(b[at]) ? (unsigned)(b[at++] - ' ') & 63 : 0;
          h[0] = (unsigned char)(q[0] << 2 | q[1] >> 4); h[1] = (unsigned char)(q[1] << 4 | q[2] >> 2); h[2] = (unsigned char)(q[2] << 6 | q[3]);
          for (i = 0; i < 3 && i < l; i++) o[n++] = h[i];
          l -= 3;
        }
        if (at < end && b[at] == '\n') at++;
        else if (at + 1 < end && b[at + 1] == '\n') at += 2; /* a checksum byte */
      }
      if (!checksum) PK_PUSH(pk_str(k->P, (char *)o, n, 0));
      free(k->tmp); k->tmp = NULL;
      break; }
    case 'C': case 'U':
      if (len == 0 && how != PK_STAR && s->len == 0) {
        if (explicit) k->utf8 = code == 'C' ? k->dou : 0;
        break;
      }
      /* FALLTHROUGH */
    case 'W':
      if (code == 'U' && len > (long)(end - at)) len = (long)(end - at);
      while (len-- > 0 && at < end) {
        uint64_t u;
        size_t used;
        if (code == 'U' && k->utf8) { /* the characters are the bytes of the encoding */
          unsigned char t[8];
          int n;
          size_t a2;
          pk_get(k, &at, end, t, 1);
          n = pk_seq(t[0]); a2 = at;
          if (n > 1 && n <= 7 && pk_get(k, &a2, end, t + 1, n - 1)) at = a2; else n = 1;
          u = pk_dec(t, (size_t)n, &used);
        } else if (code == 'U' || (code == 'W' && k->utf8)) { u = pk_dec((unsigned char *)k->b + at, end - at, &used); at += used; }
        else { unsigned char c; pk_get(k, &at, end, &c, 1); u = c; }
        if (checksum) { cuv += u; cdbl += (double)u; } else PK_PUSH(potion_big_from_u64(k->P, u));
      }
      break;
    case 'w': {
      char *d = NULL;
      size_t dn = 0;
      uint64_t u = 0;
      int some = 0;
      while (len > 0 && at < end) {
        unsigned char c;
        pk_get(k, &at, end, &c, 1);
        some = 1;
        if (!d && u >> 57) { /* beyond 64 bits: decimal digits, the last first */
          d = k->tmp = malloc((end - at) * 3 + 64);
          if (!d) potion_allocation_error();
          for (dn = 0; u; u /= 10) d[dn++] = (char)(u % 10);
        }
        if (d) {
          int carry = c & 0x7F;
          size_t j;
          for (j = 0; j < dn; j++) { int x = d[j] * 128 + carry; d[j] = (char)(x % 10); carry = x / 10; }
          while (carry) { d[dn++] = (char)(carry % 10); carry /= 10; }
        } else u = u << 7 | (c & 0x7F);
        if (c < 0x80) {
          if (d) {
            size_t j;
            PN v;
            char *o = malloc(dn + 1);
            if (!o) potion_allocation_error();
            for (j = 0; j < dn; j++) o[j] = (char)('0' + d[dn - 1 - j]);
            v = potion_str2(k->P, o, dn);
            if (checksum) cdbl += strtod(o, NULL);
            free(o); free(k->tmp); k->tmp = d = NULL;
            if (!checksum) PK_PUSH(v);
          } else if (checksum) { cuv += u; cdbl += (double)u; }
          else PK_PUSH(potion_big_from_u64(k->P, u));
          len--; u = 0; dn = 0; some = 0;
        }
      }
      if (some) pk_die(k, "Unterminated compressed integer in unpack");
      break; }
    case 'p': case 'P': {
      long want = code == 'P' ? (how == PK_NOLEN ? 1 : s->len) : 0;
      if (code == 'P') len = (long)(end - at) >= (long)sizeof(char *) ? 1 : 0;
      while (len-- > 0) {
        unsigned char t[sizeof(char *)];
        char *c;
        if (!pk_get(k, &at, end, t, sizeof t)) break;
        pk_order(t, sizeof t, mod);
        memcpy(&c, t, sizeof c);
        PK_PUSH(!c ? PN_NIL : pk_str(k->P, c, code == 'P' ? (size_t)want : strlen(c), 0));
      }
      break; }
    case 'f': case 'd': case 'F': case 'D':
      while (len-- > 0) {
        unsigned char t[sizeof(long double)];
        double d;
        if (!pk_get(k, &at, end, t, size)) break;
        pk_order(t, size, mod);
        if (code == 'f') { float f; memcpy(&f, t, 4); d = f; }
        else if (code == 'D') { long double l; memcpy(&l, t, sizeof l); d = (double)l; }
        else memcpy(&d, t, 8);
        if (checksum) cdbl += d;
        else PK_PUSH(d == floor(d) && fabs(d) < 1e15 && !(d == 0 && signbit(d)) ? PN_NUM((int64_t)d) : potion_double(k->P, d));
      }
      break;
    default: {
      int be = code == 'n' || code == 'N' || (mod & PK_BE) || (pk_big_endian() && !(mod & PK_LE) && !strchr("vV", code));
      int sign = strchr("csilqj", code) || (strchr("nNvV", code) && (mod & PK_BANG));
      if (!size) pk_die(k, "Invalid type '%c' in unpack", code);
      while (len-- > 0) {
        unsigned char t[8];
        uint64_t u = 0;
        if (!pk_get(k, &at, end, t, size)) break;
        for (i = 0; i < size; i++) u = u << 8 | t[be ? i : size - 1 - i];
        if (sign && size < 8 && u >> (8 * size - 1)) u |= ~(uint64_t)0 << (8 * size);
        if (checksum) { cuv += u; cdbl += sign ? (double)(int64_t)u : (double)u; }
        else PK_PUSH(sign ? potion_big_from_i64(k->P, (int64_t)u) : potion_big_from_u64(k->P, u));
      } }
    }
    if (checksum) {
      if (strchr("fFdD", code) || (checksum > 64 && strchr("cCsSiIlLnNUWvVqQjJ", code))) {
        double m = ldexp(1.0, checksum);
        cdbl = fmod(cdbl, m);
        if (cdbl < 0) cdbl += m;
        PK_PUSH(potion_double(k->P, cdbl));
      } else {
        if (checksum < 64) cuv &= ((uint64_t)1 << checksum) - 1;
        PK_PUSH(potion_big_from_u64(k->P, cuv));
      }
      checksum = 0;
    }
    if (s->slash) { /* the value is the count of the next item */
      PN v;
      if (PN_TUPLE_LEN(k->out) <= start) break;
      if (!pk_next(k, s)) pk_die(k, "Code missing after '/' in unpack");
      if (s->how == PK_NUM) pk_die(k, "Count after length/code in unpack");
      v = PN_TUPLE_AT(k->out, PN_TUPLE_LEN(k->out) - 1);
          { Potion *P = k->P; PN o = PN_TUP0(); PN_SIZE j; for (j = 0; j + 1 < PN_TUPLE_LEN(k->out); j++) o = PN_PUSH(o, PN_TUPLE_AT(k->out, j)); k->out = o; }
      len = (long)(int64_t)pk_u64(p5_tonum(k->P, v));
      if (len < 0) len = 0;
      code = s->code; mod = s->mod; how = PK_NUM; s->len = len; explicit = 0;
      goto redo;
    }
  }
  return at;
}
static PN pk_run(Potion *P, PN self, PN tpl, int one) {
  struct pk k;
  struct pksym s;
  const char *c;
  memset(&k, 0, sizeof k); memset(&s, 0, sizeof s);
  k.P = P; k.op = "unpack"; k.one = one;
  tpl = pk_bytesof(&k, tpl);
  self = pk_bytesof(&k, self);
  k.tpl = malloc(PN_STR_LEN(tpl) + 1);
  if (!k.tpl) potion_allocation_error();
  memcpy(k.tpl, PN_STR_PTR(tpl), PN_STR_LEN(tpl)); k.tpl[PN_STR_LEN(tpl)] = 0;
  s.p = k.tpl; s.end = k.tpl + PN_STR_LEN(tpl);
  k.n = PN_STR_LEN(self); c = PN_STR_PTR(self);
  k.strin = PN_TYPE(self) != PN_TBYTES;
  k.b = malloc(2 * k.n + 1);
  if (!k.b) potion_allocation_error();
  if (k.strin) {
    memcpy(k.b, c, k.n);
    k.dou = (strpbrk(k.tpl, "UW") != NULL) && pk_valid(c, k.n) > 0;
  }
  if (!k.dou) {
    if (pk_need_utf8(s)) { size_t i, j = 0; for (i = 0; i < k.n; i++) j += pk_enc((unsigned char)c[i], (unsigned char *)k.b + j); k.n = j; k.dou = 1; }
    else memcpy(k.b, c, k.n);
  }
  k.b[k.n] = 0;
  k.utf8 = k.dou && pk_first(s) != 'U';
  k.out = PN_TUP0();
  pk_unpack(&k, &s, 0, k.n, NULL);
  pk_free(&k);
  return k.out;
}
/* unpack in scalar context: the first value (perl semantics); list context: the whole list */
static PN p5unpack(Potion *P, PN cl, PN self, PN tpl) {
  PN out = pk_run(P, self, tpl, 1);
  return PN_TUPLE_LEN(out) > 0 ? PN_TUPLE_AT(out, 0) : PN_NIL;
}
static PN p5unpackl(Potion *P, PN cl, PN self, PN tpl) { return pk_run(P, self, tpl, 0); }
/* the last statement of a sub: the context of the call */
static PN p5unpackc(Potion *P, PN cl, PN self, PN tpl) { return p5_want_ctx() == 0 ? p5unpack(P, cl, self, tpl) : pk_run(P, self, tpl, 0); }

void p5_pack_init(Potion *P) {
  /* pack: the receiver is the (flattened) list of values (or a lone scalar); unpack: the data;
   * p5unpack = scalar (first value), p5unpackl = list (p5_listctx renames it in list contexts) */
  PN vt[8] = { PN_VTABLE(PN_TTUPLE), PN_VTABLE(PN_TSTRING), PN_VTABLE(PN_TBYTES), PN_VTABLE(PN_TNUMBER), PN_VTABLE(PN_TINTEGER), PN_VTABLE(PN_TBOOLEAN), PN_VTABLE(PN_TNIL), PN_VTABLE(PN_TDOUBLE) };
  int i;
  for (i = 0; i < 8; i++) {
    potion_method(vt[i], "p5pack", p5pack, "tpl=o");
    potion_method(vt[i], "p5unpack", p5unpack, "tpl=o");
    potion_method(vt[i], "p5unpacks", p5unpack, "tpl=o"); /* scalar(unpack ..) */
    potion_method(vt[i], "p5unpackc", p5unpackc, "tpl=o");
    potion_method(vt[i], "p5unpackl", p5unpackl, "tpl=o");
  }
}
