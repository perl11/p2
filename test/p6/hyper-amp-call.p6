# x.&f(args), hyper postfix »[i] »<k> ».&f, hyper prefix -« ~« ?«. The expected output:
#=> 4
#=> 7
#=> 6
#=> X
#=> [2 3]
#=> 6
#=> 13
#=> (1 3)
#=> (2 4)
#=> (1 2)
#=> -2
#=> 1 -2 3
#=> 2 -1 4
#=> 3 -6 9
#=> False,True,True
sub f($x) { $x + 1 }
sub g($x, $y) { $x + $y }
say 3.&f;
say 3.&g(4);
say 3.&{ $_ * 2 };
say "x".&uc;
my @r = (1, 2).map({ .&f });
say @r;
say (1, 2, 3).&{ .sum };
say 3.&(* + 10);
my @a = [1, 2], [3, 4];
say @a»[0];
say @a>>[1];
my @h = {a => 1}, {a => 2};
say @h»<a>;
my @n = 1, -2, 3;
say (-<< @n).sum;
say (~« @n).join(" ");
say (@n>>.&f).join(" ");
say (@n».&{ $_ * 3 }).join(" ");
say (?« (0, 1, 2)).join(",");
