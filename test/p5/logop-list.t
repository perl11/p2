#!perl
# the left operand of || && // is in scalar context: (EXPR), a list literal (its last item), @a (its count);
# @a = EXPR || EXPR assigns the value as a list. Cross-checked with perl.
my @a = (4, 5);
print((length "ab") // "u", "\n"); #=> 2
my $x = (5) // 1; print "$x\n"; #=> 5
my $r = (@a) // 0; print "$r\n"; #=> 2
print((1, 2) // 3, "\n"); #=> 2
my $y = (1, 2) || 0; print "$y\n"; #=> 2
my $z = (0, 0) && 1; print "[$z]\n"; #=> [0]
my $w = @a || 0; print "$w\n"; #=> 2
my @b = (1, 2) || 3; print scalar(@b), "\n"; #=> 1
my @m = (3) && 4; print "@m\n"; #=> 4
my @f = 0 || 5; print "@f\n"; #=> 5
my @e = 1 == 1; print "@e\n"; #=> 1
my @l = (1, 2) or die; print "@l\n"; #=> 1 2
my @c = 0 || (7, 8); print "@c\n"; #=> 7 8
my @d = 1 && (3, 4, 5); print "@d\n"; #=> 3 4 5
my $s = 0 || (7, 8); print "$s\n"; #=> 8
