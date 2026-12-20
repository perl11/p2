# integers between IV_MAX and UV_MAX (perl's UV): exact through numification, use integer wraps them to IVs, & | ^
# take them (and doubles below IV_MIN) as unsigned, sprintf %u %d %g of them
my $s = "9797979797979797979"; my $n = $s + 0; print "$n\n";
{ use integer; my $y = "9797979797979797979"; $y += 0; print "$y\n"; my $z = 9223372036854775807; $z += 1; print "$z\n"; }
my $m = ~0; print $m & "12121212121212121212", " ", $m & -1.84467440737096e+19, "\n";
printf("%u %d %g %g %d\n", "9797979797979797979", "9797979797979797979", ~0, $n, "99999999999999999999");
