#!perl
# the arrays in the arguments of SUPER:: and next:: methods are spread
package A; sub new { bless {}, shift } sub f { shift; join(",", @_) . "/" . scalar(@_) } sub two { return (7, 8) }
package B; our @ISA = 'A';
sub f { my $s = shift; $s->SUPER::f(@_) }
sub g { my $s = shift; $s->SUPER::f(1, @_, 2) }
sub h { my ($s, %o) = @_; $s->SUPER::f(a => 1, %o) }
sub i { my $s = shift; $s->SUPER::f($s->two, @_) }
sub j { my $s = shift; my $r = [5, 6]; $s->SUPER::f(@$r) }
package C; use mro 'c3'; our @ISA = 'A'; sub f { my $s = shift; "C" . $s->next::method(@_) }
package main;
my $o = B->new; my @x = (1, 2, 3);
print join(" ", $o->f(1, 2), $o->f(@x), $o->f(), $o->g(5, 6), $o->h(b => 2), $o->i(9), $o->j), "\n";
print C->new->f(@x), "\n";
#=> 1,2/2 1,2,3/3 /0 1,5,6,2/4 a,1,b,2/4 7,8,9/3 5,6/2
#=> C1,2,3/3
