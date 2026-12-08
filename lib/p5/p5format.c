/**\file lib/p5/p5format.c
  p5 formats: `format NAME = .. .`, `write`, `formline`, `$^A`.

  The parser rewrites a format declaration (p5_expand_formats in syn/syntax-p5.y) into
  `p5format("NAME", sub { .. })`: the closure formats one picture line at a time with
  p5formline(PICTURE, [ARGS]) and returns the text. p5formline returns the tuple
  (text, rest of the 1st ^ field, rest of the 2nd ^ field, ..): the closure stores the
  rests back into the ^ field variables. `write` calls the format of the handle
  (`$~`, else the handle name) and prints the text; the NAME_TOP format is printed
  before the first write to a handle.

  Fields: @<<< @>>> @||| (text, the first line of the value), @##.## @0#.## (numbers,
  blank for undef, ### on overflow), @* (the value, multi-line), ^<<< (as many words as fit,
  the rest goes back), ^* (one line), a trailing `...` on a ^ field (shown when text is
  left), `~` (the line is dropped when every field is empty), `~~` (the caller repeats the
  line while the fields have text). Trailing spaces of a line are removed, as perl does.

  (c) 2026 perl11.com */
#include "p5.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct p5fb { char *b; size_t n, cap; };
static void fb_add(struct p5fb *o, const char *s, size_t n) {
  if (o->n + n + 1 > o->cap) {
    size_t nc = o->cap ? o->cap : 128;
    while (o->n + n + 1 > nc) nc *= 2;
    o->b = realloc(o->b, nc);
    o->cap = nc;
  }
  memcpy(o->b + o->n, s, n);
  o->n += n;
  o->b[o->n] = 0;
}
static void fb_pad(struct p5fb *o, long n) { while (n-- > 0) fb_add(o, " ", 1); }

/* the number of UTF-8 characters of s[0..n) and the byte length of its first `chars` characters */
static long u8_len(const char *s, long n) { long c = 0, i; for (i = 0; i < n; i++) if (((unsigned char)s[i] & 0xc0) != 0x80) c++; return c; }
static long u8_bytes(const char *s, long n, long chars) {
  long i = 0, c = 0;
  while (i < n) {
    if (((unsigned char)s[i] & 0xc0) != 0x80) { if (c == chars) break; c++; }
    i++;
  }
  return i;
}
/* a malloc'ed copy of the string value of v (NULL for undef) */
static char *fv_str(Potion *P, PN v, long *len) {
  PN s;
  char *r;
  if (v == PN_NIL || v == PN_P5NOARG) { *len = 0; return NULL; }
  s = p5_tostr(P, v);
  if (!PN_IS_STR(s)) { *len = 0; return NULL; }
  *len = PN_STR_LEN(s);
  r = malloc(*len + 1);
  memcpy(r, PN_STR_PTR(s), *len);
  r[*len] = 0;
  return r;
}
static void fb_just(struct p5fb *o, const char *s, long n, long w, char kind) {
  long c = u8_len(s, n), lpad = 0;
  if (c > w) { n = u8_bytes(s, n, w); c = w; }
  if (kind == '>') lpad = w - c;
  else if (kind == '|') lpad = (w - c) / 2;
  fb_pad(o, lpad);
  fb_add(o, s, n);
  fb_pad(o, w - c - lpad);
}

/* the formatted picture (one or more lines) with the values of args; *rests gets the remaining
 * text of every ^ field. Returns the text, "" for a ~ line whose fields are all empty */
/* SAME[k] (from the format rewrite): the earlier ^ field whose argument is the same variable as that of the k-th ^ field,
 * or -1; such a field gets what the earlier one left (`$t, $t` on one line) */
