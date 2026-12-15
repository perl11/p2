#!perl
# Inf/NaN print with perl's names (also through sprintf), atan2. Cross-checked with perl.
my $i = 9**9**9; my $n = $i - $i;
print "$i ", -$i, " $n\n";                                   #=> Inf -Inf NaN
print "inf" + 0, " ", "nan" + 0, "\n";                       #=> Inf NaN
printf "%s|%f|%d|%e|%g|%5.2f|%-6f|%+f\n", $i, $i, $i, -$i, $i, $i, $i, $i;   #=> Inf|Inf|Inf|-Inf|Inf|  Inf|Inf   |+Inf
printf "%06f|%06d|%f|%d\n", $i, -$i, $n, $n;               #=> 000Inf|00-Inf|NaN|NaN
printf "%.4f %.4f\n", atan2(1, 1) * 4, atan2(-1, 0);        #=> 3.1416 -1.5708
print atan2(0, 1), "\n";                                     #=> 0
