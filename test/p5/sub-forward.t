# `sub NAME;` declares NAME: the bareword is a call before the definition (perl); a package sub too
sub rt;
rt unless caller ();
my $x = rt;
print "x=$x\n";
package A;
sub f;
f;
print "A\n";
package main;
sub rt { print "rt\n"; 3 }
sub A::f { print "A::f\n" }
