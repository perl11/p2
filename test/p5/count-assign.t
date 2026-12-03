# () = EXPR in scalar context counts: as a parenthesized item and as a ternary branch
my $x = (() = "abc" =~ /./g);
print "$x\n";                                   #=> 3
my $p = "a;b";
my $n = 1 ? () = $p =~ /(.)/g : 0;
print "$n\n";                                   #=> 3
my $m = (() = (1, 2));
print "$m\n";                                   #=> 2
my $c = () = (1, 2, 3);
print "$c\n";                                   #=> 3
my $r = (() = "0"..-1);
print "$r\n";                                   #=> 0
