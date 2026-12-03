# the sequence operator: one, two (step) or three (ratio) seeds, a value, closure or * as the end
say (1 ... 5).join(",");                  #=> 1,2,3,4,5
say (5 ... 1).join(",");                  #=> 5,4,3,2,1
say (1, 3 ... 11).join(",");              #=> 1,3,5,7,9,11
say (1, 2, 4 ... 64).join(",");           #=> 1,2,4,8,16,32,64
say ("a" ... "e").join(",");              #=> a,b,c,d,e
say (1 ... *)[^5].join(",");              #=> 1,2,3,4,5
say (1, 2 ... * > 6).join(",");           #=> 1,2,3,4,5,6,7
say (10, 8 ... 1).join(",");              #=> 10,8,6,4,2
my @a = 1 ... 3; say @a.elems;            #=> 3
say (10...1).elems;                       #=> 10
say (8, */2 ... (*-*).abs < 2).join(",");  #=> 8,4,2,1
say (1, 1, * + * ... * > 50).join(",");   #=> 1,1,2,3,5,8,13,21,34,55
say (1 ...^ 5).join(",");                 #=> 1,2,3,4
say ("a" ...^ "d").join(",");             #=> a,b,c
my @s = 1, 2, 3; say @s[*-1];             #=> 3
say (1..5).pick(5).sort.join(",");        #=> 1,2,3,4,5
say (1..3).roll(4).elems;                 #=> 4
say (1, 1, &infix:<+> ... *).[^6].join(",");  #=> 1,1,2,3,5,8
my $mul = &infix:<*>; say $mul(3, 4);         #=> 12
say (1, 1, { $^a + $^b } ... 9).[^7].join(","); #=> 1,1,2,3,5,8,13
say (42, 24, * % * ... 0)[*-2];               #=> 6
