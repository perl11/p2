#!perl
# package aliases, %Pkg::, shared @ISA, constants in the stash
sub TopLeft::speak { "Woof" } sub TopRight::speak { "Bow" }
@Sub::ISA = "Left::Side"; @Left::Side::ISA = "TopLeft"; @Right::Side::ISA = "TopRight";
my $o = bless [], "Sub";
print $o->speak, "\n";
*Left:: = *Right::;
print $o->speak, " ", $o->isa("Right::Side") ? 1 : 0, Right::Side->isa("Left::Side") ? 1 : 0, "\n";
{ package New; package Old; *{'Old::'} = *{'New::'}; }
sub New::hi { "hi" }
print Old->hi, " ", ref(bless {}, "Old"), "\n";
@Pet::ISA = ("Cur", "Hound"); @Cur::ISA = "Hyl"; sub Hyl::say1 { "Arff" } sub Hound::say1 { "Hound" }
print Pet->say1, " "; delete $::{'Cur::'}; print Pet->say1, "\n";
@Foo::ISA = "Bar"; *Phoo::ISA = *Foo::ISA; @Foo::ISA = "Baz";
print Phoo->isa("Baz") ? 1 : 0, Phoo->isa("Bar") ? 1 : 0, "\n";
$P::x = 1; sub P::y { } sub P::Q::h { }
print join(",", sort keys %P::), " ", exists $P::{y} ? 1 : 0, exists $P::{none} ? 1 : 0, "\n";
undef %P::; print P->can("y") ? 1 : 0, "\n";
$::{konst} = \"const"; print &{"konst"}(), "\n";
print defined *{"nosuch"} ? 1 : 0, defined *{"konst"} ? 1 : 0, "\n";
eval '@R1::ISA = "R2"; @R2::ISA = "R1"'; print $@ =~ /^Recursive inheritance detected/ ? 1 : 0, "\n";
sub UNIVERSAL::any { "any" } print Foo->any, "\n";
#=> Woof
#=> Bow 11
#=> hi New
#=> Arff Hound
#=> 10
#=> Q::,x,y 10
#=> 0
#=> const
#=> 01
#=> 1
#=> any
