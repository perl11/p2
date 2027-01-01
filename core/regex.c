/* PCRE2-backed regular expression support shared by p5 and p6 modes. */
#define PCRE2_CODE_UNIT_WIDTH 8
#define PCRE2_STATIC
#include <pcre2.h>

#include <ctype.h>
#include <strings.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "potion.h"
#include "table.h"

/* the number of substitutions made by the last String.subst / Regex.replace (p5 s/// value) */
long potion_regex_nsubst;
/* publish $` and $' after every match: they copy the subject, so an m//g loop over a long string is
 * quadratic. The p5 parser clears it for programs that never mention them (p2_parse) */
int potion_regex_prepost = 1;
void (*potion_regex_error_hook)(Potion *, const char *, PN, size_t);
/* the character offset of a byte offset in the subject of the previous match: m//g walks forward, so
 * counting on from the previous offset keeps @- / @+ linear */
static PN rx_cnt_subj;
static long rx_cnt_byte, rx_cnt_char;
static PN rx_valid_subj; /* the last subject that passed PCRE2's UTF-8 check (potion_regex_match_at) */
/* every match runs with a lower backtracking limit than PCRE2's 10 million: a nested quantifier that cannot
   match (re_tests: `.X(.+)+[X]` on 40 characters) is exponential without perl's super-linear cache, and gives up
   as "no match" (the answer perl finds) after about a tenth of a second instead of a second */
#define RX_MATCH_LIMIT 1000000
static pcre2_match_context *rx_limit_ctx;
/* the callout of the p5 matches ((?{ code }) blocks): a pattern with callouts is matched with it, on a copy of the
   subject (the code allocates, the collector moves strings) */
static potion_regex_callout_fn rx_p5_callout;
static Potion *rx_p5_P;
static pcre2_match_context *rx_p5_ctx;
static Potion *rx_mark_P;
static void rx_set_mark(const char *name, const char *v) { /* $main::REGMARK, $main::REGERROR: our variables of the program */
  Potion *P = rx_mark_P;
  PN k = potion_str(P, name);
  potion_define_global(P, k, v ? potion_str(P, v) : PN_STR0);
}
static int rx_p5_tramp(pcre2_callout_block *b, void *d) {
  if (b->mark) rx_set_mark("$main::REGMARK", (const char *)b->mark);
  return rx_p5_callout(rx_p5_P, (void *)b->subject, b->callout_string ? (const char *)b->callout_string : "", (long)b->start_match,
                       (long)b->current_position, (const size_t *)b->offset_vector, (int)b->capture_top);
}
static int rx_count_callout(pcre2_callout_enumerate_block *b, void *d) { (*(int *)d)++; return 0; }
void potion_regex_set_callout(Potion *P, potion_regex_callout_fn fn) { rx_p5_P = P; rx_p5_callout = fn; } /* set when a program has code blocks: no callout counting for the others */
/* the backtracking gave up (RX_MATCH_LIMIT): the DFA matcher, linear in the nesting of the quantifiers, still tells whether and
 * where the pattern matches. It has no groups ($1 .. stay undef) and takes the longest match; a pattern it does not
 * support (backreferences) is no match, as before */
static int rx_match_dfa(const pcre2_code *re, PCRE2_SPTR subj, PCRE2_SIZE len, PCRE2_SIZE off, uint32_t opts, pcre2_match_data *data) {
  int ws[2000], rc, i, n = (int)pcre2_get_ovector_count(data);
  PCRE2_SIZE *ov = pcre2_get_ovector_pointer(data);
  rc = pcre2_dfa_match(re, subj, len, off, opts, data, NULL, ws, 2000);
  if (rc < 0) return PCRE2_ERROR_NOMATCH;
  for (i = 2; i < 2 * n; i++) ov[i] = PCRE2_UNSET; /* (the shorter matches) */
  return 1;
}
static int rx_match1(const pcre2_code *re, PCRE2_SPTR subj, PCRE2_SIZE len, PCRE2_SIZE off, uint32_t opts,
                    pcre2_match_data *data, pcre2_match_context *mctx) {
  int rc;
  if (!mctx && rx_p5_callout) {
    int n = 0;
    pcre2_callout_enumerate(re, rx_count_callout, &n);
    if (n > 0) {
      char *copy = malloc(len + 1);
      if (!copy) potion_allocation_error();
      memcpy(copy, subj, len);
      copy[len] = 0;
      if (!rx_p5_ctx) {
        rx_p5_ctx = pcre2_match_context_create(NULL);
        pcre2_set_callout(rx_p5_ctx, rx_p5_tramp, NULL);
        pcre2_set_match_limit(rx_p5_ctx, RX_MATCH_LIMIT);
      }
      rx_p5_callout(rx_p5_P, NULL, "p5:begin", 0, 0, NULL, 0); /* the handler saves state ($^R) a failed match restores */
      rc = pcre2_match(re, (PCRE2_SPTR)copy, len, off, opts, data, rx_p5_ctx);
      rx_p5_callout(rx_p5_P, NULL, "p5:end", 0, 0, NULL, rc);
      free(copy);
      return rc == PCRE2_ERROR_MATCHLIMIT ? PCRE2_ERROR_NOMATCH : rc;
    }
  }
  if (!mctx) {
    if (!rx_limit_ctx) {
      rx_limit_ctx = pcre2_match_context_create(NULL);
      if (rx_limit_ctx) pcre2_set_match_limit(rx_limit_ctx, RX_MATCH_LIMIT);
    }
    mctx = rx_limit_ctx;
  } else pcre2_set_match_limit(mctx, RX_MATCH_LIMIT);
  rc = pcre2_match(re, subj, len, off, opts, data, mctx);
  return rc == PCRE2_ERROR_MATCHLIMIT ? rx_match_dfa(re, subj, len, off, opts, data) : rc;
}
static PN rx_cur_pat, rx_last_ok;
static int rx_match(const pcre2_code *re, PCRE2_SPTR subj, PCRE2_SIZE len, PCRE2_SIZE off, uint32_t opts,
                    pcre2_match_data *data, pcre2_match_context *mctx) {
  int rc = rx_match1(re, subj, len, off, opts, data, mctx);
#ifdef P2
  /* a pattern with backtracking verbs sets $REGMARK (the last name passed) or, when it fails, $REGERROR (the name of the verb
     that failed it, else 1) */
  const char *v;
  if (rx_mark_P && PN_SYNTAX(rx_mark_P) == MODE_P2 && rx_cur_pat && PN_IS_STR(rx_cur_pat) && (v = strstr(PN_STR_PTR(rx_cur_pat), "(*")) && v[2] && (isupper((unsigned char)v[2]) || v[2] == ':')) {
    const char *m = (const char *)pcre2_get_mark(data);
    char nm[256];
    if (m) snprintf(nm, sizeof nm, "%s", m);
    rx_set_mark("$main::REGMARK", rc >= 0 && m ? nm : NULL);
    rx_set_mark("$main::REGERROR", rc >= 0 ? NULL : m ? nm : "1");
  }
#endif
  return rc;
}
static long rx_chars(PN subject, long byte) {
  const char *t = PN_STR_PTR(subject);
  long k = 0, c = 0;
  if (subject == rx_cnt_subj && byte >= rx_cnt_byte) { k = rx_cnt_byte; c = rx_cnt_char; }
  for (; k < byte; k++) if ((((unsigned char)t[k]) & 0xC0) != 0x80) c++;
  rx_cnt_subj = subject; rx_cnt_byte = byte; rx_cnt_char = c;
  return c;
}
typedef struct {
  pcre2_code *code;
  uint32_t options;
} PNRegex;
static PNType regex_type;


