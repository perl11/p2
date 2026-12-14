# A routine body of pairs is a block, not a hash: the sub returns the Pair(s). Compiling such a
# body as a hash crashed the compiler (S02-literals/pairs.t). A bare { pairs } term is a hash.
# Checked against raku.
sub g () { (a => 42) }
say g().value;              #=> 42
sub h { a => 1, b => 2 }
say h().elems;              #=> 2
my &k = -> { x => 3 };
say k().key;                #=> x
my $s = sub { q => 4 };
say $s().value;             #=> 4
class C { method m { z => 5 } }
say C.new.m.key;            #=> z
my $hh = { a => 1, b => 2 };
say $hh.elems;              #=> 2
