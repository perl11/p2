/**\file lib/p5/p5string.c
  p5 string natives: ref, print/say STDERR, substr, index, rindex, join, sprintf.

  (c) 2026 perl11.com */
#include <time.h>
#include <ctype.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <math.h>
#include "p5.h"

/* uc / lc / ucfirst / lcfirst / fc. ASCII letters always change; the other characters only in a string with a
 * character beyond U+00FF, perl's utf8 flag approximated (a string of Latin-1 characters is a byte string there and
 * keeps \xE9 / \xDF without `use feature 'unicode_strings'`). The full mappings: ß -> SS, İ -> i\x{307}. */
struct p5case { unsigned cp; const char *s; };
#include "p5case.h"
static const char *p5case_find(const struct p5case *t, long n, unsigned long cp) {
  long lo = 0, hi = n - 1;
  while (lo <= hi) {
    long mid = (lo + hi) / 2;
    if (t[mid].cp == cp) return t[mid].s;
    if (t[mid].cp < cp) lo = mid + 1; else hi = mid - 1;
  }
  return NULL;
}
enum { P5C_UPPER, P5C_LOWER, P5C_TITLE, P5C_FOLD };
static PN p5_case(Potion *P, PN self, int kind, int first) {
  long n = PN_STR_LEN(self), i = 0, o = 0, k;
  int wide = 0;
  char *buf;
  PN out;
  for (k = 0; k + 1 < n; k++) /* a character beyond U+00FF: a lead byte of 3 or more bytes, or 0xC4..0xDF */
    if ((unsigned char)PN_STR_PTR(self)[k] >= 0xC4) { wide = 1; break; }
  buf = malloc(n * 3 + 4);
  if (!buf) potion_allocation_error();
  while (i < n) {
    const unsigned char *s = (const unsigned char *)PN_STR_PTR(self) + i;
    long cl = s[0] < 0x80 ? 1 : s[0] >= 0xF0 ? 4 : s[0] >= 0xE0 ? 3 : s[0] >= 0xC0 ? 2 : 1;
    if (i + cl > n) cl = n - i;
    if (first && i > 0) { memcpy(buf + o, s, n - i); o += n - i; break; }
    if (s[0] < 0x80) buf[o++] = kind == P5C_UPPER || kind == P5C_TITLE ? toupper(s[0]) : tolower(s[0]);
    else {
      const char *m = NULL;
      if (wide && cl > 1) {
        unsigned long cp = cl == 2 ? ((s[0] & 0x1F) << 6) | (s[1] & 0x3F)
                         : cl == 3 ? ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F)
                         : ((unsigned long)(s[0] & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
        m = kind == P5C_UPPER ? p5case_find(p5case_upper, sizeof p5case_upper / sizeof *p5case_upper, cp)
          : kind == P5C_LOWER ? p5case_find(p5case_lower, sizeof p5case_lower / sizeof *p5case_lower, cp)
          : kind == P5C_TITLE ? p5case_find(p5case_title, sizeof p5case_title / sizeof *p5case_title, cp)
          : p5case_find(p5case_fold, sizeof p5case_fold / sizeof *p5case_fold, cp);
      }
      if (m) { size_t ml = strlen(m); buf = realloc(buf, n * 3 + 4 + o + ml); memcpy(buf + o, m, ml); o += (long)ml; }
      else { memcpy(buf + o, s, cl); o += cl; }
    }
    i += cl;
  }
  out = PN_STRN(buf, o);
  free(buf);
  return out;
}
static PN p5_uc(Potion *P, PN cl, PN self) { return p5_case(P, self, P5C_UPPER, 0); }
static PN p5_lc(Potion *P, PN cl, PN self) { return p5_case(P, self, P5C_LOWER, 0); }
static PN p5_ucfirst(Potion *P, PN cl, PN self) { return p5_case(P, self, P5C_TITLE, 1); }
static PN p5_lcfirst(Potion *P, PN cl, PN self) { return p5_case(P, self, P5C_LOWER, 1); }
static PN p5_uc_any(Potion *P, PN cl, PN self) { PN s = p5_tostr(P, self); return p5_case(P, PN_IS_STR(s) ? s : PN_STR(""), P5C_UPPER, 0); }
static PN p5_lc_any(Potion *P, PN cl, PN self) { PN s = p5_tostr(P, self); return p5_lc(P, cl, PN_IS_STR(s) ? s : PN_STR("")); }
static PN p5_ucfirst_any(Potion *P, PN cl, PN self) { PN s = p5_tostr(P, self); return p5_ucfirst(P, cl, PN_IS_STR(s) ? s : PN_STR("")); }
static PN p5_lcfirst_any(Potion *P, PN cl, PN self) { PN s = p5_tostr(P, self); return p5_lcfirst(P, cl, PN_IS_STR(s) ? s : PN_STR("")); }
static PN p5_fold_any(Potion *P, PN cl, PN self) { PN s = p5_tostr(P, self); return p5_case(P, PN_IS_STR(s) ? s : PN_STR(""), P5C_FOLD, 0); } /* "\F..": fc */
static PN p5_fc(Potion *P, PN cl, PN self, PN s) { s = p5_tostr(P, s); return PN_IS_STR(s) ? p5_case(P, s, P5C_FOLD, 0) : PN_STR(""); }

/* ref($x): "ARRAY" (tuple), "HASH" (table), "CODE" (closure), "GLOB" (file handle), "" otherwise.
 * Registered on each of those vtables, so 'ref $x' self-chains. */
static PN p5_ref(Potion *P, PN cl, PN self) {
  PN cls = p5_class_of(P, self); /* blessed: the package name */
  if (cls != PN_NIL) return cls;
  if (PN_IS_TUPLE(self)) return PN_STR("ARRAY");
  if (PN_IS_PTR(self) && PN_TYPE(self) == PN_TTABLE) return PN_STR("HASH");
  if (PN_IS_PTR(self) && PN_TYPE(self) == PN_TCLOSURE) return PN_STR("CODE");
  if (PN_IS_PTR(self) && PN_TYPE(self) == PN_TFILE) return PN_STR("GLOB"); /* open(my $fh, ..): a glob ref in perl */
  if (PN_IS_STR(self) && PN_STR_LEN(self) >= 5 && !strncmp(PN_STR_PTR(self), "(?^", 3) && PN_STR_PTR(self)[PN_STR_LEN(self) - 1] == ')')
    return PN_STR("Regexp"); /* a qr// value (a string in p2) */
  return PN_STR("");
}

/* print STDERR LIST / say STDERR LIST */
static PN p5_str_eprint(Potion *P, PN cl, PN self) {
  p5_fputs(P, self, stderr);
  return self;
}
static PN p5_str_eprintln(Potion *P, PN cl, PN self) {
  p5_fputs(P, self, stderr);
  fputc('\n', stderr);
  return self;
}

/* use warnings (p5warnings, not lexical) or -w / $^W: the run-time warnings of the natives */
static int p5_warn_on;
static PN p5_warnings(Potion *P, PN cl, PN self, PN on) { p5_warn_on = PN_TEST(on); return PN_NIL; }
static PN p5_warnon(Potion *P, PN cl, PN self) { return p5_warn_on ? PN_TRUE : PN_FALSE; }
static int p5_warn_enabled(Potion *P) {
  PN w;
  if (p5_warn_on) return 1;
  w = potion_send(P->lobby, PN_STR("$^W"));
  return w != PN_NIL && w != PN_ZERO && w != PN_FALSE;
}
/* the start and length of substr(STR, OFF [, LEN]) in a string of N characters, perl's
   Perl_translate_substr_offsets: 0 when the substring is outside of the string */
/* a numeric argument given as a string or a double ("3" from split, 2.7): its integer; undef and the missing
   argument stay what they are */
static PN p5_intarg(PN v) {
  if (PN_IS_STR(v)) return PN_NUM(strtol(PN_STR_PTR(v), NULL, 10));
  if (PN_IS_PTR(v) && PN_IS_NUM(v) && !PN_IS_INT(v)) return PN_NUM((long)PN_DBL(v));
  return v;
}
static int p5_substr_range(long n, PN off, PN len, long *op, long *lp) {
  long o = PN_IS_INT(off) ? PN_INT(off) : PN_IS_DBL(off) ? (long)PN_DBL(off) : 0, p2;
  int neg1 = 0, neg2 = 0, haslen = len != PN_NIL && len != PN_P5NOARG;
  if (o < 0) { o += n; neg1 = o < 0; }
  if (!neg1 && o > n) return 0;
  if (haslen) {
    long l = PN_IS_INT(len) ? PN_INT(len) : PN_IS_DBL(len) ? (long)PN_DBL(len) : 0;
    if (l < 0) { p2 = n + l; neg2 = p2 < 0; }
    else if (neg1) { p2 = o + l; neg2 = p2 < 0; }
    else p2 = l > n - o ? n : o + l;
  } else p2 = n;
  if (neg2) { if (neg1) return 0; p2 = 0; }
  else if (neg1) o = 0;
  if (p2 < o) p2 = o;
  if (p2 > n) p2 = n;
  *op = o; *lp = p2 - o;
  return 1;
}
/* character <-> byte positions of a UTF-8 string (a continuation byte 0x80-0xBF is no character start) */
static long p5_u8_bytes(const char *s, long n, long chars) {
  long i = 0;
  if (chars <= 0) return 0;
  while (i < n) { i++; while (i < n && ((unsigned char)s[i] & 0xC0) == 0x80) i++; if (--chars == 0) break; }
  return i;
}
static long p5_u8_chars(const char *s, long bytes) {
  long i, c = 0;
  for (i = 0; i < bytes; i++) if (((unsigned char)s[i] & 0xC0) != 0x80) c++;
  return c;
}
/* substr(str, off [, len]): negative off/len count from the end; outside of the string it is undef (and a warning) */
static PN p5_substr(Potion *P, PN cl, PN self, PN str, PN off, PN len) {
  long nb, n, o, l, bo, be;
  str = p5_bytesem(P, p5_tostr(P, str)); /* substr($num, ..) */
  if (!PN_IS_STR(str)) return PN_NIL;
  off = p5_intarg(off); len = p5_intarg(len);
  nb = (long)PN_STR_LEN(str);
  n = p5_u8_chars(PN_STR_PTR(str), nb); /* the offsets count characters */
  if (!p5_substr_range(n, off, len, &o, &l)) {
    if (p5_warn_enabled(P)) potion_send(P->lobby, PN_STR("warn"), PN_STR("substr outside of string"));
    return PN_NIL;
  }
  bo = p5_u8_bytes(PN_STR_PTR(str), nb, o); be = p5_u8_bytes(PN_STR_PTR(str), nb, o + l);
  return potion_str2(P, PN_STR_PTR(str) + bo, be - bo);
}
/* index(STR, SUB [, POS]) / rindex: character positions, a NUL is an ordinary character */
static PN p5_index(Potion *P, PN cl, PN self, PN str, PN sub, PN pos) {
  long n, m, o, i;
  const char *s, *u;
  str = p5_tostr(P, str); sub = p5_tostr(P, sub);
  if (!PN_IS_STR(str) || !PN_IS_STR(sub)) return PN_NUM(-1);
  pos = p5_intarg(pos);
  s = PN_STR_PTR(str); u = PN_STR_PTR(sub);
  n = (long)PN_STR_LEN(str); m = (long)PN_STR_LEN(sub);
  o = PN_IS_INT(pos) ? PN_INT(pos) : 0;
  if (o < 0) o = 0;
  o = p5_u8_bytes(s, n, o);
  for (i = o; i + m <= n; i++)
    if (((unsigned char)s[i] & 0xC0) != 0x80 && !memcmp(s + i, u, m)) return PN_NUM(p5_u8_chars(s, i));
  return PN_NUM(m == 0 ? p5_u8_chars(s, n) : -1);
}
static PN p5_rindex(Potion *P, PN cl, PN self, PN str, PN sub, PN pos) {
  long n, m, o, i;
  const char *s, *u;
  str = p5_tostr(P, str); sub = p5_tostr(P, sub);
  if (!PN_IS_STR(str) || !PN_IS_STR(sub)) return PN_NUM(-1);
  pos = p5_intarg(pos);
  s = PN_STR_PTR(str); u = PN_STR_PTR(sub);
  n = (long)PN_STR_LEN(str); m = (long)PN_STR_LEN(sub);
  o = PN_IS_INT(pos) ? (PN_INT(pos) < 0 ? -1 : p5_u8_bytes(s, n, PN_INT(pos))) : n;
  if (m == 0) /* empty matches everywhere: the clamped position (perl) */
    return PN_NUM(o < 0 ? 0 : p5_u8_chars(s, o));
  if (o > n - m) o = n - m;
  for (i = o; i >= 0; i--)
    if (((unsigned char)s[i] & 0xC0) != 0x80 && !memcmp(s + i, u, m)) return PN_NUM(p5_u8_chars(s, i));
  return PN_NUM(-1);
}
typedef struct { char *p; size_t len, cap; } p5buf;
static void p5buf_add(p5buf *b, const char *s, size_t n) {
  if (b->len + n + 1 > b->cap) {
    b->cap = (b->len + n + 1) * 2;
    b->p = realloc(b->p, b->cap);
  }
  memcpy(b->p + b->len, s, n);
  b->len += n;
  b->p[b->len] = 0;
}
static void p5buf_pn(Potion *P, p5buf *b, PN v) {
  PN s = p5_tostr(P, v);
  if (PN_IS_STR(s)) p5buf_add(b, PN_STR_PTR(s), PN_STR_LEN(s));
}
/* LIST.p5joins(SEP): join(SEP, LIST); the receiver is the already flattened list (a lone scalar
 * is a one item list); undef items are "" */
static PN p5_joins(Potion *P, PN cl, PN self, PN sep) {
  p5buf buf = {0, 0, 0};
  PN_SIZE i, n;
  PN r;
  sep = p5_tostr(P, sep);
  p5buf_add(&buf, "", 0);
  if (PN_IS_PTR(self) && PN_TYPE(self) == PN_TTABLE) self = p5_table_pairs(P, self);
  if (!PN_IS_TUPLE(self)) self = PN_TUP(self);
  self = p5_flatlist(P, self); /* join(",", f()) */
  if (PN_TUPLE_LEN(self) == 1 && PN_IS_PTR(PN_TUPLE_AT(self, 0)) && PN_TYPE(PN_TUPLE_AT(self, 0)) == PN_TTABLE) self = p5_table_pairs(P, PN_TUPLE_AT(self, 0)); /* join($s, %$h) */
  n = PN_TUPLE_LEN(self);
  for (i = 0; i < n; i++) {
    if (i) p5buf_add(&buf, PN_STR_PTR(sep), PN_STR_LEN(sep));
    p5buf_pn(P, &buf, PN_TUPLE_AT(self, i));
    sep = p5_tostr(P, sep); /* the sends above may have moved it */
  }
  r = potion_str2(P, buf.p, buf.len); free(buf.p); return r;
}
/* the integer argument of %d %u %x %o: exact for integers and bigints (the 64 bit two's complement
 * for IV/UV), else the truncated double */
static unsigned long long p5_fmt_uv(PN v) {
  uint64_t u;
  if (PN_IS_INT(v)) return (unsigned long long)(long long)PN_INT(v);
  if (PN_IS_BIG(v)) {
    if (!potion_big_to_u64(v, &u)) return potion_big_cmp(v, PN_ZERO) > 0 ? ~0ULL : (unsigned long long)INT64_MIN;
    return (unsigned long long)u;
  }
  if (PN_IS_NUM(v)) {
    double d = PN_DBL(v);
    if (d >= 18446744073709551615.0) return ~0ULL;
    if (d >= 9223372036854775808.0) return (unsigned long long)d;
    return (unsigned long long)(long long)d;
  }
  return 0;
}
/* a string argument of a numeric conversion: its numeric prefix, an integer when it has no fraction or exponent */
static int p5_fmt_str_num(PN v, long long *iv, double *dv) {
  const char *s = PN_STR_PTR(v), *h = s;
  char *e;
  while (*h == ' ' || *h == '\t' || *h == '\n' || *h == '\r' || *h == '\f') h++;
  *dv = strtod(h, &e);
  if (e == h) { *iv = 0; *dv = 0; return 1; }
  if (!memchr(h, '.', e - h) && !memchr(h, 'e', e - h) && !memchr(h, 'E', e - h) && !(e - h > 2 && (h[1] == 'x' || h[1] == 'X' || h[2] == 'x' || h[2] == 'X'))) {
    errno = 0;
    *iv = strtoll(h, NULL, 10);
    if (errno == ERANGE && *h != '-') { /* an UV: up to 2**64-1 exact, beyond ~0 */
      unsigned long long u;
      errno = 0;
      u = strtoull(h, NULL, 10);
      *iv = (long long)(errno == ERANGE ? ~0ULL : u);
    }
    return 1;
  }
  *iv = (long long)*dv;
  return 0;
}
static double p5_fmt_dbl(Potion *P, PN v) {
  long long iv; double d;
  if (PN_IS_DBL(v)) return PN_DBL(v);
  if (PN_IS_INT(v)) return (double)PN_INT(v);
  if (v == PN_TRUE) return 1.0;
  if (PN_IS_BIG(v)) return potion_big_cmp(v, PN_ZERO) > 0 ? (double)p5_fmt_uv(v) : (double)(long long)p5_fmt_uv(v); /* an UV is positive */
  if (PN_IS_STR(v)) { p5_fmt_str_num(v, &iv, &d); return d; }
  return PN_IS_NUM(v) ? PN_DBL(v) : 0.0;
}
/* the integer of %d %u %x %o %b: a number as p5_fmt_uv, a string by its numeric prefix */
static unsigned long long p5_fmt_int(PN v) {
  long long iv; double d;
  if (v == PN_TRUE) return 1; /* a comparison or match result */
  if (PN_IS_STR(v)) {
    if (p5_fmt_str_num(v, &iv, &d)) return (unsigned long long)iv;
    if (d >= 9223372036854775808.0) return d >= 18446744073709551615.0 ? ~0ULL : (unsigned long long)d;
    return (unsigned long long)(long long)d;
  }
  return p5_fmt_uv(v);
}
/* one printf conversion through the C library into the output buffer (grows to fit, no fixed size) */
static void p5_fmt_c(p5buf *out, const char *spec, ...) {
  va_list ap, ap2;
  int n;
  char *tmp;
  va_start(ap, spec);
  va_copy(ap2, ap);
  n = vsnprintf(NULL, 0, spec, ap);
  va_end(ap);
  if (n >= 0 && (tmp = malloc((size_t)n + 1))) {
    vsnprintf(tmp, (size_t)n + 1, spec, ap2);
    p5buf_add(out, tmp, (size_t)n);
    free(tmp);
  }
  va_end(ap2);
}
/* PREFIX + BODY padded to WIDTH: left justified, zero filled between prefix and body, or right justified */
static void p5_fmt_pad(p5buf *out, const char *prefix, const char *body, size_t blen, long width, int left, int zero) {
  size_t plen = strlen(prefix), total = plen + blen;
  long fill = width > 0 && (size_t)width > total ? width - (long)total : 0;
  if (!left && !zero) while (fill-- > 0) p5buf_add(out, " ", 1);
  p5buf_add(out, prefix, plen);
  if (!left && zero) while (fill-- > 0) p5buf_add(out, "0", 1);
  p5buf_add(out, body, blen);
  if (left) while (fill-- > 0) p5buf_add(out, " ", 1);
}
/* the code point of the UTF-8 character at p[*i] (an invalid byte is its value), *i moves past it */
static unsigned long long p5_utf8_next(const char *p, size_t len, size_t *i) {
  const unsigned char *s = (const unsigned char *)p + *i;
  size_t n = len - *i;
  int k, need = s[0] >= 0xf0 && s[0] < 0xf8 ? 3 : s[0] >= 0xe0 ? 2 : s[0] >= 0xc0 ? 1 : 0;
  unsigned long long c;
  if (s[0] < 0x80 || need == 0 || (size_t)need >= n) { (*i)++; return s[0]; }
  for (k = 1; k <= need; k++) if ((s[k] & 0xc0) != 0x80) { (*i)++; return s[0]; }
  c = s[0] & (0x3f >> need);
  for (k = 1; k <= need; k++) c = (c << 6) | (s[k] & 0x3f);
  *i += need + 1;
  return c;
}
/* sprintf(fmt, a, b, ...): %% %c %s %d %i %u %o %x %X %e %E %f %F %g %G %b %B, flags - + space # 0, vector flag,
 * width / precision (also *), explicit argument index %N$, size letters ignored */
static PN p5_sprintf(Potion *P, PN cl, PN self, PN fmt, PN a, PN b, PN c, PN d, PN e, PN f) {
  p5buf out = {0, 0, 0};
  PN fixed[6] = { a, b, c, d, e, f };
  int packed = PN_IS_TUPLE(a) && b == PN_NIL && c == PN_NIL; /* sprintf FMT, @list: any number of arguments, read from the
                                                                list itself: a malloc'ed copy is not seen by the collector */
  PN_SIZE nargs = 6;
  long ai = 0, missing = 0;
  const char *p;
  PN r;
  if (packed) nargs = PN_TUPLE_LEN(a);
  if (!PN_IS_STR(fmt)) return PN_NIL;
  p5buf_add(&out, "", 0);
#define P5_ARG(k) (packed ? ((PN_SIZE)(k) < PN_TUPLE_LEN(a) ? PN_TUPLE_AT(a, k) : PN_NIL) : fixed[k])
#define P5_NEXTARG() (ai < (long)nargs ? (ai++, P5_ARG(ai - 1)) : (ai++, missing++, PN_NIL))
/* * or *N$ (an explicit argument index) of a width or precision; p is at the * */
#define P5_STARARG(dst) do { const char *q_ = p + 1; long n_ = 0; while (isdigit((unsigned char)*q_)) n_ = n_ * 10 + (*q_++ - '0'); \
    if (q_ > p + 1 && *q_ == '$') { dst = n_ > 0 && n_ <= (long)nargs ? P5_ARG(n_ - 1) : (missing++, PN_NIL); p = q_ + 1; } else { dst = P5_NEXTARG(); p++; } } while (0)
  char *fcopy = malloc(PN_STR_LEN(fmt) + 1); /* the format: a collection (a stringification, a warn handler) moves the string */
  if (!fcopy) potion_allocation_error();
  memcpy(fcopy, PN_STR_PTR(fmt), PN_STR_LEN(fmt)); fcopy[PN_STR_LEN(fmt)] = '\0';
  for (p = fcopy; *p; ) {
    const char *dir = p;
    int left = 0, zero = 0, plus = 0, space = 0, alt = 0, vec = 0, hasprec = 0;
    long width = 0, prec = 0, idx = 0, miss0 = missing; /* an invalid conversion is no missing argument */
    PN v, joinstr = PN_NIL;
    if (*p != '%') { const char *q = p; while (*q && *q != '%') q++; p5buf_add(&out, p, (size_t)(q - p)); p = q; continue; }
    p++;
    if (*p == '%') { p5buf_add(&out, "%", 1); p++; continue; }
    { const char *q = p; long n = 0; /* %N$ : explicit argument index */
      while (isdigit((unsigned char)*q)) n = n * 10 + (*q++ - '0');
      if (q > p && *q == '$' && n > 0) { idx = n; p = q + 1; } }
    for (;; p++) {
      if (*p == '-') left = 1;
      else if (*p == '+') plus = 1;
      else if (*p == ' ') space = 1;
      else if (*p == '#') alt = 1;
      else if (*p == '0') zero = 1;
      else break;
    }
    if (*p == '*' && p[1] == 'v') { joinstr = p5_tostr(P, P5_NEXTARG()); vec = 1; p += 2; } /* %*vX: the join string is an argument */
    else if (*p == 'v') { vec = 1; p++; }
    if (vec) while (*p == '0' || *p == '-' || *p == '+' || *p == ' ' || *p == '#') { /* %v02x: flags after the vector flag */
      if (*p == '0') zero = 1; else if (*p == '-') left = 1; else if (*p == '+') plus = 1; else if (*p == ' ') space = 1; else alt = 1;
      p++;
    }
    if (*p == '*') { PN wa; long w; P5_STARARG(wa); w = (long)p5_fmt_int(wa); if (w < 0) { left = 1; w = -w; } width = w; }
    else while (isdigit((unsigned char)*p)) width = width * 10 + (*p++ - '0');
    if (*p == '.') {
      p++; hasprec = 1;
      if (*p == '*') { PN pa; long pr; P5_STARARG(pa); pr = (long)p5_fmt_int(pa); if (pr < 0) hasprec = 0; else prec = pr; }
      else while (isdigit((unsigned char)*p)) prec = prec * 10 + (*p++ - '0');
    }
    while (*p && strchr("hlqLVzt", *p)) p++;
    if (!*p) { /* %h, %v at the end */
      p5buf_add(&out, dir, (size_t)(p - dir));
      missing = miss0;
      if (p5_warn_enabled(P)) potion_send(P->lobby, PN_STR("warn"), PN_STR("Invalid conversion in sprintf: end of string"));
      break;
    }
    if (vec && !strchr("diuoxXbBDUO", *p)) goto invalid; /* %vs, %vf: no vector form (the argument stays) */
    if (*p == 'p' && (alt || plus || space)) goto invalid;
    v = idx > 0 ? (idx <= (long)nargs ? P5_ARG(idx - 1) : (missing++, PN_NIL)) : (strchr("csdiuoxXeEfFgGbBDUOp", *p) ? P5_NEXTARG() : PN_NIL);
    switch (*p) {
    case 'c': {
      unsigned long long cp = p5_fmt_int(v);
      char ch[8]; int cn = 0;
      if (cp < 0x80) ch[cn++] = (char)cp;
      else if (cp < 0x800) { ch[cn++] = (char)(0xC0 | (cp >> 6)); ch[cn++] = (char)(0x80 | (cp & 0x3F)); }
      else if (cp < 0x10000) { ch[cn++] = (char)(0xE0 | (cp >> 12)); ch[cn++] = (char)(0x80 | ((cp >> 6) & 0x3F)); ch[cn++] = (char)(0x80 | (cp & 0x3F)); }
      else { ch[cn++] = (char)(0xF0 | ((cp >> 18) & 7)); ch[cn++] = (char)(0x80 | ((cp >> 12) & 0x3F)); ch[cn++] = (char)(0x80 | ((cp >> 6) & 0x3F)); ch[cn++] = (char)(0x80 | (cp & 0x3F)); }
      p5_fmt_pad(&out, "", ch, (size_t)cn, width, left, zero && !left);
      break;
    }
    case 'p': { /* %p: the address of the value, lowercase hex */
      char hb[32];
      int hn = snprintf(hb, sizeof hb, "%lx", (unsigned long)(PN_IS_PTR(v) ? (PN)potion_fwd(v) : v));
      p5_fmt_pad(&out, "", hb, hn, width, left, zero && !left);
      break;
    }
    case 's': {
      p5buf sb = {0, 0, 0};
      size_t n;
      p5buf_add(&sb, "", 0);
      if (v != PN_NIL) p5buf_pn(P, &sb, v);
      { /* width and precision count characters, not UTF-8 bytes */
        size_t i = 0, chars = 0;
        while (i < sb.len && (!hasprec || chars < (size_t)prec)) { p5_utf8_next(sb.p, sb.len, &i); chars++; }
        n = i;
        p5_fmt_pad(&out, "", sb.p, n, width > 0 ? width + (long)(n - chars) : width, left, zero && !left);
      }
      free(sb.p);
      break;
    }
    case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': case 'b': case 'B': case 'D': case 'U': case 'O': {
      int conv = *p == 'D' ? 'd' : *p == 'U' ? 'u' : *p == 'O' ? 'o' : *p; /* %D %U %O: %ld %lu %lo */
      if (!vec && (conv == 'd' || conv == 'i') && (PN_IS_DBL(v) || PN_IS_STR(v))) {
        double d = p5_fmt_dbl(P, v);
        if (isinf(d) || isnan(d)) { /* perl prints Inf / -Inf / NaN (a 0 flag pads with zeros too: 000Inf) */
          { const char *t = isnan(d) ? "NaN" : d < 0 ? "-Inf" : plus ? "+Inf" : "Inf"; p5_fmt_pad(&out, "", t, strlen(t), width, left, zero && !left); } /* the zeros go before the sign: 00-Inf */
          break;
        }
      }
      PN_SIZE ni = 1, ki;
      PN vs = PN_NIL;
      const char *vp = NULL; size_t vlen = 0, vi = 0;
      if (vec && v != PN_NIL) { /* %vd of $^V ("v5.42.3"): the numbers, not the characters of the text */
        const char *s, *q;
        v = p5_tostr(P, v); s = PN_STR_PTR(v);
        for (q = s + 1; *s == 'v' && (isdigit((unsigned char)*q) || *q == '.'); q++) ;
        if (*s == 'v' && !*q && isdigit((unsigned char)s[1]) && strchr(s, '.')) {
          char t[128]; int tn = 0;
          for (s++; *s && tn < 120; ) { long c = strtol(s, (char **)&s, 10); tn += c < 0x80 ? (t[tn] = (char)c, 1) : c < 0x800 ? (t[tn] = (char)(0xC0 | c >> 6), t[tn + 1] = (char)(0x80 | (c & 63)), 2) : 0; if (*s == '.') s++; else break; }
          v = potion_str2(P, t, tn);
        }
      }
      if (vec) { vs = p5_tostr(P, v); if (PN_IS_STR(vs)) { vp = PN_STR_PTR(vs); vlen = PN_STR_LEN(vs); } ni = vlen ? vlen : 1; }
      for (ki = 0; ki < ni && (!vec || !vlen || vi < vlen); ki++) {
        unsigned long long u = vec ? (vlen ? p5_utf8_next(vp, vlen, &vi) : 0) : p5_fmt_int(v); /* %vd: one number per character */
        char digits[80], prefix[4]; int dn = 0, pn = 0;
        int neg = 0;
        if (vec && ki) {
          if (joinstr != PN_NIL) p5buf_add(&out, PN_STR_PTR(joinstr), PN_STR_LEN(joinstr)); else p5buf_add(&out, ".", 1);
        }
        if (conv == 'd' || conv == 'i') {
          long long sv = (long long)u;
          neg = sv < 0;
          u = neg ? (unsigned long long)0 - u : u;
          if (neg) prefix[pn++] = '-'; else if (plus && !ki) prefix[pn++] = '+'; else if (space && !ki) prefix[pn++] = ' '; /* %+vd: the sign of the first number only */
          dn = snprintf(digits, sizeof digits, "%llu", u);
        } else if (conv == 'u') dn = snprintf(digits, sizeof digits, "%llu", u);
        else if (conv == 'o') { dn = snprintf(digits, sizeof digits, "%llo", u); if (alt && digits[0] != '0') { memmove(digits + 1, digits, (size_t)dn + 1); digits[0] = '0'; dn++; } }
        else if (conv == 'x' || conv == 'X') {
          dn = snprintf(digits, sizeof digits, conv == 'x' ? "%llx" : "%llX", u);
          if (alt && u) { prefix[pn++] = '0'; prefix[pn++] = conv; }
        } else { /* b B */
          int bit;
          for (bit = 63; bit > 0 && !((u >> bit) & 1); bit--) ;
          for (; bit >= 0; bit--) digits[dn++] = ((u >> bit) & 1) ? '1' : '0';
          digits[dn] = 0;
          if (alt && u) { prefix[pn++] = '0'; prefix[pn++] = conv; }
        }
        prefix[pn] = 0;
        if (hasprec && prec == 0 && u == 0) dn = conv == 'o' && alt ? 1 : 0; /* %.0d of 0 is empty, %#.0o is "0" */
        if (hasprec && (size_t)prec > (size_t)dn) { /* precision: minimum number of digits, no zero flag */
          char *z = malloc((size_t)prec + 1);
          if (z) { memset(z, '0', (size_t)prec - (size_t)dn); memcpy(z + prec - dn, digits, (size_t)dn); p5_fmt_pad(&out, prefix, z, (size_t)prec, width, left, 0); free(z); }
        } else p5_fmt_pad(&out, prefix, digits, (size_t)dn, width, left, zero && !hasprec);
      }
      break;
    }
    case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': {
      char spec[40]; int sn = 0;
      spec[sn++] = '%';
      if (left) spec[sn++] = '-';
      if (plus) spec[sn++] = '+';
      if (space) spec[sn++] = ' ';
      if (alt) spec[sn++] = '#';
      if (zero) spec[sn++] = '0';
      sn += snprintf(spec + sn, sizeof spec - (size_t)sn, "%ld", width);
      if (hasprec) sn += snprintf(spec + sn, sizeof spec - (size_t)sn, ".%ld", prec);
      spec[sn++] = *p; spec[sn] = 0;
      {
        double d = p5_fmt_dbl(P, v);
        if (isinf(d) || isnan(d)) /* perl prints Inf / -Inf / NaN, not printf's inf/nan */
          { const char *t = isnan(d) ? "NaN" : d < 0 ? "-Inf" : plus ? "+Inf" : "Inf"; p5_fmt_pad(&out, "", t, strlen(t), width, left, zero && !left); } /* the zeros go before the sign: 00-Inf */
        else p5_fmt_c(&out, spec, d);
      }
      break;
    }
    default: invalid: /* an unknown conversion is kept as written */
      missing = miss0;
      p5buf_add(&out, dir, (size_t)(p - dir) + 1);
      if (p5_warn_enabled(P)) {
        char dbuf[64];
        snprintf(dbuf, sizeof dbuf, "Invalid conversion in sprintf: \"%.*s\"", (int)((p - dir) + 1 < 50 ? (p - dir) + 1 : 50), dir);
        potion_send(P->lobby, PN_STR("warn"), potion_str(P, dbuf));
      }
      break;
    }
    p++;
  }