static PN p5_formline_run(Potion *P, const char *pic, long plen, PN args, PN *rests, int nl, const int *same, int nsame) {
  struct p5fb out = {0, 0, 0}, line = {0, 0, 0};
  long i = 0, ai = 0, nargs = PN_IS_TUPLE(args) ? (long)PN_TUPLE_LEN(args) : 0;
  int tilde = 0, anytext = 0, nfields = 0, ncaret = 0;
  PN r;
  *rests = PN_TUP0();
  while (i <= plen) {
    char ch = i < plen ? pic[i] : '\n';
    if (ch == '\n') { /* the end of a picture line: drop trailing spaces; a ~ line with empty fields goes away */
      if (i == plen && !nl) { /* formline without a newline: the text as it is */
        if (!(tilde && nfields && !anytext) && line.b) fb_add(&out, line.b, line.n);
        break;
      }
      while (line.n > 0 && line.b[line.n - 1] == ' ') line.n--;
      if (!(tilde && nfields && !anytext)) { if (line.b) fb_add(&out, line.b, line.n); fb_add(&out, "\n", 1); }
      line.n = 0; tilde = 0; anytext = 0; nfields = 0;
      i++;
      if (i >= plen) break;
      continue;
    }
    if (ch == '~') { tilde = 1; fb_add(&line, " ", 1); i++; continue; }
    if (ch != '@' && ch != '^') { fb_add(&line, &pic[i], 1); i++; continue; }
    {
      int caret = ch == '^';
      long j = i + 1, w, dec = -1, slen = 0;
      char kind = '<', zero = 0, *s;
      PN v = ai < nargs ? PN_TUPLE_AT(args, ai) : PN_NIL;
      ai++;
      if (caret && ncaret < nsame && same[ncaret] >= 0 && same[ncaret] < (int)PN_TUPLE_LEN(*rests)) v = PN_TUPLE_AT(*rests, same[ncaret]);
      if (caret) ncaret++;
      nfields++;
      if (pic[j] == '*' && j < plen) { kind = '*'; j++; }
      else if (j < plen && (pic[j] == '<' || pic[j] == '>' || pic[j] == '|')) { kind = pic[j]; while (j < plen && pic[j] == kind) j++; }
      else if (j < plen && (pic[j] == '#' || pic[j] == '.' || (pic[j] == '0' && j + 1 < plen && (pic[j + 1] == '#' || pic[j + 1] == '.')))) {
        kind = '#';
        if (pic[j] == '0') { zero = 1; j++; }
        while (j < plen && pic[j] == '#') j++;
        if (j + 1 < plen && pic[j] == '.' && pic[j + 1] == '#') { j++; dec = 0; while (j < plen && pic[j] == '#') { j++; dec++; } }
        else if (j < plen && pic[j] == '.') { j++; dec = -2; } /* @###. : a number with its point, no decimals */
      }
      w = j - i;
      i = j;
      s = fv_str(P, v, &slen);
      if (kind == '#') {
        char buf[128];
        if (s && slen) {
          double d = PN_IS_INT(v) ? (double)PN_INT(v) : PN_IS_DBL(v) ? PN_DBL(v) : strtod(s, NULL);
          int k = dec == -2 ? snprintf(buf, sizeof buf, zero ? "%#0*.0f" : "%#*.0f", (int)w, d)
                            : snprintf(buf, sizeof buf, zero ? "%0*.*f" : "%*.*f", (int)w, (int)(dec < 0 ? 0 : dec), d);
          if (k > w || k < 0) { memset(buf, '#', w); buf[w] = 0; }
          fb_add(&line, buf, strlen(buf));
          anytext = 1;
        } else fb_pad(&line, w);
        if (caret) *rests = PN_PUSH(*rests, v);
      } else if (kind == '*') {
        long n = slen;
        if (caret) { /* ^*: one line */
          long e = 0;
          while (e < slen && s[e] != '\n') e++;
          n = e;
          *rests = PN_PUSH(*rests, s ? (e < slen ? PN_STRN(s + e + 1, slen - e - 1) : PN_STR("")) : PN_NIL);
        } else if (n > 0 && s[n - 1] == '\n') n--;
        if (n) { fb_add(&line, s, n); anytext = 1; }
      } else if (!caret) { /* @<<< @>>> @|||: the first line of the value */
        long n = 0;
        while (n < slen && s[n] != '\n') n++;
        if (n) anytext = 1;
        fb_just(&line, s ? s : "", n, w, kind);
      } else { /* ^<<<: the words that fit, the rest goes back */
        long n = 0, take, rest, lim, cut = -1, k;
        int dots = i + 2 < plen && pic[i] == '.' && pic[i + 1] == '.' && pic[i + 2] == '.';
        while (n < slen && s[n] != '\n' && s[n] != '\r') n++; /* the first line of the text */
        long cw = w + (dots ? 3 : 0);                    /* the dots count for the chop, as in perl */
        lim = u8_bytes(s ? s : "", n, cw);
        if (u8_len(s ? s : "", n) <= cw) take = n;       /* all of it fits */
        else {
          for (k = 0; k <= lim && k < n; k++) if (s[k] == ' ' || s[k] == '\t' || s[k] == '-') cut = s[k] == '-' ? k + 1 : k;
          take = cut > 0 && cut <= lim ? cut : lim;
        }
        rest = take;
        while (rest < slen && (s[rest] == ' ' || s[rest] == '\t')) rest++;
        if (rest < slen && (s[rest] == '\n' || s[rest] == '\r') && rest == n) { rest++; if (s[rest - 1] == '\r' && rest < slen && s[rest] == '\n') rest++; }
        { long t = take; while (t > 0 && (s[t - 1] == ' ' || s[t - 1] == '\t')) t--; take = t; }
        if (take) anytext = 1;
        if (dots) {
          i += 3;
          if (rest < slen) { fb_just(&line, s, take, w, kind); fb_add(&line, "...", 3); } /* the first w characters and ... */
          else fb_just(&line, s ? s : "", take, cw, kind);
        } else fb_just(&line, s ? s : "", take, w, kind);
        *rests = PN_PUSH(*rests, s ? PN_STRN(s + rest, slen - rest) : PN_NIL);
      }
      free(s);
    }
  }
  r = out.b ? PN_STRN(out.b, out.n) : PN_STR("");
  free(out.b);
  free(line.b);
  return r;
}

