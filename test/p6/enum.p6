# Enumerations: the values, their operators and methods. The expected output:
#=> D
#=> undef
#=> (y1 1)
#=> y1 => 1
#=> {y1 => 3}
#=> 3
#=> True
#=> True
#=> True
#=> True
#=> (0 1 2)
#=> D
#=> [y1 z1]
#=> y1!
#=> False
#=> False
#=> True
#=> -2
#=> 4
#=> 4
#=> (x1 y1 z1)
#=> (x1 y1 z1)
#=> pick (D)
#=> 3
#=> (x1 y1 z1)
#=> (0 1 2)
#=> True
#=> False
#=> 1
#=> True
#=> False
#=> z1
#=> x1
#=> 1
#=> z1
#=> 1
#=> 001
#=> y1 1
#=> b
#=> y1
#=> y1x
#=> (x1 y1 z1)
#=> y1
#=> 2
#=> 1
#=> 1
#=> 1
#=> 2
#=> 3
#=> True
#=> True
#=> True
#=> {p => 0, q => 1}
#=> {bar => 1, baz => 2, foo => 0}
#=> foo2
#=> Az 101 12 Dz
#=> fooz
#=> D y1
#=> g-Dg-Intg-Str
#=> yes
#=> a D
#=> True
#=> False
#=> f
#=> True
#=> 0,1,2,
#=> 3
#=> (x1 y1 z1)
#=> y11
#=> 2
#=> z1
#=> 2
#=> 2z1
#=> (0 1)
#=> 1
#=> 2
#=> D::z1
#=> TrueTrue
#=> True
#=> True
#=> last
#=> 1
#=> (E)
#=> (D)
#=> y1
#=> y1
#=> z1
#=> x1
#=> 30
#=> (D)
#=> 1
#=> True
#=> D
#=> y1
#=> True
#=> False
enum D <x1 y1 z1>;
say D.raku; say D(7) // 'undef'; say y1.kv; say y1.pair;
my %h; %h{y1}=3; say %h; say %h<y1>; say y1 ~~ Int; say 1 ~~ y1; say y1 ~~ 1; say y1 ~~ "y1"; say (x1..z1).list; say y1.^name; say [y1, z1]; say "$(y1)!"; say ?x1; say y1 eqv 1; say y1 == 1; say -z1; say z1 * 2; say 2 ** z1; say D.^enum_value_list; say (z1,x1,y1).sort;
say 'pick ', D.pick.WHAT; say D.pick(*).elems; say D.keys.sort; say D.values.sort; say D ~~ Int; say so x1; say x1 + 1; say x1.defined; say D.defined; say y1.succ; say x1.pred;say y1 +& 3; say max(x1,z1); say D.enums<y1>; say y1.fmt("%03d"); say sprintf("%s %d", y1, y1); say <a b c>[y1];say y1 // 3;say y1.gist ~ "x"; 
say D::.keys.sort; say D::<y1>; say y1 + y1; say z1 - y1; say z1 / 2; say 5 % z1; say z1 % 5; say 5 - z1; say y1 < z1; say y1 eq 'y1'; say y1 lt z1;
my %e = enum <p q>; say %e; my %f = enum :: < foo bar baz >; say %f; enum <foo2>; say foo2;
enum Bug ("fooz" => -42, "Az", "barz" => 100, "Bz", :12berz, "Cz", "Dz"); say Az, " ", +Bz, " ", +berz, " ", Dz; say fooz;
sub f(D $x) { "D $x" }; multi g(D $x) {"g-D"}; multi g(Int $x) {"g-Int"}; multi g(Str $x) {"g-Str"}; say f(y1); say g(z1), g(3), g("a");
given y1 { when x1 {say "no"}; when y1 { say "yes" } }; given z1 { when D { say "a D" } };
say y1 === y1; say y1 === z1; if x1 { say "t" } else { say "f" }; say !x1; for x1..z1 { print $_, "," }; say ""; for D.pick(0) {}; say D.enums.elems; say D.enums.sort(*.value).map(*.key); say y1.Str ~ y1.Int; say y1.Numeric + 1; say ~z1; say +z1; say z1.value, z1.key; say (x1, y1).map(*.value); say y1.abs; say z1.chr.ord; say z1.raku; say z1.isa(D), z1.isa(Int); say z1.does(D); say z1.so;
say "last"; enum E «a1 b1»; say b1 + 0; say E; say D.gist; print y1, "\n"; say "{y1}"; my D $v = z1; say $v; $v = x1; say $v; my @a = 10,20,30; say @a[z1]; say y1.WHAT; say D::z1 - D::y1; my $s = set(y1) if 0; say D ~~ y1.WHAT; say y1.^name; say D(y1); say D(2) === z1; say z1 != 2; 
