/* An XS module for the tests of lib/p5/ExtUtils-ParseXS: the parts of the perl API that
 * MIME::Base64 and Digest::MD5 do not use (arrays, hashes, callbacks, eval, objects, context). */
#define PERL_NO_GET_CONTEXT
#include "EXTERN.h"
#include "perl.h"
#include "XSUB.h"

typedef struct { IV count; } counter_t;
typedef counter_t *XSTest__Counter;

static int add2(int a, int b) { return a + b; }

MODULE = XSTest		PACKAGE = XSTest		PREFIX = xst_

PROTOTYPES: DISABLE

BOOT:
    newCONSTSUB(gv_stashpv("XSTest", GV_ADD), "ANSWER", newSViv(42));

IV
sum(...)
    PREINIT:
	I32 i;
    CODE:
	RETVAL = 0;
	for (i = 0; i < items; i++)
	    RETVAL += SvIV(ST(i));
    OUTPUT:
	RETVAL

int
nargs(...)
    CODE:
	RETVAL = items;
    OUTPUT:
	RETVAL

char *
greet(name = "world")
	char *name
    CODE:
	RETVAL = form("hello %s", name);
    OUTPUT:
	RETVAL

int
add2(a, b)
	int a
	int b

int
xst_calc(a, b)
	int a
	int b
    ALIAS:
	plus = 1
	times = 2
    CODE:
	RETVAL = ix == 2 ? a * b : a + b;
    OUTPUT:
	RETVAL

SV *
join_av(av, sep)
	AV *av
	const char *sep
    PREINIT:
	SSize_t i;
    CODE:
	RETVAL = newSVpvs("");
	for (i = 0; i <= av_len(av); i++) {
	    SV **svp = av_fetch(av, i, 0);
	    if (i) sv_catpv(RETVAL, sep);
	    if (svp) sv_catsv(RETVAL, *svp);
	}
    OUTPUT:
	RETVAL

AV *
make_list(n)
	IV n
    PREINIT:
	IV i;
    CODE:
	RETVAL = newAV();
	sv_2mortal((SV *)RETVAL);
	for (i = 1; i <= n; i++)
	    av_push(RETVAL, newSViv(i * i));
    OUTPUT:
	RETVAL

void
set_elem(av, i, v)
	AV *av
	IV i
	SV *v
    CODE:
	av_store(av, i, newSVsv(v));

HV *
make_hash()
    CODE:
	RETVAL = newHV();
	sv_2mortal((SV *)RETVAL);
	hv_stores(RETVAL, "one", newSViv(1));
	hv_stores(RETVAL, "two", newSVpvs("zwei"));
    OUTPUT:
	RETVAL

SV *
hash_get(hv, key)
	HV *hv
	const char *key
    PREINIT:
	SV **svp;
    CODE:
	svp = hv_fetch(hv, key, strlen(key), 0);
	RETVAL = svp ? newSVsv(*svp) : &PL_sv_undef;
    OUTPUT:
	RETVAL

void
hash_set(hv, key, v)
	HV *hv
	const char *key
	SV *v
    CODE:
	hv_store(hv, key, strlen(key), newSVsv(v), 0);

SV *
hash_keys(hv)
	HV *hv
    PREINIT:
	HE *he;
	I32 n = 0;
	char *k;
	I32 kl;
    CODE:
	hv_iterinit(hv);
	while ((he = hv_iternext(hv))) {
	    k = hv_iterkey(he, &kl);
	    n += kl;
	}
	RETVAL = newSViv(n);
    OUTPUT:
	RETVAL

void
three()
    PPCODE:
	if (GIMME_V == G_LIST) {
	    EXTEND(SP, 3);
	    mPUSHi(1);
	    mPUSHi(2);
	    mPUSHi(3);
	} else {
	    mXPUSHs(newSVpvs("scalar"));
	}

SV *
call_cb(cb, arg)
	SV *cb
	SV *arg
    PREINIT:
	dSP;
	int count;
    CODE:
	ENTER;
	SAVETMPS;
	PUSHMARK(SP);
	XPUSHs(arg);
	PUTBACK;
	count = call_sv(cb, G_SCALAR);
	SPAGAIN;
	RETVAL = count == 1 ? newSVsv(POPs) : &PL_sv_undef;
	PUTBACK;
	FREETMPS;
	LEAVE;
    OUTPUT:
	RETVAL

SV *
call_eval(cb)
	SV *cb
    PREINIT:
	dSP;
	int count;
    CODE:
	PUSHMARK(SP);
	PUTBACK;
	count = call_sv(cb, G_SCALAR | G_EVAL);
	SPAGAIN;
	(void)POPs;
	PUTBACK;
	RETVAL = SvTRUE(ERRSV) ? newSVpvf("caught: %" SVf, SVfARG(ERRSV)) : newSVpvs("no error");
	PERL_UNUSED_VAR(count);
    OUTPUT:
	RETVAL

void
die_now(msg)
	const char *msg
    CODE:
	croak("%s", msg);

SV *
byte_len(sv)
	SV *sv
    PREINIT:
	STRLEN len;
    CODE:
	(void)SvPVbyte(sv, len);
	RETVAL = newSVpvf("%d:%d", (int)len, SvUTF8(sv) ? 1 : 0);
    OUTPUT:
	RETVAL

SV *
latin1_byte()
    CODE:
	RETVAL = newSVpvn("\xe9", 1);
    OUTPUT:
	RETVAL

MODULE = XSTest		PACKAGE = XSTest::Counter

XSTest::Counter
new(cls, start = 0)
	const char *cls
	IV start
    CODE:
	Newx(RETVAL, 1, counter_t);
	RETVAL->count = start;
    OUTPUT:
	RETVAL

IV
incr(self, by = 1)
	XSTest::Counter self
	IV by
    CODE:
	RETVAL = (self->count += by);
    OUTPUT:
	RETVAL

MODULE = XSTest		PACKAGE = XSTest

int
unary_len(s)
	SV *s
    PROTOTYPE: $
    CODE:
	RETVAL = (int)sv_len(s);
    OUTPUT:
	RETVAL

SV *
hop_back(s)
	SV *s
    PROTOTYPE: $
    PREINIT:
	STRLEN len;
	U8 *p, *e;
    CODE:
	p = (U8 *)SvPVutf8(s, len);
	e = p + len;
	RETVAL = boolSV(utf8_hop(e, -1) == p + len - UTF8SKIP(utf8_hop(e, -1)));
    OUTPUT:
	RETVAL
