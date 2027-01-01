# our variables of packages, computed package names, my class as a term
package Te { our $mm = 5; our @bar = 42, 1; our %h; %h<a> = 3; sub inc { $mm++; $mm } ; say inc(); package In { our $mm = 9; say "in $mm" }; our @e; @e.push(4); say @e; say "v $mm @bar[0]" }
say $Te::mm; say $Te::In::mm; say @Te::bar; say %Te::h; $Te::mm = 7; say $Te::mm; say @Te::e;
class Cc { our $n = 0; method b { $n++; $n } }
Cc.b; Cc.b; say $Cc::n; say $::('Te::mm');
module Mo { our $z = 3; our sub g { $z * 2 } }; say Mo::g();
say (my class Y { method t { 4 } }.new).t; sub f(:$x) { $x.^name }
say f(:x(my class W {}.new)); say my class V { }.new.^name; my $o = my class U { method m { 7 } }.new; say $o.m;
say ''̴'.chars; say 'it\'s', 'a';
package Tf { our $mm = 5; our @bar = 42, 1; package In { our $mm = 9 } }
my $n = 'In'; say $Tf::($n)::mm; say $::('Tf')::mm; say @::Tf::('bar')[0];
my $unused = {Int < 0}; say 4 > 3;
#=> 6
#=> in 9
#=> [4]
#=> v 6 42
#=> 6
#=> 9
#=> [42 1]
#=> {a => 3}
#=> 7
#=> [4]
#=> 2
#=> 7
#=> 6
#=> 4
#=> W
#=> V
#=> 7
#=> 1
#=> it'sa
#=> 9
#=> 5
#=> 42
#=> True