static PN potion_regex_error(Potion *P, int code, PCRE2_SIZE offset) {
  PCRE2_UCHAR message[256];
  int len = pcre2_get_error_message(code, message, sizeof(message));
  if (len < 0)
    return potion_error(P, potion_str(P, "Invalid regular expression"),
                        0, 0, PN_NIL);
  return potion_error(P,
      potion_str_format(P, "Invalid regular expression at offset %lu: %s",
                        (unsigned long)offset, (char *)message),
      0, 0, PN_NIL);
}

static PN potion_regex_runtime_error(Potion *P, int code) {
  PCRE2_UCHAR message[256];
  int len = pcre2_get_error_message(code, message, sizeof(message));
  return potion_error(P,
      len < 0
        ? potion_str(P, "Regular expression operation failed")
        : potion_str_format(P, "Regular expression operation failed: %s",
                            (char *)message),
      0, 0, PN_NIL);
}

/* perl takes a '-' next to a class escape or a POSIX class in [..] as a literal ([a-\d], [\d-z],
 * [[:digit:]-z]); PCRE2 says "invalid range". The copy with such a '-' escaped, NULL if there is none */
static int rx_set_at(const char *p, size_t i, size_t n) {
  return i + 1 < n && ((p[i] == '\\' && strchr("dwshvDWSHVpP", p[i + 1])) || (p[i] == '[' && p[i + 1] == ':'));
}
static char *rx_fix_ranges(const char *p, size_t n, size_t *outn) {
  char *o = malloc(2 * n + 1);
  size_t i = 0, k = 0;
  int cls = 0, prevset = 0, changed = 0;
  if (!o) return NULL;
  while (i < n) {
    if (p[i] == '\\' && i + 1 < n) {
      int set = cls && strchr("dwshvDWSHVpP", p[i + 1]) != NULL;
      size_t j = i + 2;
      if ((p[i + 1] == 'p' || p[i + 1] == 'P' || p[i + 1] == 'x' || p[i + 1] == 'N' || p[i + 1] == 'o') && j < n && p[j] == '{')
        while (j < n && p[j - 1] != '}') j++;
      memcpy(o + k, p + i, j - i); k += j - i; i = j;
      prevset = set;
      continue;
    }
    if (!cls) {
      o[k++] = p[i];
      if (p[i] == '[') { cls = 1; i++; if (i < n && p[i] == '^') o[k++] = p[i++]; if (i < n && p[i] == ']') o[k++] = p[i++]; prevset = 0; continue; }
      i++;
      continue;
    }
    if (p[i] == '[' && i + 1 < n && p[i + 1] == ':') { /* [:name:] */
      const char *e = strstr(p + i + 2, ":]");
      size_t j = e && (size_t)(e - p) < n ? (size_t)(e - p) + 2 : i + 1;
      prevset = j > i + 1;
      memcpy(o + k, p + i, j - i); k += j - i; i = j;
      continue;
    }
    if (p[i] == ']') { cls = 0; o[k++] = p[i++]; continue; }
    if (p[i] == '-' && i + 1 < n && p[i + 1] != ']' && (prevset || rx_set_at(p, i + 1, n))) {
      o[k++] = '\\'; o[k++] = '-'; i++; changed = 1; prevset = 0;
      continue;
    }
    o[k++] = p[i++];
    prevset = 0;
  }
  if (!changed) { free(o); return NULL; }
  o[k] = 0;
  *outn = k;
  return o;
}

/* perl's charset modifiers (?d) (?u) (?l) and the no-ops p, o in an inline group: PCRE2 knows none of them (its \w is
 * Unicode already). (?aa) is its (?ar). The fixed copy, NULL if there is none */
static char *rx_fix_flags(const char *p, size_t n, size_t *outn) {
  char *o = malloc(n + 1);
  size_t i = 0, k = 0;
  int cls = 0, changed = 0;
  if (!o) return NULL;
  while (i < n) {
    if (p[i] == '\\' && i + 1 < n) { o[k++] = p[i++]; o[k++] = p[i++]; continue; }
    if (cls) { if (p[i] == ']') cls = 0; o[k++] = p[i++]; continue; }
    if (p[i] == '[') { cls = 1; o[k++] = p[i++]; if (i < n && p[i] == '^') o[k++] = p[i++]; if (i < n && p[i] == ']') o[k++] = p[i++]; continue; }
    if (p[i] == '(' && i + 1 < n && p[i + 1] == '?') {
      size_t j = i + 2;
      while (j < n && p[j] && strchr("dulapoimsxn^-", p[j])) j++;
      if (j < n && j > i + 2 && (p[j] == ')' || p[j] == ':')) { /* a flag group */
        size_t m, k0 = k;
        o[k++] = '('; o[k++] = '?';
        for (m = i + 2; m < j; m++) {
#if PCRE2_MAJOR > 10 || PCRE2_MINOR >= 43
          if (p[m] == 'a') {
            if (m > i + 2 && memchr(p + i + 2, 'a', m - i - 2)) { o[k++] = 'r'; changed = 1; } else o[k++] = 'a';
            continue;
          }
#endif
          if (strchr("dulapo", p[m])) { changed = 1; continue; }
          o[k++] = p[m];
        }
        if (k == k0 + 2 || (k == k0 + 3 && o[k - 1] == '-')) { /* nothing left: (?d) is no group, (?d:..) a plain one */
          k = k0;
          if (p[j] == ':') { o[k++] = '('; o[k++] = '?'; o[k++] = ':'; }
          i = j + 1;
          continue;
        }
        i = j;
        continue;
      }
    }
    o[k++] = p[i++];
  }
  if (!changed) { free(o); return NULL; }
  o[k] = 0;
  *outn = k;
  return o;
}

/* perl's references to groups the pattern does not have: (?(N)..) is a false condition, \NN beyond the number of
 * groups is an octal escape (\101). The copy, NULL if none */
static char *rx_fix_backrefs(const char *p, size_t n, size_t *outn) {
  char *o = malloc(n * 4 + 8);
  size_t i = 0, k = 0;
  long groups = 0;
  int cls = 0, changed = 0;
  if (!o) return NULL;
  for (i = 0; i < n; i++) { /* the capture groups */
    if (p[i] == '\\' && i + 1 < n) { i++; continue; }
    if (cls) { if (p[i] == ']') cls = 0; continue; }
    if (p[i] == '[') { cls = 1; if (i + 1 < n && p[i + 1] == '^') i++; if (i + 1 < n && p[i + 1] == ']') i++; continue; }
    if (p[i] == '(' && i + 2 < n && p[i + 1] == '?' && p[i + 2] == '(') { i += 2; continue; } /* (?(1).. : the condition is no group */
    if (p[i] == '(' && (i + 1 >= n || p[i + 1] != '?' || (i + 2 < n && (p[i + 2] == '<' || p[i + 2] == '\'' || p[i + 2] == 'P') &&
                         !(p[i + 2] == '<' && i + 3 < n && (p[i + 3] == '=' || p[i + 3] == '!')))))
      groups++;
  }
  cls = 0; i = 0;
  while (i < n) {
    if (cls) { if (p[i] == '\\' && i + 1 < n) o[k++] = p[i++]; else if (p[i] == ']') cls = 0; o[k++] = p[i++]; continue; }
    if (p[i] == '[') { cls = 1; o[k++] = p[i++]; if (i < n && p[i] == '^') o[k++] = p[i++]; if (i < n && p[i] == ']') o[k++] = p[i++]; continue; }
    if (p[i] == '\\' && i + 1 < n && p[i + 1] >= '1' && p[i + 1] <= '9') {
      size_t j = i + 1;
      long v = 0;
      while (j < n && isdigit((unsigned char)p[j])) v = v * 10 + (p[j++] - '0');
      if (v > groups && j - i > 2) { /* \10 and up; \1..\9 stay references (perl: "Reference to nonexistent group") */
        size_t m;
        int oct = 1;
        for (m = i + 1; m < j; m++) if (p[m] > '7') oct = 0;
        if (oct) { o[k++] = '\\'; o[k++] = 'o'; o[k++] = '{'; for (m = i + 1; m < j; m++) o[k++] = p[m]; o[k++] = '}'; i = j; changed = 1; continue; }
      }
      if (v > groups && p[i + 1] >= '8') { i++; while (i < j) o[k++] = p[i++]; changed = 1; continue; } /* \8, \87: the digits (perl) */
      while (i < j) o[k++] = p[i++];
      continue;
    }
    if (p[i] == '\\' && i + 1 < n) { o[k++] = p[i++]; o[k++] = p[i++]; continue; }
    if (p[i] == '(' && i + 3 < n && p[i + 1] == '?' && p[i + 2] == '(' && isdigit((unsigned char)p[i + 3])) {
      size_t j = i + 3;
      long v = 0;
      while (j < n && isdigit((unsigned char)p[j])) v = v * 10 + (p[j++] - '0');
      if (j < n && p[j] == ')' && v > groups) { memcpy(o + k, "(?(?!)", 6); k += 6; i = j + 1; changed = 1; continue; }
    }
    o[k++] = p[i++];
  }
  if (!changed) { free(o); return NULL; }
  o[k] = 0;
  *outn = k;
  return o;
}