static PN p5_pic_copy(Potion *P, PN pic, char **c, long *n) {
  pic = p5_tostr(P, pic);
  *n = PN_IS_STR(pic) ? PN_STR_LEN(pic) : 0;
  *c = malloc(*n + 1);
  if (*n) memcpy(*c, PN_STR_PTR(pic), *n);
  (*c)[*n] = 0;
  return pic;
}

/**\memberof Lobby
  p5formline(PICTURE, [ARGS], SAME): (text, rests of the ^ fields..); SAME is "i,j,..": per ^ field the earlier ^ field
  with the same argument variable, or -1 */
static PN p5_formline(Potion *P, PN cl, PN self, PN pic, PN args, PN same) {
  char *c;
  long n;
  PN rests, text, out;
  PN_SIZE k;
  int sm[64], ns = 0;
  if (PN_IS_STR(same)) {
    const char *s = PN_STR_PTR(same);
    while (*s && ns < 64) { sm[ns++] = (int)strtol(s, (char **)&s, 10); if (*s == ',') s++; else break; }
  }
  p5_pic_copy(P, pic, &c, &n);
  text = p5_formline_run(P, c, n, args, &rests, 1, sm, ns);
  free(c);
  out = PN_TUP(text);
  for (k = 0; k < PN_TUPLE_LEN(rests); k++) out = PN_PUSH(out, PN_TUPLE_AT(rests, k));
  return out;
}

/**\memberof Lobby
  formline(PICTURE, LIST): appends the formatted text to $^A, true */
static PN p5_formline_acc(Potion *P, PN cl, PN self, PN pic, PN args) {
  char *c;
  long n;
  PN rests, text, acc;
  p5_pic_copy(P, pic, &c, &n);
  /* formline's picture keeps its own newlines: a picture without one is a part of a line */
  if (n && c[n - 1] == '\n') text = p5_formline_run(P, c, n - 1, args, &rests, 1, NULL, 0);
  else text = p5_formline_run(P, c, n, args, &rests, 0, NULL, 0);
  free(c);
  acc = potion_send(P->lobby, PN_STR("$^A"));
  { long an = PN_IS_STR(acc) ? PN_STR_LEN(acc) : 0, tn = PN_STR_LEN(text);
    char *b = malloc(an + tn + 1);
    if (an) memcpy(b, PN_STR_PTR(acc), an);
    memcpy(b + an, PN_STR_PTR(text), tn);
    acc = PN_STRN(b, an + tn);
    free(b); }
  potion_define_global(P, PN_STR("$^A"), acc);
  return PN_NUM(1);
}

static PN p5_formats;  /* name -> closure */
static PN p5_fmt_tops; /* the handles that got their top of form */

