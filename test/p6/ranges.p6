# Range objects, endless ranges, arrays and lists
say 1..3; say ^3; say 1^..^5; say "a".."c"; say (1..3).raku;
say (1..^3).excludes-max; say (1..3).bounds; say (1..10).max; say 2.5 ~~ 1..3; say 3 ~~ 1..^3; say "b" ~~ "a".."c"; say (2..3) ~~ (1..5);
say (1..*)[3]; say (1..*)[^3]; say (1..Inf).first(* > 5); say (1..*).map(* * 2)[^3]; say (1..*).grep(* %% 3).head(2); say <a b> Z 1..*;
say (1..3).WHAT; say [1..3]; say (1..3, 5); say (1..3).list; say (1..3) eqv (1..3); say (1..3) eqv (1, 2, 3);
my @a = 1..3; @a.push(4); say @a; say @a.WHAT; say (1, 2).WHAT; my @b = @a; @b.push(5); say @a.elems; my @c := @a; @c.push(6); say @a.elems;
say 1 ~~ (1, 2); say (1, 2) ~~ (1, 2); say (1, 2, 3) ~~ (1, **); say (1, 2, 3) ~~ (1, *, 3);
for 1..* { last if $_ > 3; print $_ }; say "";
#=> 1..3
#=> ^3
#=> 1^..^5
#=> "a".."c"
#=> 1..3
#=> True
#=> (1 3)
#=> 10
#=> True
#=> False
#=> True
#=> True
#=> 4
#=> (1 2 3)
#=> 6
#=> (2 4 6)
#=> (3 6)
#=> ((a 1) (b 2))
#=> (Range)
#=> [1 2 3]
#=> (1..3 5)
#=> (1 2 3)
#=> True
#=> False
#=> [1 2 3 4]
#=> (Array)
#=> (List)
#=> 4
#=> 5
#=> False
#=> True
#=> True
#=> True
#=> 123
