# warnings_like, require_ok, use_ok, run_multiple_progs of test/p5/test.pl (as perl's t/test.pl). Cross-checked with perl.
BEGIN { require "./test/p5/test.pl"; }
plan(tests => 13);
warnings_like(sub { warn "aa 1\n"; warn "bb 2\n" }, [qr/aa \d/, "bb 2\n"], "two warnings");
warnings_like(sub { 1 }, [], "none");
require_ok('strict');
use_ok('strict');
require_ok('v5.5.640');
run_multiple_progs('', \*DATA);
__END__
print "hello\n";
EXPECT
hello
########
# NAME second
print 1 + 2, "\n"; print "x\n";
EXPECT
3
x
########
-l
print "with -l";
EXPECT
with -l
########
die "boom\n";
EXPECT
OPTION regex
^bo+m
########
# SKIP not here
print "never\n";
EXPECT
never
########
# TODO a todo
print "got\n";
EXPECT
want
