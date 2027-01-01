#!perl
# print CALL prints every element of the list
package A; sub new { bless [] } sub l { return (7, 8) } sub one { "x" } sub none { return } sub ref1 { [1] }
package main; my $o = A->new; sub f { (5, 6) } my $s = "l"; my $c = \&f;
print $o->l; print "\n"; print f(); print "\n"; print $o->$s; print "\n"; print $c->(); print "\n"; print STDOUT $o->l; print "\n";
print $o->one; print $o->none; print "|\n"; print $o->ref1 =~ /^ARRAY/ ? 1 : 0; print "\n"; print uc("abc"); print "\n"; print scalar(f()); print "\n"; { local $, = "-"; print f(); } print "\n";
#=> 78
#=> 56
#=> 78
#=> 56
#=> 78
#=> x|
#=> 1
#=> ABC
#=> 6
#=> 5-6
