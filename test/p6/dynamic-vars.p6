# dynamic variables, an $*OUT of the program
class Cap { has $.b = ""; method print(*@a) { $!b ~= @a.join; True }; method say(*@a) { self.print(@a.join ~ "\n") }; method put(*@a) { self.print(@a.join ~ "\n") }; method flush {} };
my $c = Cap.new; { my $*OUT = $c; say "hi"; print "a", "b"; put 5; "m".say; (1,2).say; $*OUT.say("x"); printf "%d|", 3 }; say "out: ", $c.b.raku;
{ my $*ERR = Cap.new; note "n1"; $*ERR.print("z"); say $*ERR.b.raku }; { my $*CWD = "/tmp".IO; say $*CWD.Str }; 
{ temp $*OUT = $c; say "t" }; say $c.b.lines.elems; sub out(&code) { my $*OUT = Cap.new; code(); $*OUT.b }; say out({ say "inner" }).raku; my $*PROGRAM-NAME = "pp"; say $*PROGRAM-NAME;
{ sub f { $*x }; my $*x = 1; say f(); { my $*x = 2; say f(); { my $*x = 3; say f() }; say f(); $*x = 7; say f() }; say f();
sub g($n) { my $*x = $n; return f() if $n > 5; h() }; sub h { $*x * 10 }; say g(4), g(6), f(); say do { my $*x = 9; f() + 1 }; say f();
try { my $*x = 5; die "a" }; say f(); sub a1 { @*AR.join("|") }; { my @*AR = <foo bar>; say a1() }; { my %*h = a => 1; sub hh { %*h<a> }; say hh(); }; { my &*CC = -> $x { "b$x" }; sub a2 { &*CC("a") }; say a2() };
class CT { method foo { $*x }; method !p { $*x }; method q { self!p } }; { my $*x = "m"; say CT.foo, CT.new.q }; for 1..3 { my $*x = $_; print f() }; say ""; say f(); sub cnt { $*x++; $*x }; say cnt(), cnt(), $*x; { my $*y; say $*y.defined; $*y = 4; say "v: $*y" }; }
{ sub a2() { &*CC('a') }; my &*CC = -> $x { 'b' ~ $x }; say a2(); say &*CC("z"); }
#=> out: "hi\nab5\nm\n(1 2)\nx\n3|"
#=> "n1\nz"
#=> /tmp
#=> 6
#=> "inner\n"
#=> pp
#=> 1
#=> 2
#=> 3
#=> 2
#=> 7
#=> 1
#=> 4061
#=> 10
#=> 1
#=> 1
#=> foo|bar
#=> 1
#=> ba
#=> mm
#=> 123
#=> 1
#=> 233
#=> False
#=> v: 4
#=> ba
#=> bz
