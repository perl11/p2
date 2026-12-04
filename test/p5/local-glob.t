# local *NAME = sub {..} / *other: the sub is put back at the end of the block
sub f1 { "f1" }
{ local *f1 = sub { "g1" }; print f1(), "\n"; }      #=> g1
print f1(), "\n";                                     #=> f1
{ local *nope = sub { "n" }; print nope(), "\n"; }    #=> n
print defined(&nope) ? "def\n" : "undef\n";           #=> undef
package B0; sub foo { 1 } package D0; our @ISA = ('B0'); package main;
{ local *B0::foo = sub { $_[1] + 6 }; print D0->foo(0), "\n"; }   #=> 6
print D0->foo(0), "\n";                               #=> 1
sub FFF { $_[1] + 7 }
{ local *B0::foo = *FFF; print D0->foo(0), "\n"; }    #=> 7
print D0->foo(0), "\n";                               #=> 1
