#!perl
# p2-only
# perltypes' native words int, uint, num, str, bool name the core classes in a signature
# (they gave "Invalid signature type"); perl itself has no typed signatures.
sub f(int $a, str $b, num $c) { "$a $b $c" }
print f(3, "x", 1.5), "\n";     #=> 3 x 1.5
sub g(Int $a) { $a + 1 }
print g(41), "\n";              #=> 42
my const str $s = "string";
print "$s\n";                   #=> string
my const int @a = (0 .. 3);
print "@a\n";                   #=> 0 1 2 3
