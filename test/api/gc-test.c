//
// gc-test.c
// rudimentary garbage collection testing
// (see core/gc.c for the lightweight garbage collector,
// based on ideas from Qish by Basile Starynkevitch.)
//
// (c) 2008 why the lucky stiff, the freelance professor
//
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "potion.h"
#include "internal.h"
#include "gc.h"
#include "CuTest.h"

Potion *P;

#if defined(DEBUG)
#define DBG_Gv(P,...)				\
  if (P->flags & (DEBUG_GC | DEBUG_VERBOSE)) {	\
    printf(__VA_ARGS__);			\
  }
#define DBG_G(P,...)	       \
  if (P->flags & DEBUG_GC) {   \
    printf(__VA_ARGS__);       \
  }
#else
#define DBG_Gv(...)
#define DBG_G(...)
#endif

void gc_test_start(CuTest *T) {
  CuAssert(T, "GC struct isn't at start of first page", P->mem == P->mem->birth_lo);
  CuAssert(T, "stack length is not a positive number", potion_stack_len(P, NULL) > 0);
}

//
// everything allocated in alloc1 and alloc4 tests goes out of scope, so will
// not be moved to the old generation. data in the `forward` test will be copied.
//
void gc_test_alloc1(CuTest *T) {
  PN ptr = (PN)potion_gc_alloc(P, PN_TUSER, 16);
  PN_SIZE count = potion_mark_stack(P, 0);
  CuAssert(T, "couldn't allocate 16 bytes from GC", PN_IS_PTR(ptr));
  // mark_stack counts stack slots, not distinct objects: the one allocation may sit in a local, a
  // spilled callee-saved register (__builtin_unwind_init) and a call temporary, depending on the compiler
  CuAssert(T, "only a few stack slots should point to the allocation", count >= 1 && count <= 4);
}

void gc_test_gc_minor(CuTest *T) {
  potion_str_hash_init(P);
  PN ptr = (PN)potion_gc_alloc(P, PN_TUSER, 16);
  PN s1 = PN_STR("teststring");
  potion_garbagecollect(P, POTION_PAGESIZE, 0);
  CuAssert(T, "couldn't allocate 16 bytes from GC", PN_IS_PTR(ptr));
  CuAssert(T, "s1", PN_IS_STR(s1));
}
void gc_test_gc_major(CuTest *T) {
  POTION_INIT_STACK(sp);
  potion_destroy(P);
  P = potion_create(sp);
  PN ptr = (PN)potion_gc_alloc(P, PN_TUSER, 16);
  potion_garbagecollect(P, POTION_PAGESIZE, 1);
  CuAssert(T, "couldn't allocate 16 bytes from GC", PN_IS_PTR(ptr));
}

void gc_test_alloc4(CuTest *T) {
  PN ptr = (PN)potion_gc_alloc(P, PN_TUSER, 16);
  PN ptr2 = (PN)potion_gc_alloc(P, PN_TUSER, 16);
  PN ptr3 = (PN)potion_gc_alloc(P, PN_TUSER, 16);
  PN ptr4 = (PN)potion_gc_alloc(P, PN_TUSER, 16);
  PN_SIZE count = potion_mark_stack(P, 0);
  CuAssert(T, "couldn't allocate 16 bytes from GC", PN_IS_PTR(ptr));
  CuAssert(T, "couldn't allocate 16 bytes from GC", PN_IS_PTR(ptr2));
  CuAssert(T, "couldn't allocate 16 bytes from GC", PN_IS_PTR(ptr3));
  CuAssert(T, "couldn't allocate 16 bytes from GC", PN_IS_PTR(ptr4));
  CuAssert(T, "min. four allocations should be found", count >= 4);
}

void gc_test_forward(CuTest *T) {
  char *fj = "frances johnson.";
  vPN(Data) ptr = potion_data_alloc(P, 16);
  register unsigned long old = (PN)ptr & 0xFFFF;
  memcpy(ptr->data, fj, 16);

  //DBG_Gv(P,"forward ptr->data: %p \"%s\"\n", &ptr->data, ptr->data);
  potion_mark_stack(P, 1);
  //DBG_Gv(P,"marked ptr->data: %p \"%s\"\n", &ptr->data, ptr->data);
  CuAssert(T, "copied location identical to original", (old & 0xFFFF) != (PN)ptr);
  CuAssertIntEquals(T, "copied object not still PN_TUSER", ptr->vt, PN_TUSER);
  CuAssert(T, "copied data not identical to original",
    strncmp(ptr->data, fj, 16) == 0);
}

/* finalizers: run once when the object dies, not while it lives, with the data of the last update; a weak slot
 * follows its object and becomes nil when it dies. The dead objects are made in a function of their own, so that
 * no pointer to them stays in the scanned stack frames (the scan is conservative: a stale word may keep one). */
