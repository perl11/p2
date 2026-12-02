# === value identity across types; :$x colon pairs are x => $x and bind named parameters
class Node { }
say 5 === Int;                            #=> False
say 5 === 5;                              #=> True
say "a" === "a";                          #=> True
my $n = Node.new;
say $n === $n;                            #=> True
say $n === Node.new;                      #=> False
say 2**70 === 2**70;                      #=> True
sub f(:$x) { $x }
my $x = 5;
say f(:$x);                               #=> 5
say f(x => 6);                            #=> 6
sub g(:$x!, :$y = 3) { "$x $y" }
say g(:x(2), :y(4));                      #=> 2 4
my %h = :$x;
say %h.keys;                              #=> (x)
