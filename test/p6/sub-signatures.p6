# Sub-signatures and renamed named parameters. The expected output:
#=> 12
#=> 34
#=> 12
#=> 34
#=> a1
#=> b2
#=> a1
#=> b2
#=> a1 a
#=> b2 b
#=> 1|2|3;4
#=> 5
#=> 2 21
#=> 3
#=> (2 12)
#=> 3
#=> 6
#=> 15
#=> 3 4
#=> 5
#=> 2|(Any)|(Any)
#=> 2|3|(Any)
#=> False
#=> False
#=> 4
#=> 2
#=> two 1 2
#=> three 3
#=> 10 x ran
#=> 8
#=> 2
#=> 9
#=> 12
#=> 12
#=> 1b
#=> False
#=> a=1
for (1,2),(3,4) -> ($a, $b) { say "$a$b" }
for (1,2),(3,4) -> [$a, $b] { say "$a$b" }
for a=>1,b=>2 -> (:$key, :$value) { say "$key$value" }
for a=>1,b=>2 -> (:key($k), :value($v)) { say "$k$v" }
for a=>1,b=>2 -> Pair $p (:$key, :$value) { say "$key$value ", $p.key }
sub f1($x, [$y, *@z]) { "$x|$y|" ~ @z.join(';') }; say f1(1,(2,3,4));
sub f2(($x, $y)) { $x+$y }; say f2((2,3));
sub f3(@a [$x, *@b]) { "$x " ~ @a.elems ~ @b.elems }; say f3((2,3));
my $f = -> ($a, $b) { $a+$b }; say $f((1,2));
say ((1,2),(3,4)).map(-> ($a, $b) { $a * $b });
sub f4(:$h (:$a)) { $a }; say f4(h => {a=>3});
for (1,(2,3)),(4,(5,6)) -> ($a, ($b, $c)) { say $a+$b+$c }
sub f5(:key($k), :$b) { "$k $b" }; say f5(key => 3, b => 4);
multi g1(:x($y)!) { $y }; say g1(:x(5));
sub f6([$x, $y?, $z?]) { "$x|" ~ $y.gist ~ "|" ~ $z.gist }; say f6([2]); say f6([2,3]);
my $e = try { f6([]); 1 }; say $e.defined; my @too = 1,2,3,4; $e = try { f6(@too); 1 }; say $e.defined;
class A { has $.x }; for A.new(x => 4), A.new(x => 2) -> $ (:$x) { say $x }
multi g2(($a, $b)) { "two $a $b" }; multi g2(($a, $b, $c)) { "three $c" }; multi g2($x) { "one $x" }; say g2((1,2)); say g2((1,2,3));
sub f7(Pair (Int:D :key($plan), Pair :value((Str:D :key($desc), :value(&tests))))) { "$plan $desc " ~ tests() }; say f7(10 => 'x' => { "ran" });
sub f8(($a, $b = 7)) { $a + $b }; say f8((1,)); say f8((1,1));
my $a = 9; for ((1,2),) -> ($a, $b) { }; say $a;
my &h1 = -> [$x, $y] { $x * $y }; say h1([3,4]); class M { method m($q, (:$k, *%r)) { "$q$k" } }; say M.new.m(1, {k => 2});
sub f9([Int $x, Str $y]) { "$x$y" }; say f9([1,"b"]); $e = try { f9([1,2]); 1 }; say $e.defined;
for {a=>1}.pairs -> (:$key, :$value) { say "$key=$value" }
