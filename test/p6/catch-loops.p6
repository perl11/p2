# next, last and return out of a block with a CATCH; closures over the topic; a sub with many parameters
for 1..4 { CATCH { default { say "c" } }; next if $_ == 2; last if $_ == 4; die "x" if $_ == 3; say $_ }; say "end";
my $n = 0; loop { CATCH { default { say 'hi' } }; last if $n++ > 3 }; say $n; for 1..2 -> $a { for 1..2 { CATCH { default { } }; next if $_ == 1; say "$a$_" } };
sub f { for 1..3 { CATCH { default { } }; return $_ if $_ == 2 }; 9 }; say f(); say eager gather loop { take 1; last };
for 1..2 { my $c = { say "a" ~ $_ }; $c() }; sub ff { for 1..3 { my $c = -> { $_ == 2 }; say $c(); } }; ff();
sub t($p0,$p1,$p2,$p3,$p4,$p5,$p6,$p7,$p8,$p9,$p10,$p11,$p12,$p13,$p14,$p15,$p16,$p17,$p18,$p19) { say "$p0 $p9 $p10 $p11 $p12 $p13 $p14 $p15 $p16 $p17 $p18 $p19"; my $c = { say $p19 }; $c() };
t(0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19); t(1,2,3, |(4..20));
#=> 1
#=> c
#=> end
#=> 5
#=> 12
#=> 22
#=> 2
#=> (1)
#=> a1
#=> a2
#=> False
#=> True
#=> False
#=> 0 9 10 11 12 13 14 15 16 17 18 19
#=> 19
#=> 1 10 11 12 13 14 15 16 17 18 19 20
#=> 20
