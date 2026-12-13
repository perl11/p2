///\file string.c
/// internals of utf-8 and byte strings
///\see PNString class members
///\see PNBytes class members
//
// (c) 2008 why the lucky stiff, the freelance professor
//
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include "p2.h"
#include "internal.h"
#include "khash.h"
#include "table.h"

#define BYTES_FACTOR 1 / 8 * 9
#define BYTES_CHUNK  32
#define BYTES_ALIGN(len) PN_ALIGN(len + sizeof(struct PNBytes), BYTES_CHUNK) - sizeof(struct PNBytes)

PN potion_add_str(Potion *P, PN s) {
  int ret;
  potion_gc_root(P, &s);
  kh_put(str, P->strings, s, &ret);
  potion_gc_unroot(P, &s);
  PN_QUICK_FWD(struct PNTable *, P->strings);
  return s;
}

PN potion_lookup_strn(Potion *P, const char *str, size_t len) {
  vPN(Table) t = P->strings;
  struct PNStrKey key;
  unsigned k;
  key.s = str; key.len = len;
  k = kh_get(str, t, &key);
  if (k != kh_end(t)) return kh_key(str, t, k);
  return PN_NIL;
}
PN potion_lookup_str(Potion *P, const char *str) {
  return potion_lookup_strn(P, str, strlen(str));
}

/* the source of a string copy may be the chars of another GC string (PN_STR_PTR(x)):
 * the allocation can move or free that string, so copy such a source first */
static int potion_in_gc_heap(Potion *P, const void *p) {
  struct PNMemory *M = P->mem;
  return M && (((const char *)p > (const char *)M->birth_lo && (const char *)p < (const char *)M->birth_hi) ||
               ((const char *)p > (const char *)M->old_lo && (const char *)p < (const char *)M->old_hi));
}

PN potion_str(Potion *P, const char *str) {
  PN val = potion_lookup_str(P, str);
  if (val == PN_NIL) {
    size_t len = strlen(str);
    char *tmp = NULL;
    if (potion_in_gc_heap(P, str)) {
      tmp = malloc(len + 1);
      if (!tmp) potion_allocation_error();
      memcpy(tmp, str, len + 1);
      str = tmp;
    }
    vPN(String) s = PN_ALLOC_N(PN_TSTRING, struct PNString, len + 1);
    s->len = (PN_SIZE)len;
    PN_MEMCPY_N(s->chars, str, char, len);
    s->chars[len] = '\0';
    val = potion_add_str(P, (PN)s);
    free(tmp);
  }
  return val;
}

PN potion_str2(Potion *P, const char *str, size_t len) {
  PN exist = PN_NIL;
  char *tmp = NULL;
  vPN(String) s;

  if (potion_in_gc_heap(P, str)) {
    tmp = malloc(len + 1);
    if (!tmp) potion_allocation_error();
    memcpy(tmp, str, len);
    str = tmp;
  }
  s = PN_ALLOC_N(PN_TSTRING, struct PNString, len + 1);
  s->len = (PN_SIZE)len;
  assert(len < 0x10000000);
  PN_MEMCPY_N(s->chars, str, char, len);
  s->chars[len] = '\0';
  free(tmp);

  exist = potion_lookup_strn(P, s->chars, s->len);
  if (exist == PN_NIL) {
    exist = potion_add_str(P, (PN)s);
  }
  return exist;
}

PN potion_strcat(Potion *P, const char *str, const char *str2) {
  PN exist = PN_NIL;
  int len = strlen(str);
  int len2 = strlen(str2);
  /* the arguments may point into the GC heap (PN_STR_PTR(s)): the allocation
   * below can move or free those strings, so concatenate into a temp first */
  char *tmp = malloc(len + len2 + 1);
  vPN(String) s;
  if (!tmp) potion_allocation_error();
  memcpy(tmp, str, len);
  memcpy(tmp + len, str2, len2);
  tmp[len + len2] = '\0';
  s = PN_ALLOC_N(PN_TSTRING, struct PNString, len+len2+1);
  PN_MEMCPY_N(s->chars, tmp, char, len+len2);
  free(tmp);
  s->chars[len+len2] = '\0';
  s->len = len+len2;
  exist = potion_lookup_strn(P, s->chars, s->len);
  if (exist == PN_NIL) {
    exist = potion_add_str(P, (PN)s);
  }
  return exist;
}

