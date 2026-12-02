# type smileys (Int:D, Foo:U), smartmatch against classes, the topic method call with colon args
class Node { }
class Leaf is Node { }
my $x = Node.new;
say $x ~~ Node:D;                         #=> True
say Node ~~ Node:D;                       #=> False
say Node ~~ Node:U;                       #=> True
say Leaf.new ~~ Node;                     #=> True
say $x ~~ Leaf;                           #=> False
sub f(Int:D $n) { $n * 2 }
say f(3);                                 #=> 6
say "a" ~~ Int:D;                         #=> False
given (1, 2, 3) { say ~.grep: { $_ > 1 } } #=> 2 3
given "abc" { say .substr: 1 }            #=> bc