#undef P5_NEXTARG
#undef P5_STARARG
  r = potion_str2(P, out.p, out.len); free(out.p); free(fcopy);
  if (missing && packed && p5_warn_enabled(P)) /* the exact argument list (the parser packs it): one warning per missing one */
    while (missing-- > 0) potion_send(P->lobby, PN_STR("warn"), PN_STR("Missing argument in sprintf"));
  return r;
}

/* print LIST / say LIST to STDOUT: the receiver is the joined item, returns 1. Without a handle
 * (sel) the output goes to the handle of select(FH); print STDOUT / say STDOUT name it explicitly */
static void p5_out(Potion *P, const char *s, long n, int sel) {
  if (!(sel && p5_sel_out(P, s, n))) { PN o = potion_str2(P, s, n); p5_fputs(P, o, stdout); }
}
static PN p5_lwrite(Potion *P, PN self, int sel) {
  PN str = p5_tostr(P, self);
  if (PN_IS_STR(str)) p5_out(P, PN_STR_PTR(str), PN_STR_LEN(str), sel);
  return PN_TRUE;
}
static PN p5_print_out(Potion *P, PN self, int sel) {
  PN ors;
  p5_lwrite(P, self, sel);
  ors = potion_send(P->lobby, potion_str(P, "$\\")); /* $\ : the output record separator */
  if (PN_IS_STR(ors) && PN_STR_LEN(ors)) p5_out(P, PN_STR_PTR(ors), PN_STR_LEN(ors), sel);
  return PN_TRUE;
}
static PN p5_say_out(Potion *P, PN self, int sel) {
  p5_lwrite(P, self, sel);
  p5_out(P, "\n", 1, sel);
  return PN_TRUE;
}
static PN p5_lprint(Potion *P, PN cl, PN self) { return p5_print_out(P, self, 1); }
static PN p5_lsay(Potion *P, PN cl, PN self) { return p5_say_out(P, self, 1); }
static PN p5_oprint(Potion *P, PN cl, PN self) { return p5_print_out(P, self, 0); }
static PN p5_osay(Potion *P, PN cl, PN self) { return p5_say_out(P, self, 0); }

