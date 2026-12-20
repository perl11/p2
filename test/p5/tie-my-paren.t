# tie my($x), CLASS: the parenthesized declaration is tied like tie my $x
package HumanTie; sub TIESCALAR { bless {} } sub FETCH { "Human" }
package Human; sub eat { "eats" }
package main;
tie my($x), "HumanTie";
print "$x ", ($x->isa("Human") ? "isa" : "no"), " ", $x->eat, "\n";
