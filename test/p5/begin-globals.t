# a BEGIN block that sets a package variable of main: the value is there from the start of the program
print "[$::x] [$n]\n";
BEGIN { $::x = 4; $n = "four" }
sub f { $y } BEGIN { $y = 7 } print f(), "\n";
BEGIN { @g = (1, 2) } print "[@g]\n";
my $l; BEGIN { $l = 3 } print "[$l]\n";
