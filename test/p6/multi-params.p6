# Optional, slurpy and coerced parameters, superscript powers. The expected output:
#=> 12:2
#=> 6 3 sa
#=> a: a:1-2-3 int b:5-6
#=> one slurp 2 slurp 0
#=> none m 0 m 2 10 2
#=> 1  -|1 2 3|1 23 4
#=> 42
#=> 4
#=> 42!
#=> a!
#=> i7
#=> 9
#=> 9
#=> -9
#=> 9
#=> 1024
#=> 0.1
#=> anon
#=> 1
#=> True
#=> True
multi o1($x, $y?) { $y.defined ?? "2:$y" !! "1" }; say o1(1), o1(1,2);
multi o2(Int $x, Int $y = 5) { $x + $y }; multi o2(Str $s) { "s$s" }; say o2(1), " ", o2(1,2), " ", o2("a");
multi o3(Str $s, *@r) { "$s:" ~ @r.join("-") }; multi o3(Int $i) { "int" }; say o3("a"), " ", o3("a",1,2,3), " ", o3(4), " ", o3("b", [5,6]);
multi o4(*@r) { "slurp " ~ @r.elems }; multi o4($x) { "one" }; say o4(1), " ", o4(1,2), " ", o4();
class MO { multi method m($x, *@r) { "m " ~ @r.elems }; multi method m() { "none" }; multi method n(Int $x, $y = 9) { $x + $y } }; say MO.new.m, " ", MO.new.m(1), " ", MO.new.m(1,2,3), " ", MO.new.n(1), " ", MO.new.n(1,1);
multi o5($x, *@r, :$k) { "$x {@r.join('')} {$k // '-'}" }; say o5(1), "|", o5(1,2,:k(3)), "|", o5(1,:k(4),2,3);
sub c1(Int() $x) { $x + 1 }; say c1("41"); say c1(3.7); sub c2(Str(Cool) $s) { $s ~ "!" }; say c2(42); say c2("a");
multi c3(Int(Str) $x) { "i$x" }; say c3("7");
say 3²; my $x = 2; say $x³ + 1; say -3²; say (1+2)²; say 2¹⁰; say 10⁻¹;
my $f = -> Int $ { "anon" }; say $f(3); say (-> $ { 1 })(6);
say 3 ~~ Cool; say "a" ~~ Cool; 