/* X{5,2}: in perl a quantifier whose numbers are out of order never matches, PCRE2 refuses it. The copy with
 * X{0}(?!) for it, NULL if there is none */
static char *rx_fix_quant(const char *p, size_t n, size_t *outn) {
  char *o = malloc(n * 4 + 8);
  size_t i = 0, k = 0;
  int cls = 0, changed = 0;
  if (!o) return NULL;
  while (i < n) {
    if (p[i] == '\\' && i + 1 < n) { o[k++] = p[i++]; o[k++] = p[i++]; continue; }
    if (cls) { if (p[i] == ']') cls = 0; o[k++] = p[i++]; continue; }
    if (p[i] == '[') { cls = 1; o[k++] = p[i++]; if (i < n && p[i] == '^') o[k++] = p[i++]; if (i < n && p[i] == ']') o[k++] = p[i++]; continue; }
    if (p[i] == '{' && i + 1 < n && isdigit((unsigned char)p[i + 1])) {
      size_t j = i + 1;
      long a = 0, b = 0;
      while (j < n && isdigit((unsigned char)p[j])) a = a * 10 + (p[j++] - '0');
      if (j < n && p[j] == ',' && j + 1 < n && isdigit((unsigned char)p[j + 1])) {
        j++;
        while (j < n && isdigit((unsigned char)p[j])) b = b * 10 + (p[j++] - '0');
        if (j < n && p[j] == '}' && b < a) { memcpy(o + k, "{0}(?!)", 7); k += 7; i = j + 1; changed = 1; continue; }
      }
    }
    o[k++] = p[i++];
  }
  if (!changed) { free(o); return NULL; }
  o[k] = 0;
  *outn = k;
  return o;
}

/* case insensitive perl: a letter sequence matches the one character that folds to it and the other way round (ss and \xdf,
 * ff fi fl ffi ffl st and their ligatures), [[:lower:]] and [[:upper:]] match either case. PCRE2 folds single characters only.
 * The copy with alternations, NULL if the pattern has none of them. CI: /i; the groups' own i flags are followed. */
static const struct { const char *s, *alt; } rx_folds[] = {
  { "ffi", "ffi|\xef\xac\x83|\xef\xac\x80i|f\xef\xac\x81" }, { "ffl", "ffl|\xef\xac\x84|\xef\xac\x80l|f\xef\xac\x82" },
  { "sst", "sst|\xc3\x9ft|s\xef\xac\x85|s\xef\xac\x86" },
  { "ff", "ff|\xef\xac\x80" }, { "fi", "fi|\xef\xac\x81" }, { "fl", "fl|\xef\xac\x82" }, { "st", "st|\xef\xac\x85|\xef\xac\x86" },
  { "ss", "ss|\xc3\x9f|\xe1\xba\x9e" },
  { "\xc3\x9f", "ss|\xc3\x9f|\xe1\xba\x9e" }, { "\xe1\xba\x9e", "ss|\xc3\x9f|\xe1\xba\x9e" },
  { "\xef\xac\x80", "ff|\xef\xac\x80" }, { "\xef\xac\x81", "fi|\xef\xac\x81" }, { "\xef\xac\x82", "fl|\xef\xac\x82" },
  { "\xef\xac\x83", "ffi|\xef\xac\x83" }, { "\xef\xac\x84", "ffl|\xef\xac\x84" },
  { "\xef\xac\x85", "st|\xef\xac\x85|\xef\xac\x86" }, { "\xef\xac\x86", "st|\xef\xac\x85|\xef\xac\x86" }, { NULL, NULL } };
