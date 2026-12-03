# a range with an undef operand: undef is 0 (p5_range read PN_DBL of undef and crashed)
my @a = (undef..2);
print "@a\n";                         #=> 0 1 2
my @b = ("2"..undef);
print scalar(@b), "\n";               #=> 0
my @c = (undef.."2");
print scalar(@c), "\n";               #=> 3
my @d = (1.5..3.2);
print "@d\n";                         #=> 1 2 3
