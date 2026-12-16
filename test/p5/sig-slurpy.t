#!perl
# A signature ending with an array or hash parameter takes the rest of the arguments (it stayed empty);
# typed with the native words int/str (they gave "Invalid signature type") in sig-native-type.t.
use feature "signatures"; no warnings;
sub f($a, @r) { scalar(@r) . " $a [@r]" }
print f(1, 2, 3), "\n";          #=> 2 1 [2 3]
print f(1), "\n";                #=> 0 1 []
sub g($a, %o) { join ",", map { "$_=$o{$_}" } sort keys %o }
print g(1, x => 2, y => 3), "\n"; #=> x=2,y=3
sub h($a, $b = 5, @r) { "$a $b [@r]" }
print h(1), "|", h(1, 2), "|", h(1, 2, 3, 4), "\n"; #=> 1 5 []|1 2 []|1 2 [3 4]
my $s = sub ($x, @y) { "$x:@y" };
print $s->(1, 2, 3), " ", $s->(4), "\n"; #=> 1:2 3 4:
sub k(@r) { scalar @r }
print k(), k(1 .. 5), "\n";      #=> 05
