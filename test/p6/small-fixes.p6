my @q := (1,2); say @q.elems;                               #=> 2
my $a = 5; my $b := $a; say $b;                             #=> 5
my %h := {a => 1}; say %h<a>;                               #=> 1
my ($x, $y) := (3,4); say $x + $y;                          #=> 7
say +my @r = 7, 8, 9;                                       #=> 3
say @r;                                                     #=> [7 8 9]
my $n = +my @s := 4, 5;
say $n;                                                     #=> 2
say 1 !=== 2;                                               #=> True
say 1 !=== 1;                                               #=> False
say ∞ > 10;                                                 #=> True
my $hr = {k => 3}; say %$hr<k>;                             #=> 3
sub lastname { "smith" }; say lastname;                     #=> smith
sub nextone($v) { $v + 1 }; say nextone(1);                 #=> 2
my @k; for 1..3 { next if $_ == 2; @k.push($_) }
say @k;                                                     #=> [1 3]
class G { method getme() returns G { self }; method v { 5 } }
say G.new.getme.v;                                          #=> 5
my $r = try ...;
say $r.defined;                                             #=> False
sub fwd($a, $b) { $a + $b }
say fwd(1, 2);                                              #=> 3
