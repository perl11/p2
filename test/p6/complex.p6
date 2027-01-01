# Complex numbers, objects with a Numeric or Bridge method, %
say 1+2i, " ", (1+2i)*(3-1i), " ", (3+4i)/(2-1i), " ", 2/(3+1i); say (1+2i).re, (1+2i).im, (3+4i).abs, (1+2i).conj;
say <1+2i>.raku, " ", i, " ", (3)i, " ", 3\i, " ", -2i; say (1+2i).^name, " ", (1+2i) ~~ Complex, " ", (1+2i) ~~ Numeric;
say (1+2i) == (1+2i), " ", 1 == 1+0i, " ", (1+2i) cmp (1+3i), " ", (1+0i).Int; say Complex.new(1,2), " ", Complex.new, " ", "1+2i".Complex;
say 16.roots(4).elems, " ", (4i).polar.elems, " ", exp(i*pi) ≅ -1, " ", cis(0), " ", 1 =~= 2; say "1" + 3i, " ", 3i ** 2 ≅ -9;
class Dr does Real { has $.v; multi method new($v) { self.bless(:$v) }; method Bridge { $.v } }; my $d = Dr.new(4); say $d + 1, " ", $d.sqrt, " ", $d < 5, " ", -$d, " ", $d ~~ Real, " ", ?$d;
class Nc is Cool { has $.v; multi method new($v) { self.bless(:$v) }; method Numeric { $.v } }; my $n = Nc.new(9); say sqrt($n), " ", $n * 2, " ", +$n;
say 5.5 % 2, " ", -7.5 % 2, " ", -7 % 3, " ", 10**20 % 7, " ", log(8,2), " ", 27 ** ⅓ =~= 3;
#=> 1+2i 5+5i 0.4+2.2i 0.6-0.2i
#=> 1251-2i
#=> <1+2i> 0+1i 0+3i 0+3i 0-2i
#=> Complex True True
#=> True True Less 1
#=> 1+2i 0+0i 1+2i
#=> 4 2 True 1+0i False
#=> 1+3i True
#=> 5 2 True -4 True True
#=> 3 18 9
#=> 1.5 0.5 2 2 3 True