static char *rx_fix_folds(const char *p, size_t n, int ci, size_t *outn) {
  char *o = malloc(n * 12 + 64), stk[64];
  size_t i = 0, k = 0;
  int cls = 0, changed = 0, d = 0, aa = 0;
  if (!o) return NULL;
  while (i < n) {
    if (p[i] == '\\' && i + 1 < n) {
      if (ci && !aa && !cls && i + 3 < n && !strncasecmp(p + i + 1, "xdf", 3)) { memcpy(o + k, "(?:ss|\xc3\x9f|\xe1\xba\x9e)", 12); k += 12; i += 4; changed = 1; continue; }
      if (p[i + 1] == 'Q') { while (i < n && !(p[i] == '\\' && i + 1 < n && p[i + 1] == 'E')) o[k++] = p[i++]; continue; }
      o[k++] = p[i++]; o[k++] = p[i++]; continue;
    }
    if (cls) {
      if (ci && p[i] == '[' && i + 8 < n && (!strncmp(p + i, "[:lower:]", 9) || !strncmp(p + i, "[:upper:]", 9))) {
        memcpy(o + k, "\\p{L&}", 6); k += 6; i += 9; changed = 1; continue;
      }
      if (p[i] == '[' && i + 1 < n && p[i + 1] == ':') { while (i < n && p[i] != ']') o[k++] = p[i++]; if (i < n) o[k++] = p[i++]; continue; }
      if (p[i] == ']') cls = 0;
      o[k++] = p[i++]; continue;
    }
    if (p[i] == '[') { cls = 1; o[k++] = p[i++]; if (i < n && p[i] == '^') o[k++] = p[i++]; if (i < n && p[i] == ']') o[k++] = p[i++]; continue; }
    if (p[i] == ')') { if (d > 0) ci = stk[--d]; o[k++] = p[i++]; continue; }
    if (p[i] == '(') {
      size_t j = i + 2;
      int on = ci, neg = 0;
      if (i + 2 < n && p[i + 1] == '?' && (p[i + 2] == '#' || p[i + 2] == 'C' || p[i + 2] == '<' || p[i + 2] == 'P' || p[i + 2] == '\'' || p[i + 2] == '&')) {
        int lk = p[i + 2] == '<' && i + 3 < n && (p[i + 3] == '=' || p[i + 3] == '!'); /* a lookbehind has a fixed length: as it is */
        size_t e = i;
        int lv = 0;
        if (p[i + 2] == '#' || p[i + 2] == 'C' || p[i + 2] == '&') { while (e < n && p[e] != ')') e++; e++; }
        else if (lk) { do { if (p[e] == '\\') e++; else if (p[e] == '(') lv++; else if (p[e] == ')') lv--; e++; } while (e < n && lv); }
        else { while (e < n && p[e] != '>' && p[e] != '\'' && p[e] != ')' && p[e] != '=') e++; if (e < n && p[e] == ')') e++; else { if (d >= 64) { free(o); return NULL; } stk[d++] = (char)ci; if (e < n) e++; } }
        while (i < e && i < n) o[k++] = p[i++];
        continue;
      }
      if (d >= 64) { free(o); return NULL; }
      if (i + 1 < n && p[i + 1] == '?') {
        for (; j < n && p[j] && strchr("dulapoimsxn^-r", p[j]); j++) {
          if (p[j] == '^') on = 0;
          else if (p[j] == '-') neg = 1;
          else if (p[j] == 'i') on = !neg;
          else if (p[j] == 'r' || (p[j] == 'a' && j + 1 < n && p[j + 1] == 'a')) aa = 1;
        }
        if (j < n && p[j] == ')') { while (i <= j) o[k++] = p[i++]; ci = on; continue; } /* (?i): to the end of the group */
        stk[d++] = (char)ci;
        if (j < n && p[j] == ':') { while (i <= j) o[k++] = p[i++]; ci = on; continue; }
      } else stk[d++] = (char)ci;
      o[k++] = p[i++];
      continue;
    }
    if (ci && !aa) {
      int f;
      size_t l = 0, m;
      for (f = 0; rx_folds[f].s; f++) {
        l = strlen(rx_folds[f].s);
        if (i + l > n) continue;
        for (m = 0; m < l && tolower((unsigned char)p[i + m]) == (unsigned char)rx_folds[f].s[m]; m++) ;
        if (m == l && !((unsigned char)p[i] < 0x80 && i + l < n && strchr("*+?{", p[i + l]))) break; /* ss+ is s and s+ */
      }
      if (rx_folds[f].s) {
        size_t al = strlen(rx_folds[f].alt);
        memcpy(o + k, "(?:", 3); memcpy(o + k + 3, rx_folds[f].alt, al); k += 3 + al; o[k++] = ')';
        i += l; changed = 1;
        continue;
      }
    }
    o[k++] = p[i++];
  }
  if (!changed) { free(o); return NULL; }
  o[k] = 0;
  *outn = k;
  return o;
}
static int rx_may_fold(const char *p, size_t n, uint32_t options) { /* cheap: is there an i flag and one of the sequences? */
  size_t i;
  int ci = (options & PCRE2_CASELESS) != 0, hit = 0;
  for (i = 0; i + 1 < n && !(ci && hit); i++) {
    int c = tolower((unsigned char)p[i]), c2 = tolower((unsigned char)p[i + 1]);
    if (c == '(' && c2 == '?') { size_t j = i + 2; while (j < n && p[j] && strchr("dulapoimsxn^-r", p[j])) if (p[j++] == 'i') ci = 1; }
    else if ((c == 'f' && (c2 == 'f' || c2 == 'i' || c2 == 'l')) || (c == 's' && (c2 == 's' || c2 == 't')) || (c == 0xC3 && c2 == 0x9F) ||
             (c == '\\' && c2 == 'x' && i + 3 < n && !strncasecmp(p + i + 2, "df", 2)) || (c == 0xEF && (c2 == 0xAC)) || (c == 0xE1 && c2 == 0xBA) || (c == ':' && (c2 == 'l' || c2 == 'u'))) hit = 1;
  }
  return ci && hit;
}

/* the pattern being compiled, and the last one that matched: perl's empty pattern // is the last
   successful pattern (potion_regex_last, the p5 match natives) */
PN potion_regex_last(void) { return rx_last_ok; }
static pcre2_code *potion_regex_compile_code(Potion *P, PN pattern,
                                              uint32_t options, PN *error) {
  int code;
  PCRE2_SIZE offset;
  pcre2_code *regex;

  if (!PN_IS_STR(pattern)) {
    *error = potion_type_error(P, pattern);
    return NULL;
  }
  if (!rx_cur_pat) { rx_cur_pat = rx_last_ok = PN_NIL; potion_gc_root(P, &rx_cur_pat); potion_gc_root(P, &rx_last_ok); }
  rx_cur_pat = pattern;
#ifdef P2
  if (PN_SYNTAX(P) == MODE_P2 && strstr(PN_STR_PTR(pattern), "{L_}")) { /* \p{L_}: perl's other name of \p{L&} */
    char *c = strdup(PN_STR_PTR(pattern)), *q = c;
    if (!c) potion_allocation_error();
    while ((q = strstr(q, "{L_}"))) q[2] = '&';
    pattern = potion_str2(P, c, PN_STR_LEN(pattern));
    free(c);
  }
  if (PN_SYNTAX(P) == MODE_P2) { /* (?aa) / (?aia): PCRE2 takes it for (?a) */
    const char *s = PN_STR_PTR(pattern), *q = s;
    while ((q = strstr(q, "(?"))) {
      int a = 0;
      for (q += 2; *q && strchr("dulapoimsxn^-", *q); q++) a += *q == 'a';
      if (a > 1 && (*q == ')' || *q == ':')) {
        size_t fn;
        char *f = rx_fix_flags(s, PN_STR_LEN(pattern), &fn);
        if (f) { pattern = potion_str2(P, f, fn); free(f); }
        break;
      }
    }
  }
  if (PN_SYNTAX(P) == MODE_P2 && rx_may_fold(PN_STR_PTR(pattern), PN_STR_LEN(pattern), options)) {
    size_t fn;
    char *f = rx_fix_folds(PN_STR_PTR(pattern), PN_STR_LEN(pattern), (options & PCRE2_CASELESS) != 0, &fn);
    if (f) {
      regex = pcre2_compile((PCRE2_SPTR)f, fn, options | PCRE2_UTF | PCRE2_UCP | PCRE2_DUPNAMES, &code, &offset, NULL);
      if (!regex) { /* (perl's flags (?u) ..) */
        size_t gn;
        char *g = rx_fix_flags(f, fn, &gn);
        if (g) { regex = pcre2_compile((PCRE2_SPTR)g, gn, options | PCRE2_UTF | PCRE2_UCP | PCRE2_DUPNAMES, &code, &offset, NULL); free(g); }
      }
      free(f);
      if (regex) return regex;
    }
  }
#endif
  regex = pcre2_compile((PCRE2_SPTR)PN_STR_PTR(pattern), PN_STR_LEN(pattern),
                        options | PCRE2_UTF | PCRE2_UCP | PCRE2_DUPNAMES, /* perl allows (?<A>..)..(?<A>..) */
                        &code, &offset, NULL);
  if (regex == NULL && (code == PCRE2_ERROR_CLASS_INVALID_RANGE || code == PCRE2_ERROR_INVALID_AFTER_PARENS_QUERY ||
                        code == PCRE2_ERROR_BAD_SUBPATTERN_REFERENCE || code == PCRE2_ERROR_QUANTIFIER_OUT_OF_ORDER)) {
    /* perl syntax PCRE2 rejects: a fixed copy, maybe twice (both kinds) */
    char *cur = NULL;
    size_t cn = PN_STR_LEN(pattern);
    int code2 = code, tries;
    PCRE2_SIZE off2;
    for (tries = 0; tries < 4 && regex == NULL; tries++) {
      size_t fn;
      const char *src = cur ? cur : PN_STR_PTR(pattern);
      char *fixed = code2 == PCRE2_ERROR_CLASS_INVALID_RANGE ? rx_fix_ranges(src, cn, &fn)
                  : code2 == PCRE2_ERROR_INVALID_AFTER_PARENS_QUERY ? rx_fix_flags(src, cn, &fn)
                  : code2 == PCRE2_ERROR_BAD_SUBPATTERN_REFERENCE ? rx_fix_backrefs(src, cn, &fn)
                  : code2 == PCRE2_ERROR_QUANTIFIER_OUT_OF_ORDER ? rx_fix_quant(src, cn, &fn) : NULL;
      if (!fixed) break;
      free(cur);
      cur = fixed; cn = fn;
      regex = pcre2_compile((PCRE2_SPTR)cur, cn, options | PCRE2_UTF | PCRE2_UCP | PCRE2_DUPNAMES, &code2, &off2, NULL);
    }
    if (cur && regex == NULL) { code = code2; offset = off2 > PN_STR_LEN(pattern) ? PN_STR_LEN(pattern) : off2; } /* the error behind the fixed one */
    free(cur);
  }
  if (regex == NULL) {
    if (potion_regex_error_hook) {
      PCRE2_UCHAR message[256];
      if (pcre2_get_error_message(code, message, sizeof(message)) >= 0)
        potion_regex_error_hook(P, (const char *)message, pattern, (size_t)offset);
    }
    *error = potion_regex_error(P, code, offset);
  }
  return regex;
}

