/* test/p6/nctest.c: the native library of test/p6/nativecall.p6, built by `make test.p6`
   (libnctest.so, libnctest.dylib, nctest.dll in test/p6) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
# define NC_EXPORT __declspec(dllexport)
#else
# define NC_EXPORT
#endif

typedef struct { int32_t x; double y; char *name; } Point;
typedef struct { int32_t n; } Counter;

NC_EXPORT int32_t nc_add(int32_t a, int32_t b) { return a + b; }
NC_EXPORT double nc_mix(int8_t a, double b, int64_t c, float d, uint16_t e) { return a + b + (double)c + d + e; }
NC_EXPORT int64_t nc_big(void) { return 9007199254740993LL; }
NC_EXPORT uint64_t nc_ubig(void) { return 18446744073709551615ULL; }
NC_EXPORT int8_t nc_wrap8(int32_t a) { return (int8_t)a; }
NC_EXPORT float nc_half(float a) { return a / 2; }
NC_EXPORT void nc_swap(int32_t *a, int32_t *b) { int32_t t = *a; *a = *b; *b = t; }
NC_EXPORT void nc_divmod(int32_t a, int32_t b, int32_t *q, double *r) { *q = a / b; *r = (double)(a % b) / 2; }
NC_EXPORT int64_t nc_sum(int32_t *a, int32_t n) { int64_t s = 0; int32_t i; for (i = 0; i < n; i++) s += a[i]; return s; }
NC_EXPORT void nc_fill(double *a, int32_t n) { int32_t i; for (i = 0; i < n; i++) a[i] = i * 1.5; }
NC_EXPORT const char *nc_greet(const char *who) { static char buf[64]; snprintf(buf, sizeof buf, "hello %s", who); return buf; }
NC_EXPORT int32_t nc_strlen_or(const char *s) { return s ? (int32_t)strlen(s) : -1; }
NC_EXPORT int32_t *nc_ints(void) { static int32_t v[3] = { 7, 8, 9 }; return v; }
NC_EXPORT Point *nc_point_new(int32_t x, double y) {
  Point *p = malloc(sizeof *p);
  p->x = x; p->y = y; p->name = "origin";
  return p;
}
NC_EXPORT double nc_point_len(Point *p) { return p->x * 2 + p->y; }
NC_EXPORT void nc_point_move(Point *p, int32_t dx) { p->x += dx; }
NC_EXPORT const char *nc_point_name(Point *p) { return p->name ? p->name : "(null)"; }
NC_EXPORT Counter *nc_counter_new(int32_t start) { Counter *c = malloc(sizeof *c); c->n = start; return c; }
NC_EXPORT void nc_counter_inc(Counter *c) { c->n++; }
NC_EXPORT int32_t nc_counter_get(Counter *c) { return c->n; }
NC_EXPORT int32_t nc_is_null(void *p) { return p == NULL; }

/* callbacks */
NC_EXPORT int32_t nc_apply(int32_t (*f)(int32_t), int32_t x) { return f(x) + f(x + 1); }
NC_EXPORT double nc_applyd(double (*f)(double, int32_t, float), double x) { return f(x, 3, 0.5f); }
NC_EXPORT void nc_each3(void (*f)(const char *, int64_t)) { f("a", 1); f("bb", 2); f("ccc", 3); }
NC_EXPORT double nc_with_point(double (*f)(Point *), int32_t x) { Point p = { x, 0.5, "cb" }; return f(&p); }
NC_EXPORT int32_t nc_cb_strlen(const char *(*f)(int32_t)) { const char *s = f(3); return s ? (int32_t)strlen(s) : -1; }

/* HAS: a struct and an array embedded in a struct */
typedef struct { int32_t a; int32_t b; } Inner;
typedef struct { int8_t tag; Inner in; double d; int32_t arr[3]; } Outer;
NC_EXPORT Outer *nc_outer_new(void) {
  Outer *o = calloc(1, sizeof *o);
  o->tag = 1; o->in.a = 2; o->in.b = 3; o->d = 1.5; o->arr[0] = 4; o->arr[1] = 5; o->arr[2] = 6;
  return o;
}
NC_EXPORT int32_t nc_outer_sum(Outer *o) { return o->tag + o->in.a + o->in.b + o->arr[0] + o->arr[1] + o->arr[2]; }
NC_EXPORT int32_t nc_sizeof_outer(void) { return (int32_t)sizeof(Outer); }

/* Buf / Blob: the bytes */
NC_EXPORT int64_t nc_bufsum(uint8_t *b, int32_t n) { int64_t s = 0; int i; for (i = 0; i < n; i++) s += b[i]; return s; }
NC_EXPORT void nc_bufinc(uint8_t *b, int32_t n) { int i; for (i = 0; i < n; i++) b[i]++; }
NC_EXPORT void nc_outer_bump(Outer *o) { o->in.a += 10; o->arr[1] += 1; }
