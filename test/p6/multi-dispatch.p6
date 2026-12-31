# Multi dispatch: no matching candidate, named arguments anywhere, undefined arguments, junctions, operators. The expected output:
#=> True
#=> False
#=> True
#=> False
#=> 13
#=> 3
#=> eq
#=> True
#=> ab
#=> cat
#=> intstr
#=> True
#=> True
#=> noneone
#=> True
#=> w
#=> w
#=> int
#=> str
#=> c-intp-str
#=> True
#=> False
#=> bele
#=> BigEndian
#=> is
#=> C x name B x in name 
#=> C x name B x in name args
#=> C x name B x in name args,b
#=> C x name B x in name q
#=> g1 1 -
#=> g1 1 3
#=> g1 1 3
#=> g2 1 2 5
#=> g2 1 2 -
#=> onek 2
#=> onetwotwoone
#=> undefint
#=> h -h 1h 2
#=> k z
class PS { has $.n; }
multi sub infix:<==>(PS $l, PS $r --> Bool) { $l.n == $r.n }
multi sub infix:<+>(PS $l, PS $r) { PS.new(n => $l.n + $r.n) }
multi sub infix:<eq>(PS $l, PS $r) { "eq" }
multi sub infix:<~>(PS $l, PS $r) { "cat" }
my $b = PS.new(:n(6)); my $d = PS.new(:n(6)); my $e = PS.new(:n(7));
say $b == $d; say $b == $e; say 3 == 3; say 3 == 4; say ($b + $e).n; say 1 + 2; say $b eq $d; say "a" eq "a"; say "a" ~ "b"; say $b ~ $d;
multi f(Int $x) { "int" }; multi f(Str $x) { "str" };
say f(1), f("a"); my $a = 1.5e0; try { f($a); 1 }; say $!.defined; say "$!".contains("Cannot resolve caller f(Num");
multi g() { "none" }; multi g($x) { "one" }; say g(), g(1);
multi waz($x) { 'w' }; say &waz.defined; say waz(1); my $f = &waz; say $f(1);
class AA { multi method l(Int $x) { "int" }; multi method l(Str $x) { "str" } }; say AA.new.l(3); say AA.new.l("a");
class PA { multi method m(Int $x) { "p-int" }; multi method m(Str $x) { "p-str" } }; class P2 is PA { multi method m(Int $x) { "c-int" } };
say P2.new.m(1), P2.new.m("a");
multi js(Int $x) { $x > 1 }; say so js(any(1,2)); say so js(all(1,2));
multi en(LittleEndian) { "le" }; multi en(BigEndian) { "be" }; say en(BigEndian), en(LittleEndian); say Endian::BigEndian;
multi nt(int $x) { "i" }; multi nt(str $x) { "s" }; say nt(3), nt("s");
{
multi ff(Str $c, %e, *%o) { "A $c ", %o.keys.sort.join(',') }
multi ff(Str $c, Str $i, %e, Str $n, *%o) { "B $c $i $n " ~ %o.keys.sort.join(',') }
multi ff(Str $c, %e, Str $n, *%o) { "C $c $n " ~ ff($c, "in", %e, $n, |%o) }
say ff("x", {a => 1}, "name"); say ff("x", :args[1], {a => 1}, "name"); say ff("x", {a => 1}, :args(1), :b, "name");
say ff(:q, "x", {a => 1}, "name");
multi gg(Int $a, :$n) { "g1 $a {$n // '-'}" }; multi gg(Int $a, Int $b, :$n) { "g2 $a $b {$n // '-'}" }
say gg(1); say gg(1, :n(3)); say gg(:n(3), 1); say gg(1, :n(5), 2); say gg(1, 2);
multi hh($x) { "one" }; multi hh($x, :$k!) { "k $k" }; say hh(1), hh(1, :k(2));
}
{
multi fu($x) { "one" }; multi fu($x, $y) { "two" }; my $u; say fu($u), fu(1, $u), fu($u, $u), fu(1);
multi gu(Mu:U $a) { "undef" }; multi gu(Int:D $a) { "int" }; say gu($u), gu(3);
multi hu(Str $x, :$n) { "h {$n // '-'}" }; my Str $s; say hu($s), hu($s, :n(1)), hu(:n(2), $s);
multi ku(Int $x, *%o) { "k " ~ %o.keys }; say ku(3, :z);
}
