# assignment to the accessor of an is rw attribute
class A { has $.x is rw = 1; has $.y = 2; has $.z is rw }; my $a = A.new; $a.x = 5; say $a.x; $a.x++; say $a.x; $a.x += 3; say $a.x; try { $a.y = 3 }; say $a.y; $a.z //= 7; say $a.z; class B is A { }; my $b = B.new(x => 4); $b.x = 9; say $b.x;
class C is rw { has $.q = 1 }; my $c = C.new; $c.q = 2; say $c.q; role R { has $.w is rw = 0 }; class D does R { }; my $d = D.new; $d.w = 4; say $d.w;
my ($f, @g) = 1,2,3; say $f, @g; my ($h, %i) = 1, a => 2; say %i;
#=> 5
#=> 6
#=> 9
#=> 2
#=> 7
#=> 9
#=> 2
#=> 4
#=> 1[2 3]
#=> {a => 2}
