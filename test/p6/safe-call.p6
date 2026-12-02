# $x.?method: the method when the invocant has one, else Nil
class C { method m($x) { $x * 2 } }
my $c = C.new;
say $c.?m(21);                            #=> 42
say ($c.?nope).defined;                   #=> False
say ($c.?nope(1, 2)).defined;             #=> False
say "abc".?uc;                            #=> ABC
say "abc".?chars;                         #=> 3