PN potion_str_format(Potion *P, const char *format, ...) {
  vPN(String) s;
  PN_SIZE len;
  va_list args;

  va_start(args, format);
  len = (PN_SIZE)vsnprintf(NULL, 0, format, args);
  va_end(args);
  s = PN_ALLOC_N(PN_TSTRING, struct PNString, len + 1);

  va_start(args, format);
  vsnprintf(s->chars, len + 1, format, args);
  va_end(args);
  s->len = len;
  { /* interned like every other string: string identity is equality (AST_EQ, table keys) */
    PN exist = potion_lookup_strn(P, s->chars, s->len);
    return exist != PN_NIL ? exist : potion_add_str(P, (PN)s);
  }
}

/* the byte count of the UTF-8 sequence at c[i], 0 when it is not valid UTF-8 (a lone high
 * byte, a truncated sequence, a bad continuation byte) */
static PN_SIZE potion_utf8_seq(const unsigned char *c, PN_SIZE i, PN_SIZE len) {
  unsigned char b = c[i];
  PN_SIZE extra, k;
  if (b < 0x80) return 1;
  else if ((b & 0xE0) == 0xC0) extra = 1;
  else if ((b & 0xF0) == 0xE0) extra = 2;
  else if ((b & 0xF8) == 0xF0) extra = 3;
  else if ((b & 0xFC) == 0xF8) extra = 4; /* perl's extended UTF-8 (chr(N) beyond U+1FFFFF): 5, 6 and 7 byte forms */
  else if ((b & 0xFE) == 0xFC) extra = 5;
  else if (b == 0xFE) extra = 6;
  else return 0;
  if (i + extra >= len) return 0;
  for (k = 1; k <= extra; k++)
    if ((c[i + k] & 0xC0) != 0x80) return 0;
  return extra + 1;
}
///\memberof PNString
/// "length" method: number of UTF-8 characters. A string that is not valid
/// UTF-8 (a lone high byte, a truncated or overlong sequence) is a byte
/// string, so its length is its byte count.
static PN potion_str_length(Potion *P, PN cl, PN self) {
  const unsigned char *c = (const unsigned char *)PN_STR_PTR(self);
  PN_SIZE i = 0, n = 0, len = PN_STR_LEN(self), s;
  while (i < len) {
    if (!(s = potion_utf8_seq(c, i, len))) return PN_NUM(len); /* not valid UTF-8: a byte string, count bytes */
    n++; i += s;
  }
  return PN_NUM(n);
}

///\memberof PNString
///\memberof PNBytes
/// "size" method: number of bytes (length is the number of UTF-8 characters)
static PN potion_str_size(Potion *P, PN cl, PN self) {
  return PN_NUM(PN_STR_LEN(self));
}

///\memberof PNString
/// "eval" a string.
static PN potion_str_eval(Potion *P, PN cl, PN self) {
  return potion_eval(P, self);
}

///\memberof PNString
/// "number" method. as atoi/atof
static PN potion_str_number(Potion *P, PN cl, PN self) {
  char *str = PN_STR_PTR(self);
  int i = 0, sign = 0, len = PN_STR_LEN(self);
  if (len < 1) return PN_ZERO;

  sign = (str[0] == '-' ? -1 : 1);
  if (str[0] == '-' || str[0] == '+') {
    str++; len--;
  }
  for (i = 0; i < len; i++)
    if (str[i] < '0' || str[i] > '9')
      break;
  if (i < 10 && i == len) {
    return PN_NUM(sign * PN_ATOI(str, i, 10));
  }

  return potion_strtod(P, PN_STR_PTR(self), PN_STR_LEN(self));
}

///\memberof PNString
/// "string" method. Returns self
static PN potion_str_string(Potion *P, PN cl, PN self) {
  return self;
}

///\memberof PNString
/// "clone" method. Returns self, strings are immutable.
static PN potion_str_clone(Potion *P, PN cl, PN self) {
  return self;
}

///\memberof PNString
/// "print" method. fwrite to stdout
///\returns nil
static PN potion_str_print(Potion *P, PN cl, PN self) {
  if (fwrite(PN_STR_PTR(self), 1, PN_STR_LEN(self), stdout))
    return PN_STR0;
  else
    return PN_NIL;
}

