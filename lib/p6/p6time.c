/* p6time.c - Raku Date, DateTime, Instant and Duration (included by libp6.c)
 *
 * An object has two ivars: the fields, a tuple of numbers, and the formatter (Date, DateTime). Seconds are an integer and
 * the fraction apart, so that a fraction keeps its digits when the days are counted in. Instants count TAI seconds: 10 more
 * than the POSIX time in 1970, one more after each leap second. */
enum { P6D_DATE = 1, P6D_DT, P6D_INST, P6D_DUR };
static PN p6d_vt[5];
typedef struct { int64_t y; int mo, d, h, mi, s; double fs; int64_t tz; } p6d_t;
typedef struct { int64_t i; double f; } p6d_sec; /* seconds: f in [0, 1) */

static int p6d_kind(Potion *P, PN v) { /* 0: another type; a subclass counts as its parent */
  PN vt;
  int k, n;
  if (!PN_IS_PTR(v) || PN_TYPE(v) < PN_TUSER) return 0;
  for (vt = PN_VTABLE(PN_TYPE(v)), n = 0; n < 32 && PN_IS_PTR(vt) && PN_TYPE(vt) == PN_TVTABLE; n++) {
    PNType par;
    for (k = P6D_DATE; k <= P6D_DUR; k++) if (potion_fwd(vt) == potion_fwd(p6d_vt[k])) return k;
    par = ((struct PNVtable *)potion_fwd(vt))->parent;
    if (!par || par < PN_TUSER) return 0;
    vt = PN_VTABLE(par);
  }
  return 0;
}
/* the slot of ivar I: the ivars of a subclass are in front of the inherited ones */
#define P6D_IV(o, i) ((struct PNObject *)potion_fwd(o))->ivars[p6d_base(P, o) + (i)]
static int p6d_base(Potion *P, PN o) { return (int)PN_TUPLE_LEN(((struct PNVtable *)potion_fwd(PN_VTABLE(PN_TYPE(o))))->ivars) - 2; }
static PN p6d_f_(Potion *P, PN o, int i) { return PN_TUPLE_AT(P6D_IV(o, 0), i); }
static PN p6d_fmt_(Potion *P, PN o) { return P6D_IV(o, 1); }
#define p6d_f(o, i) p6d_f_(P, o, i)
#define p6d_fmt(o) p6d_fmt_(P, o)
static int64_t p6d_int(PN v) { return PN_IS_INT(v) ? (int64_t)PN_INT(v) : (int64_t)PN_DBL(v); }
static void p6d_get_(Potion *P, PN o, p6d_t *t) {
  memset(t, 0, sizeof *t);
  t->y = p6d_int(p6d_f(o, 0)); t->mo = (int)p6d_int(p6d_f(o, 1)); t->d = (int)p6d_int(p6d_f(o, 2));
  if (PN_TUPLE_LEN(P6D_IV(o, 0)) < 8) return;
  t->h = (int)p6d_int(p6d_f(o, 3)); t->mi = (int)p6d_int(p6d_f(o, 4)); t->s = (int)p6d_int(p6d_f(o, 5)); t->fs = PN_DBL(p6d_f(o, 6)); t->tz = p6d_int(p6d_f(o, 7));
}
static PN p6d_obj(Potion *P, PN vt, PN fields, PN fmt) {
  PN o = potion_object_new(P, PN_NIL, vt);
  P6D_IV(o, 0) = fields;
  P6D_IV(o, 1) = fmt;
  PN_TOUCH(o);
  return o;
}
static PN p6d_mk(Potion *P, PN vt, int k, const p6d_t *t, PN fmt) {
  PN f = PN_TUP(PN_NUM(t->y));
  f = PN_PUSH(f, PN_NUM(t->mo)); f = PN_PUSH(f, PN_NUM(t->d));
  if (k == P6D_DT) {
    PN x;
    f = PN_PUSH(f, PN_NUM(t->h)); f = PN_PUSH(f, PN_NUM(t->mi)); f = PN_PUSH(f, PN_NUM(t->s));
    x = potion_double(P, t->fs); f = PN_PUSH(f, x); f = PN_PUSH(f, PN_NUM(t->tz));
  }
  return p6d_obj(P, vt, f, fmt);
}
#define p6d_get(o, t) p6d_get_(P, o, t)
/* an object of the class of O (a subclass keeps its own attributes) */
static PN p6d_like(Potion *P, PN o, const p6d_t *t) {
  PN r = p6d_mk(P, PN_VTABLE(PN_TYPE(o)), p6d_kind(P, o), t, p6d_fmt(o));
  int i, n = p6d_base(P, o);
  for (i = 0; i < n; i++) ((struct PNObject *)potion_fwd(r))->ivars[i] = ((struct PNObject *)potion_fwd(o))->ivars[i];
  PN_TOUCH(r);
  return r;
}
static int64_t p6d_fdiv(int64_t a, int64_t b) { int64_t q = a / b; return q - (a % b < 0); }
static int p6d_leap(int64_t y) { return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0); }
static int p6d_dim(int64_t y, int m) { return m == 2 ? 28 + p6d_leap(y) : 30 + ((m + (m > 7)) & 1); }
/* days since 1970-01-01 in the proleptic Gregorian calendar, and back */
static int64_t p6d_days(int64_t y, int m, int d) {
  int64_t era, yoe, doy;
  y -= m <= 2;
  era = p6d_fdiv(y, 400); yoe = y - era * 400;
  doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
static void p6d_civil(int64_t z, p6d_t *t) {
  int64_t era, doe, yoe, doy, mp;
  z += 719468;
  era = p6d_fdiv(z, 146097); doe = z - era * 146097;
  yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  mp = (5 * doy + 2) / 153;
  t->d = (int)(doy - (153 * mp + 2) / 5 + 1);
  t->mo = (int)(mp < 10 ? mp + 3 : mp - 9);
  t->y = yoe + era * 400 + (t->mo <= 2);
}
#define P6D_MJD 40587 /* daycount of 1970-01-01: the modified Julian date */
static const struct { short y; char m; } p6d_ls[] = { /* a leap second ends June (6) or December (12) of the year */
  {1972,6},{1972,12},{1973,12},{1974,12},{1975,12},{1976,12},{1977,12},{1978,12},{1979,12},{1981,6},{1982,6},{1983,6},{1985,6},{1987,12},{1989,12},{1990,12},{1992,6},{1993,6},{1994,6},
  {1995,12},{1997,6},{1998,12},{2005,12},{2008,12},{2012,6},{2015,6},{2016,12} };
#define P6D_NLS ((int)(sizeof p6d_ls / sizeof p6d_ls[0]))
static int64_t p6d_lsend(int i) { return p6d_ls[i].m == 6 ? p6d_days(p6d_ls[i].y, 7, 1) : p6d_days(p6d_ls[i].y + 1, 1, 1); } /* the day after it */

/* a fraction as the double nearest to its first 9 digits: 60 - 8.5 + .4 stays .4 */
static double p6d_frac(double f) { return rint(f * 1e9) / 1e9; }
static p6d_sec p6d_norm(int64_t i, double f) {
  p6d_sec r;
  double w = floor(f);
  r.f = p6d_frac(f - w); r.i = i + (int64_t)w;
  if (r.f >= 1) { r.f = 0; r.i++; }
  return r;
}
static p6d_sec p6d_split(double d) { /* 59826610.48: the fraction has the digits the double had room for */
  double w = floor(d), k = 1e9, m;
  p6d_sec r;
  for (m = 1e6; fabs(w) >= m && k > 1; m *= 10) k /= 10;
  r.i = (int64_t)w; r.f = d - w < 1e-9 ? d - w : rint((d - w) * k) / k;
  if (r.f >= 1) { r.f = 0; r.i++; }
  return r;
}
static int64_t p6d_dsec(const p6d_t *t) { return (p6d_days(t->y, t->mo, t->d) * 24 + t->h) * 3600 + t->mi * 60; } /* local, without the seconds */
static p6d_sec p6d_tai(const p6d_t *t) {
  int64_t px = p6d_dsec(t) - t->tz + t->s;
  int i, n = 10;
  for (i = 0; i < P6D_NLS; i++) if (px - (t->s >= 60) >= p6d_lsend(i) * 86400) n++;
  { p6d_sec r = { px + n, t->fs }; return r; }
}
static void p6d_fromtai(p6d_sec c, int64_t tz, p6d_t *t) { /* the time of an Instant in a timezone */
  int i, n = 10, leap = 0;
  int64_t px, day;
  for (i = 0; i < P6D_NLS; i++) {
    int64_t e = p6d_lsend(i) * 86400 + n; /* the leap second itself is [e, e + 1) */
    if (c.i < e) break;
    if (c.i == e) { leap = 1; break; }
    n++;
  }
  px = c.i - n - leap + tz;
  day = p6d_fdiv(px, 86400); px -= day * 86400;
  p6d_civil(day, t);
  t->h = (int)(px / 3600); t->mi = (int)(px / 60 % 60); t->s = (int)(px % 60) + leap; t->fs = c.f; t->tz = tz;
}
static void p6d_fromposix(p6d_sec c, int64_t tz, p6d_t *t) {
  int64_t px = c.i + tz, day = p6d_fdiv(px, 86400);
  px -= day * 86400;
  p6d_civil(day, t);
  t->h = (int)(px / 3600); t->mi = (int)(px / 60 % 60); t->s = (int)(px % 60); t->fs = c.f; t->tz = tz;
}
static void p6d_intz(p6d_t *t, int64_t tz) { /* the same time in another timezone; a second 60 stays one */
  int leap = t->s >= 60 ? t->s - 59 : 0;
  int64_t px = p6d_dsec(t) - t->tz + t->s - leap + tz, day = p6d_fdiv(px, 86400);
  px -= day * 86400;
  p6d_civil(day, t);
  t->h = (int)(px / 3600); t->mi = (int)(px / 60 % 60); t->s = (int)(px % 60) + leap; t->tz = tz;
}
static int64_t p6d_localtz(Potion *P) { /* $*TZ: seconds east of UTC, now */
  PN z = potion_send(P->lobby, PN_STR("$*TZ"));
  time_t now = time(NULL);
  struct tm l = *localtime(&now);
  if (PN_IS_NUM(z)) return p6d_int(z); /* set by the program */
  return (p6d_days(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday) * 24 + l.tm_hour) * 3600 + l.tm_min * 60 + l.tm_sec - (int64_t)now;
}
static PN p6d_oor(Potion *P, const char *what, double is, const char *range) {
  char b[200];
  snprintf(b, sizeof b, "%s out of range. Is: %.15g, should be in %s", what, is, range);
  return p6_die(P, PN_NIL, P->lobby, potion_str(P, b));
}
static void p6d_check(Potion *P, const p6d_t *t, int k) { /* dies */
  char r[24];
  if (t->mo < 1 || t->mo > 12) p6d_oor(P, "Month", t->mo, "1..12");
  snprintf(r, sizeof r, "1..%d", p6d_dim(t->y, t->mo));
  if (t->d < 1 || t->d > p6d_dim(t->y, t->mo)) p6d_oor(P, "Day", t->d, r);
  if (k != P6D_DT) return;
  if (t->h < 0 || t->h > 23) p6d_oor(P, "Hour", t->h, "0..23");
  if (t->mi < 0 || t->mi > 59) p6d_oor(P, "Minute", t->mi, "0..59");
  if (t->s < 0 || t->s > 60) p6d_oor(P, "Second", t->s + t->fs, "0..^61");
  if (t->s == 60) { /* only the last second of a UTC day with a leap second */
    int64_t u = p6d_dsec(t) - t->tz + 60;
    int i;
    for (i = 0; i < P6D_NLS; i++) if (u == p6d_lsend(i) * 86400) return;
    p6d_oor(P, "Second", t->s + t->fs, "0..^60; There is no leap second on this day");
  }
}
static int p6d_digits(const char **s, int min, int max, int64_t *v) {
  int n = 0;
  for (*v = 0; n < max && isdigit((unsigned char)**s); n++, (*s)++) *v = *v * 10 + (**s - '0');
  return n >= min && !(n == max && max < 18 && isdigit((unsigned char)**s));
}
/* yyyy-mm-dd, [+-]yyyy..-mm-dd */
static int p6d_pdate(const char **s, p6d_t *t) {
  int64_t m, d;
  int neg = **s == '-';
  if (**s == '-' || **s == '+') (*s)++;
  if (!p6d_digits(s, 4, 18, &t->y) || *(*s)++ != '-' || !p6d_digits(s, 2, 2, &m) || *(*s)++ != '-' || !p6d_digits(s, 2, 2, &d)) return 0;
  if (neg) t->y = -t->y;
  t->mo = (int)m; t->d = (int)d;
  return 1;
}
static int p6d_pdt(const char *s, p6d_t *t, int *zone) {
  int64_t h, m, c;
  *zone = 0;
  if (!p6d_pdate(&s, t) || (*s != 'T' && *s != 't' && *s != ' ')) return 0;
  s++;
  if (!p6d_digits(&s, 2, 2, &h) || *s++ != ':' || !p6d_digits(&s, 2, 2, &m) || *s++ != ':' || !p6d_digits(&s, 2, 2, &c)) return 0;
  t->h = (int)h; t->mi = (int)m; t->s = (int)c; t->fs = 0;
  if (*s == '.' || *s == ',') {
    char b[24] = "0.";
    size_t n = 2;
    if (!isdigit((unsigned char)*++s)) return 0;
    for (; isdigit((unsigned char)*s); s++) if (n < sizeof b - 1) { b[n++] = *s; b[n] = 0; }
    t->fs = strtod(b, NULL);
  }
  if (!*s) return 1;
  *zone = 1;
  if ((*s == 'Z' || *s == 'z') && !s[1]) return 1;
  if (*s == '+' || *s == '-') {
    int neg = *s++ == '-';
    if (!p6d_digits(&s, 2, 2, &h)) { /* +hhmm */
      if (!isdigit((unsigned char)*s)) return 0;
    }
    m = 0;
    if (*s) { if (*s == ':') s++; if (!p6d_digits(&s, 2, 2, &m) || *s || m > 59) return 0; }
    t->tz = (h * 60 + m) * (neg ? -60 : 60);
    return 1;
  }
  return 0;
}
static PN p6d_badfmt(Potion *P, const char *what, const char *s, const char *use) {
  char b[300];
  snprintf(b, sizeof b, "Invalid %s string '%.120s'; use %s instead", what, s, use);
  return p6_die(P, PN_NIL, P->lobby, potion_str(P, b));
}
static double p6d_real(Potion *P, PN v) { v = p6_nv(P, v); return PN_IS_STR(v) ? p6c_dbl(p6c_strnum(P, v)) : p6c_dbl(v); }
static p6d_sec p6d_secof(Potion *P, PN v) { /* the seconds of an Instant, a Duration, a DateTime or a number */
  int k = p6d_kind(P, v);
  if (k == P6D_INST || k == P6D_DUR) { p6d_sec r = { p6d_int(p6d_f(v, 0)), PN_DBL(p6d_f(v, 1)) }; return r; }
  if (k == P6D_DT) { p6d_t t; p6d_get(v, &t); return p6d_tai(&t); }
  if (PN_IS_INT(v)) { p6d_sec r = { PN_INT(v), 0 }; return r; }
  return p6d_split(p6d_real(P, v));
}
static PN p6d_secobj(Potion *P, int k, p6d_sec s) {
  PN f = PN_TUP(PN_NUM(s.i)), x = potion_double(P, s.f);
  f = PN_PUSH(f, x);
  return p6d_obj(P, p6d_vt[k], f, PN_NIL);
}
static PN p6d_secnum(Potion *P, p6d_sec s) { return s.f == 0 ? PN_NUM(s.i) : p6c_num(P, (double)s.i + s.f); }
static int p6d_inf(Potion *P, PN v) { double d; if (!PN_IS_DBL(v)) return 0; d = PN_DBL(v); return isnan(d) || isinf(d); }

static const char *p6d_units[] = { "year", "month", "day", "hour", "minute", "second", "timezone", "week", 0 };
static int p6d_unit(const char *s) {
  size_t n = strlen(s);
  int i;
  if (n > 1 && s[n - 1] == 's') n--;
  for (i = 0; p6d_units[i]; i++) if (strlen(p6d_units[i]) == n && !memcmp(p6d_units[i], s, n)) return i;
  return -1;
}
static void p6d_setfield(Potion *P, p6d_t *t, int u, PN v) {
  double x;
  if (u == 2 && p6_is_whatever(v)) { t->d = -1000; return; } /* the last day of the month */
  if (PN_IS_CLOSURE(v) && u == 2) v = p6_call1(P, v, PN_NUM(t->mo >= 1 && t->mo <= 12 ? p6d_dim(t->y, t->mo) : 31));
  x = p6d_real(P, v);
  switch (u) {
    case 0: t->y = PN_IS_INT(v) ? (int64_t)PN_INT(v) : (int64_t)x; break;
    case 1: t->mo = (int)x; break;
    case 2: t->d = (int)x; break;
    case 3: t->h = (int)x; break;
    case 4: t->mi = (int)x; break;
    case 5: { p6d_sec s = p6d_split(x); t->s = s.i < -1 ? -1 : s.i > 1000 ? 1000 : (int)s.i; t->fs = s.i >= 0 ? p6d_frac(s.f) : 0; if (x >= 0 && (x < 1e-5 || t->fs >= 1)) t->fs = s.f; } break;
    case 6: t->tz = (int64_t)x; break;
  }
}
static void p6d_named(Potion *P, PN l, p6d_t *t, int *nn, int *tz, PN *fmt) { /* the named arguments :year, :date, :formatter .. */
  PN_SIZE i;
  int pass;
  for (pass = 0; pass < 2; pass++)
    for (i = 0; i < PN_TUPLE_LEN(l); i++) {
      PN p = PN_TUPLE_AT(l, i), k, v;
      int u;
      if (!p6l_ispair(p)) continue;
      k = PN_TUPLE_AT(p, 0); v = PN_TUPLE_AT(p, 1);
      if (!PN_IS_STR(k)) continue;
      if (!strcmp(PN_STR_PTR(k), "formatter")) { *fmt = v; continue; }
      if (!strcmp(PN_STR_PTR(k), "date") && p6d_kind(P, v)) { if (!pass) { p6d_t d; p6d_get(v, &d); t->y = d.y; t->mo = d.mo; t->d = d.d; (*nn)++; } continue; }
      u = p6d_unit(PN_STR_PTR(k));
      if (u < 0 || u == 7 || (pass == 0) == (u == 2)) continue; /* the day last: :day(*) */
      p6d_setfield(P, t, u, v);
      if (u == 6) *tz = 1; else (*nn)++;
    }
  if (t->d == -1000) t->d = p6d_dim(t->y, t->mo);
}
/* Date.new(..), DateTime.new(..), Duration.new(N) as an object of the class VT */
static PN p6d_create(Potion *P, PN vt, int k, PN l) {
  p6d_t t;
  PN pos = PN_TUP0(), fmt = PN_NIL, a;
  PN_SIZE i, n;
  int nn = 0, tz = 0, ak;
  for (i = 0; i < PN_TUPLE_LEN(l); i++) if (!p6l_ispair(PN_TUPLE_AT(l, i))) pos = PN_PUSH(pos, PN_TUPLE_AT(l, i));
  n = PN_TUPLE_LEN(pos);
  a = n ? PN_TUPLE_AT(pos, 0) : PN_NIL;
  if (k == P6D_DUR) {
    if (a == PN_NIL) a = PN_ZERO;
    if (PN_IS_STR(a)) a = p6c_strnum(P, a);
    if (p6d_inf(P, a)) return p6d_obj(P, vt, PN_PUSH(PN_TUP(PN_ZERO), a), PN_NIL);
    { p6d_sec s = p6d_secof(P, a); return p6d_secobj(P, k, s.f == 0 ? s : p6d_norm(s.i, s.f)); }
  }
  if (k == P6D_INST) return p6_die(P, PN_NIL, P->lobby, PN_STR("Cannot create an Instant with new, use Instant.from-posix or now"));
  memset(&t, 0, sizeof t);
  t.mo = t.d = 1;
  ak = p6d_kind(P, a);
  p6d_named(P, l, &t, &nn, &tz, &fmt);
  if (n && nn) return p6_die(P, PN_NIL, P->lobby, PN_STR("Cannot resolve caller new: unexpected named arguments with positional ones"));
  if (!n && !nn) return p6_die(P, PN_NIL, P->lobby, potion_str(P, k == P6D_DT ? "Cannot call DateTime.new with no arguments" : "Cannot call Date.new with no arguments"));
  if (n >= 2) { /* year, month, day, .. */
    for (i = 0; i < n && i < 6; i++) p6d_setfield(P, &t, (int)i, PN_TUPLE_AT(pos, i));
    if (t.d == -1000) t.d = t.mo >= 1 && t.mo <= 12 ? p6d_dim(t.y, t.mo) : 0;
  } else if (n && PN_IS_STR(a)) {
    const char *s = PN_STR_PTR(a);
    int64_t z = t.tz;
    int zone = 0;
    if (k == P6D_DATE) { if (!p6d_pdate(&s, &t) || *s) return p6d_badfmt(P, "Date", PN_STR_PTR(a), "yyyy-mm-dd"); }
    else {
      char *e;
      double d = strtod(s, &e);
      if (e > s && !*e) { p6d_sec c = p6d_split(d); p6d_fromposix(c, t.tz, &t); }
      else {
        t.tz = 0;
        if (!p6d_pdt(s, &t, &zone)) return p6d_badfmt(P, "DateTime", PN_STR_PTR(a), "an ISO 8601 timestamp (yyyy-mm-ddThh:mm:ssZ or yyyy-mm-ddThh:mm:ss+01:00)");
        if (tz && !zone) t.tz = z;
        else if (tz) { p6d_check(P, &t, k); p6d_intz(&t, z); }
      }
    }
  } else if (ak == P6D_DATE || ak == P6D_DT) {
    int64_t z = t.tz;
    p6d_get(a, &t);
    if (tz && ak == P6D_DT) p6d_intz(&t, z); else if (tz) t.tz = z;
  } else if (ak == P6D_INST) p6d_fromtai(p6d_secof(P, a), t.tz, &t);
  else if (n) { /* a POSIX time, or the daycount of a Date */
    double d = p6d_real(P, a);
    if (k == P6D_DATE) { p6d_sec c = { (int64_t)d, 0 }; p6d_fromposix(c, 0, &t); }
    else { p6d_sec c = p6d_split(d); c = p6d_norm(c.i, c.f); p6d_fromposix(c, t.tz, &t); }
  }
  p6d_check(P, &t, k);
  return p6d_mk(P, vt, k, &t, fmt);
}
/* ---- text ---- */
static int p6d_ymd(char *b, size_t n, const p6d_t *t, const char *sep) {
  return snprintf(b, n, t->y > 9999 ? "+%04lld%s%02d%s%02d" : t->y < 0 ? "%05lld%s%02d%s%02d" : "%04lld%s%02d%s%02d", (long long)t->y, sep, t->mo, sep, t->d);
}
static PN p6d_str(Potion *P, PN cl, PN self) {
  char b[120];
  int n, k = p6d_kind(P, self);
  p6d_t t;
  if (k == P6D_DUR || k == P6D_INST) {
    PN s = p6_strval(P, k == P6D_DUR && p6d_inf(P, p6d_f(self, 1)) ? p6d_f(self, 1) : p6d_secnum(P, p6d_secof(P, self)));
    return k == P6D_DUR ? s : potion_strcat(P, "Instant:", PN_STR_PTR(s));
  }
  if (p6d_fmt(self) != PN_NIL) { PN f = p6d_fmt(self); return p6_strval(P, PN_IS_CLOSURE(f) ? p6_call1(P, f, self) : f); }
  p6d_get(self, &t);
  n = p6d_ymd(b, sizeof b, &t, "-");
  if (k == P6D_DT) {
    int64_t z = t.tz < 0 ? -t.tz : t.tz;
    n += snprintf(b + n, sizeof b - n, "T%02d:%02d:%02d", t.h, t.mi, t.s);
    if (t.fs != 0) n += snprintf(b + n, sizeof b - n, ".%06d", (int)(t.fs * 1e6 + 1e-6));
    if (!t.tz) n += snprintf(b + n, sizeof b - n, "Z");
    else n += snprintf(b + n, sizeof b - n, "%c%02d:%02d", t.tz < 0 ? '-' : '+', (int)(z / 3600), (int)(z / 60 % 60));
  }
  return potion_str(P, b);
}
static PN p6d_raku(Potion *P, PN cl, PN self) {
  char b[200], s[40];
  int n, k = p6d_kind(P, self);
  p6d_t t;
  PN nm = ((struct PNVtable *)potion_fwd(PN_VTABLE(PN_TYPE(self))))->name;
  if (k == P6D_DUR) { PN v = p6d_str(P, cl, self); snprintf(b, sizeof b, "Duration.new(%.60s)", PN_STR_PTR(v)); return potion_str(P, b); }
  if (k == P6D_INST) {
    p6d_t u;
    p6d_sec c = p6d_secof(P, self);
    PN v;
    p6d_fromtai(c, 0, &u);
    c.i = p6d_dsec(&u) + u.s;
    v = p6_strval(P, p6d_secnum(P, c));
    snprintf(b, sizeof b, "Instant.from-posix(%.60s%s)", PN_STR_PTR(v), u.s == 60 ? ", True" : "");
    return potion_str(P, b);
  }
  p6d_get(self, &t);
  n = snprintf(b, sizeof b, "%.40s.new(%lld,%d,%d", PN_IS_STR(nm) ? PN_STR_PTR(nm) : "Date", (long long)t.y, t.mo, t.d);
  if (k == P6D_DT) {
    snprintf(s, sizeof s, "%.11g", t.s + t.fs);
    n += snprintf(b + n, sizeof b - n, ",%d,%d,%s", t.h, t.mi, s);
    if (t.tz) n += snprintf(b + n, sizeof b - n, ",:timezone(%lld)", (long long)t.tz);
  }
  snprintf(b + n, sizeof b - n, ")");
  return potion_str(P, b);
}
/* ---- arithmetic ---- */
static PN p6d_num(Potion *P, PN v) { /* the value the comparison operators see */
  int k = p6d_kind(P, v);
  p6d_t t;
  if (k == P6D_DATE) { p6d_get(v, &t); return PN_NUM(p6d_days(t.y, t.mo, t.d) + P6D_MJD); }
  if (k == P6D_DUR && p6d_inf(P, p6d_f(v, 1))) return p6d_f(v, 1);
  return p6d_secnum(P, p6d_secof(P, v));
}
static PN p6d_shift(Potion *P, PN o, p6d_sec by) { /* DateTime + seconds */
  p6d_t t;
  p6d_sec c;
  p6d_get(o, &t);
  c = p6d_tai(&t);
  p6d_fromtai(p6d_norm(c.i + by.i, c.f + by.f), t.tz, &t);
  return p6d_like(P, o, &t);
}
static PN p6d_dayshift(Potion *P, PN o, int64_t by) {
  p6d_t t;
  p6d_get(o, &t);
  p6d_civil(p6d_days(t.y, t.mo, t.d) + by, &t);
  return p6d_like(P, o, &t);
}
/* A OP B with one of these types on a side; PN_P5NOARG: as numbers */
static PN p6d_op(Potion *P, char op, PN a, PN b) {
  int ka = p6d_kind(P, a), kb = p6d_kind(P, b);
  p6d_sec x, y;
  if (!ka && !kb) return PN_P5NOARG;
  if (ka == P6D_DATE || kb == P6D_DATE) {
    if (op == '-' && ka == kb) return PN_NUM(p6d_int(p6d_num(P, a)) - p6d_int(p6d_num(P, b)));
    if (op == '-' && ka == P6D_DATE && !kb) return p6d_dayshift(P, a, -(int64_t)p6d_real(P, b));
    if (op == '+' && !kb) return p6d_dayshift(P, a, (int64_t)p6d_real(P, b));
    if (op == '+' && !ka) return p6d_dayshift(P, b, (int64_t)p6d_real(P, a));
    return PN_P5NOARG;
  }
  if (op == '%' && ka == P6D_DUR) { PN n = p6d_num(P, a), r = potion_send(n, PN_STR("%"), p6_nv(P, b)); return p6d_create(P, p6d_vt[P6D_DUR], P6D_DUR, PN_TUP(r)); }
  if (op != '+' && op != '-') return PN_P5NOARG;
  if ((ka == P6D_DUR && p6d_inf(P, p6d_f(a, 1))) || p6d_inf(P, b)) return PN_P5NOARG;
  x = p6d_secof(P, a); y = p6d_secof(P, b);
  if (op == '+') {
    if (ka == P6D_DT) return p6d_shift(P, a, y);
    if (kb == P6D_DT) return p6d_shift(P, b, x);
    return p6d_secobj(P, ka == P6D_INST || kb == P6D_INST ? P6D_INST : P6D_DUR, p6d_norm(x.i + y.i, x.f + y.f));
  }
  if (ka == P6D_DT && kb != P6D_DT && kb != P6D_INST) { p6d_sec m = { -y.i, -y.f }; return p6d_shift(P, a, m); }
  return p6d_secobj(P, ka == P6D_INST && kb != P6D_INST && kb != P6D_DT ? P6D_INST : P6D_DUR, p6d_norm(x.i - y.i, x.f - y.f));
}
static PN p6d_arith(Potion *P, char op, const char *name, PN a, PN b) {
  PN r = p6d_op(P, op, a, b);
  return r != PN_P5NOARG ? r : potion_send(p6d_num(P, a), potion_str(P, name), p6_nv(P, b));
}
static PN p6d_add(Potion *P, PN cl, PN self, PN o) { return p6d_arith(P, '+', "+", self, o); }
static PN p6d_sub(Potion *P, PN cl, PN self, PN o) { return p6d_arith(P, '-', "-", self, o); }
static PN p6d_mul(Potion *P, PN cl, PN self, PN o) { return p6d_arith(P, '*', "*", self, o); }
static PN p6d_div(Potion *P, PN cl, PN self, PN o) { return p6d_arith(P, '/', "/", self, o); }
static PN p6d_mod(Potion *P, PN cl, PN self, PN o) { return p6d_arith(P, '%', "%", self, o); }
static int p6d_same(Potion *P, PN a, PN b) { /* eqv: the same class and fields */
  PN x, y;
  PN_SIZE i;
  if (PN_TYPE(a) != PN_TYPE(b)) return 0;
  x = P6D_IV(a, 0); y = P6D_IV(b, 0);
  for (i = 0; i < PN_TUPLE_LEN(x); i++) if (PN_DBL(PN_TUPLE_AT(x, i)) != PN_DBL(PN_TUPLE_AT(y, i)) && !(p6d_inf(P, PN_TUPLE_AT(x, i)) && p6d_inf(P, PN_TUPLE_AT(y, i)))) return 0;
  return 1;
}
static PN p6d_m_cmp(Potion *P, PN cl, PN self, PN o) { return p6_cmp(P, cl, P->lobby, self, o); }
/* ---- later, earlier, truncated-to, clone ---- */
static PN p6d_move(Potion *P, PN self, PN l, int sign) {
  PN_SIZE i;
  if (PN_TUPLE_LEN(l) == 1 && PN_IS_TUPLE(PN_TUPLE_AT(l, 0)) && !p6l_ispair(PN_TUPLE_AT(l, 0))) l = PN_TUPLE_AT(l, 0); /* later((:2hours, :3minutes)) */
  for (i = 0; i < PN_TUPLE_LEN(l); i++) {
    PN p = PN_TUPLE_AT(l, i), v;
    p6d_t t;
    int u, k = p6d_kind(P, self);
    int64_t n;
    if (!p6l_ispair(p)) return p6_die(P, PN_NIL, P->lobby, PN_STR("No time unit supplied"));
    u = p6d_unit(PN_STR_PTR(PN_TUPLE_AT(p, 0)));
    if (u < 0 || u == 6 || (k == P6D_DATE && u >= 3 && u <= 5)) {
      char b[160];
      snprintf(b, sizeof b, "Cannot use unit '%.60s' with %s.later/earlier", PN_STR_PTR(PN_TUPLE_AT(p, 0)), k == P6D_DATE ? "Date" : "DateTime");
      return p6_die(P, PN_NIL, P->lobby, potion_str(P, b));
    }
    v = PN_TUPLE_AT(p, 1);
    n = sign * (PN_IS_INT(v) ? (int64_t)PN_INT(v) : v == PN_TRUE ? 1 : (int64_t)p6d_real(P, v));
    p6d_get(self, &t);
    if (u == 5) { p6d_sec s = p6d_secof(P, v); if (sign < 0) { s.i = -s.i; s.f = -s.f; } self = p6d_shift(P, self, s); continue; }
    if (u == 3 || u == 4) {
      int64_t m = (p6d_days(t.y, t.mo, t.d) * 24 + t.h) * 60 + t.mi + n * (u == 3 ? 60 : 1), d = p6d_fdiv(m, 1440);
      m -= d * 1440;
      p6d_civil(d, &t); t.h = (int)(m / 60); t.mi = (int)(m % 60);
    } else if (u == 2 || u == 7) p6d_civil(p6d_days(t.y, t.mo, t.d) + n * (u == 7 ? 7 : 1), &t);
    else {
      if (u == 0) t.y += n;
      else { int64_t m = t.mo - 1 + n, y = p6d_fdiv(m, 12); t.y += y; t.mo = (int)(m - y * 12) + 1; }
      if (t.d > p6d_dim(t.y, t.mo)) t.d = p6d_dim(t.y, t.mo);
    }
    if (t.s > 59) { /* only on a day with a leap second */
      int64_t q = p6d_dsec(&t) - t.tz + 60;
      int j;
      for (j = 0; j < P6D_NLS && q != p6d_lsend(j) * 86400; j++) ;
      if (j == P6D_NLS) t.s = 59;
    }
    self = p6d_like(P, self, &t);
  }
  return self;
}
static PN p6d_later(Potion *P, PN cl, PN self, PN l) { return p6d_move(P, self, l, 1); }
static PN p6d_earlier(Potion *P, PN cl, PN self, PN l) { return p6d_move(P, self, l, -1); }
static PN p6d_trunc(Potion *P, PN cl, PN self, PN unit) {
  p6d_t t;
  int u = PN_IS_STR(unit) ? p6d_unit(PN_STR_PTR(unit)) : -1;
  if (u < 0 || u == 6) { char b[120]; snprintf(b, sizeof b, "Cannot truncate to '%.60s'", PN_IS_STR(unit) ? PN_STR_PTR(unit) : ""); return p6_die(P, cl, self, potion_str(P, b)); }
  p6d_get(self, &t);
  t.fs = 0;
  if (u == 5) return p6d_like(P, self, &t);
  t.s = 0;
  if (u == 4) return p6d_like(P, self, &t);
  t.mi = 0;
  if (u == 3) return p6d_like(P, self, &t);
  t.h = 0;
  if (u == 7) { int64_t d = p6d_days(t.y, t.mo, t.d); p6d_civil(d - (d + 3 - p6d_fdiv(d + 3, 7) * 7), &t); }
  else if (u < 2) { t.d = 1; if (u == 0) t.mo = 1; }
  return p6d_like(P, self, &t);
}
static PN p6d_clone(Potion *P, PN cl, PN self, PN l) {
  p6d_t t;
  PN fmt = p6d_fmt(self), r;
  int nn = 0, tz = 0;
  if (p6d_kind(P, self) >= P6D_INST) return self;
  p6d_get(self, &t);
  p6d_named(P, l, &t, &nn, &tz, &fmt);
  p6d_check(P, &t, p6d_kind(P, self));
  r = p6d_like(P, self, &t);
  P6D_IV(r, 1) = fmt;
  PN_TOUCH(r);
  return r;
}
/* ---- accessors ---- */
static int64_t p6d_dow(int64_t d) { return d + 3 - p6d_fdiv(d + 3, 7) * 7 + 1; } /* 1 is Monday */
static void p6d_week(const p6d_t *t, int64_t *wy, int64_t *w) { /* ISO 8601: the week of the Thursday */
  int64_t d = p6d_days(t->y, t->mo, t->d), th = d - p6d_dow(d) + 4;
  p6d_t x;
  p6d_civil(th, &x);
  *wy = x.y; *w = (th - p6d_days(x.y, 1, 1)) / 7 + 1;
}
static double p6d_dayfrac(const p6d_t *t) { /* a day with a leap second is longer */
  int64_t e = p6d_days(t->y, t->mo, t->d) + 1;
  int i;
  for (i = 0; i < P6D_NLS && p6d_lsend(i) != e; i++) ;
  return (t->h * 3600 + t->mi * 60 + t->s + t->fs) / (86400 + (i < P6D_NLS));
}
static PN p6d_attr(Potion *P, PN self, const char *n) {
  p6d_t t;
  char b[60];
  p6d_get(self, &t);
#define IS(s) !strcmp(n, s)
  if (IS("year")) return PN_NUM(t.y);
  if (IS("month")) return PN_NUM(t.mo);
  if (IS("day") || IS("day-of-month")) return PN_NUM(t.d);
  if (IS("hour")) return PN_NUM(t.h);
  if (IS("minute")) return PN_NUM(t.mi);
  if (IS("second")) return t.fs == 0 ? PN_NUM(t.s) : p6c_num(P, t.s + t.fs);
  if (IS("whole-second")) return PN_NUM(t.s);
  if (IS("timezone") || IS("offset")) return PN_NUM(t.tz);
  if (IS("offset-in-minutes")) return p6c_num(P, t.tz / 60.0);
  if (IS("offset-in-hours")) return p6c_num(P, t.tz / 3600.0);
  if (IS("daycount")) return PN_NUM(p6d_days(t.y, t.mo, t.d) + P6D_MJD);
  if (IS("day-of-week")) return PN_NUM(p6d_dow(p6d_days(t.y, t.mo, t.d)));
  if (IS("day-of-year")) return PN_NUM(p6d_days(t.y, t.mo, t.d) - p6d_days(t.y, 1, 1) + 1);
  if (IS("days-in-month")) return PN_NUM(p6d_dim(t.y, t.mo));
  if (IS("days-in-year")) return PN_NUM(365 + p6d_leap(t.y));
  if (IS("is-leap-year")) return PN_BOOL(p6d_leap(t.y));
  if (IS("weekday-of-month")) return PN_NUM((t.d - 1) / 7 + 1);
  if (IS("week") || IS("week-year") || IS("week-number")) { int64_t y, w; p6d_week(&t, &y, &w); return IS("week") ? PN_PUSH(PN_TUP(PN_NUM(y)), PN_NUM(w)) : PN_NUM(IS("week-year") ? y : w); }
  if (IS("formatter")) return p6d_fmt(self);
  if (IS("succ") || IS("pred")) return p6d_dayshift(P, self, IS("succ") ? 1 : -1);
  if (IS("first-date-in-month") || IS("last-date-in-month")) { t.d = IS("first-date-in-month") ? 1 : p6d_dim(t.y, t.mo); return p6d_like(P, self, &t); }
  if (IS("yyyy-mm-dd") || IS("dd-mm-yyyy") || IS("mm-dd-yyyy")) {
    if (*n == 'y') p6d_ymd(b, sizeof b, &t, "-");
    else snprintf(b, sizeof b, "%02d-%02d-%04lld", *n == 'd' ? t.d : t.mo, *n == 'd' ? t.mo : t.d, (long long)t.y);
    return potion_str(P, b);
  }
  if (IS("hh-mm-ss")) { snprintf(b, sizeof b, "%02d:%02d:%02d", t.h, t.mi, t.s); return potion_str(P, b); }
  if (IS("day-fraction")) return p6c_num(P, p6d_dayfrac(&t));
  if (IS("julian-date") || IS("modified-julian-date")) {
    if (p6d_kind(P, self) == P6D_DT) p6d_intz(&t, 0);
    return p6c_num(P, (double)(p6d_days(t.y, t.mo, t.d) + P6D_MJD) + p6d_dayfrac(&t) + (IS("julian-date") ? 2400000.5 : 0));
  }
#undef IS
  return PN_NIL;
}
static PN p6d_get_m(Potion *P, PN cl, PN self) {
  const char *n = PN_STR_PTR(PN_CLOSURE(cl)->data[0]);
  char b[40];
  if (PN_IS_PTR(self) && PN_TYPE(self) == PN_TVTABLE) { snprintf(b, sizeof b, "%.30s", n); return p6_die(P, cl, self, potion_strcat(P, "Invocant must be an object instance, not a type object: ", b)); }
  snprintf(b, sizeof b, "%s", n);
  return p6d_attr(P, self, b);
}
static PN p6d_m_Date(Potion *P, PN cl, PN self) {
  p6d_t t;
  if (PN_TYPE(self) == PN_TVTABLE) return p6d_vt[P6D_DATE];
  if (p6d_kind(P, self) == P6D_DATE) return self;
  if (p6d_kind(P, self) == P6D_INST) p6d_fromtai(p6d_secof(P, self), 0, &t); else p6d_get(self, &t);
  return p6d_mk(P, p6d_vt[P6D_DATE], P6D_DATE, &t, PN_NIL);
}
static PN p6d_m_DateTime(Potion *P, PN cl, PN self) {
  p6d_t t;
  if (PN_TYPE(self) == PN_TVTABLE) return p6d_vt[P6D_DT];
  if (p6d_kind(P, self) == P6D_DT) return self;
  if (p6d_kind(P, self) == P6D_INST) p6d_fromtai(p6d_secof(P, self), 0, &t); else p6d_get(self, &t);
  return p6d_mk(P, p6d_vt[P6D_DT], P6D_DT, &t, PN_NIL);
}
static PN p6d_m_Instant(Potion *P, PN cl, PN self) { return p6d_secobj(P, P6D_INST, p6d_secof(P, self)); }
static PN p6d_m_posix(Potion *P, PN cl, PN self, PN o) { /* .posix, .posix(:real) */
  p6d_t t;
  PN v;
  int64_t px;
  p6d_get(self, &t);
  px = p6d_dsec(&t) - t.tz + t.s;
  return (p6l_pair(o, "real", &v) && v != PN_FALSE && t.fs != 0) ? p6c_num(P, (double)px + t.fs) : PN_NUM(px);
}
static PN p6d_intzone(Potion *P, PN self, int64_t tz) { p6d_t t; p6d_get(self, &t); p6d_intz(&t, tz); return p6d_like(P, self, &t); }
static PN p6d_m_intz(Potion *P, PN cl, PN self, PN tz) { return p6d_intzone(P, self, tz == PN_NIL || tz == PN_P5NOARG ? 0 : (int64_t)p6d_real(P, tz)); }
static PN p6d_m_utc(Potion *P, PN cl, PN self) { return p6d_intzone(P, self, 0); }
static PN p6d_m_local(Potion *P, PN cl, PN self) { return p6d_intzone(P, self, p6d_localtz(P)); }
static PN p6d_m_num(Potion *P, PN cl, PN self) { return p6d_num(P, self); }
static PN p6d_m_Int(Potion *P, PN cl, PN self) { PN v = p6d_num(P, self); return PN_IS_INT(v) ? v : PN_NUM((int64_t)floor(PN_DBL(v))); }
static PN p6d_m_true(Potion *P, PN cl, PN self) { return p6d_kind(P, self) == P6D_DUR ? PN_BOOL(p6d_num(P, self) != PN_ZERO) : PN_TRUE; }
static p6d_sec p6d_nowtai(void) {
  struct timeval tv;
  p6d_t t;
  p6d_sec c;
  gettimeofday(&tv, NULL);
  c.i = tv.tv_sec; c.f = tv.tv_usec / 1e6;
  p6d_fromposix(c, 0, &t);
  return p6d_tai(&t);
}
PN p6_now(Potion *P, PN cl, PN self) { return p6d_secobj(P, P6D_INST, p6d_nowtai()); }
/* ---- the methods of the type objects ---- */
static PN p6d_c_now(Potion *P, PN cl, PN self, PN l) { /* DateTime.now(:timezone(0), :formatter({..})), Date.today */
  p6d_t t;
  PN fmt = PN_NIL;
  int nn = 0, tz = 0;
  int64_t z;
  memset(&t, 0, sizeof t); t.mo = t.d = 1;
  if (PN_TYPE(self) != PN_TVTABLE) self = PN_VTABLE(PN_TYPE(self));
  p6d_named(P, l, &t, &nn, &tz, &fmt);
  z = tz ? t.tz : p6d_localtz(P);
  p6d_fromtai(p6d_nowtai(), z, &t);
  return p6d_mk(P, self, P6D_DT, &t, fmt);
}
static PN p6d_c_today(Potion *P, PN cl, PN self, PN l) {
  p6d_t t;
  PN fmt = PN_NIL;
  int nn = 0, tz = 0;
  memset(&t, 0, sizeof t); t.mo = t.d = 1;
  if (PN_TYPE(self) != PN_TVTABLE) self = PN_VTABLE(PN_TYPE(self));
  p6d_named(P, l, &t, &nn, &tz, &fmt);
  p6d_fromtai(p6d_nowtai(), p6d_localtz(P), &t);
  return p6d_mk(P, self, P6D_DATE, &t, fmt);
}
static PN p6d_c_daycount(Potion *P, PN cl, PN self, PN n) {
  p6d_t t;
  memset(&t, 0, sizeof t);
  p6d_civil((int64_t)p6d_real(P, n) - P6D_MJD, &t);
  return p6d_mk(P, p6d_vt[P6D_DATE], P6D_DATE, &t, PN_NIL);
}
static PN p6d_c_fromposix(Potion *P, PN cl, PN self, PN n, PN leap) {
  p6d_t t;
  p6d_sec c = p6d_secof(P, n);
  p6d_fromposix(c, 0, &t);
  c = p6d_tai(&t);
  if (leap == PN_TRUE) c.i--;
  return p6d_secobj(P, P6D_INST, c);
}
static PN p6d_m_toposix(Potion *P, PN cl, PN self) { /* (posix, is it a leap second) */
  p6d_t t;
  p6d_sec c = p6d_secof(P, self);
  PN r;
  p6d_fromtai(c, 0, &t);
  c.i = p6d_dsec(&t) + t.s;
  r = p6d_secnum(P, c);
  return PN_PUSH(PN_TUP(r), PN_BOOL(t.s == 60));
}
static PN p6d_coerce(Potion *P, int k, PN v) { int a = p6d_kind(P, v); return a == k ? v : p6d_create(P, p6d_vt[k], k, PN_TUP(v)); } /* Date($x) */
static PN p6d_daterange(Potion *P, PN a, PN b, int flags) { /* the dates of $a .. $b; flags: without the first (1), the last (2) */
  PN out = PN_TUP0();
  int64_t i, n = p6d_int(p6d_num(P, b)) - p6d_int(p6d_num(P, a));
  for (i = flags & 1; i <= n - !!(flags & 2); i++) out = PN_PUSH(out, p6d_dayshift(P, a, i));
  return out;
}
/* the methods with named arguments: a pair in any of the slots */
#define P6D_ARGS PN a, PN b, PN c, PN d, PN e, PN f, PN g
#define P6D_SIG "|a=o,b=o,c=o,d=o,e=o,f=o,g=o"
static PN p6d_list(Potion *P, P6D_ARGS) {
  PN v[7], l = PN_TUP0();
  int i;
  v[0] = a; v[1] = b; v[2] = c; v[3] = d; v[4] = e; v[5] = f; v[6] = g;
  for (i = 0; i < 7; i++) if (v[i] != PN_NIL && v[i] != PN_P5NOARG) l = PN_PUSH(l, v[i]);
  return l;
}
#define P6D_V(n) static PN n##_v(Potion *P, PN cl, PN self, P6D_ARGS) { return n(P, cl, self, p6d_list(P, a, b, c, d, e, f, g)); }
P6D_V(p6d_later) P6D_V(p6d_earlier) P6D_V(p6d_clone) P6D_V(p6d_c_now) P6D_V(p6d_c_today)
static void p6d_def(Potion *P, PN vt, const char *n, PN_F f, const char *sig) { potion_send(vt, PN_def, potion_str(P, n), PN_FUNC(f, (char *)sig)); }
static void p6d_init(Potion *P) {
  static const char *names[] = { 0, "Date", "DateTime", "Instant", "Duration" };
  static const char *attrs[] = { "year", "month", "day", "day-of-month", "daycount", "day-of-week", "day-of-year", "days-in-month", "days-in-year", "is-leap-year", "weekday-of-month", "week", "week-year",
    "week-number", "formatter", "yyyy-mm-dd", "dd-mm-yyyy", "mm-dd-yyyy", "julian-date", "modified-julian-date", "first-date-in-month", "last-date-in-month", 0 };
  static const char *dattrs[] = { "succ", "pred", 0 };
  static const char *tattrs[] = { "hour", "minute", "second", "whole-second", "timezone", "offset", "offset-in-minutes", "offset-in-hours", "hh-mm-ss", "day-fraction", 0 };
  const char **s;
  int k;
  potion_define_global(P, PN_STR("$*TZ"), PN_NUM(p6d_localtz(P)));
  for (k = P6D_DATE; k <= P6D_DUR; k++) {
    PN iv = PN_PUSH(PN_TUP(PN_STR("__t")), PN_STR("__fmt")), par = p6ty(P, k <= P6D_DT ? "Any" : "Cool"), nm, meta;
    potion_gc_root(P, &p6d_vt[k]);
    p6d_vt[k] = potion_class(P, 0, par, iv);
    nm = potion_str(P, names[k]);
    ((struct PNVtable *)potion_fwd(p6d_vt[k]))->name = nm;
    PN_TOUCH(p6d_vt[k]);
    potion_table_set(P, p6ty_tab, nm, p6d_vt[k]);
    p6d_def(P, p6d_vt[k], "+", (PN_F)p6d_add, "o=o"); p6d_def(P, p6d_vt[k], "-", (PN_F)p6d_sub, "o=o"); p6d_def(P, p6d_vt[k], "*", (PN_F)p6d_mul, "o=o");
    p6d_def(P, p6d_vt[k], "/", (PN_F)p6d_div, "o=o"); p6d_def(P, p6d_vt[k], "%", (PN_F)p6d_mod, "o=o"); p6d_def(P, p6d_vt[k], "cmp", (PN_F)p6d_m_cmp, "o=o");
    p6d_def(P, p6d_vt[k], "string", (PN_F)p6d_str, 0); p6d_def(P, p6d_vt[k], "Str", (PN_F)p6d_str, 0); p6d_def(P, p6d_vt[k], "gist", (PN_F)p6d_str, 0);
    p6d_def(P, p6d_vt[k], "raku", (PN_F)p6d_raku, 0); p6d_def(P, p6d_vt[k], "perl", (PN_F)p6d_raku, 0); p6d_def(P, p6d_vt[k], "Bool", (PN_F)p6d_m_true, 0);
    p6d_def(P, p6d_vt[k], "Numeric", (PN_F)p6d_m_num, 0); p6d_def(P, p6d_vt[k], "Int", (PN_F)p6d_m_Int, 0);
    meta = (PN)((struct PNVtable *)potion_fwd(p6d_vt[k]))->meta;
    if (k == P6D_DUR || k == P6D_INST) {
      p6d_def(P, p6d_vt[k], "tai", (PN_F)p6d_m_num, 0); p6d_def(P, p6d_vt[k], "narrow", (PN_F)p6d_m_num, 0); p6d_def(P, p6d_vt[k], "Num", (PN_F)p6d_m_num, 0); p6d_def(P, p6d_vt[k], "Rat", (PN_F)p6d_m_num, 0); p6d_def(P, p6d_vt[k], "Real", (PN_F)p6d_m_num, 0);
      if (k == P6D_INST) {
        p6d_def(P, p6d_vt[k], "to-posix", (PN_F)p6d_m_toposix, 0); p6d_def(P, p6d_vt[k], "Instant", (PN_F)p6d_m_Instant, 0);
        p6d_def(P, p6d_vt[k], "Date", (PN_F)p6d_m_Date, 0); p6d_def(P, p6d_vt[k], "DateTime", (PN_F)p6d_m_DateTime, 0);
        p6d_def(P, meta, "from-posix", (PN_F)p6d_c_fromposix, "n=o|leap=o");
      }
      continue;
    }
#define ATTR(list) for (s = list; *s; s++) { PN c = potion_closure_new(P, (PN_F)p6d_get_m, potion_sig(P, 0), 1), x = potion_str(P, *s); PN_CLOSURE(c)->data[0] = x; PN_TOUCH(c); \
      potion_send(p6d_vt[k], PN_def, potion_str(P, *s), c); potion_send(meta, PN_def, potion_str(P, *s), c); }
    ATTR(attrs)
    if (k == P6D_DATE) { ATTR(dattrs) } else { ATTR(tattrs) }
#undef ATTR
    p6d_def(P, p6d_vt[k], "later", (PN_F)p6d_later_v, P6D_SIG); p6d_def(P, p6d_vt[k], "earlier", (PN_F)p6d_earlier_v, P6D_SIG); p6d_def(P, p6d_vt[k], "clone", (PN_F)p6d_clone_v, P6D_SIG);
    p6d_def(P, p6d_vt[k], "truncated-to", (PN_F)p6d_trunc, "u=o");
    p6d_def(P, p6d_vt[k], "Date", (PN_F)p6d_m_Date, 0); p6d_def(P, p6d_vt[k], "DateTime", (PN_F)p6d_m_DateTime, 0);
    p6d_def(P, meta, "Date", (PN_F)p6d_m_Date, 0); p6d_def(P, meta, "DateTime", (PN_F)p6d_m_DateTime, 0);
    if (k == P6D_DATE) { p6d_def(P, meta, "today", (PN_F)p6d_c_today_v, P6D_SIG); p6d_def(P, meta, "new-from-daycount", (PN_F)p6d_c_daycount, "n=o"); }
    else {
      p6d_def(P, meta, "now", (PN_F)p6d_c_now_v, P6D_SIG);
      p6d_def(P, p6d_vt[k], "Instant", (PN_F)p6d_m_Instant, 0); p6d_def(P, p6d_vt[k], "posix", (PN_F)p6d_m_posix, "|o=o");
      p6d_def(P, p6d_vt[k], "in-timezone", (PN_F)p6d_m_intz, "|tz=o"); p6d_def(P, p6d_vt[k], "utc", (PN_F)p6d_m_utc, 0); p6d_def(P, p6d_vt[k], "local", (PN_F)p6d_m_local, 0);
    }
  }
}
