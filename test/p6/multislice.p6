# @a[0; 1], subscript adverbs with values, undefined items in lists, an if without an else as a value
use v6.e.PREVIEW;
{ my @a = [[[42,666,[314]],],]; my @i = 0,0,1; my %h = a => { b => { c => 42, d => 666 } };
  say @a[0;0;1]; say @a[||@i]; say @a[0;0;0,1]; say @a[*;0;0]; say @a[0;0;5]; say @a[0;0;1]:exists; say @a[0;0;1]:k; say @a[0;0;1]:kv; say @a[0;0;0,1]:p; say @a[0;0;*-1];
  say %h{"a";"b";"c"}; say %h{||<a b d>}; say %h{"a";"b";"c","d"}:kv; say %h{"a";"b";"c"}:delete; say %h;
  @a[0;0;0] = 9; say @a; @a[||@i] = 7; say @a; }
{ my $d = False; say "a{ ":x" if $d }b"; sub f { 5 if $d }; say f().elems; say "q{ ":x" unless !$d }r"; say (do { 7 if $d }).elems; my &c = { 3 if $d }; say c().elems; say "[{ 1 if $d; }]"; say "a{ if $d { 1 } }b"; say "a{ if $d { 1 } elsif $d { 2 } }b"; my $t = True; say "a{ ":x" if $t }b"; sub g { if $t { 8 } }; say g(); }
{ my @z = [Any,1]; say @z.elems; say (1,Nil,2).elems; say (1,(2 if 0),3).elems; my @a; say @a.elems; say [].elems; say ().elems; sub f {}; say (f(),1).elems; sub g { return }; say (g(),1).elems; say (@a[3],1).elems; my ($x,$y)=(Any,2); say $y; say (Any,).elems;say [Any].elems; say (1,slip(),2).elems;sub hq { if 0 {1} }; say (hq(),1).elems; }
{ sub g(\a) { a.push(1); a[2] = 5; say a.elems }; g my @k; say @k; g(my @j); say @j; my @q; g @q; say @q;
  sub hh(\h) { h<a> = 1 }; hh(my %h); say %h;
  my %g = a=>1,b=>2; my $ok=True; my $no=False; my @a = <a b c d>;
  say %g<a>:p; say %g<a>:p($ok); say %g<a>:!p; say %g{}.elems; say @a[]:v; say @a[]; say @a[*]:kv; say %g{*}.sort; say %g<a b>:p($no); say @a[1,9]:!k; say @a[9]:!v; say @a[1,9]:k; say @a[]:p; say (%g<a>:delete); say %g; say @a[1]:delete:kv; say @a;
  say %g<x>:!p; say %g<x>:!kv; say %g{}:kv; }
{ my %g; sub h1(\h) { h<a> = 1 }; h1(%g); say %g; sub h2(%x) { %x<b> = 2 }; h2(%g); say %g; my %i = z => 1; h1(%i); say %i; h2(%i); say %i;
  my @k; sub a1(@x) { @x[3] = 2 }; a1(@k); say @k; sub a2(@x) { @x.push(1); @x[3] = 2 }; my @l; a2(@l); say @l; my @m = 1,2; a2(@m); say @m; sub a3(@x) { @x.push(1) }; my @n; a3(@n); say @n; }
{ say (1,2, given 3).elems; say (41, (42 with Any), 43); say %(a => 1); say [[1,2],].raku; say (1,2;3); }
#=> 666
#=> 666
#=> (42 666)
#=> (42)
#=> (Any)
#=> True
#=> (0 0 1)
#=> ((0 0 1) 666)
#=> ((0 0 0) => 42 (0 0 1) => 666)
#=> [314]
#=> 42
#=> 666
#=> ((a b c) 42 (a b d) 666)
#=> 42
#=> {a => {b => {d => 666}}}
#=> [[[9 666 [314]]]]
#=> [[[9 7 [314]]]]
#=> ab
#=> 0
#=> qr
#=> 0
#=> 0
#=> []
#=> ab
#=> ab
#=> a:xb
#=> 8
#=> 2
#=> 3
#=> 2
#=> 0
#=> 0
#=> 0
#=> 2
#=> 2
#=> 2
#=> 2
#=> 1
#=> 1
#=> 2
#=> 1
#=> 3
#=> [1 (Any) 5]
#=> 3
#=> [1 (Any) 5]
#=> 3
#=> [1 (Any) 5]
#=> {a => 1}
#=> a => 1
#=> a => 1
#=> a => 1
#=> 2
#=> (a b c d)
#=> [a b c d]
#=> (0 a 1 b 2 c 3 d)
#=> (1 2)
#=> (a => 1 b => 2)
#=> (1 9)
#=> (Any)
#=> (1)
#=> (0 => a 1 => b 2 => c 3 => d)
#=> 1
#=> {b => 2}
#=> (1 b)
#=> [a (Any) c d]
#=> x => (Any)
#=> (x (Any))
#=> (b 2)
#=> {a => 1}
#=> {a => 1, b => 2}
#=> {a => 1, z => 1}
#=> {a => 1, b => 2, z => 1}
#=> [(Any) (Any) (Any) 2]
#=> [1 (Any) (Any) 2]
#=> [1 2 1 2]
#=> [1]
#=> 2
#=> (41 43)
#=> {a => 1}
#=> [[1, 2],]
#=> ((1 2) 3)
