#!perl
# use English: the long names are the variables themselves
use English qw( -no_match_vars );
{ local $OFS = "-"; local $ORS = "!\n"; print 1,2; } "abc" =~ /b(c)/; print "$LAST_PAREN_MATCH ", $PID == $$ ? 1:0, "$PROGRAM_NAME" eq $0 ? 1:0, "\n"; eval { die "x\n" }; print "err $EVAL_ERROR"; for (1,2) { print "$ARG;" } sub f { print "$ARG[1]@ARG\n" } f(3,4); { local $LIST_SEPARATOR = ":"; my @a=(1,2); print "@a\n" }
#=> 1-2!
#=> c 11
#=> err x
#=> 1;2;43 4
#=> 1:2