/* Perl's $&, $`, $' and $1..$n: a successful match publishes $&, $` and $' as
 * lobby globals and all groups as ONE tuple global "@^M" (index N = $N, 0 = $&);
 * the p5 grammar compiles $N to an element read of it, so any number of groups
 * works without creating globals at runtime. A failed match leaves them
 * untouched, like Perl. */
static void potion_regex_publish(Potion *P, PN subject, pcre2_code *code, pcre2_match_data *data,
                                 int rc) {
  PCRE2_SIZE *ovector = pcre2_get_ovector_pointer(data);
  /* subject is on the C stack, so the collector does not move it: PN_STR_PTR(subject) is re-read after
   * every allocation and the text is not copied (a copy made every match of m//g quadratic) */
  size_t len = PN_STR_LEN(subject);
  long i, n = rc > 0 ? rc : 1;
  if (rx_cur_pat) rx_last_ok = rx_cur_pat;
  PN val, groups;

  groups = PN_TUP0();
  for (i = 0; i < n; i++) {
    if (ovector[2 * i] != PCRE2_UNSET)
      val = potion_str2(P, PN_STR_PTR(subject) + ovector[2 * i],
                        ovector[2 * i + 1] - ovector[2 * i]);
    else
      val = PN_NIL;
    groups = PN_PUSH(groups, val);
  }
  potion_define_global(P, potion_str(P, "@^M"), groups);
  { /* @- and @+ (character offsets), %+ (named groups, the leftmost set one of a name) and %- (all the
     * groups of each name, an array: perl's match variables */
    PN starts = PN_TUP0(), ends = PN_TUP0(), names = potion_table_empty(P), allnames = potion_table_empty(P);
    uint32_t count = 0, entry = 0;
    PCRE2_SPTR tab = NULL;
    long k, a0 = rx_chars(subject, (long)ovector[0]);
    for (i = 0; i < n; i++) {
      long a, b;
      const char *text = PN_STR_PTR(subject);
      if (ovector[2 * i] == PCRE2_UNSET) { starts = PN_PUSH(starts, PN_NIL); ends = PN_PUSH(ends, PN_NIL); continue; }
      if ((long)ovector[2 * i] >= (long)ovector[0])
        for (a = a0, k = (long)ovector[0]; k < (long)ovector[2 * i]; k++) { if ((((unsigned char)text[k]) & 0xC0) != 0x80) a++; }
      else
        for (a = 0, k = 0; k < (long)ovector[2 * i]; k++) { if ((((unsigned char)text[k]) & 0xC0) != 0x80) a++; }   /* a group in a lookbehind */
      for (b = a; k < (long)ovector[2 * i + 1]; k++) if ((((unsigned char)text[k]) & 0xC0) != 0x80) b++;
      starts = PN_PUSH(starts, PN_NUM(a)); ends = PN_PUSH(ends, PN_NUM(b));
    }
    potion_define_global(P, potion_str(P, "@-"), starts);
    potion_define_global(P, potion_str(P, "@+"), ends);
    pcre2_pattern_info(code, PCRE2_INFO_NAMECOUNT, &count);
    if (count) {
      pcre2_pattern_info(code, PCRE2_INFO_NAMEENTRYSIZE, &entry);
      pcre2_pattern_info(code, PCRE2_INFO_NAMETABLE, &tab);
      for (k = 0; k < (long)count; k++) {
        PCRE2_SPTR e = tab + k * entry;
        int g = (e[0] << 8) | e[1];
        PN nm = potion_str(P, (const char *)e + 2), all, cur;
        PN v = g < n && ovector[2 * g] != PCRE2_UNSET ? PN_TUPLE_AT(groups, g) : PN_NIL;
        /* the name table is sorted by name, duplicates in group order */
        if (v != PN_NIL && potion_table_at(P, PN_NIL, names, nm) == PN_NIL)
          potion_table_put(P, PN_NIL, names, nm, v);
        cur = potion_table_at(P, PN_NIL, allnames, nm);
        all = PN_PUSH(PN_IS_TUPLE(cur) ? cur : PN_TUP0(), v);
        potion_table_put(P, PN_NIL, allnames, nm, all);
      }
    }
    potion_define_global(P, potion_str(P, "%+"), names);
    potion_define_global(P, potion_str(P, "%-"), allnames);
  }
  potion_define_global(P, potion_str(P, "$&"), PN_TUPLE_AT(groups, 0));
  { /* $+: the highest group that took part, $^N: the group that closed last (the outer one of two ending together) */
    long hi = 0, last = 0;
    for (i = 1; i < n; i++)
      if (ovector[2 * i] != PCRE2_UNSET) {
        hi = i;
        if (!last || ovector[2 * i + 1] > ovector[2 * last + 1]) last = i;
      }
    potion_define_global(P, potion_str(P, "$+"), hi ? PN_TUPLE_AT(groups, hi) : PN_NIL);
    potion_define_global(P, potion_str(P, "$^N"), last ? PN_TUPLE_AT(groups, last) : PN_NIL);
  }
  if (potion_regex_prepost) {
    potion_define_global(P, potion_str(P, "$`"),
                         potion_str2(P, PN_STR_PTR(subject), ovector[0]));
    potion_define_global(P, potion_str(P, "$'"),
                         potion_str2(P, PN_STR_PTR(subject) + ovector[1], len - ovector[1]));
  }
#ifdef P2
  { /* ${^PREMATCH} ${^MATCH} ${^POSTMATCH}: only after a /p (marked "(?#p)" by the p5 parser) or (?p) match, else undef */
    static int rx_p_set;
    int pm = 0;
    if (rx_cur_pat && PN_IS_STR(rx_cur_pat)) {
      const char *pp = PN_STR_PTR(rx_cur_pat);
      size_t pl = PN_STR_LEN(rx_cur_pat), k;
      for (k = 0; k + 3 < pl && !pm; k++)
        if (pp[k] == '(' && pp[k + 1] == '?' && (pp[k + 2] == 'p' || (pp[k + 2] == '#' && pp[k + 3] == 'p'))) pm = 1;
    }
    if (pm || rx_p_set) {
      potion_define_global(P, potion_str(P, "$^PREMATCH"), pm ? potion_str2(P, PN_STR_PTR(subject), ovector[0]) : PN_NIL);
      potion_define_global(P, potion_str(P, "$^MATCH"), pm ? PN_TUPLE_AT(groups, 0) : PN_NIL);
      potion_define_global(P, potion_str(P, "$^POSTMATCH"), pm ? potion_str2(P, PN_STR_PTR(subject) + ovector[1], len - ovector[1]) : PN_NIL);
      rx_p_set = pm;
    }
  }
#endif
}

