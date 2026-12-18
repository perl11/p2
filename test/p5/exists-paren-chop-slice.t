# exists(..) in parentheses (hash, array, chain, %^H, &sub) and chop/chomp of an array or hash slice. Cross-checked with perl.
my %h = (a => 1); my @a = (1); my $r = { a => { b => 1 } };
sub f { 1 }
print exists($h{a}) ? "y" : "n", exists($h{b}) ? "y" : "n", "\n";
print exists($a[0]) ? "y" : "n", exists($a[3]) ? "y" : "n", "\n";
print exists($r->{a}{b}) ? "y" : "n", exists($r->{a}{c}) ? "y" : "n", "\n";
print exists(&f) ? "y" : "n", exists(&g) ? "y" : "n", "\n";
BEGIN { $^H{foo} = 1; print exists($^H{foo}) ? "y" : "n", "\n" }
print "ok\n" if exists $h{a} and !exists($h{z});
my @s = ("ab", "cd", "ef"); print chop(@s[0, 1]), " @s\n";
my @t = ("ab\n", "cd\n", "x\n"); print chomp(@t[0 .. 1]), " ", join("|", @t);
my %c = (a => "xy\n", b => "z\n", c => "q\n"); print chomp(@c{qw(a b)}), " ", join(",", map { "$_=$c{$_}" } sort keys %c);
my $q = ["ab", "cd"]; print chop(@$q[-1]), " @$q\n";
