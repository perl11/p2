#!perl
# $h{k}++ / ++$a[i] / $r->{k}++: the string magic increment, the postfix value is the old one (undef is 0). Cross-checked with perl.
my %h = (k => "az"); $h{k}++; print "$h{k}\n"; #=> ba
my @a = ("Zz"); $a[0]++; print "$a[0]\n"; #=> AAa
my $o = $h{k}++; print "$o $h{k}\n"; #=> ba bb
my $p = ++$a[0]; print "$p $a[0]\n"; #=> AAb AAb
my %c; $c{x}++ for 1..3; print "$c{x}\n"; #=> 3
my $u = $c{y}++; print "[$u] $c{y}\n"; #=> [0] 1
my $r = {n => 9}; $r->{n}++; print "$r->{n}\n"; #=> 10
my @b = (1); print $b[0]++ + 10, " $b[0]\n"; #=> 11 2
$h{z} = "a9"; ++$h{z}; print "$h{z}\n"; #=> b0
my %w; $w{$_}++ for qw(a b a); print join(",", map {"$_=$w{$_}"} sort keys %w), "\n"; #=> a=2,b=1
$a[3]--; print "$a[3]\n"; #=> -1
