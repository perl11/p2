# =~ binds tighter than < > <= >=: $s =~ s///g > 1 is (the count) > 1
my $reg = '../xxx/';
my @te  = ($reg =~ m{^(/?(?:\.\./)*)},
           $reg =~ s/(x)/'b'/eg > 1 ? '##' : '++');
print "$reg $te[0] $te[1]\n";          #=> ../bbb/ ../ ##
my $r = "axx";
print(($r =~ tr/x//) >= 2 ? "y\n" : "n\n"); #=> y
# the pattern may be the value of a call
sub RX1 { qr/c/ }
my $x = "abc";
print "y\n" if $x =~ RX1() || $x =~ /z/;   #=> y
print "n\n" if $x !~ RX1();
print "ok\n";                              #=> ok
# qr//i followed by &&, an element behind a reference, tr with a space after =~ / !~
print "c\n" if "foo" =~ qr/(foo)/i && $1 eq "foo";    #=> c
my $t = [0, qr/b/];
print "e\n" if "abc" =~ $t->[1];                      #=> e
my $f = "dx";
print "t\n" if $f =~ tr /dDfF//;                      #=> t
print "n\n" if $f !~ tr /z//;                         #=> n
