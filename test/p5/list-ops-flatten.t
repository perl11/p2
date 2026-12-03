# arrays among the items of sort/map/grep LIST are spread; @a = COND ? @$r : $s
my @p = (3, 1);
my @x = sort { $a <=> $b } 4, @p;
print "@x\n";                                  #=> 1 3 4
sub numerically { $a <=> $b }
my @y = sort numerically 4, @p;
print "@y\n";                                  #=> 1 3 4
my @m = map { $_ * 2 } 1, @p;
print "@m\n";                                  #=> 2 6 2
my @g = grep { $_ > 1 } 0, @p, 5;
print "@g\n";                                  #=> 3 5
my $t = [1, 2]; my @a;
@a = (ref $t) ? @$t : $t;
print "@a\n";                                  #=> 1 2
my $u = 5;
my @b = (ref $u) ? @$u : $u;
print scalar(@b), " @b\n";                     #=> 1 5
