# Set, Bag, Mix and the set operators
say set(1, 2, 2); say <a b a>.Bag; say (a => 1.5, b => 2).Mix; say <a b> (|) <b c>; say <a b> ∩ <b c>; say <a b> (-) <b c>; say <a b> (^) <b c>;
say <a b> (+) <b c>; say <a b b>.Bag (.) <b c>.Bag; say "a" (elem) <a b>; say "c" ∉ <a b>; say <a b> ∋ "a"; say <a> (<=) <a b>; say <a b> (<) <a b>; say <a b>.Set (==) <b a>.Set;
say <a b>.Set eqv <b a>.Set; say <a b a>.Bag<a>; say <a b a>.Bag<x>; say <a b>.Set<a>; say <a b a>.Bag.total; say <a b a>.Bag.elems; say <a b b>.Bag.kxxv.sort;
say [(|)] <a b>, <c>, <d>; say <a b> (^) <b c> (^) <c d>; say (1..3, 1..3 Z(|) 2..4, 2..5); my $h = <a b>.SetHash; $h<a> = False; $h<c> = True; say $h; say $h<b>:delete; say $h;
my $b = BagHash.new; $b<x>++ for ^3; say $b<x>; say set() eqv set(1); say so set(); say Set.new(<a b>) ~~ Set; say <a b>.Set ~~ Bag; say &infix:<(|)>(<a>, <b>, <c>);
my $s = set(1); $s (|)= 5; say $s; say {a => 2, b => 0}.Set; say bag().raku; say +<a b b>.Bag; try { set(1)<2> = True; }; say $!.defined;
#=> Set(1 2)
#=> Bag(a(2) b)
#=> Mix(a(1.5) b(2))
#=> Set(a b c)
#=> Set(b)
#=> Set(a)
#=> Set(a c)
#=> Bag(a b(2) c)
#=> Bag(b(2))
#=> True
#=> True
#=> True
#=> True
#=> False
#=> True
#=> True
#=> 2
#=> 0
#=> True
#=> 3
#=> 2
#=> (a b b)
#=> Set(a b c d)
#=> Set(a d)
#=> (Set(1 2 3 4) Set(1 2 3 4 5))
#=> SetHash(b c)
#=> True
#=> SetHash(c)
#=> 3
#=> False
#=> False
#=> True
#=> False
#=> Set(a b c)
#=> Set(1 5)
#=> Set(a)
#=> bag()
#=> 3
#=> True
