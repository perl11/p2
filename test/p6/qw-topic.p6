# <a b> is one item of a list, { .method } takes the topic. The expected output:
#=> 2
#=> (2 3)
#=> 6
#=> 2
#=> 2
#=> 3
#=> 1
#=> a
#=> xyz
#=> 2
#=> b
#=> 3
#=> a-b
#=> 3
#=> True
#=> (a1 a2 b1 b2)
my &f = { .elems }; say f((1,2));
say (<a b>, <c d e>).map({ .elems });
my @l = 1,2,3; say @l.&{ .sum };
say (<a b>, <c d>).elems; my @w = <a b>, <c d>; say @w.elems; my @v = <a b c>; say @v.elems;
my @o = <a>; say @o.elems; say <a>; for <x y> { print $_ }; for <z> { print $_ }; print "\n";
my %h = <a 1 b 2>; say %h<b>; say <a b c>[1]; say (1, <a b>, 2).elems; say <a b>.join("-");
sub cnt(*@a) { @a.elems }; say cnt(<a b>, "c"); say "b" ~~ any(<a b>); say (<a b> X~ <1 2>);
