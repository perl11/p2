# isa, does, defined, gist of types; hashes as lists; say of several items; constants. The expected output:
#=> True
#=> True
#=> True
#=> (F)
#=> True
#=> 1
#=> (a)
#=> (b a)
#=> (a2 b1)
#=> 1
#=> (Int)
#=> x (Int)
#=> True
#=> [1 2](3 4)
#=> x{a => 1}
#=> n (Int)3.5True
#=> q[1 2]n(1 2)
#=> u (Any)
#=> ab
#=> 12
#=> (1 2)3
#=> 10
#=> 10
#=> 3
#=> 2
#=> 8
#=> True
#=> True
#=> True
#=> False
#=> True
#=> False
#=> False
#=> (a => 1 a => 2 b => 1)
#=> (x => q y => (1 2) z => 1)
#=> ((1 1) (1 2) (2 1))
#=> (1 3 a b)
#=> LittleEndian
#=> BigEndian
#=> True
#=> False
#=> True
#=> True
#=> False
{
class F { }; class G is F { }; role R { }; class H does R { }
say G.new.isa(F);
say G.new.isa("F");
say 3.isa(Int);
say F.gist;
say G ~~ F;
say 3 +& 1;
say {a=>1}.sort(*.key).map(*.key);
my %h = a=>2, b=>1; say %h.sort(*.value).map(*.key);
say %h.map({ .key ~ .value }).sort;
say %h.grep(*.value > 1).elems;
say (3).WHAT;
say 'x ', Int;
enum D <x1 y1>;
say D ~~ Int;
}
{
my @a = 1,2; my $x = (3,4); my %h = a => 1;
say @a, $x; say "x", %h; say "n ", Int, 3.5, True; say 'q', [1,2], Nil // 'n', (1,2);
my $u; say "u ", $u; say "a", "b"; say 1, 2; say (1,2), 3;
}
{
my Int constant nine = 9; say nine + 1;
constant ten = 10; say ten;
constant $foo = 3; say $foo;
constant \b2 = 3; say b2 - 1;
constant isx is export = 4; say isx * 2;
class F3 { }; say F3.new.defined; say 3.defined; say (1,2).defined; say F3.defined; say "a".defined;
my $u; say $u.defined; say defined(F3);
}
{
say (b=>1, a=>2, a=>1).sort; say {z=>1, y=>(1,2), x=>"q"}.sort; say ((2,1),(1,2),(1,1)).sort; say (3,"b",1,"a").sort;
}
{
say Kernel.endian; say Endian::BigEndian; say Str ~~ Str; say Int ~~ Str; say Int ~~ Int; class Q { }; say Q ~~ Q; say (Str).defined;
}
