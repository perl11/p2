# a parenthesized list as the last statement of a sub is flattened like return LIST; SUPER:: and next::method
# calls in scalar context give the last element of a list result
sub f { my @r = (1, 2); (@r, "x") } sub h { my @r = (1, 2); (@r) } sub l { my %h = (a => 1); (%h) }
print join(",", f()), " ", join(",", h()), " ", join(",", l()), " ", scalar(f()), "\n";
use mro; package C; sub m { return (1, 2, 3) } package D; our @ISA = ("C");
sub m { my $s = shift; my $x = $s->SUPER::m(); my $y = $s->next::method; "$x $y" }
package main; print D->m, "\n";