/**\memberof Lobby
  p5format(NAME, CLOSURE): declares the format NAME */
static PN p5_format(Potion *P, PN cl, PN self, PN name, PN code) {
  potion_table_put(P, PN_NIL, p5_formats, name, code);
  return PN_NIL;
}

static PN p5_fmt_get(Potion *P, PN name) {
  PN f = potion_table_at(P, PN_NIL, p5_formats, name);
  if (f == PN_NIL && PN_IS_STR(name) && PN_STR_LEN(name) > 6 && !strncmp(PN_STR_PTR(name), "main::", 6))
    f = potion_table_at(P, PN_NIL, p5_formats, PN_STRN(PN_STR_PTR(name) + 6, PN_STR_LEN(name) - 6));
  return f;
}

static PN p5_fmt_vt; /* *NAME{FORMAT}: the format as a value (ivar: the closure) */
PN p5_format_slot(Potion *P, PN qn) {
  PN f = p5_fmt_get(P, qn), o;
  if (f == PN_NIL) return PN_NIL;
  o = potion_object_new(P, PN_NIL, p5_fmt_vt);
  ((struct PNObject *)o)->ivars[0] = f;
  PN_TOUCH(o);
  return o;
}
/* *NAME = *OTHER{FORMAT}: 1 when V is such a format value */
int p5_format_assign(Potion *P, PN qn, PN v) {
  const char *n;
  if (!(PN_IS_PTR(v) && PN_TYPE(v) == potion_class_type(P, p5_fmt_vt))) return 0;
  n = PN_STR_PTR(qn);
  if (!strncmp(n, "main::", 6)) n += 6;
  potion_table_put(P, PN_NIL, p5_formats, potion_str(P, n), ((struct PNObject *)v)->ivars[0]);
  return 1;
}
static void p5_fmt_out(Potion *P, PN fh, PN text) {
  if (!PN_IS_STR(text) || PN_STR_LEN(text) == 0) return;
  if (fh == PN_NIL) {
    char *c = malloc(PN_STR_LEN(text) + 1);
    long n = PN_STR_LEN(text);
    memcpy(c, PN_STR_PTR(text), n);
    if (!p5_sel_out(P, c, n)) fwrite(c, 1, n, stdout), fflush(stdout);
    free(c);
  } else potion_send(fh, PN_STR("p5print"), text);
}

static PN p5_fmt_active = PN_NIL; /* the format running now */
static PN p5_fh_names; /* handle => the bareword name it was selected by (p5fhname) */
/**\memberof Lobby
  p5fhname(NAME, FH): select(FH) remembers the name of the handle; the handle */
static PN p5_fhname(Potion *P, PN cl, PN self, PN name, PN fh) {
  if (PN_IS_PTR(fh) && PN_VTYPE(fh) == PN_TFILE && PN_IS_STR(name)) potion_table_put(P, PN_NIL, p5_fh_names, fh, name);
  potion_define_global(P, PN_STR("$P5::SELNAME_NEXT"), name); /* select() takes it: a handle that is not open yet has its name too */
  return fh;
}
/* the bareword name a handle was selected or written by, or nil */
PN p5_fh_name_of(Potion *P, PN fh) { return p5_fh_names == PN_NIL ? PN_NIL : potion_table_at(P, PN_NIL, p5_fh_names, fh); }
/* PRE NAME POST as an interned string; NAME is copied first: a GC string moves when the result is allocated
 * (potion_str_format re-reads its %s arguments after its allocation) */
static PN p5_fmt_cat(Potion *P, const char *pre, PN name, const char *post) {
  char buf[512];
  snprintf(buf, sizeof buf, "%s%.*s%s", pre, PN_IS_STR(name) ? (int)PN_STR_LEN(name) : 0, PN_IS_STR(name) ? PN_STR_PTR(name) : "", post);
  return potion_str(P, buf);
}
/**\memberof Lobby
  write / write FH: the format of the handle ($~, else its name, else the name of the selected handle), after NAME_TOP the first time */
