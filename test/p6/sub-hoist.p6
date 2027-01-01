# subs called above their definition, slips in method calls, more named arguments, join, extension
{ say a1(3); my $x = 5; say f5(:a(1), :b(2), :c(3), :d(4), :e(5), :f(6)); say fact(5); say isev(4);
  sub a1($n) { helper($n) + 1 }
  sub helper($n) { $n * 2 }
  sub a2($n) { $n + $x }
  say a2(2); my $s = "x$x"; sub st { "s: $s" }; say st();
  sub f5(*%h) { %h.keys.sort.join }; sub fact($n) { $n < 2 ?? 1 !! $n * fact($n - 1) }; sub isev($n) { $n == 0 ?? True !! isod($n - 1) }; sub isod($n) { $n == 0 ?? False !! isev($n - 1) };
  { say in1(2); my $q = 3; sub in1($z) { $z + 40 }; sub in2 { $q }; say in2(); }
  class P { method m(*@a, *%h) { "@a[] {%h.keys.sort}" } }; my @l = 1,2; my %o = k => 1; say P.new.m(|@l); say P.new.m(|@l, |%o); say "abc".substr(|(1,1));
  sub named(:$a, *%r) { "$a {%r.elems}" }; say named(a => 1, b => 2, c => 3, d => 4); }
{ say time.^name; say time ~~ Int; my $t = time; say $t ~~ Int;
  say join ' ', floor(1.5), 2, 3, 4, 5, 6, 7;
  sub ds(*%args) { my %h = (|{year => 1984, %args}); %h.sort.join(",") }; say ds(month => 3); say ds month => 0; say ds(); say ds :a(1), :b(2);
  sub frac($x) { $x - floor($x) }; sub ndp($x) { my $f = frac $x; $f == 0 ?? 0 !! ($f.chars-2) }; say ndp 2.125; my $q = ndp 2.5; say $q; say frac(2.25);
  sub modf($x) { my $i = $x.Int; ($x - $i, $i) }; my ($df, $d) = modf 24.5; say $df, " ", $d; my ($a,$b,$c) = modf 2.5; say $a, $b;
  my $k = 0; Nil while $k++ < 3; say $k; $k = 0; sub tt { $k++ }; my $z = tt; Nil while tt() < 5; say $k; }
{ our $c = 2; sub tbc($x) { $c += $x }; sub tester(&m) { m(4) }; tester(&tbc); say $c; for a => 1 { say .key, .value }; sub d1(@a?, %h?) { @a.^name, %h.^name }; say d1(); say "foo.tar.gz".IO.extension(:2parts), " ", "foo.tar.gz".IO.extension("x"), " ", "foo.tar.gz".IO.extension("x", :parts(0..2)), " ", "foo".IO.extension("x"); given 5 -> $t { say "t$t" } }
#=> 7
#=> abcdef
#=> 120
#=> True
#=> 7
#=> s: x5
#=> 42
#=> 3
#=> 1 2 
#=> 1 2 k
#=> b
#=> 1 3
#=> Int
#=> True
#=> True
#=> 1 2 3 4 5 6 7
#=> month	3,year	1984
#=> month	0,year	1984
#=> year	1984
#=> a	1,b	2,year	1984
#=> 3
#=> 1
#=> 0.25
#=> 0.5 24
#=> 0.52
#=> 4
#=> 6
#=> 6
#=> a1
#=> (Array Hash)
#=> tar.gz "foo.tar.x".IO "foo.x".IO "foo.x".IO
#=> t5
