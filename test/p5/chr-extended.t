#!perl
# chr(N) beyond U+1FFFFF is perl's extended UTF-8 (5-7 bytes): one character for length, split //, ord.
no warnings;
my $c = chr(0x3FFFFFFF) . "a\x{263a}b";
print length($c), "\n"; #=> 4
print join(",", map { ord } split //, $c), "\n"; #=> 1073741823,97,9786,98
print length(chr 0x7FFFFFFF), " ", ord(chr 0x7FFFFFFF), "\n"; #=> 1 2147483647
print join("|", split(//, "abcd", 2)), "\n"; #=> a|bcd
