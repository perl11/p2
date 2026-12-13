#!perl
# ** like perl's pp_pow: an integer result when it surely fits, a double for a power of two base or beyond IV_MAX.
# Cross-checked with perl.
print 2**10, " ", 2**53, " ", 3**31, " ", (-2)**51, " ", (-3)**3, " ", 10**16, " ", 15**16, " ", 3**39, "\n"; #=> 1024 9.00719925474099e+15 617673396283947 -2.25179981368525e+15 -27 10000000000000000 6568408355712890625 4.05255515301898e+18
my ($b, $e) = (2, 53); my $x = 10; $x **= 16; print $b**$e, " $x ", 2**-1, "\n"; #=> 9.00719925474099e+15 10000000000000000 0.5
