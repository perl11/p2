# Failure, fail, typed exceptions, try, xx of a call
sub f { fail "no" }; my $r = f(); say $r.defined; say $r ~~ Failure; say $r.exception.message; say $r.exception.^name; say $r // "dflt"; say f() // "d2"; say $r ?? 1 !! 2;
try { die "x1" }; say $!.message, " ", $!.^name; say $! ~~ X::AdHoc; say $! ~~ Exception;
class AnEx is Exception { has $.v; method message { "an ex $.v" } }; try { die AnEx.new(v => 3) }; say $!.message; say $!.^name; say $!.v;
{ AnEx.new(v => 4).throw; CATCH { when AnEx { say "caught ", .message } } };
{ die "zz"; CATCH { default { say "dflt ", .Str } } };
try { +"abc" + 1 }; say $! ~~ X::Str::Numeric; my $n = +"a1"; say $n ~~ Failure; say $n.defined;
try { X::AdHoc.new(payload => "pl").throw }; say $!.message; say $!.payload;
try { f() + 1 }; say $!.message; my $z = try { f() }; say $z.defined; say $!.message;
sub g { fail AnEx.new(v => 9) }; say g().exception.message;
try { die 42 }; say $!.payload; say "$!"; 
my $i = 0; my @x = $i++ xx 3; say @x; my @y = [] xx 2; @y[0].push(1); say @y; say (1,2) xx 2; say ('a' xx *)[^3]; sub h { try { return 42 }; 23 }; say h();
#=> False
#=> True
#=> no
#=> X::AdHoc
#=> dflt
#=> d2
#=> 2
#=> x1 X::AdHoc
#=> True
#=> True
#=> an ex 3
#=> AnEx
#=> 3
#=> caught an ex 4
#=> dflt zz
#=> True
#=> True
#=> False
#=> pl
#=> pl
#=> no
#=> False
#=> no
#=> an ex 9
#=> 42
#=> 42
#=> [0 1 2]
#=> [[1] []]
#=> ((1 2) (1 2))
#=> (a a a)
#=> 42
