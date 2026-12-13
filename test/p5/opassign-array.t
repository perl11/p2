#!perl
# an array as the rhs of an op-assignment is its count (scalar context). Cross-checked with perl.
my @d = (1, 2); my $a = 6; $a /= @d; my $b = 1; $b += @d; my $s = "n"; $s .= @d; my $q = 5; $q -= @d; print "$a $b $s $q\n"; #=> 3 3 n2 3
my $u = "a"; $u .= "@d"; print "$u\n"; #=> a1 2
