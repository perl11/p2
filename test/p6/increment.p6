# ++ and -- of numbers, strings, undefined values
my $x; $x++; say $x; my $y; say $y++; my $s = "a9"; $s++; say $s; my $z = "zz"; $z++; say $z; my $c = "Az"; say ++$c; my $d = "b0"; $d--; say $d;
my $n = "5"; $n++; say $n; my $b = False; $b++; say $b; my $i = 5; my $j = $i++; say $j, $i; my %h; %h<a>++; %h<a>++; say %h; my @a; @a[2]++; say @a[2]; my $f = 1.5; $f++; say $f;
#=> 1
#=> 0
#=> b0
#=> aaa
#=> Ba
#=> a9
#=> 6
#=> True
#=> 56
#=> {a => 2}
#=> 1
#=> 2.5
