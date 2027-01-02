#!perl
# s/// and tr/// on elements and references, next in do BLOCK
{ package U0; no strict; for my $o ("a","b") { $o =~ /a/ && do { print "A"; next; }; print "n$o"; } print "\n"; }
{ package U1; no strict; for my $o ("a","b") { $o =~ /a/ and do { print "A"; next }; print "n$o"; } print "\n"; }
{ package U2; no strict; for my $o ("a","b") { $o eq "a" && do { unless (0) { print "u"; next; } }; print "n$o"; } print "\n"; }
{ package U3; no strict; my $x = do { 5; }; print $x; for (1..3) { my $y = do { next if $_ == 2; $_ }; print $y } print "\n"; }
{ package U4; no strict; sub f { my $c = shift; $c && do { return "r"; }; "e" } print f(1), f(0); print "\n"; }
{ package U5; no strict; sub d { my ($c, @a) = @{ $_[0] }; local $@ if 1; eval { $c->(@a); 1; } or do { print "w" }; } d([sub { print "c@_" }, 3]); print "\n"; }
{ package U6; no strict; { package T9; sub sup { no strict 'refs'; @{$_[0] . '::ISA'}; } package T8; our @ISA = qw(T9); package T7; our @ISA = qw(T8); package T6; our @ISA = ('T7','T8'); } print T6->can('sup') ? 1 : 0, T9->can('sup') ? 1:0; print join ",", T6->sup, T7->sup; my $m = "sup"; my $r = "T7"; print $r->$m; print "\n"; }
{ package U7; no strict; my %g = (a=>5); my $m; my $w = "a"; if ( $w !~ /^(\w)$/ || not $m= $g{ lc $1 } ) { print "no" } print $m; print "\n"; }
{ package U8; no strict; our $o; my $self = {NAME=>"A::B"}; warn "x" unless $self->{NAME} =~ m!^[A-Z][a-z]*(?:::[A-Z]+)*$!; print 1; print "\n"; }
{ package U9; no strict; my $v = "aB"; my $r = $v =~ /a/ ? do { $v =~ s/a/b/; $v; } : 0; print $r; print "\n"; }
{ package U10; no strict; my $s = "ab:c"; my $r = \$s; my $old; $old = $1 if $$r =~ s/^(ab)://o; print $old, $s; print "\n"; }
{ package U11; no strict; my $s = "ab:c"; my $r = \$s; if (1) { my $old; $old = $1 if $$r =~ s/^(ab)://; print $old, $$r; } print "\n"; }
{ package U12; no strict; my $o = {n => "a-b"}; ($o->{s} = $o->{n}) =~ s/\W+/_/g; print $o->{s}, $o->{n}; print "\n"; }
{ package U13; no strict; my $s = "a\$x b"; my %v = (x=>5); $s =~ s{\$(\w+)}{ my $v = $1; my $w; if ($v{$v}) { $w = $v{$v}; } else { $w = ''; } $w; }gex; print $s; print "\n"; }
{ package U15; no strict; my @a = ("a b"); my $r = \@a; $r->[0] =~ s/b/c/ and print $a[0]; $$r[0] =~ s/c/d/; print $a[0]; print "\n"; }
{ package U16; no strict; sub u { my $self = shift; my $old; my $new = shift; if (defined($new)) { die "Bad" unless $new =~ /^\w$/o; $old = $1 if $$self =~ s/^(\w)://o; my $n = "$new:$$self"; $$self = $n; bless $self, ref($self); } else { if (0) { $old = 1; } else { $old = $1 if $$self =~ m/^(\w):/o; } } return $old } my $s = "a:b"; my $o = bless \$s; print u($o), u($o, "c"), $$o; print "\n"; }
{ package U17; no strict; my $x = 1; do { print $x } while ($x++ < 3); print "\n"; }
{ package U18; no strict; my $i = 0; while ($i < 5) { $i++; do { next } if $i == 2; print $i; last if $i > 3 } print "\n"; }
{ package U19; no strict; my $b = "abcdef"; my $h = substr $b, 0, 2, ""; print $h, $b; print "\n"; }
{ package U20; no strict; sub up { print $_[0], "," } up($_) for unpack "C*", "ab"; print "\n"; }
{ package U21; no strict; my @h = (1,2,3); my $x = (unpack "C3", pack "C*", @h)[2]; print $x; print "\n"; }
{ package U23; no strict; my $b = "ab"; $b = pack "C*" => map { $_ + 1 } unpack "C*" => $b; print $b; print "\n"; }
{ package U24; no strict; my @h = map { $_ + 1 } unpack "C*", "ab"; print "@h"; print "\n"; }
{ package U25; no strict; my $s = {a=>256,b=>0}; my $x = $s->{b} ? ($s->{a} >> 8) & 0xff : $s->{a} >> 4; print $x; print "\n"; }
{ package U26; no strict; my @h = (1,2); sub ck { my $x = 2; $h[-1] == $x or return ""; "ok" } print ck(); print "\n"; }
{ package U28; no strict; my $s = "x y"; my $n = ($s =~ tr/ /_/); print $s; my $r = \$s; $$r =~ tr/x/z/; print $s; my $h = {k=>"ab"}; $h->{k} =~ tr/a/c/; print $h->{k}; $h->{k}{z} = 1 if 0; print "\n"; }
{ package U29; no strict; my $h = {}; $h->{a}{b} = "xx"; $h->{a}{b} =~ s/x/y/; print $h->{a}{b}; my @l = ("ab"); $l[0] =~ s/a/c/; print $l[0]; print "\n"; }
{ package U30; no strict; my $m; if (0 || not $m = 5) { print "no" } print $m; print "\n"; }
{ package U31; no strict; my $m; my $r = (not $m = 5); print $m; print "\n"; }
{ package U32; no strict; my $m; my $r = 0 || not $m = 5; print $m; print "\n"; }
{ package U33; no strict; my $o = {n => "a-b"}; ($o->{s} = $o->{n}) =~ s/-/_/; print $o->{s}; print "\n"; }
{ package U34; no strict; my $o = {n => "a-b"}; my $c = ($o->{s} = $o->{n}) =~ s/-/_/; print $o->{s}; print "\n"; }
{ package U35; no strict; my $o = {n => "a-b"}; my $c = ($o->{s} = $o->{n}) =~ tr/-/_/; print $o->{s}; print "\n"; }
{ package U36; no strict; my $o = {n => "a-b"}; my $t; ($t = $o->{n}) =~ s/-/_/; print $t; my %h; ($h{a} = $t) =~ s/_/+/; print $h{a}; print "\n"; }
#=> Anb
#=> Anb
#=> unb
#=> 513
#=> re
#=> c3
#=> 11T7,T8,T8T8
#=> 5
#=> 1
#=> bB
#=> abc
#=> abc
#=> a_ba-b
#=> a5 b
#=> a ca d
#=> aac:b
#=> 123
#=> 134
#=> abcdef
#=> 97,98,
#=> 3
#=> bc
#=> 98 99
#=> 16
#=> ok
#=> x_yz_ycb
#=> yxcb
#=> 5
#=> 5
#=> 5
#=> a_b
#=> a_b
#=> a_b
#=> a_ba+b
