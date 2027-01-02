#!perl
# foreach aliasing, package variables by name, list assignments (from CPAN modules)
{ $c=1; $c ? $x : $y = 12; print $x;  print "\n"; }
{ $c=1; $c ? $h{a} : $h{b} = 12; print $h{a};  print "\n"; }
{ $c=1; ($c ? $h->{a} : $h->{b}) .= 12; print $h->{a};  print "\n"; }
{ if (($m) = ("ab" =~ /(b)/)) { print $m }  print "\n"; }
{ ($m) = ("ab" =~ /(b)/); print $m; print "\n"; }
{ ($m,$n) = ("x", "ab" =~ /(b)/); print $m,$n; print "\n"; }
{ print ((qw"x y")[1]);  print "\n"; }
{ @a=qw"x y"; print "@a";  print "\n"; }
{ print "-", (qw"x y")[1], "\n";  print "\n"; }
{ s/a/b/ for (my $c1 = "aa"); print $c1;  print "\n"; }
{ s/a/b/ for my $c1 = "aa"; print $c1;  print "\n"; }
{ $a="a";$b="ca"; s/a/b/ for $a,$b; print "$a$b";  print "\n"; }
{ $a="a";$b="ca"; s/a/b/ for ($a,$b); print "$a$b";  print "\n"; }
{ $a="a";$h{x}="ca"; for ($a,$h{x}) { s/a/b/; $_ .= 1 } print "$a$h{x}";  print "\n"; }
{ $a="a"; for my $q ($a) { $q =~ s/a/b/; next if 1; } print "$a";  print "\n"; }
{ $a="a"; for ($a) { chomp; $_ .= 1 } print "$a"; $b="x\n"; chomp for $b; print "$b.";  print "\n"; }
{ $h->{x}="a"; for ($h->{x}) { s/a/b/; $_ .= 1 } print $h->{x};  print "\n"; }
{ $h->{x}=["a","b"]; for (@{$h->{x}}) { $_ .= 1 } print @{$h->{x}};  print "\n"; }
{ $r=[1,2,3]; $_ *= 2 for @$r; print "@$r"; for my $i (@$r) { last if $i == 4; $i++ } print "@$r";  print "\n"; }
{ $g=\*GG; ${*$g}{a}=5; print ${*$g}{a}; print *$g->{a}; print exists ${*$g}{b} ? 1:0; print join ",", keys %{*$g};  print "\n"; }
{ s/^\s+//, s/\s+$// for (my ($p,$q) = (" a ", " b "));  print "\n"; }
{ $s=" x "; s/^\s+//, s/\s+$// for $s; print "$s.";  print "\n"; }
{ my @l=map { my $t=$_; s/a/b/ for $t; $t } qw(a ca); print "@l";  print "\n"; }
{ sub trim { my $s = shift; for ($s) { s/^\s+//; s/\s+$//; } return $s } print trim(" q "),".";  print "\n"; }
{ foreach my $k (1,2) { $_ = $k; } for my $i (1..3) { $i *= 2; print $i }  print "\n"; }
{ ($a,$b)=("ab"=~/(a)(b)/); print $a,$b; ($a)=("ab"=~/(a)(b)/)[1]; print $a;  print "\n"; }
{ if ((my ($u,$v) = ("ab"=~/(a)(b)/)) == 2) { print $u,$v }  print "\n"; }
{ s/a/b/ for (my $c1 = "aa"), (my $c2 = "ca"); print "$c1 $c2";  print "\n"; }
{ sub f { my ($a) = @_ or return (7,8); "got$a" } print f(1), join "-", f();  print "\n"; }
{ sub g { my ($a) = $_[0] =~ /(x)/ or return ("no","ne"); $a } print g("axb"), g("b");  print "\n"; }
{ sub RX { qr/b+/ } print "abbc" =~ RX ? "y$&" : "n";   print "\n"; }
{ package R; sub new { bless {}, shift } sub not { "not$_[1]" } package main; print R->new->not(3);  print "\n"; }
{ @{$A{x}||={}}{qw(a b)} = (1,2); print join ",", map {"$_$A{x}{$_}"} sort keys %{$A{x}};  print "\n"; }
{ sub gfl { {k=>5} } print exists gfl->{k} ? 1:0, gfl->{k};   print "\n"; }
{ @d=({a=>3}); $x = ($t = shift @d)->{a}; print $x, $t->{a}; ($t = {})->{b} = 2; print $t->{b};  print "\n"; }
{ print q#a b#, join("-", qw#a b#);  print "\n"; }
{ @x = grep { $s ||= $_ > 1 } 1,2,3; print "@x";  print "\n"; }
{ if ( ( $p = ( $t = {_t=>'pre'} )->{'_t'} ) eq 'pre' ) { print "ok" }  print "\n"; }
package EE38; our %O; sub f { my $n = shift; $O{$n} = 5 unless $O{$n}; return $O{$n} } print f("a"); print "\n"; package main;
package EE39; our %O; sub f { my $n = shift; $O{$n} = 5; return $O{$n} } print f("a"); print "\n"; package main;
package EE40; our %O; sub f { my $n = shift; $O{$n} = {a=>1}; return $O{$n}{a} } print f("a"); print "\n"; package main;
package EE41; our %O; sub f { my $n = shift; $O{$n} = bless { N => $n }, 'X'; return ref $O{$n} } print f("a"); print "\n"; package main;
package EE42; our %O; sub f { my $n = shift; $O{$n} = bless { N => $n }, 'X' unless $O{$n}; return ref $O{$n} } print f("a"); print "\n"; package main;
package EE43; our %O; sub f { my $n = $_[0]; return $n if ref $n; $O{$n} = 6; return $O{$n} } print f("a"); print "\n"; package main;
package EE44; our %O = (); sub f { my $n = shift; $O{$n} = 5; return $O{$n} } print f("a"); print "\n"; package main;
package EE45; my %O; sub f { my $n = shift; $O{$n} = 5 unless $O{$n}; return $O{$n} } print f("a"); print "\n"; package main;
package EE46; our @O; sub f { push @O, 5; $O[3] = 1; return "@O[0,3]" } print f("a"); print "\n"; package main;
package EE47; our %O = (a=>1); sub f { $O{b} = 5; $O{a}++; return join ",", map {"$_$O{$_}"} sort keys %O } print f(); print $EE47::O{b}; package main; print $EE47::O{b}, scalar keys %EE47::O; print "\n"; package main;
package EE48; our @O = (1); sub f { push @O, 5; return "@O" } print f(); package main; print "@EE48::O"; push @EE48::O, 7; print EE48::f(); print "\n"; package main;
package EE49; our %H; $H{q}=1; { no strict 'refs'; print ${"EE49::H"}{q}, join ",", keys %{"EE49::H"}; } print "\n"; package main;
package EE50; our @L = (1,2); print "@{'EE50::L'}"; push @{"EE50::L"}, 3; print "@L"; print "\n"; package main;
package EE51; our $V = 3; { no strict 'refs'; print ${"EE51::V"}; ${"EE51::V"} = 4; } print $V; print "\n"; package main;
package EE52; sub set { my ($c,$k,$v)=@_; no strict 'refs'; ${"${c}::CFG"}{$k} = $v; } sub get { no strict 'refs'; ${"$_[0]::CFG"}{$_[1]} } set('Foo52','a',3); print get('Foo52','a'), $Foo52::CFG{a}; print "\n"; package main;
@Foo53::ISA = ('Bar'); sub Bar::hi { "hi" } print Foo53->hi; %Foo53::h = (a=>1); print $Foo53::h{a}; sub q1 { $Foo53::h{b}=2; keys %Foo53::h } print scalar(q1()); print "\n"; package main;
#=> 12
#=> 12
#=> 12
#=> b
#=> b
#=> xb
#=> y
#=> x y
#=> -y
#=> 
#=> ba
#=> ba
#=> bcb
#=> bcb
#=> b1cb1
#=> b
#=> a1x.
#=> b1
#=> a1b1
#=> 2 4 63 4 6
#=> 550a
#=> 
#=> x.
#=> b cb
#=> q.
#=> 246
#=> abb
#=> ab
#=> ba cb
#=> got17-8
#=> xnone
#=> ybb
#=> not3
#=> a1,b2
#=> 15
#=> 332
#=> a ba-b
#=> 1 2 3
#=> ok
#=> 5
#=> 5
#=> 1
#=> X
#=> X
#=> 6
#=> 5
#=> 5
#=> 5 1
#=> a2,b5552
#=> 1 51 51 5 7 5
#=> 1q
#=> 1 21 2 3
#=> 34
#=> 33
#=> hi12
