# when, default and given give the value of a sub, closure or do. The expected output:
#=> 2
#=> 16
#=> one
#=> two
#=> many
#=> 9
#=> three
#=> 7
#=> t1
#=> t2
#=> 1
#=> t1
#=> t2
#=> 2
#=> 9
#=> int
#=> after
#=> (10 two 30 40)
#=> not 1
#=> two
#=> not 3
#=> m1
#=> rest
#=> 1-21-xx
my &g = { when * %% 2 { $_ / 2 }; when * !%% 2 { 3 * $_ + 1 }; };
say g(4); say g(5);
sub f($x) { given $x { when 1 { "one" }; when 2 { "two" }; default { "many" } } }
say f(1); say f(2); say f(3);
say +(6, { when * %% 2 { $_ / 2 }; when * !%% 2 { 3 * $_ + 1 }; } ... 1);
my $r = do given 3 { when 3 { "three" }; default { "x" } }; say $r;
my $q = do given 5 { 7 }; say $q;
for 1..2 { sub r($n) { given $n { when 0 { 0 }; default { r($n - 1); say "t$_" } } }; r(2); say $_ }
sub clen($s) { given $s { when 1 { 1 }; when * !%% 2 { 1 + clen(3 * $_ + 1) }; when * %% 2 { 1 + clen($_ / 2) } } }
say clen(6);
sub k($x) { given $x { when Int { return "int" }; when Str { "str" } }; "after" }
say k(1); say k("s");
say (1..4).map({ when 2 { "two" }; default { $_ * 10 } });
for 1..3 { when 2 { say "two" }; say "not $_" }
class C { method m($x) { given $x { when 1 { "m1" }; "rest" } } }; say C.new.m(1); say C.new.m(9);
sub nest($a, $b) { given $a { when 1 { given $b { when 2 { "1-2" }; default { "1-x" } } }; default { "x" } } }
say nest(1, 2), nest(1, 3), nest(2, 2);