static PN potion_regex_run_match(Potion *P, pcre2_code *regex, PN subject) {
  pcre2_match_data *data;
  int rc;

  if (!PN_IS_STR(subject) && subject != PN_NIL) subject = potion_send(subject, PN_string); /* numbers, references */
  if (!PN_IS_STR(subject))
    return potion_type_error(P, subject);
  data = pcre2_match_data_create_from_pattern(regex, NULL);
  if (data == NULL)
    return potion_error(P, potion_str(P, "Unable to allocate regex match data"),
                        0, 0, PN_NIL);
  rc = rx_match(regex, (PCRE2_SPTR)PN_STR_PTR(subject), PN_STR_LEN(subject),
                   0, 0, data, NULL);
  if (rc >= 0)
    potion_regex_publish(P, subject, regex, data, rc);
  pcre2_match_data_free(data);
  if (rc >= 0)
    return PN_TRUE;
  if (rc == PCRE2_ERROR_NOMATCH)
    return PN_FALSE;
  return potion_regex_runtime_error(P, rc);
}

static PNRegex *potion_compiled_regex(Potion *P, PN self, PN *error) {
  PN storage;
  PNRegex *regex;
  if (!PN_IS_PTR(self) || PN_VTYPE(self) != regex_type) {
    *error = potion_type_error(P, self);
    return NULL;
  }
  storage = ((struct PNObject *)potion_fwd(self))->ivars[0];
  if (!PN_IS_PTR(storage) || PN_VTYPE(storage) != PN_TUSER) {
    *error = potion_error(P, potion_str(P, "Invalid compiled regular expression"),
                          0, 0, PN_NIL);
    return NULL;
  }
  regex = (PNRegex *)PN_DATA(potion_fwd(storage));
  if (regex->code == NULL) {
    *error = potion_error(P, potion_str(P, "Regular expression is closed"),
                          0, 0, PN_NIL);
    return NULL;
  }
  return regex;
}

/* Regex.compile(pattern, options) returns a persistent compiled expression.
 * options is the raw PCRE2 compile-option bitmask; UTF and UCP remain enabled
 * for compatibility with String.match and String.captures. */
static PN potion_compiled_regex_compile(Potion *P, PN cl, PN self,
                                         PN pattern, PN options) {
  PN object, storage;
  PNRegex *compiled;
  PN error = PN_NIL;
  double raw;
  uint32_t flags;
  pcre2_code *code;

  PN_CHECK_NUM(options);
  raw = PN_DBL(options);
  if (raw < 0 || raw > UINT32_MAX || raw != (double)(uint32_t)raw)
    return potion_error(P, potion_str(P, "Regex options must be a uint32"),
                        0, 0, PN_NIL);
  flags = (uint32_t)raw;
  code = potion_regex_compile_code(P, pattern, flags, &error);
  if (code == NULL)
    return error;

  storage = (PN)potion_data_alloc(P, sizeof(PNRegex));
  compiled = (PNRegex *)PN_DATA(storage);
  compiled->code = code;
  compiled->options = flags;
  object = (PN)PN_ALLOC_N(regex_type, struct PNObject, sizeof(PN));
  storage = potion_fwd(storage);
  ((struct PNObject *)object)->ivars[0] = storage;
  PN_TOUCH(object);
  return object;
}

static PN potion_compiled_regex_match(Potion *P, PN cl, PN self, PN subject) {
  PN error = PN_NIL;
  PNRegex *regex = potion_compiled_regex(P, self, &error);
  return regex == NULL ? error : potion_regex_run_match(P, regex->code, subject);
}

/* Replace the first (or with PCRE2_SUBSTITUTE_GLOBAL every) match. Returns
 * subject itself when nothing matched. Replacement syntax is PCRE2's: $1,
 * ${1}, $0 for the whole match. */
static pcre2_match_context *rx_sub_ctx;
static PCRE2_SIZE rx_sub_start;
static int rx_sub_last(pcre2_substitute_callout_block *b, void *d) { *(PCRE2_SIZE *)d = b->ovector[0]; return 0; }
static PN potion_regex_substitute(Potion *P, pcre2_code *code, PN subject,
                                  PN replacement, uint32_t flags) {
  pcre2_match_data *data;
  PCRE2_UCHAR *output;
  PCRE2_SIZE capacity, length;
  int rc;

  if (!PN_IS_STR(subject) && subject != PN_NIL) subject = potion_send(subject, PN_string); /* numbers, references */
  if (!PN_IS_STR(subject))
    return potion_type_error(P, subject);
  if (!PN_IS_STR(replacement))
    return potion_type_error(P, replacement);

  data = pcre2_match_data_create_from_pattern(code, NULL);
  if (data == NULL)
    return potion_error(P, potion_str(P, "Unable to allocate regex match data"),
                        0, 0, PN_NIL);
  capacity = PN_STR_LEN(subject) + PN_STR_LEN(replacement) + 1;
  output = malloc(capacity);
  if (output == NULL) {
    pcre2_match_data_free(data);
    return potion_error(P, potion_str(P, "Unable to allocate regex output"),
                        0, 0, PN_NIL);
  }

  if (!rx_sub_ctx) { /* the start of the last substituted match: s///g publishes that match */
    rx_sub_ctx = pcre2_match_context_create(NULL);
    if (rx_sub_ctx) pcre2_set_substitute_callout(rx_sub_ctx, rx_sub_last, &rx_sub_start);
  }
  rx_sub_start = PCRE2_UNSET;
  for (;;) {
    length = capacity;
    rc = pcre2_substitute(code,
        (PCRE2_SPTR)PN_STR_PTR(subject), PN_STR_LEN(subject), 0,
        flags | PCRE2_SUBSTITUTE_OVERFLOW_LENGTH, data, rx_sub_ctx,
        (PCRE2_SPTR)PN_STR_PTR(replacement), PN_STR_LEN(replacement),
        output, &length);
    if (rc != PCRE2_ERROR_NOMEMORY)
      break;
    capacity = length + 1;
    {
      PCRE2_UCHAR *larger = realloc(output, capacity);
      if (larger == NULL) {
        free(output);
        pcre2_match_data_free(data);
        return potion_error(P, potion_str(P, "Unable to grow regex output"),
                            0, 0, PN_NIL);
      }
      output = larger;
    }
  }

  potion_regex_nsubst = rc > 0 ? rc : 0;
  if (rc > 0 && !(flags & PCRE2_SUBSTITUTE_GLOBAL)) /* s/// sets $& $1 .. like a match */
    potion_regex_publish(P, subject, code, data, (int)pcre2_get_ovector_count(data));
  else if (rc > 0 && rx_sub_start != PCRE2_UNSET) { /* s///g: the last match (matched again from its start) */
    int rc2 = rx_match(code, (PCRE2_SPTR)PN_STR_PTR(subject), PN_STR_LEN(subject), rx_sub_start, 0, data, NULL);
    if (rc2 > 0) potion_regex_publish(P, subject, code, data, rc2);
  }
  pcre2_match_data_free(data);
  if (rc == PCRE2_ERROR_NOMATCH) {
    free(output);
    return subject;
  }
  if (rc < 0) {
    free(output);
    return potion_regex_runtime_error(P, rc);
  }
  {
    PN result = potion_str2(P, (char *)output, length);
    free(output);
    return result;
  }
}


static PN potion_compiled_regex_replace(Potion *P, PN cl, PN self,
                                         PN subject, PN replacement) {
  PN error = PN_NIL;
  PNRegex *regex = potion_compiled_regex(P, self, &error);
  if (regex == NULL)
    return error;
  return potion_regex_substitute(P, regex->code, subject, replacement, 0);
}

