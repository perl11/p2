# a .= m(args), my T $x .= new, has T $.a .= new, state $n++. The expected output:
#=> AB
#=> [1 2 3]
#=> xB
#=> 7
#=> 3
#=> Q
#=> [2 3]
#=> 9
#=> 7
#=> 2
#=> 3
#=> AB
#=> [1 2]
my $s = "ab"; $s .= uc; say $s;
my @a = 3,1,2; @a .= sort; say @a;
$s .= subst("A", "x"); say $s;
class A { has $.v = 7 }; my A $x .= new; say $x.v;
my $y = A; $y .= new(v => 3); say $y.v;
my %h = a => "q"; %h<a> .= uc; say %h<a>;
my @b = 1, 2; @b .= map: { $_ + 1 }; say @b;
my A $z .= new: v => 9; say $z.v;
class B { has A $.foo .= new; has A $.bar .= new(v => 2) }; say B.new.foo.v; say B.new.bar.v;
sub cnt { state $n++; $n }; cnt; cnt; say cnt;
$_ = "ab"; .=uc; say $_;
my @t; sub tr { state $s++; @t.push: $s }; tr; tr; say @t;
