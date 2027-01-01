# roles that do roles, role type checks, dynamic method names
class Q { method a($x) { "a$x" } }; my $m = "a"; say Q.new."$m"(3); say Q.new."a"(4); say "abc"."uc"();
role A1 { method a { "a" } }; role B1 does A1 { method b { "b" ~ self.a } }; class C1 does B1 { }; my $c = C1.new; say $c.a, $c.b; say $c ~~ A1, $c ~~ B1, C1 ~~ A1; say $c.does(A1); class D1 is C1 { }; say D1.new ~~ A1; say 3 ~~ A1; sub tk(A1 $z) { "ok" }; say tk($c);
my $k = "a"; say C1.new."$k"();
#=> a3
#=> a4
#=> ABC
#=> aba
#=> TrueTrueTrue
#=> True
#=> True
#=> False
#=> ok
#=> a
