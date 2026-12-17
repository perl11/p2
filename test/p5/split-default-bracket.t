# split with no string argument splits $_, also inside [ ]: [ split ' ' ], [ split ], [ split /,/ ]. Cross-checked with perl.
my @f = map { [ split ' ' ] } ("b 2", "a 1");
print "$f[1][0] $f[1][1]\n";
$_ = "x,y,z"; my $r = [ split /,/ ]; print scalar(@$r), " $r->[2]\n";
$_ = " p  q "; my $w = [ split ]; print join("|", @$w), "\n";
