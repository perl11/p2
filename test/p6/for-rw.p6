# for over an array: the loop variable is the element, assignments are stored back
my @a = 1,2,3; for @a { $_++ }; say @a;
$_ *= 2 for @a; say @a;
for @a -> $x is rw { $x -= 1; next if $x > 4; $x += 10 }; say @a;
for @a <-> $x { $x = 5 }; say @a;
my @e = 1..4; for @e <-> $x, $y { $x = $y; $y++ }; say @e;
my ($p, $q) = 1, 2; for $p, $q { $_ += 5 }; say "$p $q";
my @s = <ab cb>; for @s { s/b/X/ }; say @s; for @s { $_ ~~ s/X/Y/ }; say @s;
for @a.values { $_ ~= "x"; last if $_ eq "5x" }; say @a;
my @b = 1..3; my @c = @b; for @b { $_ = 0 }; say @b, @c;
for @c -> $x is copy { $x++ }; say @c;
sub f(@l) { for @l { $_ = $_ ~ "!" } }; my @g = <a b>; f(@g); say @g;
#=> [2 3 4]
#=> [4 6 8]
#=> [13 5 7]
#=> [5 5 5]
#=> [2 3 4 5]
#=> 6 7
#=> [aX cX]
#=> [aY cY]
#=> [5x 5 5]
#=> [0 0 0][1 2 3]
#=> [1 2 3]
#=> [a! b!]
