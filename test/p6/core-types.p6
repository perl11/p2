# type objects of the core classes
say Pair; say Array[Int]; say Pair.^name; say (a => 1).WHAT === Pair; say ((a => 1), 2).grep(Pair); say Int ~~ Cool; say Array ~~ List; say (2, "a").grep({ .WHAT === Int }); say {;} ~~ Callable;
say (1, 2) ~~ Positional; say 5 ~~ Positional; say Array.new(1, 2); say Pair.new("a", 1); say Pair.new(key => "a", value => 1); say Range.new(1, 3); say Pair // 5; for Int, Str -> $t { say $t }
for 3, Int -> \t { say t }; say 1 <=> 2; say "b" cmp "a"; say (1 <=> 1) == 0; say Order::More.Int; say q{"a" ~ "b"}.EVAL;
#=> (Pair)
#=> (Array[Int])
#=> Pair
#=> True
#=> (a => 1)
#=> True
#=> True
#=> (2)
#=> True
#=> True
#=> False
#=> [1 2]
#=> a => 1
#=> a => 1
#=> 1..3
#=> 5
#=> (Int)
#=> (Str)
#=> 3
#=> (Int)
#=> Less
#=> More
#=> True
#=> 1
#=> ab