/// returns byte position of the index-th utf8 char
// Maybe use the optimized strlen in contrib.c
static size_t potion_utf8char_offset(const char *s, size_t index) {
  int i;
  for (i = 0; s[i]; i++)
    if ((s[i] & 0xC0) != 0x80)
      if (index-- == 0)
        return i;
  return i;
}

/// returns byte position of next utf8 char after s[offset]
static size_t potion_utf8char_nextchar(const char *s, size_t offset) {
  size_t i;
  for (i = offset+1; s[i]; i++)
    if ((s[i] & 0xC0) != 0x80)
      return i;
  return i;
}

/// decode the utf8 codepoint at s, i.e. ord. Also perl's extended forms: 5 and 6 byte sequences up to 0x7FFFFFFF and 0xFE + 6 continuation bytes
static unsigned long potion_utf8char_decode(const char *s) {
  unsigned char byte = (unsigned char)*s++;
  unsigned long unic;
  int len, k;
  if (byte < 0xC0) return byte;
  len = byte < 0xE0 ? 2 : byte < 0xF0 ? 3 : byte < 0xF8 ? 4 : byte < 0xFC ? 5 : byte < 0xFE ? 6 : 7;
  unic = len == 7 ? 0 : byte & (0x7f >> len);
  for (k = 1; k < len && ((unsigned char)*s & 0xC0) == 0x80; k++) unic = (unic << 6) | ((unsigned char)*s++ & 0x3f);
  return unic;
}

/// helper function for potion_str_slice to fix index.
inline static PN potion_str_slice_index(PN index, size_t len, int nilvalue) {
  int i = PN_INT(index);
  int corrected;
  if (PN_IS_NIL(index)) {
    corrected = nilvalue;
  } else if (i < 0) {
    corrected = i + len;
    if (corrected < 0) {
      corrected = 0;
    }
  } else if (i > len) {
    corrected = len;
  } else {
    corrected = i;
  }
  return PN_NUM(corrected);
}

///\memberof PNString
/// "slice" method. supports negative indices, and end<start
///\param start PNInteger
///\param end   PNInteger
///\return PNString substring
static PN potion_str_slice(Potion *P, PN cl, PN self, PN start, PN end) {
  char *str = PN_STR_PTR(self);
  size_t len = potion_cp_strlen_utf8(str);
  size_t endoffset;
  if (!start)
    return self;
  else {
    DBG_CHECK_TYPE(start, PN_TNUMBER);
  }
  size_t startoffset = potion_utf8char_offset(str,
                         PN_INT(potion_str_slice_index(start, len, 0)));
  if (!end)
    end = PN_NUM(len);
  else {
    DBG_CHECK_INT(end);
  }
  if (end < start) {
    endoffset = potion_utf8char_offset(str,
                  PN_INT(potion_str_slice_index(start+end, len, len)));
  } else {
    endoffset = potion_utf8char_offset(str,
                  PN_INT(potion_str_slice_index(end, len, len)));
  }
  return potion_str2(P, str + startoffset, endoffset - startoffset);
}

///\memberof PNString
/// "bytes" method. Convert PNString to PNBytes
static PN potion_str_bytes(Potion *P, PN cl, PN self) {
  return potion_byte_str2(P, PN_STR_PTR(self), PN_STR_LEN(self));
}

///\memberof PNString
/// "+" method.
///\param x PNString
///\return concat PNString
PN potion_str_add(Potion *P, PN cl, PN self, PN x) {
  if (!PN_IS_STR(x)) x = potion_send(x, PN_string);
  char *s = malloc(PN_STR_LEN(self) + PN_STR_LEN(x));
  PN str;
  if (s == NULL) potion_allocation_error();
  PN_MEMCPY_N(s, PN_STR_PTR(self), char, PN_STR_LEN(self));
  PN_MEMCPY_N(s + PN_STR_LEN(self), PN_STR_PTR(x), char, PN_STR_LEN(x));
  str = potion_str2(P, s, PN_STR_LEN(self) + PN_STR_LEN(x));
  free(s);
  return str;
}

///\memberof PNString
/// default function type_call_is for PNString, returning the character at
/// the given position.
///\param index PNInteger
///\return PNString substring index .. index+1
static PN potion_str_at(Potion *P, PN cl, PN self, PN index) {
  size_t startoffset, endoffset;
  ssize_t start;
  char *str  = PN_STR_PTR(potion_fwd(self));
  DBG_CHECK_TYPE(index, PN_TNUMBER);
  start = PN_INT(index);
  if (start < 0) {
    size_t len = potion_cp_strlen_utf8(str);
    start = PN_INT(potion_str_slice_index(index, len, 0)); // supports s(-1)
  }
  startoffset = potion_utf8char_offset(str, start);
  endoffset = potion_utf8char_nextchar(str, startoffset);
  return potion_str2(P, str + startoffset, endoffset - startoffset);
}

