/**\file lib/p5/p5.h
  p5 runtime library (libp5): perl5 specific natives, kept out of the core.
  Loaded once at startup by front/p2.c; see lib/p5/p5.c.

  (c) 2026 perl11.com */
#ifndef P5_H
#define P5_H

#include <stdio.h>
#include "potion.h"

/* the 12th hidden @_ parameter of a sub that was called with more than 12 arguments is the tuple
 * (PN_P5REST, arg12, arg13, ...): p5args appends them to @_ */
#define PN_P5REST PN_NUM(0x2b6b6b6b)
void p5_file_init(Potion *P);
void p5_table_init(Potion *P);
void p5_string_init(Potion *P);
void p5_number_init(Potion *P);
void p5_env_sync(Potion *P); /* %ENV -> environ before a child process starts */
void p5_hh_enter(Potion *P, PN idx);
void p5_hh_leave(Potion *P);
void p5_eval_init(Potion *P);
void p5_ref_init(Potion *P);
void p5_class_init(Potion *P);
void p5_oo_init(Potion *P);
/* the identity of a value: a hash that has grown leaves a forwarding header behind, whose uniq field is its size */
#define P5_UNIQ(x) (PN_IS_PTR(x) ? ((struct PNObject *)potion_fwd(x))->uniq : PN_NUMHASH(x))
/* endless recursion (an AUTOLOAD that calls itself) dies instead of overflowing the C stack */
#define P5_STACK_CHECK() do { char sc_; if (p5_stack_low(&sc_)) { potion_send(P->lobby, PN_STR("die"), PN_STR("Out of stack: endless recursion")); } } while (0)
int p5_stack_low(const char *here);
void p5_glob_init(Potion *P);
PN p5_symglobal(Potion *P, PN name, const char *sigil, int container); /* the global NAME; container 1/2: made when missing */
void p5_uniprop_init(Potion *P); /* \p{..} (lib/p5/p5uniprop.c) */
void p5_tie_init(Potion *P);
void p5_pack_init(Potion *P);
void p5_xs_init(Potion *P); /* XSLoader::load, DynaLoader::bootstrap (lib/p5/p5xs.c) */
void p5_format_init(Potion *P); /* format, write, formline (lib/p5/p5format.c) */
void p5_version_init(Potion *P); /* p5verscan: version strings (lib/p5/p5version.c) */
PN p5_format_slot(Potion *P, PN qn); /* *NAME{FORMAT} (lib/p5/p5format.c) */
int p5_format_assign(Potion *P, PN qn, PN v); /* *NAME = *OTHER{FORMAT}: 1 if V is a format */
long p5_ival(Potion *P, PN v); /* V in numeric context as an integer (lib/p5/p5number.c) */
void p5_sig_dispatch(Potion *P); /* a pending SIGALRM: run $SIG{ALRM} (lib/p5/p5eval.c) */
PN p5_lastfh_suffix(Potion *P); /* ", <FH> line N" of the last handle read, or nil (lib/p5/p5file.c) */
PN p5_fh_name_of(Potion *P, PN fh); /* the bareword name a handle was selected/written by, or nil (lib/p5/p5format.c) */
PN p5_handle_fmt(Potion *P, PN key, int top); /* $~ (top: $^) of the handle KEY (lib/p5/p5file.c) */
int p5_is_undef_stub(PN c); /* the sub of undef &NAME (lib/p5/p5oo.c) */
PN p5_sub_get(Potion *P, PN name); /* a named sub of the registry ("Pkg::name"), or nil */
int p5_in_eval(void); /* inside eval { } or eval STRING (lib/p5/p5eval.c) */
void p5_sub_set(Potion *P, PN name, PN closure); /* register a named sub */
void p5_sub_del(Potion *P, PN name); /* undef *Pkg::name: forget the sub */
PN p5_call_method(Potion *P, PN closure, PN recv, PN args); /* closure.call(recv, args...) with the signature defaults */
PN p5_class_of(Potion *P, PN v);
PN p5_method_of(Potion *P, PN v, const char *name); /* the method NAME of the class of blessed V, or nil */
PN p5_fh_method(Potion *P, PN h, PN name, PN args); /* IO::Handle methods (lib/p5/p5file.c), PN_NONE: no handle or method */
void p5_stash_alias(Potion *P, PN from, PN to); /* *From:: = *To:: (lib/p5/p5oo.c) */
void p5_isa_alias(Potion *P, PN pkg, PN other);
PN p5_isa_owner(Potion *P, PN v);
PN p5_globundef(Potion *P, PN cl, PN self, PN name, PN pkg);
PN p5_stash_detach(Potion *P, PN name);
PN p5_stash_of(Potion *P, PN t);
int p5_is_pkg(Potion *P, PN name); /* a package of the name, or one below it, exists */
int p5_is_glob(Potion *P, PN v); /* a glob object *name (lib/p5/p5glob.c) */
PN p5_overload_find(Potion *P, PN obj, const char *key); /* the code of use overload, or nil */
PN p5_overload_str(Potion *P, PN obj); /* "$obj" through an overloaded "", or nil */ /* the package a reference is blessed into, or nil */
PN p5_table_pairs(Potion *P, PN tbl); /* %h in list context: key, value, ... */
int p5_is_listret(PN v); /* a sub's list result (lib/p5/p5table.c) */
int p5_want_ctx(void);
void p5_want_put(int w); /* the wantarray context set by the call site (lib/p5/p5eval.c) */
PN p5_flatlist(Potion *P, PN t); /* T with the list results among its elements spliced in */
PN p5_frame_get(void);
void p5_frame_set(PN f);
void p5_at_text(char *atb, size_t n, PN at); /* "<eval> line N" -> "(eval N) line N" */
PN p5_listret_scalar(PN v); /* a list result in scalar context: the count, or the last element of a (a, b) list */
PN p5_ovl_numeq(Potion *P, PN a, PN b, int *handled); /* == through an overloaded == or <=> */
int p5_sel_out(Potion *P, const char *s, long len); /* write to the select()ed handle: 1 if there is one */
PN p5_tonum(Potion *P, PN v); /* V in numeric context: an integer, bigint or double (lib/p5/p5number.c) */
PN p5_tostr(Potion *P, PN v); /* string value of v: a code reference is CODE(0x...) */
int p5_is_sref(Potion *P, PN v); /* a scalar reference (\$x, \"str") */

/* a p5 string is a sequence of characters, stored as UTF-8; bytes are the characters U+00..U+FF. Input, output, file names and
 * sources convert (lib/p5/p5file.c): */
PN p5_chars(Potion *P, const char *b, size_t n); /* the bytes B as a string */
char *p5_octets(Potion *P, PN s, size_t *n, int *wide); /* malloc'ed: the bytes of S; *wide: a character > U+FF, S in UTF-8 */
PN p5_bytes(Potion *P, PN s); /* S with its characters as bytes, a PNBytes; S itself when it is ASCII or has a wide character */
const char *p5_cstr(Potion *P, PN s); /* S as a C string for the system (valid for the next 8 calls) */
PN p5_bytesem(Potion *P, PN s); /* under use bytes: the octets of the UTF-8 encoding when S has a character > U+FF */
void p5_fputs(Potion *P, PN s, FILE *f);
PN p5_swap_locpkg(Potion *P, PN pkg);
long p5_lmark(void); /* the save stack of local $r->{k} (p5table.c) */
void p5_lpop_to(Potion *P, long mark);
#endif