#define FIN_N 100
static int fin_runs, fin_kept_runs, fin_cancelled_runs, fin_updated, fin_stale;
static PN fin_kept, fin_weak_live, fin_weak_dead;
static void fin_count(Potion *P, void *data) { fin_runs++; }
static void fin_kept_fn(Potion *P, void *data) { fin_kept_runs++; }
static void fin_cancelled_fn(Potion *P, void *data) { fin_cancelled_runs++; }
static void fin_update_fn(Potion *P, void *data) { if ((intptr_t)data == 2) fin_updated++; else fin_stale++; }
static __attribute__((noinline)) void fin_make(Potion *P) {
  int i;
  PN o = (PN)potion_gc_alloc(P, PN_TUSER, 16);
  fin_weak_dead = o;
  potion_gc_weak(P, &fin_weak_dead);
  for (i = 0; i < FIN_N; i++) potion_gc_finalizer(P, (PN)potion_gc_alloc(P, PN_TUSER, 16), fin_count, NULL);
  o = (PN)potion_gc_alloc(P, PN_TUSER, 16);
  potion_gc_finalizer(P, o, fin_cancelled_fn, (void *)&fin_kept);
  potion_gc_finalizer_cancel(P, o, (void *)&fin_kept);
  o = (PN)potion_gc_alloc(P, PN_TUSER, 16);
  potion_gc_finalizer(P, o, fin_update_fn, (void *)1);
  potion_gc_finalizer_update(P, o, (void *)1, (void *)2);
  fin_kept = (PN)potion_gc_alloc(P, PN_TUSER, 16);
  potion_gc_finalizer(P, fin_kept, fin_kept_fn, NULL);
  fin_weak_live = fin_kept;
  potion_gc_weak(P, &fin_weak_live);
}
void gc_test_finalizer(CuTest *T) {
  potion_gc_root(P, &fin_kept);
  fin_make(P);
  potion_garbagecollect(P, POTION_PAGESIZE, 0);
  potion_garbagecollect(P, POTION_PAGESIZE, 1);
  CuAssert(T, "the finalizers of the dead objects did not run", fin_runs >= FIN_N - 10 && fin_runs <= FIN_N);
  CuAssertIntEquals(T, "the finalizer of a live object ran", 0, fin_kept_runs);
  CuAssertIntEquals(T, "a cancelled finalizer ran", 0, fin_cancelled_runs);
  CuAssert(T, "the weak slot does not follow its moved object", fin_weak_live == fin_kept);
  CuAssert(T, "the weak slot of a dead object is not nil", fin_weak_dead == PN_NIL);
  CuAssertIntEquals(T, "the updated finalizer ran with its old data", 0, fin_stale);
  CuAssertIntEquals(T, "the updated finalizer did not run", 1, fin_updated);
  potion_garbagecollect(P, POTION_PAGESIZE, 1); /* no finalizer runs twice */
  CuAssert(T, "a finalizer ran twice", fin_runs <= FIN_N);
}

CuSuite *gc_suite() {
  CuSuite *S = CuSuiteNew();
  SUITE_ADD_TEST(S, gc_test_start);
#ifndef __SANITIZE_ADDRESS__
  SUITE_ADD_TEST(S, gc_test_alloc1);
  SUITE_ADD_TEST(S, gc_test_alloc4);
#endif
  SUITE_ADD_TEST(S, gc_test_forward);
  SUITE_ADD_TEST(S, gc_test_gc_minor);
  SUITE_ADD_TEST(S, gc_test_gc_major);
  SUITE_ADD_TEST(S, gc_test_finalizer);
  return S;
}

int main(int argc, char **argv) {
  POTION_INIT_STACK(sp);
  int count;

  // manually initialize the older generation
  P = potion_gc_boot(sp);
  if (argc == 2) {
#ifdef DEBUG
    if (!strcmp(argv[1], "-DG"))  P->flags |= DEBUG_GC;
    if (!strcmp(argv[1], "-DGv")) P->flags |= (DEBUG_GC|DEBUG_VERBOSE);
#endif
  }
  if (P->mem->old_lo == NULL) {
    struct PNMemory *M = P->mem;
    int gensz = POTION_BIRTH_SIZE * 2;
    void *page = pngc_page_new(&gensz, 0);
    if (page == NULL)
      potion_fatal("Not enough memory");
    SET_GEN(old, page, gensz);
  }
  CuString *out = CuStringNew();
  CuSuite *suite = gc_suite();
  CuSuiteRun(suite);
  CuSuiteSummary(suite, out);
  CuSuiteDetails(suite, out);
  printf("%s\n", out->buffer);
  count = suite->failCount;
  CuSuiteFree(suite);
  CuStringFree(out);
  potion_destroy(P);
  return count;
}