///\memberof PNString
///\memberof PNBytes
/// "ord" method for PNString and PNBytes. return nil on strings longer than 1 char
///\param index int (optional, default: 0)
///\return PNInteger
static PN potion_str_ord(Potion *P, PN cl, PN self, PN index) {
  const char *str = PN_STR_PTR(potion_fwd(self));
  if (PN_STR_LEN(self) > 255) goto slow;
  else {
    long len = potion_cp_strlen_utf8(str);
    if (len == PN_STR_LEN(self) && PN_INT(index) < len) {
      return PN_NUM(str[PN_INT(index)]);
    }
    else {
    slow:
      return PN_NUM(potion_utf8char_decode(
               &str[potion_utf8char_offset(str, PN_INT(index))]));
    }
  }
}

PN potion_byte_str(Potion *P, const char *str) {
  return potion_byte_str2(P, str, strlen(str));
}

PN potion_byte_str2(Potion *P, const char *str, size_t len) {
  vPN(Bytes) s = (struct PNBytes *)potion_bytes(P, len);
  PN_MEMCPY_N(s->chars, str, char, len);
  s->chars[len] = '\0';
  return (PN)s;
}

PN potion_bytes(Potion *P, size_t len) {
  size_t siz = BYTES_ALIGN(len + 1);
  vPN(Bytes) s = PN_ALLOC_N(PN_TBYTES, struct PNBytes, siz);
  s->siz = (PN_SIZE)siz;
  s->len = (PN_SIZE)len;
  return (PN)s;
}

///\memberof PNBytes
/// "clone" returns a copy of the byte buffer
///\return PNBytes
PN potion_bytes_clone(Potion *P, PN cl, PN self) {
  vPN(Bytes) b = (struct PNBytes *)potion_fwd(self);
  vPN(Bytes) s = PN_ALLOC_N(PN_TBYTES, struct PNBytes, b->siz);
  s->siz = b->siz;
  s->len = b->len;
  return (PN)s;
}

PN_SIZE pn_printf(Potion *P, PN bytes, const char *format, ...) {
  PN_SIZE len;
  va_list args;
  vPN(Bytes) s = (struct PNBytes *)potion_fwd(bytes);

  va_start(args, format);
  len = (PN_SIZE)vsnprintf(NULL, 0, format, args);
  va_end(args);

  if (s->len + len + 1 > s->siz) {
    size_t siz = BYTES_ALIGN(((s->len + len) * BYTES_FACTOR) + 1);
    PN_REALLOC(s, PN_TBYTES, struct PNBytes, siz);
    s->siz = (PN_SIZE)siz;
  }

  va_start(args, format);
  vsnprintf(s->chars + s->len, len + 1, format, args);
  va_end(args);

  s->len += len;
  return len;
}

void potion_bytes_obj_string(Potion *P, PN bytes, PN obj) {
  potion_bytes_append(P, 0, bytes, obj ? potion_send(obj, PN_string) : PN_STR(NIL_NAME));
}

///\memberof PNBytes
/// "append" method.
///\param str PNBytes or PNString
///\return PNBytes
PN potion_bytes_append(Potion *P, PN cl, PN self, PN str) {
  vPN(Bytes) s = (struct PNBytes *)potion_fwd(self);
  PN fstr = potion_fwd(str);
  PN_SIZE len = PN_STR_LEN(fstr);

  if (s->len + len + 1 > s->siz) {
    size_t siz = BYTES_ALIGN(((s->len + len) * BYTES_FACTOR) + 1);
    PN_REALLOC(s, PN_TBYTES, struct PNBytes, siz);
    s->siz = (PN_SIZE)siz;
  }

  PN_MEMCPY_N(s->chars + s->len, PN_STR_PTR(fstr), char, len);
  s->len += len;
  s->chars[s->len] = '\0';
  return self;
}

///\memberof PNBytes
/// "length" method. Number of bytes, not chars.
///\return PNInteger
static PN potion_bytes_length(Potion *P, PN cl, PN self) {
  PN str = potion_fwd(self);
  return PN_NUM(PN_STR_LEN(str));
}

