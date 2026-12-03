# a list assignment as a list item / foreach modifier list: its value is the targets after the assignment
my ($a1, $b1);
print join(",", ($a1, $b1) = (1, 2)), "\n";              #=> 1,2
my (%h, $x);
my @r = ((%h, $x) = (1, 2, 3, 4));
print scalar(@r), "\n";                                  #=> 5
my %g; my $n = 0;
$n += $_ foreach %g = (1, 2, 3, 4);
print "$n ", join(",", map { "$_=$g{$_}" } sort keys %g), "\n";   #=> 10 1=2,3=4
my ($y, %k); my $m = 0;
$m += $_ foreach ($y, %k) = (0, 1, 2, 3, 4);
print "$m $y\n";                                         #=> 10 0
