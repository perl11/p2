# methods called on the type object, self.new, bless, own gist and Str
class A { has $.x = 3; method f { 5 }; method g($x) { self.f + $x }; method h { self.defined ?? "obj" !! "type" }; method n { self.new(x => 8).x } }; say A.f; say A."f"(); say A.g(2); say A.^name; my $t = A; say $t.f; say $t.new.f; say A.h, A.new.h; say A.n; class B is A { method f { 6 } }; say B.g(1); say B.h; say A.WHAT; say A.defined;
class P { has $.v; method new($v) { self.bless(v => $v) }; method mk { P.new(3) } }; say P.new(4).v; say P.mk.v; class Q { method new { "q" } }; say Q.new; say A.can("f").elems; say B ~~ A; say A.gist;
role R { method r { "r" } }; class S does R { }; say S.r; say A.new.f, A.f; my class T { method gist { "TG" }; method Str { "TS" } }; say T.new; say "{T.new}"; say T;
#=> 5
#=> 5
#=> 7
#=> A
#=> 5
#=> 5
#=> typeobj
#=> 8
#=> 7
#=> type
#=> (A)
#=> False
#=> 4
#=> 3
#=> q
#=> 1
#=> True
#=> (A)
#=> r
#=> 55
#=> TG
#=> TS
#=> TG