///\memberof PNBytes
/// "string" method.
// TODO: ensure it's UTF-8 data
PN potion_bytes_string(Potion *P, PN cl, PN self) {
  PN exist;
  self = potion_fwd(self);
  exist = potion_lookup_strn(P, PN_STR_PTR(self), PN_STR_LEN(self));
  if (exist == PN_NIL) {
    PN_SIZE len = PN_STR_LEN(self);
    vPN(String) s = PN_ALLOC_N(PN_TSTRING, struct PNString, len + 1);
    s->len = len;
    PN_MEMCPY_N(s->chars, PN_STR_PTR(self), char, len + 1);
    exist = potion_add_str(P, (PN)s);
  }
  return exist;
}

///\memberof PNBytes
/// "print" method.
static PN potion_bytes_print(Potion *P, PN cl, PN self) {
  self = potion_fwd(self);
  if (fwrite(PN_STR_PTR(self), 1, PN_STR_LEN(self), stdout))
    return PN_STR0;
  else
    return PN_NIL;
}

///\memberof PNBytes
/// "each" method. call block on all bytes
///\param block=&
///\return PN_NIL
static PN potion_bytes_each(Potion *P, PN cl, PN self, PN block) {
  self = potion_fwd(self);
  char *s = PN_STR_PTR(self);
  int i;
  for (i = 0; i < PN_STR_LEN(self); i++)
    PN_CLOSURE_CALL2(P, block, P->lobby,
                     potion_byte_str2(P, &s[i], 1));
  return PN_NIL;
}

///\memberof PNBytes
/// type_call_is() for PNBytes. (?)
///\param index PNInteger
///\return PNString substring index .. index+1
static PN potion_bytes_at(Potion *P, PN cl, PN self, PN index) {
  char c;
  self = potion_fwd(self);
  index = PN_INT(index);
  if (index >= PN_STR_LEN(self) || (signed long)index < 0)
    return PN_NIL;
  c = PN_STR_PTR(self)[index];
  return potion_byte_str2(P, &c, 1);
}

/**\memberof PNString
  "cmp" a string to argument str, casted to a string
   \code "a" cmp "b" #=> -1 \endcode
   \code "a" cmp "a" #=>  0 \endcode
   \code "z" cmp "a" #=>  1 \endcode
 \param str PN string compared to
 \return PNInteger (positive, negative or 0)
 \sa potion_tuple_sort. */
static PN potion_str_cmp(Potion *P, PN cl, PN self, PN str) {
  int c = PN_IS_STR(str)
    ? strcmp(PN_STR_PTR(self), PN_STR_PTR(str))
    : strcmp(PN_STR_PTR(self), PN_STR_PTR(potion_send(PN_string, str)));
  return PN_NUM(c < 0 ? -1 : c > 0 ? 1 : 0);
}

void potion_str_hash_init(Potion *P) {
  P->strings = PN_CALLOC_N(PN_TSTRINGS, struct PNTable, 0);
}

/* byte oriented (ASCII-correct) String methods, self-chained: 'lc $x' */
static PN potion_str_lc(Potion *P, PN cl, PN self) {
  size_t i, n = PN_STR_LEN(self);
  char *b = malloc(n + 1);
  PN r;
  for (i = 0; i < n; i++) {
    char c = PN_STR_PTR(self)[i];
    b[i] = (c >= 'A' && c <= 'Z') ? c + 32 : c;
  }
  r = potion_str2(P, b, n); free(b); return r;
}
static PN potion_str_uc(Potion *P, PN cl, PN self) {
  size_t i, n = PN_STR_LEN(self);
  char *b = malloc(n + 1);
  PN r;
  for (i = 0; i < n; i++) {
    char c = PN_STR_PTR(self)[i];
    b[i] = (c >= 'a' && c <= 'z') ? c - 32 : c;
  }
  r = potion_str2(P, b, n); free(b); return r;
}
/* the characters backwards; a string that is not valid UTF-8 (pack output) is a byte string: its
 * bytes backwards (as length counts them) */
