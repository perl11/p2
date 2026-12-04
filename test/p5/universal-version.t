# Class->VERSION / Class->VERSION(REQ) (UNIVERSAL::VERSION)
package Foo; our $VERSION = "1.5"; package main;
print Foo->VERSION, "\n";                                  #=> 1.5
print Foo->VERSION(1), "\n";                               #=> 1.5
eval { Foo->VERSION(2) };
print $@ =~ /^Foo version 2 required--this is only version 1.5/ ? "ok\n" : "no\n";   #=> ok
package Bar; package main;
eval { Bar->VERSION(1) };
print $@ =~ /^Bar does not define \$Bar::VERSION--version check failed/ ? "ok\n" : "no\n";   #=> ok
print defined(Bar->VERSION) ? "d\n" : "u\n";               #=> u
package Baz 2.5; package main;
print Baz->VERSION, "\n";                                  #=> 2.5
# SUPER::isa / SUPER::can without a parent method: the UNIVERSAL ones
package A1; package B1; our @ISA = ('A1');
sub isa { my $s = shift; return $s->SUPER::isa(@_) }
sub can { my $s = shift; $s->SUPER::can(@_) }
package main;
print B1->isa('A1') ? "y" : "n", B1->isa('X') ? "y" : "n", B1->can('isa') ? "c" : "-", "\n";   #=> ync
my $colon = $:;
print "ok\n";                                              #=> ok
# can() finds the UNIVERSAL methods; \&UNIVERSAL::isa is that sub
package D9; package main;
print D9->can("isa") == \&UNIVERSAL::isa ? "same\n" : "diff\n";   #=> same
print ref(\&UNIVERSAL::isa), "\n";                                 #=> CODE
print UNIVERSAL::can("D9", "can") ? "c\n" : "-\n";                 #=> c
