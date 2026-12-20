# cperl native lexicals: my int/uint/num/str $x convert on assignment, int % is C's, int ops stay integers
my int $a = -13; my int $b = 4;
print $a % $b, "\n";
my int $i = "42abc"; my int $f = 2.9; my num $n = 3; my str $s = 42;
print "$i $f ", $n + 0.5, " ", $s . "x", "\n";
my str $e = undef; print defined $e ? "def" : "undef", "\n";
{ my $x = 2.5; my int $t; $t = $x * 2; print "$t\n"; }
{ my $f = 2.5; print $f * 2, "\n"; }
my int $s2 = 0; for (my int $k = 0; $k < 10; $k++) { $s2 += $k } print "$s2\n";
$s2 += 2.75; print "$s2\n";
eval { my int $z = 0; my int $r = $b % $z; }; print $@ =~ /^Illegal modulus zero/ ? "ok\n" : "not ok $@\n";
{ my str $d; print defined $d ? "def" : "undef", " ", length($d), " ", length(12345), "\n"; }
sub nstr_len (str $s) { length $s } print nstr_len(12345), "\n";
