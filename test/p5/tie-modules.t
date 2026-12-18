# Tie::Hash/Tie::Array/Tie::Scalar (p2's stand-ins) with their Std classes, a bareword tie class, UNTIE, tie %$r / @$r. Cross-checked with perl.
use Tie::Hash; use Tie::Array; use Tie::Scalar;
tie my %h, 'Tie::StdHash'; $h{b} = 2; $h{a} = 1; print join(",", map { "$_=$h{$_}" } sort keys %h), " ", exists $h{a} ? 1 : 0, "\n";
delete $h{a}; print join(",", sort keys %h), "\n"; %h = (); print scalar(keys %h), "\n";
tie my @a, 'Tie::StdArray'; push @a, 1, 2, 3; print "@a ", scalar(@a), " ", pop(@a), " ", shift(@a), " @a\n";
unshift @a, 9; print "@a $#a\n";
tie my $s, 'Tie::StdScalar', 5; print "$s\n"; $s = 7; print "$s ", ref(tied $s), "\n";
tie my %e, 'Tie::ExtraHash', 'x'; $e{k} = 'v'; print $e{k}, " ", (tied %e)->[1], "\n";
{ package MyH; our @ISA = ('Tie::StdHash'); sub STORE { $_[0]{$_[1]} = uc $_[2] } }
tie my %m, 'MyH'; $m{x} = 'abc'; print $m{x}, "\n";
{ package U; sub TIEHASH { bless {}, shift } sub UNTIE { print "Untied\n" } }
tie %u, U; print ref(tied %u), "\n"; untie %u; print "end\n";
package TR; sub TIEHASH { bless [], shift } sub FIRSTKEY { "k1" } sub NEXTKEY { undef } sub FETCH { "v($_[1])" } sub STORE { print "STORE $_[1]=$_[2]\n" }
package TA; sub TIEARRAY { bless [], shift } sub FETCHSIZE { 2 } sub FETCH { "e$_[1]" }
package main;
{ my $h = {}; tie %$h, 'TR'; print ref(tied %$h), "\n"; my @k = keys %$h; print "@k\n"; print $h->{x}, "\n"; $h->{y} = 3;
my $r = []; tie @$r, 'TA'; print ref(tied @$r), " ", scalar(@$r), " $r->[1]\n";
tie my %plain, 'TR'; print $plain{z}, "\n";
}
