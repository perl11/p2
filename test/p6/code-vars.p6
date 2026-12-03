# &name code variables: parameters (-> &op, sub f(&g)), my &f = .., &f(args), &infix:<op>; "\(" escapes
say "a\(b) \@x \{y}";                        #=> a(b) @x {y}
my @r;
for &infix:<+>, "plus", &infix:<*>, "times" -> &op, $name {
    @r.push("$name=" ~ op(3, 4));
}
say @r.join(",");                            #=> plus=7,times=12
my &f = { $_ * 2 };
say f(5);                                    #=> 10
sub apply(&g, $x) { g($x) }
say apply({ $_ + 1 }, 9);                    #=> 10
sub infix:<plus>($a, $b) { $a + $b }
say &infix:<plus>(2, 3);                     #=> 5
say &infix:<*>(3, 4);                        #=> 12
sub g($x) { $x + 1 }
say &g(1);                                   #=> 2
