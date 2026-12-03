# qq with / [ ( { | ! delimiters, nested bracket pairs, and closures in strings that contain strings
say "a{(1,2).join(",")}b";                                            #=> a1,2b
say qq/a {1+1} b/;                                                    #=> a 2 b
$_ = 3; say qq/x{.succ}/;                                             #=> x4
my $f = "d"; say qq/sprintf("$f",{(1,2).join(",")}) eq '{$f.uc}'/;    #=> sprintf("d",1,2) eq 'D'
say qq[a [x] {1}];                                                    #=> a [x] 1
say qq|a\|b|;                                                         #=> a|b
say qq/a\/b $f/;                                                      #=> a/b d
my %h = a => 1; say "v=%h{"a"} {"x"}";                                #=> v=1 x
say qq{x};                                                            #=> x
say qq{a {1+1} b};                                                    #=> a {1+1} b
my $y = 5;
say qq{v=$y};                                                         #=> v=5
