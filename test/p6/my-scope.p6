# my in a sub, closure or do block is a variable of its own. The expected output:
#=> z0 z1 z2 o
#=> 3
#=> [1 2]
#=> b
#=> a
#=> 7
#=> 1
#=> 2
#=> 2
#=> 2,4,6
#=> 5
#=> 6
#=> 3
#=> 10
#=> 3
#=> 7
#=> 10
#=> 1
#=> 10
#=> 4
my $z = "o"; sub r($n) { my $z = $n; if $n > 0 { r($n - 1) }; print "z$z " }; r(2); say $z;
my @a = 1, 2; sub h { my @a = 9, 8, 7; @a.elems }; say h(); say @a;
my %h = a => 1; sub hh { my %h = b => 2; %h.keys.join }; say hh(); say %h.keys.join;
my $i = 1; my $f = -> { my $i = 7; $i }; say $f(); say $i;
sub cnt { my $c = 0; my $inc = -> { $c++ }; $inc(); $inc(); $c }; say cnt(); say cnt();
my @subs; for 1..3 -> $n { my $k = $n * 2; @subs.push(-> { $k }) }; say @subs.map({ $_() }).join(",");
my $late = 5; sub uses { $late }; say uses(); $late = 6; say uses();
sub u { my $x; $x //= 3; $x }; my $x = 10; say u(); say $x;
sub d { my ($p, $q) = 1, 2; $p + $q }; my $p = 7; say d(); say $p;
sub o($v) { my $v2 = $v; my $r = $v2 > 0 ?? o($v - 1) !! 0; $v2 + $r }; say o(4);
my $s = 1; my $s2 = do { my $s = 5; $s * 2 }; say $s; say $s2;
my $y = 3; { $y = 4 }; say $y;
