# Enumerations: declaration forms, types in signatures, class scope. The expected output:
#=> True
#=> False
#=> True
#=> False
#=> False
#=> False
#=> True
#=> f
#=> f
#=> (z1)
#=> 3
#=> y1
#=> z1
#=> y1
#=> 3
#=> x1y1
#=> (0 1 2)
#=> 3
#=> True
#=> x1
#=> z1
#=> 2
#=> 2
#=> aa foo bb bb
#=> True
#=> aa
#=> 3
#=> True
#=> 11
#=> 9
#=> 20
#=> 10
#=> -10
#=> O1::LEFT
#=> 01
#=> 1
#=> s1b
#=> arent
#=> 0
#=> y1
#=> x1
#=> zero
#=> other z1
#=> x1 y1 z1 
#=> D
#=> Int
#=> z1 is 2 and z1
#=> True
#=> True
#=> True
#=> True
#=> True
#=> 2
#=> 2
#=> 3
#=> a
#=> 12
#=> e
#=> b2
#=> 6
enum D <x1 y1 z1>;
say D ~~ Int;
say so x1;
say x1.defined;
say D.defined;
say Int.defined;
class F { }; say F.defined; say F.new.defined;
if D { say "t" } else { say "f" };
if x1 { say "t" } else { say "f" };


say (D::x1, z1).grep(* == 2);
sub plus1(Int $i) { $i + 1 }; say plus1(z1);
sub col(--> D) { y1 }; say col;
class P { has D $.d = z1; method m { $!d } }; say P.new.d; say P.new(d => y1).m;

say [+] x1..z1; say [~] x1, y1;
say D.^enum_value_list.map(*.value);
my @s = D.enums.pairs.sort(*.value); say @s.elems;
say z1.WHAT === D;

say (z1, y1, x1).min; say (z1, y1, x1).max;
{ my enum L <p1 q1>; say q1 + 1; }
say EVAL 'enum EE <r1 s1>; s1 + 1';
enum Str2 (aa => 'foo', bb => 'bar'); say aa, " ", ~aa, " ", bb.key, " ", Str2('bar').key; say aa eq 'foo'; say aa;
enum Flags (R => 1, W => 2, X => 4); say R +| W; say so (R +| W) +& W; 
constant ten = 10; say ten + 1; say ten - 1; say ten * 2; my Int constant nine = 9; say nine + 1;
our enum O1 (:LEFT(-1), :NEUTRAL(0), :RIGHT(1)); say LEFT + 0, NEUTRAL + 0; say LEFT.raku;
enum BE (:!Lies, :Truth); say Lies + 0, Truth + 0;
enum :: < fa fb >; say fb + 0;
constant @stuff = <s1a s1b>; enum Stuff (@stuff); say s1b;
enum Neg << :isnt<isnt> :arent<arent> >>; say arent.value;
enum EmptyE < >; say EmptyE.enums.elems;
sub withs(D $d = y1) { $d }; say withs(); say withs(x1);
multi mm(x1) { "zero" }; multi mm(D $d) { "other $d" }; say mm(x1); say mm(z1);
for D.enums.keys.sort -> $k { print $k, ' ' }; say '';
say y1.^name; say z1.Int.^name;
say "z1 is {z1.value} and {z1}";
say x1 == 0; say 0 == x1; say x1 < z1 < 5; say z1 > 1; say 3 > z1;
class EC { enum C <a b c>; method m { b + 1 } }; say +EC::C::c; say EC.new.m; say EC::C.enums.elems; say EC::C::a;
enum ZE <Z e>; say Z + 1, e + 1; say Z.succ;
my enum rt ('a'..'c' X~ 1 .. 2); say b2; say rt.enums.elems;