/* String#subst(pattern, replacement, global): backs p5 s/pattern/repl/[g]. */
static PN potion_regex_subst(Potion *P, PN cl, PN subject, PN pattern,
                             PN replacement, PN global) {
  PN error = PN_NIL, result;
  pcre2_code *code = potion_regex_compile_code(P, pattern, 0, &error);
  if (code == NULL)
    return error;
  result = potion_regex_substitute(P, code, subject, replacement,
                                   PN_TEST(global) ? PCRE2_SUBSTITUTE_GLOBAL : 0);
  pcre2_code_free(code);
  return result;
}

static PN potion_compiled_regex_options(Potion *P, PN cl, PN self) {
  PN error = PN_NIL;
  PNRegex *regex = potion_compiled_regex(P, self, &error);
  return regex == NULL ? error : PN_NUM(regex->options);
}

/* The GC has no native-resource finalizers. close permits deterministic
 * release for applications that compile an unbounded number of patterns. */
static PN potion_compiled_regex_close(Potion *P, PN cl, PN self) {
  PN error = PN_NIL;
  PNRegex *regex = potion_compiled_regex(P, self, &error);
  if (regex == NULL)
    return error;
  pcre2_code_free(regex->code);
  regex->code = NULL;
  return self;
}

PN potion_regex_match(Potion *P, PN cl, PN subject, PN pattern) {
  PN error = PN_NIL;
  pcre2_code *regex = potion_regex_compile_code(P, pattern, 0, &error);
  PN result;
  if (regex == NULL)
    return error;
  result = potion_regex_run_match(P, regex, subject);
  pcre2_code_free(regex);
  return result;
}

PN potion_regex_captures(Potion *P, PN cl, PN subject, PN pattern) {
  PN error = PN_NIL;
  PN captures = PN_TUP0();
  pcre2_code *regex;
  pcre2_match_data *data;
  PCRE2_SIZE *ovector;
  int rc, i;

  if (!PN_IS_STR(subject) && subject != PN_NIL) subject = potion_send(subject, PN_string); /* numbers, references */
  if (!PN_IS_STR(subject))
    return potion_type_error(P, subject);
  regex = potion_regex_compile_code(P, pattern, 0, &error);
  if (regex == NULL)
    return error;
  data = pcre2_match_data_create_from_pattern(regex, NULL);
  if (data == NULL) {
    pcre2_code_free(regex);
    return potion_error(P, potion_str(P, "Unable to allocate regex match data"),
                        0, 0, PN_NIL);
  }
  rc = rx_match(regex, (PCRE2_SPTR)PN_STR_PTR(subject), PN_STR_LEN(subject),
                   0, 0, data, NULL);
  if (rc >= 0) {
    ovector = pcre2_get_ovector_pointer(data);
    for (i = 0; i < rc; i++) {
      if (ovector[2 * i] == PCRE2_UNSET)
        captures = PN_PUSH(captures, PN_NIL);
      else
        captures = PN_PUSH(captures,
            potion_str2(P, PN_STR_PTR(subject) + ovector[2 * i],
                        ovector[2 * i + 1] - ovector[2 * i]));
    }
  } else if (rc != PCRE2_ERROR_NOMATCH) {
    captures = potion_regex_runtime_error(P, rc);
  }
  pcre2_match_data_free(data);
  pcre2_code_free(regex);
  return captures;
}

/// All successive non-overlapping matches of PATTERN in SUBJECT (at most LIMIT,
/// 0 = all): a tuple of (start, end, group1, group2, ...) tuples, offsets in bytes,
/// unset groups are nil. An empty match advances by one UTF-8 character.
PN potion_regex_all(Potion *P, PN cl, PN subject, PN pattern, PN limit) {
  PN error = PN_NIL;
  PN all = PN_TUP0();
  pcre2_code *regex;
  pcre2_match_data *data;
  PCRE2_SIZE *ovector, off = 0, len;
  long max = PN_IS_INT(limit) ? PN_INT(limit) : 0, found = 0;
  int rc, i;

  if (!PN_IS_STR(subject) && subject != PN_NIL) subject = potion_send(subject, PN_string); /* numbers, references */
  if (!PN_IS_STR(subject))
    return potion_type_error(P, subject);
  regex = potion_regex_compile_code(P, pattern, 0, &error);
  if (regex == NULL)
    return error;
  data = pcre2_match_data_create_from_pattern(regex, NULL);
  if (data == NULL) {
    pcre2_code_free(regex);
    return potion_error(P, potion_str(P, "Unable to allocate regex match data"),
                        0, 0, PN_NIL);
  }
  len = PN_STR_LEN(subject);
  uint32_t mopts = 0;
  while (off <= len && (max <= 0 || found < max)) {
    PN rec;
    rc = rx_match(regex, (PCRE2_SPTR)PN_STR_PTR(subject), len, off, mopts, data, NULL);
    if (rc < 0) {
      if (rc != PCRE2_ERROR_NOMATCH) all = potion_regex_runtime_error(P, rc);
      break;
    }
    ovector = pcre2_get_ovector_pointer(data);
    rec = PN_PUSH(PN_PUSH(PN_TUP0(), PN_NUM((long)ovector[0])), PN_NUM((long)ovector[1]));
    /* every group has a slot, also the trailing ones that did not participate (rc stops
     * at the highest matched group) */
    for (i = 1; i < (int)pcre2_get_ovector_count(data); i++) {
      if (i >= rc || ovector[2 * i] == PCRE2_UNSET)
        rec = PN_PUSH(rec, PN_NIL);
      else
        rec = PN_PUSH(rec, potion_str2(P, PN_STR_PTR(subject) + ovector[2 * i],
                                       ovector[2 * i + 1] - ovector[2 * i]));
    }
    all = PN_PUSH(all, rec);
    found++;
    off = ovector[1];
    /* after an empty match the next one may not be empty at the same place (perl: "123x" =~ /(\d*|x)/g
       finds "x" there), but may start at it */
    mopts = ovector[1] == ovector[0] ? PCRE2_NOTEMPTY_ATSTART : 0;
    if (mopts && off >= len) break;
  }
  pcre2_match_data_free(data);
  pcre2_code_free(regex);
  return all;
}

