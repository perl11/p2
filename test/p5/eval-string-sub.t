#!perl
# a named sub of main is callable from an eval STRING (compiled as its own program)
sub greet { print "hi $_[0]\n" }
eval q{ greet("a"); };                               #=> hi a
my $r = eval qq{ greet("b"); 7 };                    #=> hi b
print "$r\n";                                        #=> 7
sub twice { "one" }
sub twice { "two" }
print eval q{ twice() }, "\n";                       #=> two
sub join { "mine" }                                  # a builtin name keeps the builtin
print join("-", 3, 4), "\n";                         #=> 3-4
print eval q{ join("-", 5, 6) }, "\n";               #=> 5-6
sub one { "one" }                                    # no parameters: called once, not a getter
my $o = eval q{ one() };
print "$o\n";                                        #=> one
my $c = 3;
sub up { $c++ }                                      # the eval shares the upvalue of the sub
eval q{ up(); up() };
print "c=$c\n";                                      #=> c=5
