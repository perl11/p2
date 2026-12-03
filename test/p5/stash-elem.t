# the symbol table hash: ${Pkg::}{name} = CODE, $Pkg::{name} = \&f, $::{name} reads the glob
package MCB; sub foo { 1 } package main;
${MCB::}{foo} = sub { $_[1] + 11 };
print MCB->foo(0), "\n";   #=> 11
sub XYZ { 7 }
$MCB::{bar} = \&XYZ;
print MCB->bar(), "\n";   #=> 7
print "$::x\n" if 0; $::x = 3; print "$::x\n";   #=> 3
