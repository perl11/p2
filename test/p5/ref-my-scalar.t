#!perl
# \my $x: declares $x and aliases it (open to an in-memory buffer). Cross-checked with perl.
open(my $out, ">", \my $buf) or die "open"; print $out "x"; printf $out "%d", 5; close $out; print "[$buf]\n"; #=> [x5]
my $r = \my $b; $$r = 3; print "$b\n"; #=> 3
$b = 4; print "$$r\n"; #=> 4
