sub lst(@items) { @items.elems }
say lst((1,2,3));                       #=> 3
sub two($a, $b) { "$a|$b" }
say two((1,2), 3);                      #=> 1 2|3
say two(1, 2);                          #=> 1|2
my @x = 4,5,6;
say lst(@x);                            #=> 3
say (1,2,3).elems;                      #=> 3
say join("-", (1,2,3));                 #=> 1-2-3
say elems((1,2,3));                     #=> 3
say max((3,9,2));                       #=> 9
say sum((1,2,3));                       #=> 6
say reverse((1,2,3));                   #=> (3 2 1)
say sort((3,1,2));                      #=> (1 2 3)
say ((1,2),(3,4)).elems;                #=> 2
sub sl(*@a) { @a.elems }
say sl((1,2,3));                        #=> 3
say sl((1,2),(3,4));                    #=> 4
my @sa = 3,1,2;
say sum(@sa);                           #=> 6
say sort(@sa);                          #=> (1 2 3)
say sum(1,2,3);                         #=> 6
say elems(@sa);                         #=> 3
