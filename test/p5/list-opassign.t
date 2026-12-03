# (LIST) ||= v / &&= v: the comma operator, only the last item is assigned
("const", my $x) ||= 1;
print "$x\n";                    #=> 1
my $y = 2; (0, $y) &&= 5;
print "$y\n";                    #=> 5
my $z = 3; (1, $z) ||= 9;
print "$z\n";                    #=> 3
