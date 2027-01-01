# the enum Order
say 1 <=> 2; say "b" cmp "a"; say "a" leg "a"; say 2 <=> 1 == More; say (1 cmp 2) ~~ Order; say Order::Less; say Less.Int; say (1 <=> 2).WHAT;
say (3,1,2).sort(* <=> *); say (3,1,2).sort({ $^b <=> $^a }); say <b a c>.sort(* cmp *); say (1 <=> 1) || (2 <=> 3); say (1 <=> 2) || 5;
say so 1 <=> 1; say Order.^name; say (1 <=> 2).raku; say -(1 <=> 2); say (1 <=> 2) + 5; my $r = 2 cmp 10; say $r; say "2" cmp "10"; say 2 <=> "10";
say Same == 0; say (1 cmp 2) === Less; say (1,2,3) Z<=> (3,2,1); say (1,2) >>cmp<< (2,1); say max(3, 9, 4); say min(<b a>); say "a" min "b";
say (3,1,2).sort(-*); say +"3.5"; say +"0x1f"; say +[1,2,3]; say +{a => 1}; say so 3 <=> 3 == Same;
given 1 <=> 2 { when Less { say "less" } }
say (4, 2, 7).sort: { $^a <=> $^b }; say <10 9 8>.sort(+*); say 1 cmp 1.5; say sort { $^b leg $^a }, <x y>; 
my \v := 70000; say v - 65536; sub f(\b) { b + 1 }; say f(2);
#=> Less
#=> More
#=> Same
#=> True
#=> True
#=> Less
#=> -1
#=> (Order)
#=> (1 2 3)
#=> (3 2 1)
#=> (a b c)
#=> Less
#=> Less
#=> False
#=> Order
#=> Order::Less
#=> 1
#=> 4
#=> Less
#=> More
#=> Less
#=> True
#=> True
#=> (Less Same More)
#=> (Less More)
#=> 9
#=> a
#=> a
#=> (3 2 1)
#=> 3.5
#=> 31
#=> 3
#=> 1
#=> True
#=> less
#=> (2 4 7)
#=> (8 9 10)
#=> Less
#=> (y x)
#=> 4464
#=> 3
