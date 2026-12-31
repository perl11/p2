# truth values: empty lists and hashes are false, "0" is true, || and && keep the value
my @a;
my %h;
my @b = 0;
my %g = a => 1;
my $s = "0";
my $e = "";
my $z = 0;
my $l = ();
my $d = 0.0;
my $ob = class { }.new;
for @a, @b { print $_ ?? 1 !! 0 };
say "";
print (if @a {1} else {0}), (if %h {1} else {0}), (if @b {1} else {0}), (if %g {1} else {0}), (if $s {1} else {0}), (if $e {1} else {0}), (if $z {1} else {0}), (if $l {1} else {0}), (if $d {1} else {0}), (if $ob {1} else {0});
say "";
say !@a, !%h, !@b, !%g, !$s, !$e, !$z, !$l, !$d, !$ob;
say ?@a, ?%h, ?@b, ?%g, ?$s, ?$e, ?$z, ?$l, ?$d, ?$ob;
say so @a, so $l;
say 1 if 0;
say ($l || 5);
say ($s || 5);
say ($e && 5) eq "";
say ($l && 5).elems;
say not $s;
my $r = [];
say ?$r;
say ?{};
say (@a or 3);
while $l { last };
until $s { say "bad"; last };
say "x" unless $l;
say "y" if $s;
say @a ?? 1 !! 2;
say ?Any, ?Int, ?1;
say !(0 or ());
say (0 xor 5);
say ?(0,), ?"0.0", ?" ";
sub t { () };
say t() ?? "t" !! "f";
say [||] 0, (), 3;
say (1,(),"0","",2).grep({ $_ }).elems;
say so "0";
say !!"0";
class B1 { has $.v; method Bool { $!v > 1 } };
say ?B1.new(v => 1), ?B1.new(v => 2), so(B1.new(v => 1));
say "y" if B1.new(v => 5);
my $q = 0 || Any || "z";
say $q;
my @l = () || (1,2);
say @l;
my %o = a => 0;
%o<a> ||= 7;
say %o<a>;
my $w = "";
$w ||= "d";
say $w;
my $h = 3;
$h &&= 8;
say $h;
sub rec($n) { $n == 0 && return "end"; $n && rec($n-1) };
say rec 3;
#=> 01
#=> 0011100001
#=> TrueTrueFalseFalseFalseTrueTrueTrueTrueFalse
#=> FalseFalseTrueTrueTrueFalseFalseFalseFalseTrue
#=> FalseFalse
#=> 5
#=> 0
#=> True
#=> 0
#=> False
#=> False
#=> False
#=> 3
#=> x
#=> y
#=> 2
#=> FalseFalseTrue
#=> True
#=> 5
#=> TrueTrueTrue
#=> f
#=> 3
#=> 3
#=> True
#=> True
#=> FalseTrueFalse
#=> y
#=> z
#=> [1 2]
#=> 7
#=> d
#=> 8
#=> end
