# references compare equal with eq / ne (their strings are interned like every other string)
sub f { 1 }
my $r = \&f; my $q = $r;
print(($q eq $r) ? "eq\n" : "ne\n");      #=> eq
my $a = [1]; my $b = $a;
print(($a eq $b) ? "eq\n" : "ne\n");      #=> eq
my $h = {}; my $g = $h;
print(($g ne $h) ? "ne\n" : "eq\n");      #=> eq
print(([1] eq [1]) ? "eq\n" : "ne\n");    #=> ne