/* split PATTERN, STRING [, LIMIT] (the parser passes "\001" for the awk mode ' ') */
static PN p5_split(Potion *P, PN cl, PN self, PN pat, PN str, PN limit) {
  PN out = PN_TUP0(), all;
  const char *s;
  long len, pos = 0, i, lim = PN_IS_INT(limit) ? PN_INT(limit) : 0, nf = 0;
  int awk = PN_IS_STR(pat) && PN_STR_LEN(pat) == 1 && PN_STR_PTR(pat)[0] == '\001';
  str = p5_tostr(P, str);
  if (!PN_IS_STR(str)) return out;
  s = PN_STR_PTR(str);
  len = PN_STR_LEN(str);
  if (awk) { /* leading white space (also the Unicode one \s knows) is skipped */
    while (pos < len && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\n' || s[pos] == '\r' || s[pos] == '\f')) pos++;
    if (pos < len && (unsigned char)s[pos] >= 0x80) {
      PN rec = potion_send(str, potion_str(P, "match_at"), PN_STR("\\G\\s+"), PN_NUM(pos));
      if (PN_IS_TUPLE(rec) && PN_INT(PN_TUPLE_AT(rec, 0)) == pos) pos = PN_INT(PN_TUPLE_AT(rec, 1));
      s = PN_STR_PTR(str);
    }
    pat = PN_STR("\\s+");
  }
  if (len == 0) return out;
  if (PN_IS_STR(pat) && (PN_STR_LEN(pat) == 0 || (PN_STR_LEN(pat) == 9 && !memcmp(PN_STR_PTR(pat), "(?#empty)", 9)))) { /* split // (the parser's "(?#empty)"), split "": one field per character, without PCRE (it rejects perl's 5-7 byte extended UTF-8 of chr(N > 0x1FFFFF)) */
    while (pos < len) {
      long n = 1;
      if (lim > 0 && nf >= lim - 1) n = len - pos;
      else {
        unsigned char b = (unsigned char)PN_STR_PTR(str)[pos];
        long k, need = b < 0xC0 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : b < 0xF8 ? 4 : b < 0xFC ? 5 : b < 0xFE ? 6 : b == 0xFE ? 7 : 1;
        if (pos + need > len) need = 1;
        for (k = 1; k < need; k++) if ((((unsigned char)PN_STR_PTR(str)[pos + k]) & 0xC0) != 0x80) { need = 1; break; }
        n = need;
      }
      out = PN_PUSH(out, PN_STRN(PN_STR_PTR(str) + pos, n));
      nf++; pos += n;
    }
    return out;
  }
  if (PN_IS_STR(pat) && PN_STR_LEN(pat) == 1 && PN_STR_PTR(pat)[0] == '^') pat = PN_STR("(?m)^"); /* split /^/ is /^/m */
  if (pat == PN_TRUE) pat = PN_STR("1"); /* split 'abc' =~ /b/, ...: the match result is the pattern */
  /* at most LIMIT fields: LIMIT-1 separators */
  all = potion_regex_all(P, PN_NIL, str, pat, lim > 0 ? PN_NUM(lim) : PN_NUM(0));
  if (!PN_IS_TUPLE(all)) return all;
  for (i = 0; i < (long)PN_TUPLE_LEN(all); i++) {
    PN rec = PN_TUPLE_AT(all, i);
    long st = PN_INT(PN_TUPLE_AT(rec, 0)), en = PN_INT(PN_TUPLE_AT(rec, 1)), g;
    if (lim > 0 && nf >= lim - 1) break;
    if (st < pos) continue;
    if (en == st && (st == 0 || st >= len || st == pos)) continue; /* an empty match never splits at the ends */
    if (st == 0 && en > 0 && pos == 0) { /* a leading separator gives a leading empty field */ }
    out = PN_PUSH(out, PN_STRN(PN_STR_PTR(str) + pos, st - pos));
    nf++;
    for (g = 2; g < (long)PN_TUPLE_LEN(rec); g++) out = PN_PUSH(out, PN_TUPLE_AT(rec, g));
    pos = en;
  }
  out = PN_PUSH(out, PN_STRN(PN_STR_PTR(str) + pos, len - pos));
  if (lim == 0) { /* trailing empty fields are removed */
    long n = (long)PN_TUPLE_LEN(out);
    PN kept;
    while (n > 0) {
      PN last = PN_TUPLE_AT(out, n - 1);
      if (last != PN_NIL && !(PN_IS_STR(last) && PN_STR_LEN(last) == 0)) break;
      n--;
    }
    kept = potion_tuple_with_size(P, n);
    for (i = 0; i < n; i++) PN_TUPLE_AT(kept, i) = PN_TUPLE_AT(out, i);
    out = kept;
  }
  return out;
}

/* =~ on a number, undef or a reference: match/subst the string value */
/* SUBJECT.p5match(PATTERN): the scalar context of m// */
/* m?pat? (PMf_ONCE): matches once until reset; the parser marks the pattern
 * with a "\001<id>;" prefix, unique per textual occurrence (perl's once state
 * is per op, not per pattern text). The fired states live in a GC-rooted
 * table keyed by the full marked text. */
static PN p5_fired;
/* strip the marker; *id_end (when non-nil) is set to the marked text up to and
 * including the ';' (the per-op key), and *pat_start to the pattern proper */
static PN p5_once_strip(Potion *P, PN pattern, char **pat_start) {
  if (PN_IS_STR(pattern) && PN_STR_LEN(pattern) > 1 && PN_STR_PTR(pattern)[0] == '\001') {
    const char *s = PN_STR_PTR(pattern);
    long i, n = PN_STR_LEN(pattern);
    for (i = 1; i < n && s[i] != ';'; i++)
      ;
    if (i < n && i > 1) {
      *pat_start = (char *)s + i + 1;
      return pattern;
    }
  }
  *pat_start = PN_IS_STR(pattern) ? PN_STR_PTR(pattern) : NULL;
  return pattern;
}
static int p5_once_marked(PN pattern) {
  return PN_IS_STR(pattern) && PN_STR_LEN(pattern) > 1 && PN_STR_PTR(pattern)[0] == '\001';
}
/* 1 = the match may proceed (the op is not fired yet); *real is the pattern
 * without the marker */
static int p5_once_gate(Potion *P, PN pattern, PN *real) {
  char *pat;
  p5_once_strip(P, pattern, &pat);
  *real = pat ? PN_STRN(pat, PN_STR_PTR(pattern) + PN_STR_LEN(pattern) - pat) : pattern;
  if (!p5_once_marked(pattern)) return 1;
  if (!PN_IS_PTR(p5_fired)) { p5_fired = potion_table_empty(P); potion_gc_root(P, &p5_fired); }
  return !PN_TEST(potion_table_at(P, PN_NIL, p5_fired, pattern));
}
/* record a successful m?pat? match so the op does not match again */
static void p5_once_mark(Potion *P, PN pattern) {
  if (p5_once_marked(pattern)) potion_table_put(P, PN_NIL, p5_fired, pattern, PN_TRUE);
}
/* reset / reset EXPR: clear the m?pat? one-time match states (all, or those whose
 * pattern begins with the argument) */
static PN p5_reset(Potion *P, PN cl, PN self, PN arg) {
  if (!PN_IS_PTR(p5_fired)) return PN_NIL;
  if (arg == PN_NIL) {
    p5_fired = potion_table_empty(P);
  } else {
    PN s = p5_tostr(P, arg), ks = potion_send(p5_fired, potion_str(P, "keys")), kv;
    PN_SIZE i, n = PN_IS_TUPLE(ks) ? PN_TUPLE_LEN(ks) : 0;
    for (i = 0; i < n; i++) {
      const char *pp;
      kv = PN_TUPLE_AT(ks, i);
      p5_once_strip(P, kv, (char **)&pp);
      if (pp && PN_STR_LEN(s) <= (long)strlen(pp) && !memcmp(pp, PN_STR_PTR(s), PN_STR_LEN(s)))
        potion_table_put(P, PN_NIL, p5_fired, kv, PN_NIL);
    }
  }
  return PN_NIL;
}
/* the empty pattern // is the last pattern that matched (perl): the parser marks a literal // as (?#empty)
   (p5_regexp). An interpolated empty string is not: perl scopes the last match dynamically (a sub's matches
   end with it), here it is global, so test.pl's like($x, '') would see a match made inside is() */
static PN p5_rx_empty(PN pattern) {
  PN last;
  size_t n;
  if (!PN_IS_STR(pattern) || (n = PN_STR_LEN(pattern)) < 9 || memcmp(PN_STR_PTR(pattern) + n - 9, "(?#empty)", 9)) return pattern;
  last = potion_regex_last();
  return PN_IS_STR(last) ? last : pattern;
}
static PN p5_match_m(Potion *P, PN cl, PN self, PN pattern) {
  PN real, r;
  if (!p5_once_gate(P, pattern, &real)) return PN_FALSE;
  real = p5_rx_empty(real);
  r = potion_regex_match(P, cl, p5_tostr(P, self), real);
  if (PN_TEST(r)) p5_once_mark(P, pattern);
  return r;
}
/* SUBJECT.p5matchl(PATTERN): m// in list context: the groups, (1) without groups, () on failure */
static PN p5_matchl(Potion *P, PN cl, PN self, PN pattern) {
  PN real, subject, rec, out = PN_TUP0();
  PN_SIZE i;
  if (!p5_once_gate(P, pattern, &real)) return out;
  real = p5_rx_empty(real);
  subject = p5_tostr(P, self);
  rec = potion_send(subject, potion_str(P, "match_at"), real, PN_NUM(0));
  if (!PN_IS_TUPLE(rec)) return out;
  if (PN_TUPLE_LEN(rec) <= 2) { p5_once_mark(P, pattern); return PN_PUSH(out, PN_NUM(1)); }
  for (i = 2; i < PN_TUPLE_LEN(rec); i++) out = PN_PUSH(out, PN_TUPLE_AT(rec, i));
  p5_once_mark(P, pattern);
  return out;
}
static PN p5_any_match(Potion *P, PN cl, PN self, PN pattern) {
  PN str = p5_tostr(P, self);
  return potion_regex_match(P, cl, str, pattern);
}

/* chomp: the string without one trailing newline; undef and non-strings are unchanged */
static PN p5_chomp(Potion *P, PN cl, PN self) {
  PN rs = potion_send(P->lobby, PN_STR("$/"));
  long n = PN_STR_LEN(self), rl = 0, k;
  /* no raw PN_STR_PTR across an allocation (the defines and PN_STRN below): the collector moves strings */
  if (PN_IS_STR(rs)) rl = PN_STR_LEN(rs);
  else if (rs != PN_NIL) { potion_define_global(P, PN_STR("$^CHOMPED"), PN_ZERO); return self; } /* $/ = \N: record reads, nothing to chomp */
  if (rs == PN_NIL) { potion_define_global(P, PN_STR("$^CHOMPED"), PN_ZERO); return self; } /* undef $/: nothing is removed */
  if (rl == 0) { /* paragraph mode: all trailing newlines */
    k = n;
    while (k > 0 && PN_STR_PTR(self)[k - 1] == '\n') k--;
  } else if (n >= rl && !memcmp(PN_STR_PTR(self) + n - rl, PN_STR_PTR(rs), rl) &&
             (n == rl || ((unsigned char)PN_STR_PTR(self)[n - rl] & 0xC0) != 0x80)) k = n - rl; /* at a character start */
  else k = n;
  if (k == n) { potion_define_global(P, PN_STR("$^CHOMPED"), PN_ZERO); return self; }
  { long rc = p5_u8_chars(PN_STR_PTR(self) + k, n - k); /* the number of characters removed */
    potion_define_global(P, PN_STR("$^CHOMPED"), PN_NUM(rc)); }
  return PN_STRN(PN_STR_PTR(self), k);
}
/* substr($s, OFF, LEN) = R: the string with that part replaced (LEN nil: to the end); outside of the string it dies */
static PN p5_substrset(Potion *P, PN cl, PN self, PN off, PN len, PN repl) {
  long nb, n, o, l;
  PN r, out;
  char *buf;
  if (!PN_IS_STR(self)) self = self == PN_NIL ? PN_STR0 : p5_tostr(P, self); /* substr($undef, 0, 1) = "X", a number */
  nb = PN_STR_LEN(self); n = p5_u8_chars(PN_STR_PTR(self), nb);
  if (!p5_substr_range(n, off, len, &o, &l))
    return potion_send(P->lobby, PN_STR("die"), PN_STR("substr outside of string"));
  r = p5_tostr(P, repl);
  { long bo = p5_u8_bytes(PN_STR_PTR(self), nb, o), be = p5_u8_bytes(PN_STR_PTR(self), nb, o + l); /* character offsets to bytes */
    o = bo; l = be - bo; n = nb; }
  buf = (char *)malloc(n - l + PN_STR_LEN(r) + 1);
  if (!buf) potion_allocation_error();
  memcpy(buf, PN_STR_PTR(self), o);
  memcpy(buf + o, PN_STR_PTR(r), PN_STR_LEN(r));
  memcpy(buf + o + PN_STR_LEN(r), PN_STR_PTR(self) + o + l, n - o - l);
  out = PN_STRN(buf, n - l + PN_STR_LEN(r));
  free(buf);
  return out;
}
/* utf8:: functions. p2 strings are character strings (UTF-8 inside) without perl's utf8 flag: an octet string is
   the string of the characters U+0000..U+00FF, one per octet. */
static long p5_u8dec(const unsigned char *s, long n, long *cp) { /* one valid UTF-8 sequence: its length, else 0 */
  long len, i; unsigned long c = s[0];
  if (c < 0x80) { *cp = c; return 1; }
  if ((c & 0xE0) == 0xC0) { len = 2; c &= 0x1F; } else if ((c & 0xF0) == 0xE0) { len = 3; c &= 0x0F; }
  else if ((c & 0xF8) == 0xF0) { len = 4; c &= 0x07; } else return 0;
  if (len > n) return 0;
  for (i = 1; i < len; i++) { if ((s[i] & 0xC0) != 0x80) return 0; c = (c << 6) | (s[i] & 0x3F); }
  if ((len == 2 && c < 0x80) || (len == 3 && c < 0x800) || (len == 4 && (c < 0x10000 || c > 0x10FFFF))) return 0;
  *cp = (long)c; return len;
}
/* utf8::encode($s): the octets of the UTF-8 encoding, each a character */
static PN p5_utf8_encode(Potion *P, PN cl, PN self, PN x) {
  PN s = p5_tostr(P, x), out;
  long n = PN_STR_LEN(s), i, o = 0;
  unsigned char *buf = malloc(2 * n + 1);
  const unsigned char *p = (const unsigned char *)PN_STR_PTR(s);
  for (i = 0; i < n; i++)
    if (p[i] < 0x80) buf[o++] = p[i]; else { buf[o++] = 0xC0 | (p[i] >> 6); buf[o++] = 0x80 | (p[i] & 0x3F); }
  out = PN_STRN((char *)buf, o);
  free(buf);
  return out;
}
/* utf8::decode($s): the octets (characters < 256) read as UTF-8; $^UTF8OK is false and the string unchanged when they
   are not valid UTF-8 or a character is wider */
static PN p5_utf8_decode(Potion *P, PN cl, PN self, PN x) {
  PN s = p5_tostr(P, x), out;
  long n = PN_STR_LEN(s), i = 0, o = 0, cp, l, ok = 1;
  unsigned char *oct = malloc(n + 1);
  const unsigned char *p = (const unsigned char *)PN_STR_PTR(s);
  while (i < n) {
    if (!(l = p5_u8dec(p + i, n - i, &cp)) || cp > 0xFF) { ok = 0; break; }
    oct[o++] = (unsigned char)cp; i += l;
  }
  for (i = 0; ok && i < o; i += l) if (!(l = p5_u8dec(oct + i, o - i, &cp))) ok = 0;
  out = ok ? PN_STRN((char *)oct, o) : s;
  free(oct);
  potion_define_global(P, PN_STR("$^UTF8OK"), ok ? PN_NUM(1) : PN_STR0);
  return out;
}
/* utf8::upgrade($s): the number of octets of the UTF-8 encoding (no flag to set) */
static PN p5_utf8_upgrade(Potion *P, PN cl, PN self, PN x) {
  PN s = p5_tostr(P, x);
  return PN_NUM(PN_STR_LEN(s));
}
/* utf8::downgrade($s [, FAIL_OK]): true when every character fits an octet, else dies "Wide character" (false with FAIL_OK) */
static PN p5_utf8_downgrade(Potion *P, PN cl, PN self, PN x, PN failok) {
  PN s = p5_tostr(P, x);
  long n = PN_STR_LEN(s), i = 0, cp, l;
  const unsigned char *p = (const unsigned char *)PN_STR_PTR(s);
  while (i < n) {
    if (!(l = p5_u8dec(p + i, n - i, &cp))) { l = 1; cp = p[i]; }
    if (cp > 0xFF) {
      if (failok != PN_NIL && failok != PN_P5NOARG && PN_TEST(failok)) return PN_STR0;
      return potion_send(P->lobby, PN_STR("die"), PN_STR("Wide character in subroutine entry"));
    }
    i += l;
  }
  return PN_NUM(1);
}
/* utf8::is_utf8($s): p2 has no flag; true when the string has a character beyond U+00FF (one perl could not keep as octets) */
static PN p5_utf8_is(Potion *P, PN cl, PN self, PN x) {
  PN s = p5_tostr(P, x);
  long n = PN_STR_LEN(s), i = 0, cp, l;
  const unsigned char *p = (const unsigned char *)PN_STR_PTR(s);
  while (i < n) {
    if (!(l = p5_u8dec(p + i, n - i, &cp))) { l = 1; cp = p[i]; }
    if (cp > 0xFF) return PN_NUM(1);
    i += l;
  }
  return PN_STR0;
}
/* utf8::valid($s), utf8::native_to_unicode($n), utf8::unicode_to_native($n): strings are always valid, ASCII platform */
static PN p5_utf8_valid(Potion *P, PN cl, PN self, PN x) { return PN_NUM(1); }
static PN p5_utf8_ident(Potion *P, PN cl, PN self, PN x) { return x; }
/* chop: the string without its last character (UTF-8 aware) */
static PN p5_chop(Potion *P, PN cl, PN self) {
  long n = PN_STR_LEN(self);
  PN removed, rest;
  if (n <= 0) { potion_define_global(P, PN_STR("$^CHOPPED"), PN_STR0); return self; }
  n--;
  while (n > 0 && (((unsigned char)PN_STR_PTR(self)[n]) & 0xC0) == 0x80) n--;
  removed = PN_STRN(PN_STR_PTR(self) + n, PN_STR_LEN(self) - n); /* the value of chop */
  potion_define_global(P, PN_STR("$^CHOPPED"), removed);
  rest = PN_STRN(PN_STR_PTR(self), n);
  return rest;
}
/* chomp(@a): every string element chomped */
static PN p5_chomp_list(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0();
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) {
    PN e = PN_TUPLE_AT(self, i);
    out = PN_PUSH(out, PN_IS_STR(e) ? p5_chomp(P, cl, e) : e);
  }
  return out;
}
/* chop(@a): every string element chopped */
static PN p5_chop_list(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0();
  PN_SIZE i;
  for (i = 0; i < PN_TUPLE_LEN(self); i++) {
    PN e = PN_TUPLE_AT(self, i);
    out = PN_PUSH(out, PN_IS_STR(e) ? p5_chop(P, cl, e) : e);
  }
  return out;
}
static PN p5_chomp_id(Potion *P, PN cl, PN self) { return self; }


