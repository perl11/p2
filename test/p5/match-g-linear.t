# m//g over a long string is linear (pos bookkeeping, no per-match UTF-8 check or subject copy);
# pos, @- / @+ stay character offsets (no pre/post match variables here: they copy the subject)
my $x = "\x{100}" x 100000;
my $n = 0;
while ($x =~ /./g) { my $p = pos($x); $n++ }
print "$n\n";                                   #=> 100000
my $s = "a\x{100}bc";
while ($s =~ /(.)/g) { print pos($s), $-[0], $+[0], " " }
print "\n";                                     #=> 101 212 323 434 
pos($s) = 2;
$s =~ /(.)/g;
print pos($s), "\n";                            #=> 3
