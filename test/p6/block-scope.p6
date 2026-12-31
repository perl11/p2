# A `my` in a block hides the variable of an enclosing block. The expected output:
#=> 2
#=> 1
#=> 3
#=> 1
#=> 1
#=> 2
#=> (b)
#=> (a)
#=> 1
#=> 1
#=> 1
#=> 1
#=> 5
#=> 1
#=> 2
#=> False
#=> 1
#=> 7
#=> 3
#=> 5
#=> 1
#=> 1
#=> 1
#=> 421
#=> 1
#=> 2
#=> 7
#=> 2
#=> in 2 and 3
#=> m
#=> 2
#=> 1
#=> [4 5]
#=> 6
#=> 3
#=> e
#=> caught inner
#=> (10 20 30)
#=> 1
#=> (b c)
#=> 3
#=> 11
#=> [9 4]
#=> 9 9 4
#=> [1 2]
#=> 3
#=> 6
#=> 1
#=> 6
#=> 5
#=> 4
#=> 3
#=> 1
#=> 6
#=> 6
#=> 3
#=> 1
#=> 4
#=> 3
#=> 2
#=> 3
#=> 8
#=> c in 1 2
#=> 1
#=> 2
#=> 1 1
#=> 2 2
#=> 6
my $x = 1; { my $x = 2; say $x }; say $x;
if True { my $x = 3; say $x }; say $x;
my @a = 1,2; { my @a = 9; say @a.elems }; say @a.elems; my %h = a=>1; { my %h = b=>2; say %h.keys }; say %h.keys;
for 1..2 { my $x = $_; }; say $x;
sub fsc { my $y = 1; { my $y = 2; }; if 1 { my $y = 5; { my $y = 6 } }; $y }; say fsc();
my $z = 1; { my $z = 3; $z = 4; }; say $z;
my $w = 1; my $c; { my $w = 5; $c = { $w } }; say $w; say $c();
my $i = 0; while $i < 3 { my $x = 10 + $i; $i++; next if $i == 2; }; say $x;
sub g { my $q = 1; if 1 { my $q = 2; return $q }; $q }; say g();
my $v = 1; { my $v; say $v.defined; $v = 3 }; say $v;
my ($m, $n) = 1, 2; { my ($m, $n) = 3, 4; say $m + $n }; say $m + $n;
my $k = 1; given 5 { my $k = $_; say $k }; say $k; { { my $k = 7 }; say $k }; say $k;
my $s = do { my $k = 42; $k }; say $s, $k; unless False { my $k = 8 }; say $k;
{
my $x = 1;
{ my $x = 2; say $x; for 7 -> $x { say $x }; say $x; say "in $x and {$x + 1}"; say "a2b" ~~ /a $x b/ ?? "m" !! "n"; say $x };
say $x;
{ my $x = 3; my @c = (1..2).map({ $x + $_ }); say @c; my $f = sub ($y) { $x * $y }; say $f(2); sub in1 { $x }; say in1() };
{ my $x = "e"; try { die "oops" }; say $x; { CATCH { default { say "caught $x" } }; my $x = "inner"; die "z" } };
my @s; for 1..3 -> $i { my $x = $i * 10; @s.push({ $x }) }; say @s.map({ $_() }); say $x;
my %h = a => 1; { my %h = b => 2; %h<c> = 3; say %h.keys.sort; %h<b>++; say %h<b> }; say %h<a>, %h.elems;
{ my @a = 1,2; { my @a = 3; @a.push(4); @a[0] = 9; say @a; say "@a[0] @a[]" }; say @a };
sub rec($n) { if $n > 0 { my $r = $n; { my $r = rec($n - 1); }; return $r }; 0 }; say rec(3);
my $s = 1; { state $s = 5; $s++; say $s }; say $s;
{ my $x = 4; { my $x = 5; { my $x = 6; say $x }; say $x }; say $x };
my ($p, $q) = 1, 2; if 1 { my $p = $q; $p++; say $p }; say $p;
{ my $x = 1; $x += 5; $x .= Str; say $x; my Int $y = 3; { my Int $y = 4; $y = 6; say $y }; say $y }; say $x;
class CC { has $.v = 1; method m($x) { my $t = $x; { my $t = 5; my $x = 6; }; $t + $x } }; say CC.new.m(2);
my $i = 0; while $i < 3 { my $i2 = $i; { my $i = 100; }; $i++ }; say $i;
{ my $x = 8; say (EVAL '1 + 1'); given 3 { my $x = $_; say $x }; say $x }
}
{
my $x = 1; { my $x = "in"; my @l = 1,2; die "z"; CATCH { default { say "c $x @l[]" } } }; say $x;
sub t($p) { my $q = $p * 2; die "big" if $q > 5; return $q; CATCH { default { return "caught $q" } } }; say t(1);
for 1..2 { my $i = $_; my $c = { $i }; die "e$i"; CATCH { default { say "$i ", $c() } } };
{ my $n = 0; $n++; $n += 5; die "m"; CATCH { when "m" { say $n } } }
}
