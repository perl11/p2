#!perl
# map { [ map/grep/@a .. ] } LIST: one array reference per element (p5mapr). Cross-checked with perl.
my @m = ([1,2],[3,4]);
my @t = map { my $i = $_; [ map { $_->[$i] } @m ] } 0..1;
print scalar(@t), " $t[0][1]$t[1][0]\n"; #=> 2 32
my @g = map { [ grep { $_ } 0..2 ] } 1..2; print scalar(@g), " @{$g[0]}\n"; #=> 2 1 2