static PN p5_write_fmt(Potion *P, PN cl, PN self, PN name, PN fh) {
  PN sel, f, top, key, tn;
  if (fh == PN_P5NOARG) fh = PN_NIL;
  if (name == PN_P5NOARG) name = PN_NIL;
  if (PN_IS_STR(name) && !(PN_IS_PTR(fh) && PN_VTYPE(fh) == PN_TFILE)) return PN_FALSE; /* write FH of an unopened handle */
  if (PN_IS_STR(name)) { /* write FH: the $~ / $^ of FH (p5_handle_fmt, lib/p5/p5file.c) */
    PN hk = potion_str(P, PN_STR_PTR(name));
    potion_table_put(P, PN_NIL, p5_fh_names, fh, hk);
    sel = p5_handle_fmt(P, hk, 0);
    tn = p5_handle_fmt(P, hk, 1);
  } else {
    sel = potion_send(P->lobby, PN_STR("$~"));
    tn = potion_send(P->lobby, PN_STR("$^"));
  }
  if (PN_IS_STR(sel) && PN_STR_LEN(sel)) name = sel;
  if (!PN_IS_STR(name)) {
    PN s = fh != PN_NIL ? fh : potion_send(P->lobby, PN_STR("*P5::SELECTED"));
    if (PN_IS_PTR(s) && PN_VTYPE(s) == PN_TFILE) name = potion_table_at(P, PN_NIL, p5_fh_names, s);
    if (!PN_IS_STR(name) && fh == PN_NIL) {
      name = potion_send(P->lobby, PN_STR("$P5::SELNAME"));
      if (PN_IS_STR(name)) { /* select(FH) before open(FH, ..): the handle FH is now */
        PN g = potion_send(P->lobby, p5_fmt_cat(P, "*", name, ""));
        if (PN_IS_PTR(g) && PN_VTYPE(g) == PN_TFILE) fh = g;
      }
    }
  }
  if (!PN_IS_STR(name)) name = PN_STR("STDOUT");
  f = p5_fmt_get(P, name);
  if (f == PN_NIL) {
    PN die = potion_bind(P, P->lobby, PN_STR("die"));
    PN argv[2] = { P->lobby, p5_fmt_cat(P, "Undefined format \"", name, "\" called") };
    if (die != PN_NIL) potion_call(P, die, 2, argv);
    return PN_NIL;
  }
  key = fh == PN_NIL ? PN_STR("") : fh;
  if (potion_table_at(P, PN_NIL, p5_fmt_tops, key) == PN_NIL) {
    potion_table_put(P, PN_NIL, p5_fmt_tops, key, PN_TRUE);
    top = p5_fmt_get(P, PN_IS_STR(tn) && PN_STR_LEN(tn) ? tn : p5_fmt_cat(P, "", name, "_TOP"));
    if (top != PN_NIL) p5_fmt_out(P, fh, potion_call(P, top, 1, &P->lobby));
  }
  if (f == p5_fmt_active) return PN_FALSE; /* the format writes its own handle (perl uses the handle's new format) */
  { PN old = p5_fmt_active, text;
    p5_fmt_active = f;
    text = potion_call(P, f, 1, &P->lobby);
    p5_fmt_active = old;
    if (!PN_IS_STR(text)) return PN_FALSE; /* `return` in the arguments: nothing is written */
    p5_fmt_out(P, fh, text); }
  return PN_NUM(1);
}

void p5_format_init(Potion *P) {
  p5_formats = potion_table_empty(P);
  potion_gc_root(P, &p5_formats);
  potion_gc_root(P, &p5_fmt_active);
  potion_gc_root(P, &p5_fh_names);
  p5_fh_names = potion_table_empty(P);
  potion_method(P->lobby, "p5fhname", p5_fhname, "name=o,fh=o");
  p5_fmt_tops = potion_table_empty(P);
  potion_gc_root(P, &p5_fmt_tops);
  potion_gc_root(P, &p5_fmt_vt);
  p5_fmt_vt = potion_class(P, 0, 0, PN_TUP(PN_STR("code")));
  potion_define_global(P, PN_STR("$^A"), PN_STR(""));
  potion_method(P->lobby, "p5formline", p5_formline, "pic=o,args=o|same=o");
  potion_method(P->lobby, "p5formlinea", p5_formline_acc, "pic=o,args=o");
  potion_method(P->lobby, "p5format", p5_format, "name=o,code=o");
  potion_method(P->lobby, "p5writefmt", p5_write_fmt, "name=o,fh=o");
}
