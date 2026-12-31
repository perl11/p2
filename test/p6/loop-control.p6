# next, last and redo: through a given, with labels, in expressions and in blocks; pointy if/while, with/without/orwith
for 1..3 { given $_ { next if $_ == 2; }; say $_ }
OUTL: for 1..3 -> $i { for 1..3 -> $j { next OUTL if $j == 2; say "$i$j" } }
OUT: for 1..3 -> $i { for 1..3 { last OUT if $i == 2; say "$i $_" } }
loop (my $i = 0; $i < 5; $i++) { next if $i == 2; last if $i == 4; say $i }
loop (my $k = 0; $k < 2; $k++) { say "k$k" }
my $n = 0;
repeat { $n++; last if $n == 1 } while $n < 5;
say $n;
$n = 0;
repeat { $n++; next if $n == 2; print $n } while $n < 4;
say "";
repeat { $n++ } until $n > 6;
say $n;
$n = 0;
L1: while $n < 5 { $n++; my $m = 0; while $m < 3 { $m++; next L1 if $n == 2; last L1 if $n == 4 }; say "w$n" }
my $r = 0;
for 1..2 { $r++; redo if $r == 1; say "r$r $_" };
say (1..5).map({ next if $_ == 3; $_ });
say (1..5).grep({ last if $_ == 4; $_ > 1 });
for 1..5 { $_ == 3 and next; $_ == 5 && last; say $_ };
for 1..4 { when 2 { next }; when 3 { say "three" }; default { say "d$_" } };
for 1..3 { given $_ { when 2 { next }; default { say "g$_" } }; say "after $_" };
if 5 -> $x { say $x };
if 0 -> $x { say "no" } else { say "else" };
if 0 { } elsif 7 -> $y { say $y };
if 0 -> $x { } else -> $z { say $z };
with 9 -> $w { say $w };
with 9 { say $_ + 1 };
with Any { say "no" } else { say "undef" };
without Any { say "without" };
my $u;
with $u { say 1 } orwith 6 { say $_ };
my @a = 1,2,3;
while @a.shift -> $e { say $e };
$_ = "outer";
with 1 { };
say $_;
sub fw($v) { with $v { return $_ * 2 }; 0 };
say fw(4), fw(Any);
for 1..3 -> $q { with $q { next if $_ == 2; say "wq$_" } };
if 42, 43 -> *@l { say @l };
my $x = 3;
if $x -> $x { my $x2 = $x; say $x2 };
say $x;
for 1..2 { my @z = 1..3; for @z { next if $_ < 3; say "z$_" } };
sub nl { for 1..3 { return $_ if $_ == 2 } };
say nl();
my $t = do if 1 -> $v { $v + 1 };
say $t;
say (with 5 { $_ + 1 });
#=> 1
#=> 3
#=> 11
#=> 21
#=> 31
#=> 1 1
#=> 1 2
#=> 1 3
#=> 0
#=> 1
#=> 3
#=> k0
#=> k1
#=> 1
#=> 134
#=> 7
#=> w1
#=> w3
#=> r2 1
#=> r3 2
#=> (1 2 4 5)
#=> (2 3)
#=> 1
#=> 2
#=> 4
#=> d1
#=> three
#=> d4
#=> g1
#=> after 1
#=> g3
#=> after 3
#=> 5
#=> else
#=> 7
#=> 0
#=> 9
#=> 10
#=> undef
#=> without
#=> 6
#=> 1
#=> 2
#=> 3
#=> outer
#=> 80
#=> wq1
#=> wq3
#=> [42 43]
#=> 3
#=> 3
#=> z3
#=> z3
#=> 2
#=> 2
#=> 6
