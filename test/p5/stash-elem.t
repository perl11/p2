# the symbol table hash: ${Pkg::}{name} = CODE, $Pkg::{name} = \&f, $::{name} reads the glob
package MCB; sub foo { 1 } package main;
${MCB::}{foo} = sub { $_[1] + 11 };
print MCB->foo(0), "\n";   #=> 11
sub XYZ { 7 }
$MCB::{bar} = \&XYZ;
print MCB->bar(), "\n";   #=> 7
print "$::x\n" if 0; $::x = 3; print "$::x\n";   #=> 3
# undef *NAME removes the sub
package B0; sub foo { 1 } package D0; our @ISA = ('B0'); package main;
undef *B0::foo;
eval { D0->foo(0) };
print $@ =~ /locate object method/ ? "gone\n" : "still\n";   #=> gone
eval 'package B0; sub foo { $_[1]+12 }';
print D0->foo(0), "\n";                                     #=> 12
my $x = 3 * 2;
print "$x\n";                                               #=> 6
