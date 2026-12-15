# say / .gist of lists, arrays, pairs, hashes (keys sorted) and matches. Checked against raku.
say (1, 2);                         #=> (1 2)
my @a = 1, 2, 3;
say @a;                             #=> [1 2 3]
say [1, 2];                         #=> [1 2]
say (1, (2, 3));                    #=> (1 (2 3))
say ("a", "b");                     #=> (a b)
my %h = b => 2, a => 1;
say %h;                             #=> {a => 1, b => 2}
say (a => 1);                       #=> a => 1
say ();                             #=> ()
say (1, 2).gist;                    #=> (1 2)
say "x" ~~ /x/;                     #=> ｢x｣
