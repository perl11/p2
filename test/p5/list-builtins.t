#!perl
# chomp/chop @array without parentheses, unlink LIST (an array or map), map/grep over one element
# ((LIST)[i], $a[i], $h{k}). Cross-checked with perl.
my @l = ("a\n", "b\n"); chomp @l; print "[@l]\n"; #=> [a b]
my @c = ("xy", "zw"); chop @c; print "[@c]\n"; #=> [x z]
my @x = map { $_ * 2 } (4, 5, 6)[0]; print "@x\n"; #=> 8
my @a = (7); my %h = (k => 3); print join(",", map { $_ + 1 } $a[0], $h{k}), " ", join(",", map { $_ * 2 } $a[0]), "\n"; #=> 8,4 14
my $d = "list-builtins-tmp.$$"; mkdir $d; # relative: Windows has no /tmp
for my $n (qw(a b c)) { open(my $fh, '>', "$d/$n") or die; close $fh }
my @files = map { "$d/$_" } qw(a b); my $n = unlink @files; my $m = unlink map { "$d/$_" } qw(c); rmdir $d;
print "$n $m ", (-e $d ? "left" : "gone"), "\n"; #=> 2 1 gone
