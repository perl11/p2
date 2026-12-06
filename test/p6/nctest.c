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
