# repeat while, and do for / do given / (for ..) / (with ..) as values
my $x = 0;
repeat while $x < 3 { $x++; next if $x == 1; print $x };
say "";
$x = 0;
repeat { $x++ } while False;
say $x;
$x=0;
repeat until $x > 3 { $x++; last if $x == 2 };
say $x;
$x=0;
repeat until $x >= 3 -> $a { print $a.defined; $x++ };
say $x;
my $k = 5 ?? 6 !! 7;
say $k;
say !!0;
my $t = do given 5 { $_ + 1 };
say $t;
say (given 5 { $_ + 2 });
say (do for 1..3 { $_*2 });
my @o = do for 1..4 -> $i { next if $i == 2; $i };
say @o;
say (for <a b> { .uc });
sub wv($v) { with $v { $_ * 2 } else { "none" } };
say wv(4);
say wv(Any);
my @p = (for 1..4 -> $a, $b { $a + $b });
say @p;
my $v = do given 3 { when 3 { "three" }; default { "d" } };
say $v;
say do with 7 { $_ + 1 };
#=> 23
#=> 1
#=> 2
#=> FalseTrueTrue3
#=> 6
#=> False
#=> 6
#=> 7
#=> (2 4 6)
#=> [1 3 4]
#=> (A B)
#=> 8
#=> none
#=> [3 7]
#=> three
#=> 8