/* ---- m//g: scalar context walks the matches, the position is kept per variable name ---- */
static PN p5_pos_tab;
static PN p5_postab(Potion *P) {
  if (!p5_pos_tab) { p5_pos_tab = potion_table_empty(P); potion_gc_root(P, &p5_pos_tab); }
  return p5_pos_tab;
}
/* the byte offset after the last /g match of the variable KEY (a string "$s") on SUBJECT, -1 if none.
 * The entry is (subject, byte offset, empty-match flag, character offset) */
static long p5_pos_of(Potion *P, PN key, PN subject) {
  PN e = potion_table_at(P, PN_NIL, p5_postab(P), key);
  if (!PN_IS_TUPLE(e) || !PN_IS_STR(PN_TUPLE_AT(e, 0))) return -1;
  if (PN_TUPLE_AT(e, 0) != subject && /* the same string object: no compare (an m//g loop over a long string) */
      (PN_STR_LEN(PN_TUPLE_AT(e, 0)) != PN_STR_LEN(subject) ||
       memcmp(PN_STR_PTR(PN_TUPLE_AT(e, 0)), PN_STR_PTR(subject), PN_STR_LEN(subject)))) return -1; /* assigned a new value */
  return PN_INT(PN_TUPLE_AT(e, 1));
}
/* the pos key "&" ($$r, $h->{k}): the entry of the same string, set through the variable itself or another reference to it */
static PN p5_pos_rkey(Potion *P, PN key, PN subject) {
  PN ks, e;
  PN_SIZE i;
  if (!PN_IS_STR(key) || !PN_STR_LEN(key)) return key;
  if (PN_STR_LEN(key) != 1 || PN_STR_PTR(key)[0] != '&') { /* a variable without an entry: set through a reference? */
    if (p5_pos_of(P, key, subject) >= 0) return key;
    e = potion_table_at(P, PN_NIL, p5_postab(P), PN_STR("&"));
    return PN_IS_TUPLE(e) && PN_TUPLE_LEN(e) && PN_TUPLE_AT(e, 0) == subject ? PN_STR("&") : key;
  }
  e = potion_table_at(P, PN_NIL, p5_postab(P), key);
  if (PN_IS_TUPLE(e) && PN_TUPLE_AT(e, 0) == subject) return key;
  ks = potion_send(p5_postab(P), PN_STR("keys"));
  for (i = 0; PN_IS_TUPLE(ks) && i < PN_TUPLE_LEN(ks); i++) {
    e = potion_table_at(P, PN_NIL, p5_postab(P), PN_TUPLE_AT(ks, i));
    if (PN_IS_TUPLE(e) && PN_TUPLE_LEN(e) && PN_TUPLE_AT(e, 0) == subject) return PN_TUPLE_AT(ks, i);
  }
  return key;
}
static long p5_charcount(const char *s, long from, long to) {
  long n = 0;
  for (; from < to; from++) if ((((unsigned char)s[from]) & 0xC0) != 0x80) n++;
  return n;
}
static PN p5_posrec(Potion *P, PN subject, long off, int empty, long chars) {
  return PN_PUSH(PN_PUSH(PN_PUSH(PN_PUSH(PN_TUP0(), subject), PN_NUM(off)), empty ? PN_TRUE : PN_FALSE), PN_NUM(chars));
}
/* SUBJECT.p5matchg(PATTERN, KEY): the next match after pos(KEY): true and the new pos, else false and pos reset */
static PN p5_matchg(Potion *P, PN cl, PN self, PN pattern, PN key, PN keep) {
  PN subject = p5_tostr(P, self), rec, e;
  pattern = p5_rx_empty(pattern);
  key = p5_pos_rkey(P, key, subject);
  long off = p5_pos_of(P, key, subject), start, end, chars = 0;
  int again = 0;
  PN tab = p5_postab(P);
  if (off < 0) off = 0;
  else {
    PN old = potion_table_at(P, PN_NIL, tab, key);
    again = PN_TUPLE_LEN(old) > 2 && PN_TUPLE_AT(old, 2) == PN_TRUE; /* the last match was empty */
    chars = PN_TUPLE_LEN(old) > 3 ? PN_INT(PN_TUPLE_AT(old, 3)) : p5_charcount(PN_STR_PTR(subject), 0, off);
  }
  /* after an empty match the next one may start there, but not be empty there */
  rec = potion_send(subject, potion_str(P, again ? "match_at_ne" : "match_at"), pattern, PN_NUM(off));
  if (!PN_IS_TUPLE(rec)) {
    if (keep != PN_TRUE) potion_table_put(P, PN_NIL, tab, key, PN_NIL); /* m//gc keeps pos */
    return PN_FALSE;
  }
  start = PN_INT(PN_TUPLE_AT(rec, 0)); end = PN_INT(PN_TUPLE_AT(rec, 1));
  chars = end >= off ? chars + p5_charcount(PN_STR_PTR(subject), off, end) : p5_charcount(PN_STR_PTR(subject), 0, end);
  e = p5_posrec(P, subject, end, end == start, chars);
  potion_table_put(P, PN_NIL, tab, key, e);
  return PN_TRUE;
}
/* SUBJECT.p5matchpos(PATTERN, KEY): a match without /g of a pattern with \G: it starts at pos(KEY), which stays */
static PN p5_matchpos(Potion *P, PN cl, PN self, PN pattern, PN key) {
  PN subject = p5_tostr(P, self), rec;
  key = p5_pos_rkey(P, key, subject);
  long off = PN_IS_STR(key) && PN_STR_LEN(key) ? p5_pos_of(P, key, subject) : -1; /* "": no variable */
  pattern = p5_rx_empty(pattern);
  if (PN_IS_STR(pattern)) { /* \G is pos: a lookbehind of that many characters from the start (also after other items,
                               /^..\G/, /.\G./), the match starts at 0 */
    const char *p = PN_STR_PTR(pattern);
    size_t n = PN_STR_LEN(pattern), i, k = 0;
    char *buf = malloc(n * 24 + 64), rep[48]; /* a \\G (2 bytes) becomes at most 40 */
    long chars = off > 0 ? p5_charcount(PN_STR_PTR(subject), 0, off) : 0;
    int rl = chars > 0 ? snprintf(rep, sizeof rep, "(?<=\\A(?s:.{%ld}))", chars) : snprintf(rep, sizeof rep, "\\A");
    if (!buf) potion_allocation_error();
    for (i = 0; i < n; i++) {
      if (p[i] == '\\' && i + 1 < n) {
        if (p[i + 1] == 'G') { memcpy(buf + k, rep, rl); k += rl; i++; continue; }
        buf[k++] = p[i++];
      }
      buf[k++] = p[i];
    }
    { PN np = potion_str2(P, buf, k); free(buf);
      rec = potion_send(subject, potion_str(P, "match_at"), np, PN_NUM(0));
      return PN_IS_TUPLE(rec) ? PN_TRUE : PN_FALSE; }
  }
  rec = potion_send(subject, potion_str(P, "match_at"), pattern, PN_NUM(off > 0 ? off : 0));
  return PN_IS_TUPLE(rec) ? PN_TRUE : PN_FALSE;
}
/* pos($s): the character position after the last /g match, undef if none (KEY is "$s") */
static PN p5_subst_subj = PN_NIL; /* while the replacement of an s///e runs: the subject and the match start (pos) */
static long p5_subst_at = -1;
static PN p5_pos(Potion *P, PN cl, PN self, PN key, PN subject) {
  PN s = p5_tostr(P, subject), e;
  long off;
  if (p5_subst_subj != PN_NIL && PN_IS_STR(s) && (s == p5_subst_subj || (PN_STR_LEN(s) == PN_STR_LEN(p5_subst_subj) &&
      !memcmp(PN_STR_PTR(s), PN_STR_PTR(p5_subst_subj), PN_STR_LEN(s)))))
    return PN_NUM(p5_charcount(PN_STR_PTR(s), 0, p5_subst_at));
  key = p5_pos_rkey(P, key, s);
  off = p5_pos_of(P, key, s);
  if (off < 0) return PN_NIL;
  e = potion_table_at(P, PN_NIL, p5_postab(P), key);
  if (PN_TUPLE_LEN(e) > 3) return PN_TUPLE_AT(e, 3);
  return PN_NUM(p5_charcount(PN_STR_PTR(s), 0, off));
}
/* pos($s) = N: the next //g match starts after character N (negative: from the end; clamped), undef resets it */
static PN p5_posset(Potion *P, PN cl, PN self, PN key, PN subject, PN val) {
  PN s = p5_tostr(P, subject), tab = p5_postab(P);
  long n, chars = 0, i, off = 0, at;
  key = p5_pos_rkey(P, key, s);
  if (val == PN_NIL) { potion_table_put(P, PN_NIL, tab, key, PN_NIL); return PN_NIL; }
  n = PN_IS_INT(val) ? PN_INT(val) : PN_IS_DBL(val) ? (long)PN_DBL(val) : 0;
  for (i = 0; i < (long)PN_STR_LEN(s); i++) if ((((unsigned char)PN_STR_PTR(s)[i]) & 0xC0) != 0x80) chars++;
  if (n < 0) n += chars;
  if (n < 0) n = 0;
  if (n > chars) n = chars;
  at = n;
  for (i = 0; i < (long)PN_STR_LEN(s) && n > 0; i++)
    if (i + 1 >= (long)PN_STR_LEN(s) || (((unsigned char)PN_STR_PTR(s)[i + 1]) & 0xC0) != 0x80) { n--; off = i + 1; }
  potion_table_put(P, PN_NIL, tab, key, p5_posrec(P, s, off, 0, at));
  return PN_NUM(off == 0 ? 0 : PN_INT(val) < 0 ? chars + PN_INT(val) : PN_INT(val) > chars ? chars : PN_INT(val));
}
/* SUBJECT.p5matchall(PATTERN): m//g in list context: the groups of every match, or the matches
 * when the pattern has no groups */
