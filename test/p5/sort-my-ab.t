#!perl
# my $a / my $b in a block end with it: a later sort block uses the sort variables. Cross-checked with perl.
for (1) { my $b = 1; my $a = 2; print "$a$b\n" } #=> 21
my @s = sort { $a <=> $b } (3, 1, 2); print "@s\n"; #=> 1 2 3
my @r = sort { $b <=> $a } (3, 1, 2); print "@r\n"; #=> 3 2 1
my $x = "x"; { my $x = "cd"; my $s = "abcdef"; $s =~ s/(b${x}e)/[$1]/; print "$s\n" } #=> a[bcde]f
