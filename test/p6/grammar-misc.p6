# grammar: exclusive ranges, $0, anonymous parameters, block statement modifiers, orelse, negated
# comparisons, proto/multi without sub, literal multi parameters
say ~(1..^4);                                  #=> 1 2 3
say ~(1^..4);                                  #=> 2 3 4
say ~(1^..^4);                                 #=> 2 3
say ~(1..^4.5);                                #=> 1 2 3 4
say ~('a'..^'d');                              #=> a b c
"abc" ~~ /(b)(c)/;
say ~$0, ~$1;                                  #=> bc
sub two($, $x) { $x }
say two(1, 2);                                 #=> 2
sub ar(@) { "arr" }
say ar([1]);                                   #=> arr
my $a; { $a = 'ok' } if 1;
say $a;                                        #=> ok
my $b = 'x'; { $b = 'no' } unless 1;
say $b;                                        #=> x
my $u;
say ($u orelse 2);                             #=> 2
say (1 orelse 2);                              #=> 1
say 4 !< 5;                                    #=> False
say 3 !== 3;                                   #=> False
say "a" !eq "b";                               #=> True
proto mul(|) {*}
multi mul($a) { $a * 2 }
multi mul($a, $b) { $a * $b }
say mul(3), " ", mul(3, 4);                    #=> 6 12
multi sub fib(1) { 1 }
multi sub fib(2) { 1 }
multi sub fib(Int $i) { fib($i - 1) + fib($i - 2) }
say fib(10);                                   #=> 55
multi sub g("a") { "is a" }
multi sub g(Str $s) { "other $s" }
my $x = "a";
say g("a"), "/", g("b"), "/", g($x);           #=> is a/other b/is a