static PN p5_matchall(Potion *P, PN cl, PN self, PN pattern, PN key, PN keep) {
  PN subject = p5_tostr(P, self), all, out = PN_TUP0();
  int haskey = PN_IS_STR(key) && PN_STR_LEN(key);
  key = p5_pos_rkey(P, key, subject);
  long off = haskey ? p5_pos_of(P, key, subject) : -1;   /* the matches start at pos() of a variable (\G is there), which they reset (/gc: set to the end of the last match) */
  PN_SIZE i, j;
  if (off >= 0 && keep != PN_TRUE) potion_table_put(P, PN_NIL, p5_postab(P), key, PN_NIL);
  pattern = p5_rx_empty(pattern);
  if (off > 0) { /* from pos(): match_at walks the matches (potion_regex_all starts at 0) */
    long o = off, len = PN_STR_LEN(subject);
    int ne = 0; /* after an empty match the next may not be empty at the same place */
    all = PN_TUP0();
    while (o <= len) {
      PN rec = potion_send(subject, potion_str(P, ne ? "match_at_ne" : "match_at"), pattern, PN_NUM(o));
      long st, en;
      if (!PN_IS_TUPLE(rec)) break;
      all = PN_PUSH(all, rec);
      st = PN_INT(PN_TUPLE_AT(rec, 0)); en = PN_INT(PN_TUPLE_AT(rec, 1));
      o = en; ne = en == st;
      if (ne && o >= len) break;
    }
  } else all = potion_regex_all(P, PN_NIL, subject, pattern, PN_NUM(0));
  if (!PN_IS_TUPLE(all)) return out;
  if (off <= 0 && PN_TUPLE_LEN(all) > 0) /* $&, $`, $1.. are the ones of the last match (match_at publishes them) */
  { PN lr = PN_TUPLE_AT(all, PN_TUPLE_LEN(all) - 1); /* a non-empty one: not the empty match that may be at its start */
    potion_send(subject, potion_str(P, PN_TUPLE_AT(lr, 1) != PN_TUPLE_AT(lr, 0) ? "match_at_ne" : "match_at"), pattern, PN_TUPLE_AT(lr, 0)); }
  if (keep == PN_TRUE && haskey && PN_TUPLE_LEN(all) > 0) { /* //gc in list context: pos is the end of the last match */
    long en = PN_INT(PN_TUPLE_AT(PN_TUPLE_AT(all, PN_TUPLE_LEN(all) - 1), 1));
    potion_table_put(P, PN_NIL, p5_postab(P), key, p5_posrec(P, subject, en, 0, p5_charcount(PN_STR_PTR(subject), 0, en)));
  }
  for (i = 0; i < PN_TUPLE_LEN(all); i++) {
    PN rec = PN_TUPLE_AT(all, i);
    if (PN_TUPLE_LEN(rec) <= 2) {
      long st = PN_INT(PN_TUPLE_AT(rec, 0)), en = PN_INT(PN_TUPLE_AT(rec, 1));
      out = PN_PUSH(out, potion_str2(P, PN_STR_PTR(subject) + st, en - st));
    } else {
      for (j = 2; j < PN_TUPLE_LEN(rec); j++) out = PN_PUSH(out, PN_TUPLE_AT(rec, j));
    }
  }
  return out;
}

/* ---- s/// and tr/// ---- */
/* STR.p5subst(PATTERN, REPLACEMENT, GLOBAL): the new string; p5subcount is the number of substitutions */
static PN p5_subst_m(Potion *P, PN cl, PN self, PN pattern, PN repl, PN global) {
  PN str = p5_tostr(P, self);
  PN r = potion_send(str, potion_str(P, "subst"), p5_rx_empty(pattern), repl, global);
  return self == PN_NIL && potion_regex_nsubst == 0 ? PN_NIL : r; /* undef stays undef when nothing matched */
}
/* STR.p5substf(PATTERN, CLOSURE, GLOBAL): s/// whose replacement is computed for every match by
 * CLOSURE (it sees $1, $& of that match); p5subcount is the number of substitutions */
