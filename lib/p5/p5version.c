/**\file lib/p5/p5version.c
  perl's version strings (the `version` module and `package NAME VERSION`): p5verscan(STR, STRICT) validates
  STR like perl's prescan_version (vutil.c) and gives the error text ("Invalid version format (..)"), "" when
  the string is a version; the version module in p5_builtin_mods (syn/syntax-p5.y) is built on it.

  (c) 2026 perl11.com */
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "p5.h"

/* the error of S as a strict (package NAME VERSION, is_strict) or lax (version->new, is_lax) version, else NULL */
static const char *p5_verscan_c(const char *s, int strict) {
  int qv = 0, saw_decimal = 0, alpha = 0;
  const char *d = s;
#define P5V_END(c) (!(c) || (c) == ';' || isspace((unsigned char)(c)) || (c) == '{' || (c) == '}')
  if (*d == 'v') { /* an explicit v-string */
    d++;
    if (isdigit((unsigned char)*d)) qv = 1;
    else return "Invalid version format (dotted-decimal versions require at least three parts)";
dotted:
    if (strict && d[0] == '0' && isdigit((unsigned char)d[1])) return "Invalid version format (no leading zeros)";
    while (isdigit((unsigned char)*d)) d++;
    if (*d == '.') { saw_decimal++; d++; }
    else if (strict) return "Invalid version format (dotted-decimal versions require at least three parts)";
    else goto finish;
    {
      int i = 0, j = 0;
      while (isdigit((unsigned char)*d)) {
        i++;
        while (isdigit((unsigned char)*d)) {
          d++; j++;
          if (strict && j > 3) return "Invalid version format (maximum 3 digits between decimals)";
        }
        if (*d == '_') {
          if (strict) return "Invalid version format (no underscores)";
          if (alpha) return "Invalid version format (multiple underscores)";
          d++;
          alpha = 1;
        } else if (*d == '.') {
          if (alpha) return "Invalid version format (underscores before decimal)";
          saw_decimal++;
          d++;
        } else if (!isdigit((unsigned char)*d)) break;
        j = 0;
      }
      if (strict && i < 2) return "Invalid version format (dotted-decimal versions require at least three parts)";
    }
  } else { /* a decimal version */
    if (strict) {
      if (*d == '.') return "Invalid version format (0 before decimal required)";
      if (*d == '0' && isdigit((unsigned char)d[1])) return "Invalid version format (no leading zeros)";
    }
    if (*d == '-') return "Invalid version format (negative version number)";
    while (isdigit((unsigned char)*d)) d++;
    if (*d == '.') { saw_decimal++; d++; }
    else if (P5V_END(*d)) {
      if (d == s) return "Invalid version format (version required)";
      goto finish;
    } else if (d == s) return "Invalid version format (non-numeric data)";
    else if (*d == '_') {
      if (strict) return "Invalid version format (no underscores)";
      if (isdigit((unsigned char)d[1])) return "Invalid version format (alpha without decimal)";
      return "Invalid version format (misplaced underscore)";
    } else return "Invalid version format (non-numeric data)";
    if (!isdigit((unsigned char)*d) && (strict || !P5V_END(*d))) return "Invalid version format (fractional part required)";
    while (isdigit((unsigned char)*d)) {
      d++;
      if (*d == '.' && isdigit((unsigned char)d[-1])) {
        if (alpha) return "Invalid version format (underscores before decimal)";
        if (strict) return "Invalid version format (dotted-decimal versions must begin with 'v')";
        d = s; /* again, as a dotted-decimal version */
        qv = 1;
        saw_decimal++;
        goto dotted;
      }
      if (*d == '_') {
        if (strict) return "Invalid version format (no underscores)";
        if (alpha) return "Invalid version format (multiple underscores)";
        if (!isdigit((unsigned char)d[1])) return "Invalid version format (misplaced underscore)";
        d++;
        alpha = 1;
      }
    }
  }
finish:
  (void)qv;
  while (isspace((unsigned char)*d)) d++;
  if (!isdigit((unsigned char)*d) && !(!*d || *d == ';' || *d == '{' || *d == '}')) return "Invalid version format (non-numeric data)";
  if (saw_decimal > 1 && d > s && d[-1] == '.') return "Invalid version format (trailing decimal)";
  return NULL;
#undef P5V_END
}

/* p5verscan(STR, STRICT): the error text, "" for a valid version */
static PN p5_verscan(Potion *P, PN cl, PN self, PN str, PN strict) {
  char buf[256];
  const char *e;
  PN s = str == PN_NIL ? PN_STR("") : p5_tostr(P, str);
  snprintf(buf, sizeof buf, "%s", PN_IS_STR(s) ? PN_STR_PTR(s) : "");
  e = p5_verscan_c(buf, PN_IS_INT(strict) ? PN_INT(strict) != 0 : PN_TEST(strict));
  return potion_str(P, e ? e : "");
}

void p5_version_init(Potion *P) {
  potion_method(P->lobby, "p5verscan", p5_verscan, "s=o,strict=o");
}
