#!perl
# `return unpack(..)` is a list result: all the values in list context, the single value of a
# one value template in scalar context. Expected stdout is pinned with inline markers, compared by
# test/runtests.sh -p5 (and cross-checked with perl).
sub all   { return unpack('C*', "abc"); }
sub one   { return unpack('N', pack('N', 7)); }
sub wrap  { all(@_) }
my @l = all();
print "@l\n"; #=> 97 98 99
my $x = one();
print "$x\n"; #=> 7
print join(",", map { $_ + 1 } wrap()), "\n"; #=> 98,99,100
print join(" ", map sprintf("%02X", $_), all()), "\n"; #=> 61 62 63