static PN p5_substf(Potion *P, PN cl, PN self, PN pattern, PN closure, PN global, PN key) {
  PN subject = p5_tostr(P, self), out = PN_NIL;
  long len = PN_STR_LEN(subject), pos = 0, last = 0, count = 0;
  if (PN_IS_STR(key) && PN_STR_LEN(key)) { /* s/\G../: from pos(), where PCRE's \G (the start offset) is */
    key = p5_pos_rkey(P, key, subject);
    long off = p5_pos_of(P, key, subject);
    if (off > 0) pos = off;
  }
  char *src = malloc(len + 1), *buf = NULL;
  size_t blen = 0, bcap = 0;
  PN result;
  if (!src) potion_allocation_error();
  memcpy(src, PN_STR_PTR(subject), len);
  pattern = p5_rx_empty(pattern);
#define P5_APPEND(p, n) do { size_t nn_ = (n); if (blen + nn_ + 1 > bcap) { bcap = (blen + nn_ + 1) * 2; buf = realloc(buf, bcap); if (!buf) potion_allocation_error(); } memcpy(buf + blen, (p), nn_); blen += nn_; } while (0)
  int ne = 0; /* after an empty match: first a non-empty match at the same place (perl, PCRE2_NOTEMPTY_ATSTART) */
  while (pos <= len) {
    PN rec = potion_send(subject, potion_str(P, ne ? "match_at_ne" : "match_at"), pattern, PN_NUM(pos)), r;
    long start, end;
    if (!PN_IS_TUPLE(rec)) {
      if (!ne) break;
      ne = 0; pos++; /* no non-empty match there: on one character further */
      while (pos < len && (src[pos] & 0xC0) == 0x80) pos++;
      continue;
    }
    start = PN_INT(PN_TUPLE_AT(rec, 0)); end = PN_INT(PN_TUPLE_AT(rec, 1));
    { PN osubj = p5_subst_subj; long oat = p5_subst_at;
      static int rooted;
      if (!rooted) { potion_gc_root(P, &p5_subst_subj); rooted = 1; }
      p5_subst_subj = subject; p5_subst_at = start;
      r = p5_tostr(P, PN_CLOSURE_CALL2(P, closure, P->lobby, PN_NIL));
      p5_subst_subj = osubj; p5_subst_at = oat; }
    P5_APPEND(src + last, start - last);
    P5_APPEND(PN_STR_PTR(r), PN_STR_LEN(r));
    last = end; count++;
    if (!PN_TEST(global)) break;
    ne = end == start;
    pos = end;
  }
  P5_APPEND(src + last, len - last);
#undef P5_APPEND
  potion_regex_nsubst = count;
  result = count ? PN_STRN(buf ? buf : "", blen) : subject;
  if (count && PN_IS_STR(key) && PN_STR_LEN(key)) potion_table_put(P, PN_NIL, p5_postab(P), key, PN_NIL); /* the changed string has no pos */
  (void)out;
  free(src); free(buf);
  return result;
}
static PN p5_subcount(Potion *P, PN cl, PN self) { return PN_NUM(potion_regex_nsubst); }

static long p5_trcount_v;
/* the character after a backslash at S[*I]: \n \t \r \f \e \a, octal \0 .. \377, \xHH and \x{H..}; any other char stands for itself. Advances *I */
static unsigned p5_tr_esc(const char *s, long len, long *ip) {
  long i = *ip;
  unsigned char e = (unsigned char)s[i];
  unsigned c;
  if (e >= '0' && e <= '7') {
    int k = 0;
    c = 0;
    while (k < 3 && i < len && s[i] >= '0' && s[i] <= '7') { c = c * 8 + (unsigned)(s[i] - '0'); i++; k++; }
  } else if (e == 'x') {
    c = 0; i++;
    if (i < len && s[i] == '{') {
      i++;
      while (i < len && s[i] != '}') { c = c * 16 + (unsigned)(isdigit((unsigned char)s[i]) ? s[i] - '0' : (tolower((unsigned char)s[i]) - 'a' + 10)); i++; }
      if (i < len) i++;
    } else {
      int k = 0;
      while (k < 2 && i < len && isxdigit((unsigned char)s[i])) { c = c * 16 + (unsigned)(isdigit((unsigned char)s[i]) ? s[i] - '0' : (tolower((unsigned char)s[i]) - 'a' + 10)); i++; k++; }
    }
  } else {
    c = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'f' ? '\f' : e == 'e' ? 27 : e == 'a' ? 7 : e;
    i++;
  }
  *ip = i;
  return c;
}
/* the code points of the tr list S: ranges a-z, escapes \n \t \r \\ \- and \x for x */
static long p5_tr_expand(const char *s, long len, unsigned *out, long max) {
  long i = 0, n = 0;
  unsigned prev = 0;
  int have_prev = 0;
  while (i < len && n < max) {
    unsigned c;
    int l = 1;
    unsigned char b = (unsigned char)s[i];
    if (b == '\\' && i + 1 < len) {
      long q = i + 1;
      c = p5_tr_esc(s, len, &q);
      i = q; l = 0;
    } else if (b >= 0xF0 && i + 3 < len) { c = ((b & 7) << 18) | ((s[i+1] & 63) << 12) | ((s[i+2] & 63) << 6) | (s[i+3] & 63); i += 4; l = 0; }
    else if (b >= 0xE0 && i + 2 < len) { c = ((b & 15) << 12) | ((s[i+1] & 63) << 6) | (s[i+2] & 63); i += 3; l = 0; }
    else if (b >= 0xC0 && i + 1 < len) { c = ((b & 31) << 6) | (s[i+1] & 63); i += 2; l = 0; }
    else { c = b; i++; }
    (void)l;
    if (c == '-' && b == '-' && have_prev && i < len) { /* a range prev-NEXT */
      unsigned hi, k;
      unsigned char e = (unsigned char)s[i];
      if (e == '\\' && i + 1 < len) { long q = i + 1; hi = p5_tr_esc(s, len, &q); i = q; }
      else if (e >= 0xF0 && i + 3 < len) { hi = ((e & 7) << 18) | ((s[i+1] & 63) << 12) | ((s[i+2] & 63) << 6) | (s[i+3] & 63); i += 4; }
      else if (e >= 0xE0 && i + 2 < len) { hi = ((e & 15) << 12) | ((s[i+1] & 63) << 6) | (s[i+2] & 63); i += 3; }
      else if (e >= 0xC0 && i + 1 < len) { hi = ((e & 31) << 6) | (s[i+1] & 63); i += 2; }
      else { hi = e; i++; }
      for (k = prev + 1; k <= hi && n < max; k++) out[n++] = k;
      have_prev = 0;
      continue;
    }
    out[n++] = c;
    prev = c; have_prev = 1;
  }
  return n;
}
static long p5_utf8_put(unsigned c, char *o) {
  if (c < 0x80) { o[0] = (char)c; return 1; }
  if (c < 0x800) { o[0] = (char)(0xC0 | (c >> 6)); o[1] = (char)(0x80 | (c & 63)); return 2; }
  if (c < 0x10000) { o[0] = (char)(0xE0 | (c >> 12)); o[1] = (char)(0x80 | ((c >> 6) & 63)); o[2] = (char)(0x80 | (c & 63)); return 3; }
  o[0] = (char)(0xF0 | (c >> 18)); o[1] = (char)(0x80 | ((c >> 12) & 63)); o[2] = (char)(0x80 | ((c >> 6) & 63)); o[3] = (char)(0x80 | (c & 63));
  return 4;
}
/* STR.p5tr(FROM, TO, FLAGS): flags c (complement FROM), d (delete), s (squeeze), r is the caller's */
static PN p5_tr_m(Potion *P, PN cl, PN self, PN from, PN to, PN flags) {
  PN str = p5_tostr(P, self);
  long len = PN_STR_LEN(str), flen = PN_STR_LEN(from), tlen = PN_STR_LEN(to), nf, nt, i, o = 0;
  unsigned *F = malloc(sizeof(unsigned) * 70000), *T = malloc(sizeof(unsigned) * 70000); /* a range a-z expands */
  char *src = malloc(len + 1), *out = malloc(len * 4 + 1);
  int c = 0, d = 0, sq = 0, lastmapped = 0;
  unsigned lastc = 0;
  const char *fl = PN_STR_PTR(flags);
  long k, fln = PN_STR_LEN(flags);
  PN result;
  if (!F || !T || !src || !out) potion_allocation_error();
  memcpy(src, PN_STR_PTR(str), len);
  nf = p5_tr_expand(PN_STR_PTR(from), flen, F, 70000);
  nt = p5_tr_expand(PN_STR_PTR(to), tlen, T, 70000);
  for (k = 0; k < fln; k++) { if (fl[k] == 'c') c = 1; else if (fl[k] == 'd') d = 1; else if (fl[k] == 's') sq = 1; }
  p5_trcount_v = 0;
  for (i = 0; i < len;) {
    unsigned ch;
    unsigned char b = (unsigned char)src[i];
    int w = 1;
    long idx = -1, j;
    if (b >= 0xF0 && i + 3 < len) { ch = ((b & 7) << 18) | ((src[i+1] & 63) << 12) | ((src[i+2] & 63) << 6) | (src[i+3] & 63); w = 4; }
    else if (b >= 0xE0 && i + 2 < len) { ch = ((b & 15) << 12) | ((src[i+1] & 63) << 6) | (src[i+2] & 63); w = 3; }
    else if (b >= 0xC0 && i + 1 < len) { ch = ((b & 31) << 6) | (src[i+1] & 63); w = 2; }
    else ch = b;
    for (j = 0; j < nf; j++) if (F[j] == ch) { idx = j; break; }
    if ((idx >= 0) != (c != 0)) { /* translated */
      unsigned m;
      int del = 0;
      p5_trcount_v++;
      if (nt == 0) { if (d) del = 1; else m = ch; }
      else if (c || idx >= nt) { if (d) del = 1; else m = T[nt - 1]; }
      else m = T[idx];
      if (del) { i += w; continue; }
      if (nt == 0) m = ch;
      if (sq && lastmapped && lastc == m) { i += w; continue; }
      o += p5_utf8_put(m, out + o);
      lastmapped = 1; lastc = m;
    } else {
      memcpy(out + o, src + i, w); o += w;
      lastmapped = 0;
    }
    i += w;
  }
  result = PN_STRN(out, o);
  free(F); free(T); free(src); free(out);
  return result;
}
static PN p5_trcount(Potion *P, PN cl, PN self) { return PN_NUM(p5_trcount_v); }

/* is the code point beyond ASCII quoted by quotemeta of a UTF-8 string: Pattern_Syntax, Pattern_White_Space,
 * White_Space, Default_Ignorable_Code_Point or a control character (perlfunc quotemeta) */
static int p5_qm_quoted(unsigned long c) {
  static const unsigned long r[][2] = {
    {0x80, 0xA7}, {0xA9, 0xA9}, {0xAB, 0xAE}, {0xB0, 0xB1}, {0xB6, 0xB6}, {0xBB, 0xBB}, {0xBF, 0xBF}, {0xD7, 0xD7}, {0xF7, 0xF7},
    {0x34F, 0x34F}, {0x61C, 0x61C}, {0x115F, 0x1160}, {0x1680, 0x1680}, {0x17B4, 0x17B5}, {0x180B, 0x180F},
    {0x2000, 0x203E}, {0x2041, 0x2053}, {0x2055, 0x206F}, {0x2190, 0x245F}, {0x2500, 0x2775}, {0x2794, 0x2BFF},
    {0x2E00, 0x2E7F}, {0x3000, 0x3003}, {0x3008, 0x3020}, {0x3030, 0x3030}, {0x3164, 0x3164}, {0xFD3E, 0xFD3F},
    {0xFE00, 0xFE0F}, {0xFE45, 0xFE46}, {0xFEFF, 0xFEFF}, {0xFFA0, 0xFFA0}, {0xFFF0, 0xFFF8}, {0x1BCA0, 0x1BCA3},
    {0x1D173, 0x1D17A}, {0xE0000, 0xE0FFF} };
  size_t k;
  for (k = 0; k < sizeof r / sizeof r[0]; k++) if (c >= r[k][0] && c <= r[k][1]) return 1;
  return 0;
}
/* quotemeta: a backslash before every ASCII non-word character and before the quoted characters beyond ASCII
   (p5_qm_quoted; p2 strings are UTF-8, perl's rule for its UTF-8 strings) */
static PN p5_quotemeta_str(Potion *P, PN str) {
  str = p5_tostr(P, str);
  PN_SIZE n = PN_STR_LEN(str), i, o = 0;
  char *buf = (char *)malloc(n * 2 + 1);
  PN r;
  if (!buf) potion_allocation_error();
  for (i = 0; i < n; ) {
    unsigned char c = (unsigned char)PN_STR_PTR(str)[i];
    if (c >= 128) {
      size_t j = i;
      unsigned long cp = p5_utf8_next(PN_STR_PTR(str), n, &j);
      if (p5_qm_quoted(cp)) buf[o++] = '\\';
      memcpy(buf + o, PN_STR_PTR(str) + i, j - i); o += j - i; i = j;
      continue;
    }
    if (!(isalnum(c) || c == '_')) buf[o++] = '\\';
    buf[o++] = (char)c; i++;
  }
  r = PN_STRN(buf, o);
  free(buf);
  return r;
}
static PN p5_quotemeta(Potion *P, PN cl, PN self) { return p5_quotemeta_str(P, self); }
static PN p5quotemeta_fn(Potion *P, PN cl, PN self, PN str) { return p5_quotemeta_str(P, str); }

