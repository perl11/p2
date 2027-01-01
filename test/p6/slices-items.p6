# assignment to slices, scalars as items, named arguments in front, lazy zip and reduce
my @b = 1,2,3; @b[0,1] = @b[1,0]; say @b; my @c = 1,2,3; (@c[0], @c[1]) = (@c[1], @c[0]); say @c; my @d; @d[1,2] = 5,6; say @d;
my @e = 1..5; my $i = 1; (@e[1,2], $i) = 7,8,9; say @e, $i; my %h; %h<a b> = 1,2; say %h; my @n = <a b c>; @n[*-1] = "z"; say @n; my @o = 1,2,3,4; @o[1..2] = 8,9; say @o; @o[1..*] = 0,0,0; say @o;
my $x = (1,2); my @a = $x; say @a.elems; for $x { say "one: $_" }; my ($s, $, $t) = 1,2,3; say $s, $t;
sub f(Str $foo, Int :$times = 1) { "$foo-$times" }; say f(:times(2),"bar"), f("bar", :times(3)); class F2 { has Int $.oh; multi method new(Int $a) { self.bless(:oh($a * 100)) }; multi method new(Str $a) { self.bless(:oh(7)) }; }; say F2.new(1).oh, F2.new("x").oh, F2.new(oh => 5).oh;
say ((1..*) Z (4..*))[^3]; say ((1,2) X (3..*))[^4]; say ([\+] 1..*)[^5]; say 1234567890.polymod(10 xx *); say <abcd efgh>.map(*.substr(1,*-1)); say "pix000.jpg".succ, "a-b.c".succ, "Zz9".succ;
say "0b111" + 1, " ", +"1_000", " ", +"0x1F"; my @aa = 1,2; append @aa, 3, 4; prepend @aa, 9; say @aa;
#=> [2 1 3]
#=> [2 1 3]
#=> [(Any) 5 6]
#=> [1 7 8 4 5]9
#=> {a => 1, b => 2}
#=> [a b z]
#=> [1 8 9 4]
#=> [1 0 0 0]
#=> 1
#=> one: 1 2
#=> 13
#=> bar-2bar-3
#=> 10075
#=> ((1 4) (2 5) (3 6))
#=> ((1 3) (1 4) (1 5) (1 6))
#=> (1 3 6 10 15)
#=> (0 9 8 7 6 5 4 3 2 1)
#=> (bc fg)
#=> pix001.jpga-c.cAAa0
#=> 8 1000 31
#=> [9 1 2 3 4]