/// SUBJECT.match_at(PATTERN, OFFSET): match from the byte offset OFFSET: the tuple (start, end,
/// group1, ...) with nil for unset groups, else nil. A match publishes $&, $1.. like String.match.
static PN rx_match_at(Potion *P, PN subject, PN pattern, PN off, uint32_t xopts);
PN potion_regex_match_at(Potion *P, PN cl, PN subject, PN pattern, PN off) { return rx_match_at(P, subject, pattern, off, 0); }
/** match_at_ne: match_at that does not take an empty match at the offset itself (the //g step after an empty match) */
PN potion_regex_match_at_ne(Potion *P, PN cl, PN subject, PN pattern, PN off) {
  return rx_match_at(P, subject, pattern, off, PCRE2_NOTEMPTY_ATSTART);
}
static PN rx_match_at(Potion *P, PN subject, PN pattern, PN off, uint32_t xopts) {
  PN error = PN_NIL, rec = PN_NIL;
  pcre2_code *regex;
  pcre2_match_data *data;
  PCRE2_SIZE *ovector, o = PN_IS_INT(off) && PN_INT(off) > 0 ? (PCRE2_SIZE)PN_INT(off) : 0;
  int rc, i;

  if (!PN_IS_STR(subject) && subject != PN_NIL) subject = potion_send(subject, PN_string);
  if (!PN_IS_STR(subject))
    return potion_type_error(P, subject);
  if (o > PN_STR_LEN(subject)) return PN_NIL;
  regex = potion_regex_compile_code(P, pattern, 0, &error);
  if (regex == NULL)
    return error;
  data = pcre2_match_data_create_from_pattern(regex, NULL);
  if (data == NULL) {
    pcre2_code_free(regex);
    return potion_error(P, potion_str(P, "Unable to allocate regex match data"), 0, 0, PN_NIL);
  }
  /* PCRE2 checks the whole subject for valid UTF-8 on every call: an m//g loop over a long string was
   * quadratic. A subject that passed once (the previous one) is matched without the check */
  rc = rx_match(regex, (PCRE2_SPTR)PN_STR_PTR(subject), PN_STR_LEN(subject), o,
                   (subject == rx_valid_subj ? PCRE2_NO_UTF_CHECK : 0) | xopts, data, NULL);
  if (rc >= 0 || rc == PCRE2_ERROR_NOMATCH) rx_valid_subj = subject;
  if (rc >= 0) {
    ovector = pcre2_get_ovector_pointer(data);
    potion_regex_publish(P, subject, regex, data, rc);
    rec = PN_PUSH(PN_PUSH(PN_TUP0(), PN_NUM((long)ovector[0])), PN_NUM((long)ovector[1]));
    for (i = 1; i < (int)pcre2_get_ovector_count(data); i++) {
      if (i >= rc || ovector[2 * i] == PCRE2_UNSET) rec = PN_PUSH(rec, PN_NIL);
      else rec = PN_PUSH(rec, potion_str2(P, PN_STR_PTR(subject) + ovector[2 * i],
                                          ovector[2 * i + 1] - ovector[2 * i]));
    }
  } else if (rc != PCRE2_ERROR_NOMATCH) {
    rec = potion_regex_runtime_error(P, rc);
  }
  pcre2_match_data_free(data);
  pcre2_code_free(regex);
  return rec;
}

struct rx_callout_ctx { Potion *P; potion_regex_callout_fn fn; void *data; };
static int rx_callout_tramp(pcre2_callout_block *b, void *d) {
  struct rx_callout_ctx *c = (struct rx_callout_ctx *)d;
  return c->fn(c->P, c->data, b->callout_string ? (const char *)b->callout_string : "", (long)b->start_match,
               (long)b->current_position, (const size_t *)b->offset_vector, (int)b->capture_top);
}

/** a match of pattern in subject from byte offset off: the byte offsets (start, end, start1, end1, ..; nil for an
    unset group), nil when there is none, or an error. A successful match publishes the match variables like
    the other matches. fn (may be NULL) is called for the callouts of the pattern, (?C"tag"): 0 continues the
    match, 1 fails at that point. A callout may allocate and the collector move the subject, so with fn the
    subject is matched as a copy (the offsets are the same). */
PN potion_regex_exec(Potion *P, PN subject, PN pattern, long off, potion_regex_callout_fn fn, void *fndata) {
  PN error = PN_NIL, rec = PN_NIL;
  pcre2_code *regex;
  pcre2_match_data *data;
  pcre2_match_context *mctx = NULL;
  struct rx_callout_ctx ctx;
  PCRE2_SIZE *ovector, len;
  char *copy = NULL;
  int rc, i;

  if (!PN_IS_STR(subject) && subject != PN_NIL) subject = potion_send(subject, PN_string);
  if (!PN_IS_STR(subject))
    return potion_type_error(P, subject);
  len = PN_STR_LEN(subject);
  if (off < 0 || (PCRE2_SIZE)off > len) return PN_NIL;
  regex = potion_regex_compile_code(P, pattern, 0, &error);
  if (regex == NULL)
    return error;
  data = pcre2_match_data_create_from_pattern(regex, NULL);
  if (data == NULL) {
    pcre2_code_free(regex);
    return potion_error(P, potion_str(P, "Unable to allocate regex match data"), 0, 0, PN_NIL);
  }
  if (fn) {
    copy = malloc(len + 1);
    if (!copy) potion_allocation_error();
    memcpy(copy, PN_STR_PTR(subject), len + 1);
    ctx.P = P; ctx.fn = fn; ctx.data = fndata;
    mctx = pcre2_match_context_create(NULL);
    pcre2_set_callout(mctx, rx_callout_tramp, &ctx);
  }
  rc = rx_match(regex, (PCRE2_SPTR)(copy ? copy : PN_STR_PTR(subject)), len, (PCRE2_SIZE)off, 0, data, mctx);
  if (rc >= 0) {
    int n;
    ovector = pcre2_get_ovector_pointer(data);
    n = (int)pcre2_get_ovector_count(data);
    potion_regex_publish(P, subject, regex, data, rc);
    rec = PN_TUP0();
    for (i = 0; i < n; i++) {
      if (i >= rc || ovector[2 * i] == PCRE2_UNSET) rec = PN_PUSH(PN_PUSH(rec, PN_NIL), PN_NIL);
      else rec = PN_PUSH(PN_PUSH(rec, PN_NUM((long)ovector[2 * i])), PN_NUM((long)ovector[2 * i + 1]));
    }
  } else if (rc != PCRE2_ERROR_NOMATCH) {
    rec = potion_regex_runtime_error(P, rc);
  }
  if (mctx) pcre2_match_context_free(mctx);
  free(copy);
  pcre2_match_data_free(data);
  pcre2_code_free(regex);
  return rec;
}

void potion_regex_init(Potion *P) {
  rx_mark_P = P;
  potion_gc_root(P, &rx_cnt_subj); /* kept alive, so its address is not reused by another string */
  potion_gc_root(P, &rx_valid_subj);
  { /* pre-create the match variables so a match only updates existing keys */
#ifdef P2
    potion_define_global(P, potion_str(P, "$main::REGMARK"), PN_NIL);
    potion_define_global(P, potion_str(P, "$main::REGERROR"), PN_NIL);
#endif
    potion_define_global(P, potion_str(P, "$&"), PN_NIL);
    potion_define_global(P, potion_str(P, "$`"), PN_NIL);
    potion_define_global(P, potion_str(P, "$'"), PN_NIL);
    potion_define_global(P, potion_str(P, "@^M"), PN_TUP0());
    potion_define_global(P, potion_str(P, "@-"), PN_TUP0());
    potion_define_global(P, potion_str(P, "@+"), PN_TUP0());
    potion_define_global(P, potion_str(P, "%+"), potion_table_empty(P));
    potion_define_global(P, potion_str(P, "%-"), potion_table_empty(P));
    potion_define_global(P, potion_str(P, "$*MATCH"), PN_NIL); /* p6 $/, set by grammar parse and actions */
  }
  PN str_vt = PN_VTABLE(PN_TSTRING);
  PN regex_vt = potion_class(P, PN_NIL, PN_VTABLE(PN_TOBJECT),
                             PN_TUP(PN_STR("_data")));
  regex_type = potion_class_type(P, regex_vt);

  potion_define_global(P, potion_str(P, "Regex"), regex_vt);
  potion_class_method(regex_vt, "compile", potion_compiled_regex_compile,
                      "pattern=S,options=N");
  potion_method(regex_vt, "match", potion_compiled_regex_match, "subject=S");
  potion_method(regex_vt, "replace", potion_compiled_regex_replace,
                "subject=S,replacement=S");
  potion_method(regex_vt, "options", potion_compiled_regex_options, 0);
  potion_method(regex_vt, "close", potion_compiled_regex_close, 0);

  potion_method(str_vt, "match", potion_regex_match, "pattern=S");
  potion_method(str_vt, "subst", potion_regex_subst,
                "pattern=S,replacement=S,global=o");
  potion_method(str_vt, "captures", potion_regex_captures, "pattern=S");
  potion_method(str_vt, "match_at", potion_regex_match_at, "pattern=S,offset=N");
  potion_method(str_vt, "match_at_ne", potion_regex_match_at_ne, "pattern=S,offset=N");
}