/* 3 x 4, $n x 2: a number repeats its string form */
static PN p5_num_repeat(Potion *P, PN cl, PN self, PN count) {
  PN str = p5_tostr(P, self);
  return PN_IS_STR(str) ? potion_send(str, PN_STR("repeat"), count) : PN_NIL;
}
/* a pattern that PCRE2 does not compile dies with perl's message (core/regex.c potion_regex_error_hook), so
 * eval { /$re/ } sets $@ and a match is not the true error object */
static void p5_rx_error(Potion *P, const char *msg, PN pattern, size_t off) {
  static const char *const map[][2] = {
    { "missing terminating ] for character class", "Unmatched [" },
    { "range out of order in character class", "Invalid [] range" },
    { "missing closing parenthesis for condition", "Switch condition not recognized" },
    { "missing closing parenthesis", "Unmatched (" },
    { "closing parenthesis", "Unmatched )" },
    { "reference to non-existent subpattern", "Reference to nonexistent group" },
    { "(*VERB) not recognized", "Unknown verb" },
    { "lookbehind assertion is not fixed length", "Variable length lookbehind not implemented" },
    { "name must start with a non-digit", "Group name must start with a non-digit word character" },
    { "missing ) after (?# comment", "Sequence (?#... not terminated" },
    { "\\ at end of pattern", "Trailing \\" },
    { "subpattern name expected", "Group name must start with a non-digit word character" },
    { "length of lookbehind assertion is not limited", "Variable length lookbehind not implemented" },
    { "a relative value of zero is not allowed", "Reference to invalid group 0" },
    { "more than two branches", "Switch (?(condition)... contains too many branches" },
    { "digits missing after \\x", "Invalid hexadecimal number in \\N{U+...}" },
    { "non-hex character in \\x{}", "Invalid hexadecimal number in \\N{U+...}" },
    { "\\N is not supported in a class", "\\N in a character class must be a named character: \\N{...}" },
    { NULL, NULL } };
  char pat[1024], pm[256];
  const char *pmsg = msg;
  size_t n, i;
  if (PN_SYNTAX(P) == MODE_P6) return; /* p6: the error object */
  if (P->parse_roots) return; /* a constant pattern checked by the parser: the match at run time dies */
  if (!p5_in_eval()) return; /* outside of an eval a translation gap of p2 must not end the program: the error object */
  n = PN_IS_STR(pattern) ? PN_STR_LEN(pattern) : 0;
  if (n >= sizeof pat) n = sizeof pat - 1;
  if (n) memcpy(pat, PN_STR_PTR(pattern), n); /* the allocations below may move the pattern */
  pat[n] = 0;
  if (off > n) off = n;
  for (i = 0; map[i][0]; i++) if (strstr(msg, map[i][0])) { pmsg = map[i][1]; break; }
  if (strstr(msg, "quantifier does not follow a repeatable item"))
    pmsg = off > 1 && pat[off - 1] == '*' && pat[off - 2] == '(' ? "Unknown verb"
         : off > 1 && strchr("*+?}", pat[off - 1]) && strchr("*+?}", pat[off - 2]) ? "Nested quantifiers"
         : off == 1 || (off > 1 && (pat[off - 2] == '(' || pat[off - 2] == '|')) || (off == 5 && !strncmp(pat, "(?", 2) && pat[3] == ')') ? "Quantifier follows nothing" : msg; /* \G? is fine in perl */
  else if (!strcmp(pmsg, "Reference to nonexistent group")) { /* \g0 \g{0}: group 0, \g-1: a relative one */
    if (off >= 2 && !strncmp(pat + off - 2, "(?(", 3)) return; /* (?(1)a|b) without group 1 is false in perl */
    const char *g = NULL, *q;
    for (q = pat; (q = strstr(q, "\\g")) && q < pat + off; q++) g = q;
    for (q = pat; (q = strstr(q, "\\k")) && q < pat + off; q++) if (!g || q > g) { g = NULL; pmsg = "Reference to nonexistent named group"; }
    { size_t d = off; /* \87: two or more digits are an octal or literal in perl, no backreference */
      while (d > 0 && pat[d - 1] >= '0' && pat[d - 1] <= '9') d--;
      if (off - d >= 2 && d > 0 && pat[d - 1] == '\\') return; }
    if (g && (!strncmp(g, "\\g0", 3) || !strncmp(g, "\\g{0}", 5))) pmsg = "Reference to invalid group 0";
    else if (g && (g[2] == '-' || (g[2] == '{' && g[3] == '-'))) pmsg = "Reference to nonexistent or unclosed group";
  }
  else if (!strcmp(pmsg, "Unmatched (") && n >= 2 && off == n && pat[n - 2] == '(' && pat[n - 1] == '?')
    pmsg = "Sequence (? incomplete";
  else if (strstr(msg, "unknown POSIX class name")) { /* POSIX class [:xyz:] unknown */
    const char *b = NULL, *e;
    size_t k;
    for (k = off; k-- > 0;) if (pat[k] == '[' && pat[k + 1] == ':') { b = pat + k; break; }
    e = b ? strstr(b, ":]") : NULL;
    if (e) { snprintf(pm, sizeof pm, "POSIX class %.*s unknown", (int)(e + 2 - b), b); pmsg = pm; }
  }
  if (strstr(msg, "unrecognized character after (?P") && off > 0) { snprintf(pm, sizeof pm, "Sequence (?P%c...) not recognized", pat[off - 1]); pmsg = pm; }
  else if (strstr(msg, "\\N{name}")) { const char *q = strstr(pat, "\\N{"); if (q && !strchr(q, '}')) pmsg = "Missing right brace on \\N{}"; }
  if (strstr(pmsg, "\\N{U+...}") && !strstr(pat, "\\N{U+")) return; /* \x{..}: perl only warns */
  if (pmsg == msg) return; /* a PCRE2 limit, not a perl error (code blocks, \N{name}, ..): the error object as before */
  potion_send(P->lobby, PN_STR("die"), potion_str_format(P, "%s in regex; marked by <-- HERE in m/%.*s <-- HERE %s/",
                                                       pmsg, (int)off, pat, pat + off));
}
/* qr/$x/flags: "(?^flags:" . $x . ")", but a $x that is a qr already (no flags given) is that pattern (perl returns the
 * same Regexp) */
static PN p5_qrwrap(Potion *P, PN cl, PN self, PN flags, PN pat) {
  PN s = p5_tostr(P, pat);
  const char *p = PN_STR_PTR(s), *f = PN_STR_PTR(p5_tostr(P, flags));
  size_t n = PN_STR_LEN(s);
  if (!*f && n >= 5 && !strncmp(p, "(?^", 3) && p[n - 1] == ')') {
    size_t i; long depth = 0; int whole = 1;
    for (i = 0; i < n; i++) {
      if (p[i] == '\\') { i++; continue; }
      if (p[i] == '(') depth++;
      else if (p[i] == ')' && --depth == 0 && i != n - 1) { whole = 0; break; }
    }
    if (whole && depth == 0) return s;
  }
  {
    char *buf = malloc(n + strlen(f) + 8);
    PN r;
    if (!buf) potion_allocation_error();
    int l = sprintf(buf, "(?^%s:", f), nl = 0;
    size_t k;
    memcpy(buf + l, PN_STR_PTR(s), n); /* re-read: sprintf does not allocate */
    if (strchr(f, 'x')) /* a # comment runs to the end of the line: perl ends the pattern with a newline */
      for (k = 0; k < n; k++) { if (buf[l + k] == '\\') k++; else if (buf[l + k] == '#') { nl = 1; break; } }
    if (nl) buf[l + n++] = '\n';
    buf[l + n] = ')';
    r = potion_str2(P, buf, l + n + 1);
    free(buf);
    return r;
  }
}
/* (?{ CODE }) blocks (syn/syntax-p5.y p5_regexp_code): PATTERN.p5rxreg((K, closure, ..)) registers the closures of
 * the callouts (?C"p5:K") / (?C"p5c:K") and returns the pattern; the callout runs the closure, $^R is its value,
 * a condition (p5c) is true when it is */
static PN p5_rx_codes;
static PN p5_rx_saved_R[32]; /* $^R before each running match (nested by the code blocks): a failed match puts it back */
static int p5_rx_depth;
static int p5_rx_callout(Potion *P, void *data, const char *tag, long start, long cur, const size_t *ov, int top) {
  int cond = !strncmp(tag, "p5c:", 4);
  long k;
  PN c, r;
  if (!strcmp(tag, "p5:begin")) {
    if (p5_rx_depth < 32) p5_rx_saved_R[p5_rx_depth] = potion_send(P->lobby, PN_STR("$^R"));
    p5_rx_depth++;
    return 0;
  }
  if (!strcmp(tag, "p5:end")) {
    if (p5_rx_depth > 0 && --p5_rx_depth < 32 && top < 0) potion_define_global(P, PN_STR("$^R"), p5_rx_saved_R[p5_rx_depth]);
    return 0;
  }
  if (!cond && strncmp(tag, "p5:", 3)) return 0;
  k = atol(tag + (cond ? 4 : 3));
  c = p5_rx_codes ? potion_table_at(P, PN_NIL, p5_rx_codes, PN_NUM(k)) : PN_NIL;
  if (!PN_IS_PTR(c) || PN_TYPE(c) != PN_TCLOSURE) return 0;
  { /* the code sees $& $1 .. of the match so far and $_ = the subject (restored after) */
    const char *subj = (const char *)data;
    PN groups = PN_TUP0(), topic, save;
    int g;
    groups = PN_PUSH(groups, potion_str2(P, subj + start, cur - start));
    for (g = 1; g < top; g++)
      groups = PN_PUSH(groups, ov[2 * g] == (size_t)-1 ? PN_NIL : potion_str2(P, subj + ov[2 * g], ov[2 * g + 1] - ov[2 * g]));
    potion_define_global(P, PN_STR("@^M"), groups);
    potion_define_global(P, PN_STR("$&"), PN_TUPLE_AT(groups, 0));
    topic = potion_str(P, subj);
    save = potion_send(P->lobby, PN_STR("$_"));
    potion_define_global(P, PN_STR("$_"), topic);
    { PN tab = p5_postab(P), pk = PN_STR("$_"), psave = potion_table_at(P, PN_NIL, tab, pk); /* pos() in the code: where the match is */
      potion_table_put(P, PN_NIL, tab, pk, p5_posrec(P, topic, cur, 0, p5_charcount(subj, 0, cur)));
      r = potion_send(c, PN_STR("p5callv"), PN_TUP(topic));
      tab = p5_postab(P);
      if (psave == PN_NIL) potion_send(tab, PN_STR("delete"), pk); else potion_table_put(P, PN_NIL, tab, pk, psave); }
    potion_define_global(P, PN_STR("$_"), save);
  }
  if (cond) return PN_TEST(r) && r != PN_ZERO && !(PN_IS_STR(r) && (PN_STR_LEN(r) == 0 || (PN_STR_LEN(r) == 1 && PN_STR_PTR(r)[0] == '0'))) ? 0 : 1;
  potion_define_global(P, PN_STR("$^R"), r);
  return 0;
}
static PN p5_rxreg(Potion *P, PN cl, PN self, PN pat, PN regs) {
  PN_SIZE i;
  if (!p5_rx_codes) { int ri; p5_rx_codes = potion_table_empty(P); potion_gc_root(P, &p5_rx_codes); potion_regex_set_callout(P, p5_rx_callout);
                      for (ri = 0; ri < 32; ri++) { p5_rx_saved_R[ri] = PN_NIL; potion_gc_root(P, &p5_rx_saved_R[ri]); } }
  for (i = 0; PN_IS_TUPLE(regs) && i + 1 < PN_TUPLE_LEN(regs); i += 2)
    potion_table_set(P, p5_rx_codes, PN_TUPLE_AT(regs, i), PN_TUPLE_AT(regs, i + 1));
  return pat;
}
/* PATTERN.p5rxdyn((code, ..)): (??{ CODE }) in PATTERN (the marker (?#p5d:N), syn/syntax-p5.y p5_regexp_code) is
   the pattern the Nth code returns, as a group; the code runs when the match op does, before the match */
static PN p5_rxdyn(Potion *P, PN cl, PN self, PN pat, PN codes) {
  PN_SIZE k;
  pat = p5_tostr(P, pat);
  for (k = 0; PN_IS_TUPLE(codes) && k < PN_TUPLE_LEN(codes); k++) {
    char mark[32];
    int ml = snprintf(mark, sizeof mark, "(?#p5d:%ld)", (long)k + 1);
    PN r = potion_send(PN_TUPLE_AT(codes, k), PN_STR("p5callv"), PN_TUP0()), sub;
    const char *at;
    r = p5_tostr(P, p5_listret_scalar(r));
    { /* its groups are its own (perl): (x) becomes (?:x), outside of [..] */
      const char *q = PN_STR_PTR(r);
      size_t qn = PN_STR_LEN(r), qi, bn = 0;
      char *buf = malloc(qn * 3 + 8);
      int cls = 0;
      if (!buf) potion_allocation_error();
      buf[bn++] = '('; buf[bn++] = '?'; buf[bn++] = ':';
      for (qi = 0; qi < qn; qi++) {
        char c = q[qi];
        if (c == '\\' && qi + 1 < qn) { buf[bn++] = c; buf[bn++] = q[++qi]; continue; }
        if (cls) { if (c == ']') cls = 0; buf[bn++] = c; continue; }
        if (c == '[') { cls = 1; buf[bn++] = c; if (qi + 1 < qn && q[qi + 1] == ']') buf[bn++] = q[++qi]; continue; }
        buf[bn++] = c;
        if (c == '(' && (qi + 1 >= qn || q[qi + 1] != '?')) { buf[bn++] = '?'; buf[bn++] = ':'; }
      }
      buf[bn++] = ')';
      sub = potion_str2(P, buf, bn);
      free(buf);
    }
    if (!PN_IS_STR(pat) || !(at = strstr(PN_STR_PTR(pat), mark))) continue;
    { long pre = at - PN_STR_PTR(pat);
      PN head = potion_str2(P, PN_STR_PTR(pat), pre);
      PN tail = potion_str(P, PN_STR_PTR(pat) + pre + ml);
      pat = potion_strcat(P, PN_STR_PTR(potion_strcat(P, PN_STR_PTR(head), PN_STR_PTR(sub))), PN_STR_PTR(tail)); }
  }
  return pat;
}
static double p5_vnum(Potion *P, PN v) {
  if (PN_IS_INT(v)) return (double)PN_INT(v);
  if (PN_IS_DBL(v)) return PN_DBL(v);
  if (PN_IS_STR(v)) return strtod(PN_STR_PTR(v), NULL);
  return 0;
}
/* vec(STR, OFFSET, BITS): the OFFSETth BITS wide unsigned field of STR; fields of 8 bits and more are big endian,
   smaller ones fill a byte from its low bits */
