# `X or $v = Y` / `X and $v = Y`: or/and bind looser than the assignment on their right
my $f;
0 or $f = 1;
print "$f\n";                         #=> 1
my $g;
eval { 0 } or $g = 2;
print "$g\n";                         #=> 2
my $h; my $r = 0 or $h = 3;
print "$h\n";                         #=> 3
my $i; my $s = 1 and $i = 4;
print "$i $s\n";                      #=> 4 1
my @a = (0 or 5);
print "@a\n";                         #=> 5
my ($e, $w); my $op = "t";
$op eq "t" || $op eq "B" and ($e, $w) = (1, "is");
print "$e $w\n";                      #=> 1 is
