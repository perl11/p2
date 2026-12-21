# cperl native arrays my int/uint/num @a (converted elements, zero filled) and shaped arrays my [Type] @a[N]
my int @a = (1, 2, 3);
print "@a ", scalar(@a), " $#a $a[1] $a[-1]\n";
$a[1] = 20; $a[5] = 6; print "@a\n";
@a = (4.7, -4.7, "12", "3abc", undef); print "@a\n";
$a[0] = "x"; print "$a[0]\n";
my num @n = ("2.25", 1, "1e3"); print "@n\n";
my int @p; push @p, 1, 2.5, "3"; print "@p\n"; unshift @p, 7.5, 8; print "@p\n";
my int $i = 0; $a[$i] += 2.5; print "$a[0]\n";
splice(@p, 1, 0, 20.5, 21); print "@p\n";
my $s = 0; for my int $j (0..$#p) { $s += $p[$j] } print "$s\n";
my @a[5]; my Int @i[5]; my int @in[5]; my Num @n[5]; my Str @s[5];
my @b0[] = (0,1,2); my @b4[] :const = (0,1,2);
print defined $a[0] ? "def" : "undef", " ", scalar(@i), " $i[4] $in[4] $n[4] [$s[4]] $b0[2] $b4[2]\n";
my int @x[4]; $x[2] = 5; print $x[2] + 1, " ", scalar(@x), "\n";
# slices and $# on native arrays, computed @a[] lists, shaped array bounds and modification errors
my int @sl = (10, 20, 30, 40);
@sl[0, 1] = (1.5, "2x"); print "@sl ", join(",", @sl[1, 2]), "\n";
$#sl = 1; print "@sl\n"; $#sl = 3; print scalar(@sl), " ", $sl[3], "\n";
my @b1[] = (0..2); my @b2[] = (qw(0 1 2)); my @b3[] = (0, (1, 2));
print "$b1[2] $b2[2] $b3[2]\n";
my @sh[5];
for my $c ('defined $a[5];', 'push @a, 1;', 'pop @a;', 'unshift @a;', 'splice @a;', 'splice(@a, 1, 2);',
           'splice(@a, 1, 2, 7, 8); 1', 'splice(@a, 5); 1') {
  eval $c; print "$c => ", ($@ =~ /^(.*?)(?: at |$)/ ? $1 : 'ok'), "\n";
}
my $n = 2;
eval { splice @sh, 1, $n; }; print $@ =~ /^Invalid modification of shaped array: splice/ ? "ok\n" : "not ok\n";
eval { splice @sh, 1, $n, 1, 2; }; print $@ eq '' ? "ok\n" : "not ok $@\n";