static int p5_vec_bits(Potion *P, PN bits) {
  long b = PN_IS_INT(bits) ? PN_INT(bits) : (long)p5_vnum(P, bits);
  return (b == 1 || b == 2 || b == 4 || b == 8 || b == 16 || b == 32 || b == 64) ? (int)b : 0;
}
static PN p5_vec(Potion *P, PN cl, PN self, PN str, PN off, PN bits) {
  PN s = p5_bytes(P, str);
  long o = PN_IS_INT(off) ? PN_INT(off) : (long)p5_vnum(P, off);
  int b = p5_vec_bits(P, bits);
  const unsigned char *c = (const unsigned char *)PN_STR_PTR(s);
  size_t n = PN_STR_LEN(s);
  if (!b) return potion_send(P->lobby, PN_STR("die"), PN_STR("Illegal number of bits in vec"));
  if (o < 0) return PN_ZERO;
  if (b < 8) {
    size_t byte = (size_t)o * b / 8;
    int sh = (int)(((size_t)o * b) % 8);
    return byte < n ? PN_NUM((c[byte] >> sh) & ((1 << b) - 1)) : PN_ZERO;
  } else {
    size_t nb = b / 8, at = (size_t)o * nb, i;
    uint64_t v = 0;
    for (i = 0; i < nb; i++) v = (v << 8) | (at + i < n ? c[at + i] : 0);
    return b == 64 ? potion_big_from_u64(P, v) : PN_NUM((long)v);
  }
}
/* vec($x, OFFSET, BITS) = VAL through the reference \$x: the string grows with NUL bytes; the value is VAL */
static PN p5_vecset(Potion *P, PN cl, PN self, PN ref, PN off, PN bits, PN val) {
  PN cur = potion_send(ref, PN_STR("p5deref")), s;
  long o = PN_IS_INT(off) ? PN_INT(off) : (long)p5_vnum(P, off);
  int b = p5_vec_bits(P, bits);
  uint64_t v;
  size_t n, need;
  unsigned char *buf;
  if (!b) return potion_send(P->lobby, PN_STR("die"), PN_STR("Illegal number of bits in vec"));
  if (o < 0) return potion_send(P->lobby, PN_STR("die"), PN_STR("Negative offset to vec in lvalue context"));
  if (PN_IS_BIG(val)) { if (!potion_big_to_u64(val, &v)) v = 0; }
  else if (PN_IS_INT(val)) v = (uint64_t)PN_INT(val);
  else v = (uint64_t)(long long)p5_vnum(P, val);
  s = cur == PN_NIL ? PN_STR0 : p5_bytes(P, cur);
  n = PN_STR_LEN(s);
  need = b < 8 ? ((size_t)o * b) / 8 + 1 : ((size_t)o + 1) * (b / 8);
  buf = calloc(need > n ? need : n, 1);
  if (!buf) potion_allocation_error();
  memcpy(buf, PN_STR_PTR(s), n);
  if (b < 8) {
    size_t byte = (size_t)o * b / 8;
    int sh = (int)(((size_t)o * b) % 8);
    unsigned mask = ((1u << b) - 1) << sh;
    buf[byte] = (unsigned char)((buf[byte] & ~mask) | ((v << sh) & mask));
  } else {
    size_t nb = b / 8, at = (size_t)o * nb, i;
    for (i = 0; i < nb; i++) buf[at + nb - 1 - i] = (unsigned char)(v >> (8 * i));
  }
  s = p5_chars(P, (char *)buf, need > n ? need : n);
  free(buf);
  potion_send(ref, PN_STR("p5assign"), s);
  return val;
}
void p5_string_init(Potion *P) {
  potion_regex_error_hook = p5_rx_error;
  { int vi; PN nv[4] = { PN_VTABLE(PN_TNUMBER), PN_VTABLE(PN_TINTEGER), PN_VTABLE(PN_TDOUBLE), PN_VTABLE(PN_TBIGINT) };
    for (vi = 0; vi < 4; vi++) potion_method(nv[vi], "repeat", p5_num_repeat, "count=o"); }
  potion_method(P->lobby, "vec", p5_vec, "str=o,off=o,bits=o");
  potion_method(P->lobby, "p5vecset", p5_vecset, "ref=o,off=o,bits=o,val=o");
  potion_define_global(P, PN_STR("$\""), PN_STR(" ")); /* the list separator of interpolated arrays */
  potion_define_global(P, PN_STR("$;"), PN_STR("\034")); /* the separator of a multi-dimensional hash key $h{$a, $b} */
  potion_define_global(P, PN_STR("$]"), PN_STR("5.042003")); /* the perl version we emulate */
  potion_define_global(P, PN_STR("$^V"), PN_STR("v5.42.3")); /* (perl: a version object, which prints like that) */
  potion_define_global(P, PN_STR("$["), PN_ZERO); /* the array base, deprecated, always 0 */
  potion_define_global(P, PN_STR("$^W"), PN_ZERO);
  potion_define_global(P, PN_STR("$^CHOPPED"), PN_STR0);
  potion_define_global(P, PN_STR("$^CHOMPED"), PN_ZERO);
  potion_define_global(P, PN_STR("$^GLOBAL_PHASE"), PN_STR("START")); /* BEGIN blocks; the program sets CHECK, INIT, RUN, END */
  potion_define_global(P, PN_STR("$^T"), PN_NUM((long)time(NULL)));
#if defined(_WIN32)
  potion_define_global(P, PN_STR("$^O"), PN_STR("MSWin32"));
#elif defined(__APPLE__)
  potion_define_global(P, PN_STR("$^O"), PN_STR("darwin"));
#elif defined(__FreeBSD__)
  potion_define_global(P, PN_STR("$^O"), PN_STR("freebsd"));
#elif defined(__NetBSD__)
  potion_define_global(P, PN_STR("$^O"), PN_STR("netbsd"));
#elif defined(__OpenBSD__)
  potion_define_global(P, PN_STR("$^O"), PN_STR("openbsd"));
#else
  potion_define_global(P, PN_STR("$^O"), PN_STR("linux"));
#endif
  {
    PN rv[5] = { PN_VTABLE(PN_TNUMBER), PN_VTABLE(PN_TINTEGER), PN_VTABLE(PN_TDOUBLE),
                 PN_VTABLE(PN_TNIL), PN_VTABLE(PN_TOBJECT) };
    int i;
    for (i = 0; i < 5; i++) potion_method(rv[i], "match", p5_any_match, "pattern=S");
    for (i = 0; i < 5; i++) potion_method(rv[i], "quotemeta", p5_quotemeta, 0);
    potion_method(PN_VTABLE(PN_TSTRING), "quotemeta", p5_quotemeta, 0);
  }
  potion_method(P->lobby, "split", p5_split, "pat=o,str=o,limit=o");
  potion_method(P->lobby, "p5qrwrap", p5_qrwrap, "flags=o,pat=o");
  potion_method(P->lobby, "p5rxreg", p5_rxreg, "pat=o,regs=o");
  potion_method(P->lobby, "p5rxdyn", p5_rxdyn, "pat=o,codes=o");
  potion_method(P->lobby, "p5lprint", p5_lprint, 0);
  potion_method(P->lobby, "p5lsay", p5_lsay, 0);
  potion_method(P->lobby, "p5oprint", p5_oprint, 0); /* print STDOUT: not to the select()ed handle */
  potion_method(P->lobby, "p5osay", p5_osay, 0);
  PN str_vt = PN_VTABLE(PN_TSTRING);
  potion_method(P->lobby, "p5match", p5_match_m, "pattern=o");
  potion_method(P->lobby, "p5reset", p5_reset, "arg=o");
  potion_method(P->lobby, "p5matchl", p5_matchl, "pattern=o");
  potion_method(P->lobby, "p5matchg", p5_matchg, "pattern=o,key=o,keep=o");
  potion_method(P->lobby, "p5pos", p5_pos, "key=o,subject=o");
  potion_method(P->lobby, "p5posset", p5_posset, "key=o,subject=o,val=o");
  potion_method(P->lobby, "p5matchall", p5_matchall, "pattern=o|key=o,keep=o");
  potion_method(P->lobby, "p5matchpos", p5_matchpos, "pattern=o,key=o");
  potion_method(P->lobby, "p5subst", p5_subst_m, "pattern=o,repl=o,global=o");
  potion_method(P->lobby, "p5substf", p5_substf, "pattern=o,closure=o,global=o|key=o");
  potion_method(P->lobby, "p5subcount", p5_subcount, 0);
  potion_method(P->lobby, "p5tr", p5_tr_m, "from=o,to=o,flags=o");
  potion_method(P->lobby, "p5trcount", p5_trcount, 0);
  potion_method(str_vt, "p5chomp", p5_chomp, 0);
  potion_method(str_vt, "p5chop", p5_chop, 0);
  { /* uc(undef) is "", uc(5) is "5" */
    PN ov[4] = { PN_VTABLE(PN_TNIL), PN_VTABLE(PN_TNUMBER), PN_VTABLE(PN_TINTEGER), PN_VTABLE(PN_TDOUBLE) };
    int vi;
    for (vi = 0; vi < 4; vi++) {
      potion_method(ov[vi], "uc", p5_uc_any, 0); potion_method(ov[vi], "lc", p5_lc_any, 0);
      potion_method(ov[vi], "ucfirst", p5_ucfirst_any, 0); potion_method(ov[vi], "lcfirst", p5_lcfirst_any, 0);
      potion_method(ov[vi], "p5fold", p5_fold_any, 0);
    }
    potion_method(str_vt, "p5fold", p5_fold_any, 0);
  }
  potion_method(str_vt, "uc", p5_uc, 0);
  potion_method(str_vt, "lc", p5_lc, 0);
  potion_method(str_vt, "ucfirst", p5_ucfirst, 0);
  potion_method(str_vt, "lcfirst", p5_lcfirst, 0);
  potion_method(P->lobby, "fc", p5_fc, "s=o");
  potion_method(P->lobby, "p5utf8encode", p5_utf8_encode, "s=o");
  potion_method(P->lobby, "p5utf8decode", p5_utf8_decode, "s=o");
  potion_method(P->lobby, "utf8::encode", p5_utf8_encode, "s=o");
  potion_method(P->lobby, "utf8::decode", p5_utf8_decode, "s=o");
  potion_method(P->lobby, "utf8::upgrade", p5_utf8_upgrade, "s=o");
  potion_method(P->lobby, "utf8::downgrade", p5_utf8_downgrade, "s=o|failok=o");
  potion_method(P->lobby, "utf8::is_utf8", p5_utf8_is, "s=o");
  potion_method(P->lobby, "utf8::valid", p5_utf8_valid, "s=o");
  potion_method(P->lobby, "utf8::native_to_unicode", p5_utf8_ident, "n=o");
  potion_method(P->lobby, "utf8::unicode_to_native", p5_utf8_ident, "n=o");
  potion_method(str_vt, "p5substrset", p5_substrset, "off=o,len=o,repl=o");
  { int vi; PN vts[4] = { PN_VTABLE(PN_TNIL), PN_VTABLE(PN_TNUMBER), PN_VTABLE(PN_TINTEGER), PN_VTABLE(PN_TDOUBLE) };
    for (vi = 0; vi < 4; vi++) potion_method(vts[vi], "p5substrset", p5_substrset, "off=o,len=o,repl=o"); }
  potion_method(PN_VTABLE(PN_TNIL), "p5chomp", p5_chomp_id, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "p5chomp", p5_chomp_list, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "p5chop", p5_chop_list, 0);
  potion_method(str_vt, "eprint", p5_str_eprint, 0);
  potion_method(str_vt, "eprintln", p5_str_eprintln, 0);
  potion_method(str_vt, "ref", p5_ref, 0);
  potion_method(PN_VTABLE(PN_TTUPLE), "ref", p5_ref, 0);
  potion_method(PN_VTABLE(PN_TTABLE), "ref", p5_ref, 0);
  potion_method(PN_VTABLE(PN_TCLOSURE), "ref", p5_ref, 0);
  potion_method(PN_VTABLE(PN_TFILE), "ref", p5_ref, 0);
  potion_method(PN_VTABLE(PN_TNUMBER), "ref", p5_ref, 0);
  potion_method(P->lobby, "substr", p5_substr, "str=o,off=o|len=o");
  potion_method(P->lobby, "p5warnings", p5_warnings, "on=o");
  potion_method(P->lobby, "p5warnon", p5_warnon, 0);
  potion_method(P->lobby, "index", p5_index, "str=o,sub=o|pos=o");
  potion_method(P->lobby, "rindex", p5_rindex, "str=o,sub=o|pos=o");
  potion_method(P->lobby, "quotemeta", p5quotemeta_fn, "str=o");
  potion_method(PN_VTABLE(PN_TTUPLE), "p5joins", p5_joins, "sep=o");
  potion_method(PN_VTABLE(PN_TTABLE), "p5joins", p5_joins, "sep=o");
  potion_method(PN_VTABLE(PN_TSTRING), "p5joins", p5_joins, "sep=o");
  potion_method(P->lobby, "sprintf", p5_sprintf, "fmt=S|a=o,b=o,c=o,d=o,e=o,f=o");
}
