# the topic and the variables of a loop are its own. The expected output:
#=> 89o1 89o2 
#=> 56o1 56o2 
#=> 78n1 78n2 
#=> 9o1 9o2 
#=> 12 5
#=> 121122
#=> 12top
#=> 1 2 top
#=> 1 3 
#=> 1,2,3,1,2,3
#=> 12 12 34 
#=> 1top
for 1..2 { for 8..9 { print $_ }; print "o$_ " }; print "\n";
sub w { for 5..6 { print $_ }; "" }; for 1..2 { w(); print "o$_ " }; print "\n";
for 1..2 -> $n { sub q2 { for 7..8 -> $n { print $n } }; q2(); print "n$n " }; print "\n";
for 1..2 { given 9 { print $_ }; print "o$_ " }; print "\n";
my $n = 5; for 1..2 -> $n { print $n }; print " $n\n";
sub walk($d) { return if $d == 0; for 1..2 { walk($d - 1); print $_ } }; walk(2); print "\n";
$_ = "top"; for 1..2 { print $_ }; say $_;
print "$_ " for 1..2; say $_;
for 1..3 { next if $_ == 2; print "$_ " }; print "\n";
my @c; for 1..3 { my $v = $_; @c.push(-> { $v }) }; for 1..3 -> $k { @c.push(-> { $k }) }; say @c.map({ $_() }).join(",");
for 1..2 -> $a, $b { print "$a$b " }; for ((1,2),(3,4)) -> ($p, $q) { print "$p$q " }; print "\n";
my @m = 1,2,3; for @m { last if $_ == 2; print $_ }; print "$_\n";