static PN potion_str_reverse(Potion *P, PN cl, PN self) {
  size_t i, n = PN_STR_LEN(self), s = 1;
  const unsigned char *c = (const unsigned char *)PN_STR_PTR(self);
  char *b = malloc(n + 1);
  PN r;
  if (!b) potion_allocation_error();
  for (i = 0; i < n && s; i += s) s = potion_utf8_seq(c, i, n);
  if (s) /* valid UTF-8: each sequence keeps its byte order */
    for (i = 0; i < n; i += s) { s = potion_utf8_seq(c, i, n); memcpy(b + n - i - s, c + i, s); }
  else
    for (i = 0; i < n; i++) b[i] = c[n - 1 - i];
  r = potion_str2(P, b, n); free(b); return r;
}
static PN potion_str_ucfirst(Potion *P, PN cl, PN self) {
  size_t n = PN_STR_LEN(self);
  char *b = malloc(n + 1);
  PN r;
  memcpy(b, PN_STR_PTR(self), n);
  if (n && b[0] >= 'a' && b[0] <= 'z') b[0] -= 32;
  r = potion_str2(P, b, n); free(b); return r;
}
static PN potion_str_lcfirst(Potion *P, PN cl, PN self) {
  size_t n = PN_STR_LEN(self);
  char *b = malloc(n + 1);
  PN r;
  memcpy(b, PN_STR_PTR(self), n);
  if (n && b[0] >= 'A' && b[0] <= 'Z') b[0] += 32;
  r = potion_str2(P, b, n); free(b); return r;
}

/* "ab" x 3 */
static PN potion_str_repeat(Potion *P, PN cl, PN self, PN count) {
  long i, c = PN_IS_NUM(count) ? (long)PN_DBL(count) : PN_IS_STR(count) ? strtol(PN_STR_PTR(count), NULL, 10) : count == PN_TRUE ? 1 : 0; /* "x" x "3", "x" x !!1 */
  size_t n = PN_STR_LEN(self);
  char *b;
  PN r;
  if (c <= 0 || n == 0) return PN_STR("");
  b = malloc(n * c + 1);
  for (i = 0; i < c; i++) memcpy(b + i * n, PN_STR_PTR(self), n);
  r = potion_str2(P, b, n * c); free(b); return r;
}

void potion_str_init(Potion *P) {
  PN str_vt = PN_VTABLE(PN_TSTRING);
  PN byt_vt = PN_VTABLE(PN_TBYTES);
  potion_type_call_is(P, str_vt, PN_FUNC(potion_str_at, 0));
  potion_method(str_vt, "eval", potion_str_eval, 0);
  potion_method(str_vt, "lc", potion_str_lc, 0);
  potion_method(str_vt, "ucfirst", potion_str_ucfirst, 0);
  potion_method(str_vt, "lcfirst", potion_str_lcfirst, 0);
  potion_method(str_vt, "repeat", potion_str_repeat, "count=o");
  potion_method(str_vt, "uc", potion_str_uc, 0);
  potion_method(str_vt, "reverse", potion_str_reverse, 0);
  potion_method(str_vt, "length", potion_str_length, 0);
  potion_method(str_vt, "size", potion_str_size, 0);
  potion_method(str_vt, "number", potion_str_number, 0);
  potion_method(str_vt, "print", potion_str_print, 0);
  potion_method(str_vt, "string", potion_str_string, 0);
  potion_method(str_vt, "clone", potion_str_clone, 0);
  potion_method(str_vt, "slice", potion_str_slice, "start=N|end=N");
  potion_method(str_vt, "bytes", potion_str_bytes, 0);
  potion_method(str_vt, "+", potion_str_add, "str=S");
  potion_method(str_vt, "ord", potion_str_ord, "|index=N");
  potion_method(str_vt, "cmp", potion_str_cmp, "str=o");
  
  potion_type_call_is(P, byt_vt, PN_FUNC(potion_bytes_at, 0));
  potion_method(byt_vt, "append", potion_bytes_append, "str=S");
  potion_method(byt_vt, "length", potion_bytes_length, 0);
  potion_method(byt_vt, "size", potion_str_size, 0);
  potion_method(byt_vt, "reverse", potion_str_reverse, 0); /* reverse(pack(..)): a byte buffer is not valid UTF-8, its bytes backwards */
  potion_method(byt_vt, "print", potion_bytes_print, 0);
  potion_method(byt_vt, "string", potion_bytes_string, 0);
  potion_method(byt_vt, "clone", potion_bytes_clone, 0);
  potion_method(byt_vt, "ord", potion_str_ord, 0);
  potion_method(byt_vt, "each", potion_bytes_each, "block=&");
}
