# Subsets, the types of variables and parameters. The expected output:
#=> False
#=> True
#=> False
#=> True
#=> False
#=> True
#=> False
#=> False
#=> OddEven
#=> IntEven
#=> 4
#=> True
#=> True
#=> 3
#=> True
#=> 5
#=> 5
#=> 7
#=> True
#=> False
#=> True
#=> False
#=> True
#=> False
#=> True
#=> False
#=> True
#=> False
#=> True
#=> False
#=> TrueTrueFalse
#=> True
#=> False
#=> True
#=> True
#=> (MyStr)
#=> MyStr
#=> False
#=> even
#=> 3
#=> x
#=> True
#=> 8
#=> True
#=> 4
#=> True
#=> TrueFalse
#=> False
#=> (Even)
#=> (2 4 6)
#=> (2 4 6)
#=> True
#=> True
subset Even of Int where { $_ % 2 == 0 };
say 3 ~~ Even; say 4 ~~ Even; say "a" ~~ Even;
subset Pos where * > 0; say 3 ~~ Pos; say -3 ~~ Pos;
subset EvenPos of Even where * > 0; say 4 ~~ EvenPos; say -4 ~~ EvenPos; say 3 ~~ EvenPos;
subset Odd of Int where { $_ % 2 == 1 };
multi sub ts(Even $y){ 'Even' }; multi sub ts(Odd $y){ 'Odd' }; say ts(3), ts(4);
multi sub mmd(Int $x) { 'Int' }; multi sub mmd(Even $x) { 'Even' }; say mmd(3), mmd(4);
sub odds(Odd $o) { $o + 1 }; say odds(3); my $four = 4; try { odds($four) }; say $!.defined; say "$!".contains("binding to parameter '\$o'");
my Odd $a = 3; try { $a = 4; }; say $a; say $!.defined; $a = 5; say $a; try { $a += 1 }; say $a; $a += 2; say $a;
subset IP::Num of Int where { $^num > 2 }; say 3 ~~ IP::Num; say 1 ~~ IP::Num;
my subset F1 where 5; say 5 ~~ F1; say 6 ~~ F1; my subset F2 where 1|42; say 42 ~~ F2; say 41 ~~ F2;
my subset F3 where /b/; say "abc" ~~ F3; say "xyz" ~~ F3; my subset F4 of Int where ^10; say 9 ~~ F4; say 10 ~~ F4;
my subset F5 where .is-prime; say 7 ~~ F5; say 8 ~~ F5; my subset F6 where Int|Str; say 3 ~~ F6, "a" ~~ F6, 3.5 ~~ F6;
my Str subset MyStr; say "a" ~~ MyStr; say 3 ~~ MyStr; say MyStr ~~ Str; say Str ~~ MyStr; say MyStr; say MyStr.^name; say MyStr.defined;
given 4 { when Odd { say "odd" }; when Even { say "even" } };
my Int $i = 3; try { $i = "a" }; say $i; my Str $s = "x"; try { $s = 3 }; say $s; sub so2(Str $q) { $q }; my $n3 = 3; try { so2($n3) }; say "$!".contains("expected Str but got Int (3)");
my $f = -> Even $x { $x * 2 }; say $f(4); my $five = 5; try { $f($five); 1 }; say $!.defined;
sub ww(Int $x where * > 3) { $x }; say ww(4); my $t = 2; try { ww($t) }; say $!.defined;
class CS { my subset Low of Int where * < 5; method t($x) { $x ~~ Low } }; say CS.new.t(3), CS.new.t(9);
my Even $undef; say $undef.defined; say Even.gist; say (1..6).grep(Even); say (1..6).grep({ $_ ~~ Even });
my \lim = 3; subset Lim where { $_ > lim }; say 4 ~~ Lim; say 2**70 ~~ Int;
