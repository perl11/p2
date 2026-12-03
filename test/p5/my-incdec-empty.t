# ++my $x->{foo}: a fresh $x vivified by the store; my () declares nothing
sub foo3 { ++my $x->{foo}; print defined $x->{bar} ? "def" : "undef", " $x->{foo}\n"; ++$x->{bar}; }
foo3();                                  #=> undef 1
foo3();                                  #=> undef 1
eval "my ()";
print "[$@]\n";                          #=> []
my ();
print "ok\n";                            #=> ok
