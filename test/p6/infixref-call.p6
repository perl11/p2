# &[op] is the infix operator as a sub; (EXPR)(args) calls any code value
my $f = &[+];
say $f(1, 2);                             #=> 3
say &[~]("a", "b");                       #=> ab
say (1, 2, 3).reduce(&[*]);               #=> 6
say &[max](3, 7);                         #=> 7
say ({ $^a ~ $^b })("x", "y");            #=> xy
my @c = (-> $x { $x * 10 },);
say @c[0](4);                             #=> 40
