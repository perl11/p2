# list methods with adverbs, number methods, whatever closures
say (1, 5, 3).max(-*); say <a bb c>.max(*.chars); say (1, 1, 2, 1).unique; say (1, 1, 2, 1).squish; say (1, 1, 2, 1).repeated;
say <a A b>.unique(:as(*.lc)); say (1, 2, 3, 4).unique(:with({ $^a % 2 == $^b % 2 })); say <a b c d e>.rotor(2); say <a b c d e>.rotor(2, :partial);
say (1..5).rotor(2 => -1); say <a b c>.batch(2); say <a b c>.combinations(2); say <a b>.antipairs; say (a => 1, b => 2).invert; say (1, 2, 3, 4).pairup;
say (1, 2, 3).produce(&[+]); say <a b c>.classify(*.ord %% 2); say [*] 1..30; say [max] <a c b>; say max 1, 7, 3, 9, 2;
say (3 min 2) max 5; say 255.polymod(16, 16); say 5.expmod(3, 7); say 10.msb; say 10.lsb; say (1, 2, 3).toggle(* < 2); say sort { $^b leg $^a }, <x z y>;
say (1, 2) X+ (10, 20); say <a b> Z~ <c d>; say 1, 3 ... 9; say -5 +& 2**70; say 1 +< 100; say (-2**70) +> 60; say +^5; say "ab" ~| "  ";
say (8, 16).map: 1 +< * - 1; say ((1, 2), (3, 4)).map(*[1]); say (3, 1).map(-*); my \x = 5; say x - 1; my \y := 7; say y * 2;
#=> 1
#=> bb
#=> (1 2)
#=> (1 2 1)
#=> (1 1)
#=> (a b)
#=> (1 2)
#=> ((a b) (c d))
#=> ((a b) (c d) (e))
#=> ((1 2) (2 3) (3 4) (4 5))
#=> ((a b) (c))
#=> ((a b) (a c) (b c))
#=> (a => 0 b => 1)
#=> (1 => a 2 => b)
#=> (1 => 2 3 => 4)
#=> (1 3 6)
#=> {False => [a c], True => [b]}
#=> 265252859812191058636308480000000
#=> c
#=> 9
#=> 5
#=> (15 15 0)
#=> 6
#=> 3
#=> 1
#=> (1)
#=> (z y x)
#=> (11 21 12 22)
#=> (ac bd)
#=> (1 3 5 7 9)
#=> 1180591620717411303424
#=> 1267650600228229401496703205376
#=> -1024
#=> -6
#=> ab
#=> (255 65535)
#=> (2 4)
#=> (-3 -1)
#=> 4
#=> 14
