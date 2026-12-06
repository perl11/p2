# the perl API emulation of lib/p5/ExtUtils-ParseXS, through the XS module test/xs/XSTest
use XSTest;
use XSTest qw(greet :lists);

my $n = 0;
sub is { my ($got, $want, $name) = @_; $n++;
  if (defined $got && defined $want && $got eq $want || !defined $got && !defined $want) { print "ok $n - $name\n" }
  else { print "not ok $n - $name\n# got '", (defined $got ? $got : 'undef'), "' want '", (defined $want ? $want : 'undef'), "'\n" } }
print "1..33\n";

is(sum(1, 2, 3), 6, "imported varargs XSUB");
is(XSTest::sum(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15), 120, "more than 12 arguments");
is(XSTest::nargs(), 0, "no arguments");
is(XSTest::nargs(undef, undef), 2, "undef arguments count");
is(XSTest::twice(21), 42, "an XSUB called by its short name in its package");
is(greet(), "hello world", "default parameter");
is(greet("p2"), "hello p2", "given parameter");
is(XSTest::add2(40, 2), 42, "autocall of a C function");
is(XSTest::plus(3, 4), 7, "ALIAS ix 1");
is(XSTest::times(3, 4), 12, "ALIAS ix 2");
is(XSTest::calc(3, 4), 7, "PREFIX stripped, the main name");
is(XSTest::ANSWER(), 42, "newCONSTSUB in BOOT");
is(join_av([1, "b", 3.5], "-"), "1-b-3.5", "AV argument, av_fetch");
my $l = make_list(4);
is(ref($l), "ARRAY", "AV result is an array reference");
is(join(",", @$l), "1,4,9,16", "av_push");
my @a = (1, 2, 3);
XSTest::set_elem(\@a, 1, "two");
is(join(",", @a), "1,two,3", "av_store writes into the caller's array");
my $h = XSTest::make_hash();
is(ref($h), "HASH", "HV result is a hash reference");
is(join(",", map { "$_=$h->{$_}" } sort keys %$h), "one=1,two=zwei", "hv_stores");
my %h = (k => "v");
my $hr = \%h;
is(XSTest::hash_get($hr, "k"), "v", "hv_fetch");
is(XSTest::hash_get($hr, "none"), undef, "hv_fetch of a missing key");
XSTest::hash_set($hr, "new", 7);
is($h{new}, 7, "hv_store writes into the caller's hash");
is(XSTest::hash_keys({ ab => 1, cde => 2 }), 5, "hv_iterinit/hv_iternext/hv_iterkey");
my @three = XSTest::three();
is(scalar(@three), 3, "PPCODE list in list context");
my $s = XSTest::three();
is($s, "scalar", "GIMME_V scalar");
is(XSTest::call_cb(sub { $_[0] * 2 }, 21), 42, "call_sv G_SCALAR");
is(XSTest::call_eval(sub { die "oops\n" }), "caught: oops\n", "call_sv G_EVAL catches die");
eval { XSTest::die_now("bad things") };
is($@, "bad things at " . __FILE__ . " line " . (__LINE__ - 1) . ".\n", "croak is a die");
is(XSTest::byte_len("\xe9t\xe9"), "3:0", "SvPVbyte of latin-1 characters");
is(ord(XSTest::latin1_byte()), 233, "a byte string result is a latin-1 character");
my $c = XSTest::Counter->new(10);
is(ref($c), "XSTest::Counter", "T_PTROBJ object");
$c->incr;
is($c->incr(5), 16, "the C struct of the object is kept");
my $c2 = XSTest::Counter->new;
is($c2->incr, 1, "a second object");
is($c->incr(0), 16, "objects are separate");
