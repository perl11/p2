#!perl
# @{EXPR}[LIST] / @{EXPR}{LIST} slices of an expression's array or hash (read, assign, delete), and in strings
# "@{$h->{l}}[1]", "$#{$h->{l}}", "@{x}". Cross-checked with perl.
my $h = { l => [1,2,3], h => {a=>1,b=>2,c=>3} };
print join(" ", @{$h->{l}}[1,2]), "\n"; #=> 2 3
my @s = @{$h->{l}}[0,2]; print "@s\n"; #=> 1 3
my @t = @{$h->{h}}{qw(a c)}; print "@t\n"; #=> 1 3
@{$h->{l}}[0,1] = (9,8); print "@{$h->{l}}\n"; #=> 9 8 3
@{$h->{h}}{qw(a b)} = (7,6); print join(",", map {"$_=$h->{h}{$_}"} sort keys %{$h->{h}}), "\n"; #=> a=7,b=6,c=3
my @d = delete @{$h->{h}}{qw(c)}; print "@d ", scalar(keys %{$h->{h}}), "\n"; #=> 3 2
my $r = [4,5,6];
print "a $#{$h->{l}}|$#{$r}|$#$r\n"; #=> a 2|2|2
print "b @{$h->{l}}[1]|@{$r}[0,2]|@{$h->{h}}{qw(a b)}\n"; #=> b 8|4 6|7 6
my @x = (1,2); print "d $#x @x[0,1] @{x}\n"; #=> d 1 1 2 1 2
