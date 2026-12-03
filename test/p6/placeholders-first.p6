# $^name placeholders (any name, $^k is also $k in the block) and List.first
my $c = 0; say (1,2,3,4).first({ $c++; $^x %% 2 });    #=> 2
say $c;                                                #=> 2
say <a b>.map({ $^k ~ ":" ~ $k }).join(",");           #=> a:a,b:b
say (1,2,3).map({ $^x * 2 }).join(",");                #=> 2,4,6
my $f = { $^y - $^x }; say $f(10, 3);                  #=> -7
my $g = { $^b ~ $^a ~ $^name }; say $g(1, 2, 3);       #=> 213
my $abc = 5; say { $^ab + 1 }(1);                      #=> 2
say (1,2,3,4).first(* > 2);                            #=> 3
say (1,2,3,4).first(* > 2, :k);                        #=> 2
say (1,2,3,4).first(* > 1, :end);                      #=> 4
say (1,2,3,4).first(* > 9).defined;                    #=> False
say (5,6).first;                                       #=> 5
