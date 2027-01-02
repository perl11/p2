#!perl
# constructs of CPAN modules, part 2
{ package T0; no strict; my %c = ( A => [ (map { chr($_) } 040..0137, 000..037), 1]); print 1; print "\n"; }
{ package T1; no strict; my ($a,$b) = (1,0); $a += 1 for 1; print "x"; print "\n"; }
{ package T3; no strict; my $W = 0; for ("u") { /u/ and $W |= 1, next; $W |= 8 } print $W; print "\n"; }
{ package T4; no strict; my $W = 0; for ("u") { if (/[-+=]/) { $W ||= 7; } /g/ and $W |= 2, next; $W |= 8 } print $W; print "\n"; }
{ package T5; no strict; my $s = {c=>1}; ++( $s->{'c'} ) if exists $s->{'c'}; print $s->{c}; print "\n"; }
{ package T6; no strict; my $s = {c=>1}; my $pos; my $e = 5; $s->{'_pos'} = $pos = $e unless 0 || $e->{'_empty'}; print $s->{_pos}; print "\n"; }
{ package T7; no strict; my %M = ( a => sub { return 1 eq 2, 7; }, b => 2 ); print $M{b}; print "\n"; }
{ package T8; no strict; my %M = ( s => sub { my $x = 1; return $x == !!$x; }, ); print $M{s}->(); print "\n"; }
{ package T9; no strict; my $m = sub { my($v, $uri) = @_; return unless 1; return $v eq $v, 7; }; print $m->(1); print "\n"; }
{ package T11; no strict; my %w; die "'$_' bad" foreach grep {$w{$_} && ref $w{$_} ne 'CODE'} qw(pre post); print 1; print "\n"; }
{ package T12; no strict; sub g { 3 } my $o = \&g; my $r = sub { my $x = [ &$o ]; return @$x }; print $r->(); print "\n"; }
{ package T13; no strict; my $w = { pre => sub { 4 } }; my @a; () = $w->{pre}->(@a, 1) if $w->{pre}; print 1; print "\n"; }
{ package T14; no strict; sub f { my $s = @_ && ref $_[0] ? shift : undef; local $_ = shift or return 'e'; return $_ } print f("x"), f(); print "\n"; }
{ package T15; no strict; $_ = "JOHN o'neil"; s/\b(\w+)/\L\u$1/igo; print; print "\n"; }
{ package T16; no strict; $_ = "o'neil xiv"; s/\bo'(\w)/O'\u$1/igo; s/\b(x*(ix)?v*(iv)?i*)\b/\U$1/igo; print; print "\n"; }
{ package T17; no strict; my @d = ([1,2],3); my $fh = \*STDOUT; print( {$fh} map { ref eq 'ARRAY' ? @$_ : $_ } @d ) or die; print "\n"; }
{ package T18; no strict; if ( eval { require Strict::No; defined &URI::x && defined &URI::y }) { print 1 } elsif ( eval { require strict; 1 } ) { print 2 } print "\n"; }
{ package T19; no strict; my %m = map +($_=>1), qw(" ' `); print join ",", sort keys %m; print "\n"; }
{ package T20; no strict; my (%r, %q); my $t = \"x"; $r{$t} = 1, $q{$t} = 0 if !pos($$t); print $r{$t}; print "\n"; }
{ package T21; no strict; my (%r, %q); my $t = \"x"; $r{$t} = 1, $q{$t} = 0 if !pos($$t) or !defined $r{$t}; print $r{$t}; print "\n"; }
{ package T22; no strict; sub cc { "@_" } sub f { shift, return cc( "/", @_ ) if !@_ || $_[0] eq ""; return cc( ($_[0].'\\'), @_[1..$#_] ) if $_[0] =~ m{^a\z}o; 7 } print f("","b"), f("a", 2), f("x"); print "\n"; }
{ package T23; no strict; ${^WARNING_BITS} ^= ${^WARNING_BITS} ^ "\x0c\x3f"; print 1; print "\n"; }
{ package T26; no strict; my $f = "./x"; substr($f, 0, 1) = lc "AB"; print $f; print "\n"; }
{ package T27; no strict; print exists &Config::KEYS ? 1 : 0; print "\n"; }
{ package T28; no strict; sub f { my $s = $_[0]; my $d = ($s < 0) ? $_[2] : ($s > 0) ? $_[3] : return $_[4]; "d$d" } print f(0,0,1,2,3), f(1,0,1,2,3); print "\n"; }
{ package T29; no strict; my ($a1,$b1); my $s = []; @$s = ( $a1, $b1 ) = (4,5); print "@$s$a1"; print "\n"; }
{ package T30; no strict; my ($a1,$b1); my $s = [9]; { @$s = ( $a1, $b1 ) = @$s; } print "@$s$a1"; print "\n"; }
{ package T31; no strict; sub sp { print ref $_[0], $_[1] } sub abc2 {} sp \&abc2, '_'; print "\n"; }
{ package T32; no strict; sub co :method { my $s = shift; 2 } print co(); print "\n"; }
{ package T33; no strict; sub con { my $err = defined con2( 1, 2 ) ? 0 : $!+0; $err } sub con2 { 1 } print con(); print "\n"; }
{ package T34; no strict; my @v = (1,2); my $act = sub { $_ *= 2 }; &$act foreach my @w = @v; print "@w"; print "\n"; }
{ package T35; no strict; my %s; my ($d,$t)=("a","b"); $s{$d}{$t} = $s{$d}{$t} ? "$s{$d}{$t}, x" : "x"; print $s{a}{b}; print "\n"; }
{ package T36; no strict; my $x = "a"; $x .= "b", $x .= "c" unless $x eq "q"; print $x; print "\n"; }
{ package T37; no strict; my $M = "P::"; { no strict 'refs'; *{$M.'b::e'} = sub { my($P,$e,$o)=@_; $o->{b}=sub{my($m,$n,%a)=@_;my$b=$a{b}or return$m; 5}}; } my $o = {}; P::b::e(1,2,$o); print $o->{b}->(3,4); print "\n"; }
{ package T38; no strict; my $m = sub { 9 }; my $n = "k"; my $b = "z"; my $s = sub { $#_ ? $m->(@_) : !exists$_[0]{$n}?$_[0]{$n}=$b:$m->(@_)}; print $s->({}), $s->(1,2); print "\n"; }
{ package T39; no strict; my @a = (040..042); print "@a"; print "\n"; }
{ package T40; no strict; my @a = (4..7, 1); print "@a"; print "\n"; }
{ package T41; no strict; my @a = (000..003); print "@a"; print "\n"; }
{ package T42; no strict; my @a = (map { $_ } 040..042, 1); print "@a"; print "\n"; }
{ package T43; no strict; my $fh = \*STDOUT; print({$fh} 1, 2); print "\n"; }
{ package T44; no strict; my $fh = \*STDOUT; print({$fh} map { $_ } 1, 2) or die; print "\n"; }
{ package T45; no strict; my $fh = \*STDOUT; print( {$fh} 1); print "\n"; }
{ package T46; no strict; my $v = "a"; $v .= "/" unless $v =~ m,/\z,,; print $v; print "\n"; }
{ package T47; no strict; my $v = "a"; $v .= "/" unless $v =~ m,/\z,; print $v; print "\n"; }
{ package T48; no strict; if ($0 eq '-e' || $0 eq '-') { print 1 } else { print 2 } print "\n"; }
{ package T49; no strict; sub pr { "yes" } unless (0) { pr ("Continue anyways? ", "y") =~ /^y/i and print 1 } print "\n"; }
{ package T52; no strict; my $k = "a"; if (0) { tied(%Cx::Cy)->{$k} = 3; } print 1; print "\n"; }
{ package T53; no strict; my ($t) = {line => "abc"}; pos $t->{line} = 1; print "ok" if $t->{line} =~ /\Gb/gc; print "\n"; }
{ package T54; no strict; my $o = *STDOUT; for my $s (qw(SCALAR IO)) { *alias = *$o{$s}; } print 1; print "\n"; }
{ package T56; no strict; my (%w, %h, %x) = (); %w = (1=>1); %x = (5,5); my ($l) = sort { $b <=> $a } ( keys(%w), keys(%h), map { $_-1 } keys(%x)); print $l; print "\n"; }
{ package T57; no strict; my $s = "abc"; my $r = \$s; pos($$r) = 2; my $p = pos($$r)--; print $p, pos($$r); print "\n"; }
{ package T58; no strict; my %c; my $k = "k"; my @a = @{ $c{$k} = [1,2] }; print "@a$c{k}[1]"; print "\n"; }
{ package T59; no strict; sub fl { "f@_" } sub g2 { my ($w,$t) = @_; return fl $w, $t, } print g2(1,2); print "\n"; }
{ package T60; no strict; my $s = "abc"; my $r = \$s; $s =~ /b/g; sub fm { print "@_" } fm "x", pos $$r; print "\n"; }
{ package T61; no strict; my @q = (1,2,3,4); while (my ($f, $l) = splice @q, 0, 2) { print "$f$l " } print "\n"; }
{ package T62; no strict; sub sc { my ($e, $x) = @_ > 2 ? splice(@_, -2, 2) : (0, 0); print "$e$x" } sc(1,2,3); sc(1); print "\n"; }
{ package T63; no strict; $_ = "xb"; /x/g; $_ = "f"; my $f = defined($1) ? $1 : substr("abc", $-[0], $+[0] - $-[0]); print $f; print "\n"; }
{ package T64; no strict; my $b = ["a"]; for( my $i=0; $i<@$b; $i++ ) { print $i } my $len = 0; if ( $len < @$b ) { print "y" } print "\n"; }
{ package T65; no strict; my $s = "ab"; my $i = ""; if ($i && $s =~ m/\G(?:$i)/gc) { } elsif ($s =~ m/\G(a)/gc) { print 1 } print "\n"; }
{ package T66; no strict; my $ld = "<"; my $s = "<"; my @n; if ($s =~ m/$ld/gc) { if ($#n < 0) { print 1 } } print "\n"; }
{ package T67; no strict; my $o = bless { }, 'Tx::Err'; $@ = bless { error => 1, }, 'Tx::E2'; print ref $@; print "\n"; }
{ package T68; no strict; my ($a1, $b1, $c1, $d1); { $a1 = $b1 = $c1 = $d1 = 3; } print $b1; print "\n"; }
{ package T69; no strict; my $str = qr/[{[]/; my $s2 = qr/[}\]]/; print "{" =~ $str ? 1 : 0, "]" =~ $s2 ? 1 : 0; print "\n"; }
{ package T70; no strict; my $t = "x\$"; if ($t =~ m/(?:\d|[\)\]])\s*$/) { } elsif (!0 && $t =~ m/x\$\s*$/) { print 1 } print "\n"; }
{ package T71; no strict; my $x = "aFOO\n"; my $l = "FOO"; unless ($x =~ m{.*?\n(?=\Q$l\E\n)}gc) { print 1 } print "\n"; }
{ package T72; no strict; my ($p, $q) = (";\@", 1); if ($p =~ m{^\s* (?: [;] \s*)? \@}x) { print 1 } print "\n"; }
{ package T73; no strict; sub h1 { my $h; SCOPE: { $h = "x" if not defined $h } print $h } h1(); print "\n"; }
{ package T74; no strict; my $h; SC: { $h = (5,6,7)[1] if not defined $h } print $h; print "\n"; }
{ package T75; no strict; my $h; SCOPE: { $h = (split /,/, "a,b")[1] } print $h; print "\n"; }
{ package T76; no strict; for ([1]) { print ref eq 'ARRAY' ? 1 : 0 } print "\n"; }
{ package T77; no strict; my @r = map { ref eq 'ARRAY' ? @$_ : $_ } [1,2], 3; print "@r"; print "\n"; }
{ package T78; no strict; my @r = map { ref() eq 'ARRAY' ? 1 : 0 } [1,2], 3; print "@r"; print "\n"; }
{ package T79; no strict; $_ = [1]; print "x" if ref && ref eq 'ARRAY'; print "y" if ref =~ /A/; print "\n"; }
{ package T80; no strict; $_ = "AB"; print lc eq "ab" ? 1 : 0; print length == 2 ? 1 : 0; print "z" if defined && length; print "\n"; }
{ package T81; no strict; my ($a1,$b1); my $s = []; @$s = ( $a1, $b1 ) = (4,5); print "@$s$a1"; print "\n"; }
{ package T82; no strict; my ($a1,$b1); my $s = [9]; sub q1 { @$s = ( $a1, $b1 ) = @_; } q1(3,4); print "@$s$a1"; print "\n"; }
{ package T83; no strict; my $h; { $h = 1 if not defined $h } print $h; print "\n"; }
{ package T84; no strict; my $h; { $h = 1 if !defined $h } print $h; print "\n"; }
{ package T85; no strict; my $h; { $h = 1 if not $h; } print $h; print "\n"; }
{ package T86; no strict; my $h; L: { $h = 1; } print $h; print "\n"; }
{ package T87; no strict; my $h; L: { $h = (5,6)[1]; } print $h; print "\n"; }
{ package T88; no strict; my $h; { $h = (5,6)[1]; } print $h; print "\n"; }
{ package T89; no strict; my $h; { $h = (5,6)[1] } print $h; print "\n"; }
{ package T90; no strict; my $s = "abc"; pos($s) = 2; pos($s)--; print pos $s; print "\n"; }
{ package T91; no strict; my $s = "abc"; pos($s) = 2; my $p = pos($s)--; print $p; print "\n"; }
{ package T92; no strict; my $s = "abc"; pos($s) = 2; my $p = pos($s)-1; print $p; print "\n"; }
{ package T93; no strict; my ($a1,$b1,$s); $s=[]; @$s = ($a1,$b1) = (4,5); print "@$s"; print "\n"; }
{ package T94; no strict; my ($a1,$b1,$s); $s=[]; @{$s} = ($a1,$b1) = (4,5); print "@$s"; print "\n"; }
{ package T95; no strict; my ($a1,$b1,@s); @s = ($a1,$b1) = (4,5); print "@s"; print "\n"; }
{ package T96; no strict; my $v = "a"; print "x" if $v,; print 1; print "\n"; }
{ package T97; no strict; my $v = "a"; $v = 2 unless $v,; print $v; print "\n"; }
{ package T98; no strict; my ($a,$b); { ($a,$b) = (1,2) } print $a,$b; print "\n"; }
{ package T99; no strict; my %h; { $h{a}{b} = 1 if !$h{a} } print $h{a}{b}; print "\n"; }
{ package T100; no strict; sub g { my $x = shift; +{ $x => 1, b => 2 } } print g("k")->{k}; print "\n"; }
{ package T101; no strict; my $n = 0; { $n += $_ for 1..3 } print $n; print "\n"; }
{ package T102; no strict; my $s = "ab"; { $s =~ s/a/b/, $s =~ s/b/c/ if 1 } print $s; print "\n"; }
{ package T103; no strict; my @l = map { { n => $_ } } 1,2; print $l[1]{n}; print "\n"; }
{ package T104; no strict; my @l = map { { $_ => 1 } } 1,2; print ref($l[0]) || $l[0]; print "\n"; }
{ package T105; no strict; my $s = "abc"; my $r = \$s; pos($$r) = 2; my $p = pos($$r); print $p; print "\n"; }
{ package T106; no strict; my $s = "abc"; my $r = \$s; pos($$r) = 2; my $p = pos($$r)-1; print $p; print "\n"; }
{ package T107; no strict; my $s = "abc"; my $r = \$s; pos($$r) = 2; pos($$r)--; print pos($$r); print "\n"; }
{ package T108; no strict; my $s = "abc"; my $r = \$s; pos($$r) = 2; my $p = pos($$r)--; print $p; print "\n"; }
{ package T109; no strict; my $t = {l => "a1b2"}; my @r; while ($t->{l} =~ /(\d)/g) { push @r, $1, pos $t->{l} } print "@r"; print "\n"; }
{ package T110; no strict; my $s = "aab"; sub adv { my $r = shift; $$r =~ /\Ga/gc ? pos($$r) : -1 } print adv(\$s), adv(\$s), adv(\$s), pos($s); print "\n"; }
{ package T111; no strict; sub l { require File::Basename; my @a = ("/x/y.c", ".c"); return File::Basename::basename(@a) } print l(); print "\n"; }
{ package T112; no strict; my %o = ( f => sub { S_I ($_[0][2]) }, p => sub { S_I($_[0][2]) }, M => sub { ($^T - $_[0][0] ) / 86400 > 1 ? 1 : 0 }, ); sub S_I { "s$_[0]" } print $o{f}->([1,2,3]), $o{M}->([1]); print "\n"; }
{ package T113; no strict; my $s = {a=>1}; sub sh { print $s->{a} // "u" } { local $s->{a} = 5; sh() } sh(); print "\n"; }
{ package T114; no strict; my $s = {a=>1}; sub sh { print $s->{a} // "u" } { local $s->{b}{c} = 5; print $s->{b}{c}; } sh(); print "\n"; }
{ package T115; no strict; my $s = {a=>1}; if (1) { my $b = "x"; local $s->{a} = sprintf '%s v %s', $b, 3; print $s->{a}; } print $s->{a}; print "\n"; }
{ package T116; no strict; sub Bk::Dump { "d$_[0]" } my $b = "Bk"; my $d = eval { no strict 'refs'; &{"$b\::Dump"}(3) }; print $d; print "\n"; }
{ package T118; no strict; my @p = (1,2,3); my $t; my @m; Node: while ( defined( $t = shift @p ) ) { for my $c (1,2) { next Node if ( defined( $t ) ) ? ( !defined $c or ( $c == 2 ? 0 : ( $t ne 2 or lc($t) ne 2 ) ) ) : ( defined $c ); } push @m, $t; } continue { unshift @p, grep ref($_), @{ [] || [] }; } print "@m"; print "\n"; }
{ package T119; no strict; sub f { my @a = @_; my ($g, $m); return "u" unless $INC{'x'} or @a and $g = 5 and $m = 6; "$g$m" } print f(1), f(); print "\n"; }
{ package T120; no strict; sub sgr { print "s@_" } sub g { if (1) { sgr 33; print "x" } } g(); print "\n"; }
{ package T121; no strict; my $s = {a=>1}; eval { local $s->{a} = 2; die "x" }; print $s->{a}; sub e { local $s->{a} = 3; if (1) { return $s->{a} } } print e(), $s->{a}; print "\n"; }
{ package T122; no strict; my $s = {l=>[1,2]}; { local $s->{l}[1] = 9; print "@{$s->{l}}"; } print "@{$s->{l}}"; { local $s->{n}; print exists $s->{n} ? 1:0 } print exists $s->{n} ? 1:0; print "\n"; }
{ package T123; no strict; my $o = bless {d=>0}; sub dp { my $self = shift; local $self->{d} = $self->{d} + 1; return $self->{d} > 2 ? "e" : $self->{d} . $self->dp } print $o->dp, $o->{d}; print "\n"; }
{ package T131; no strict; if (exists &Config::KEYX) { tied(%Cx::Config)->{k} = 2; } print 1; print "\n"; }
{ package T132; no strict; for (my $i = 0, my $t = 5; $i < 2; $i++, $t += 2) { print $i, $t } print "\n"; }
{ package T133; no strict; for (my ($i, $j) = (0, 3); $i < $j; $i++, $j--) { print "$i$j " } print "\n"; }
{ package T134; no strict; sub ld { my ($val,$this) = (1, {a=>1}); my $c = ["a", 1]; for my $z (1) { next if ( defined( $val = $this->{ $c->[0] } ) ) ? ( !defined $c->[ 1 ] or ( ( $c->[2]||"") eq 'Regexp' ? $val !~ $c->[1] : ( ref $val ne "" or lc($val) ne lc( $c->[1] ) ) ) ) : ( defined $c->[1] ); print "eq"; } } ld(); print "\n"; }
{ package T135; no strict; my @cr; sub fc { $_[1] } sub l2 { my $i = 1; push @cr, [ scalar( fc( 1, $_[$i] ) ), defined( $_[ $i + 1 ] ) ? ( ( ref $_[ $i + 1 ] ? $_[ $i + 1 ] : lc( $_[ $i + 1 ] ) ), ref( $_[ $i + 1 ] ) ) : undef ]; $i += 2; print "@{$cr[0]}|", scalar @{$cr[0]}; } l2("o","k","V"); print "\n"; }
{ package T136; no strict; sub l3 { my @c; for ( my $i = 1; $i < @_; ) { if ( ref $_[$i] ) { push @c, $_[ $i++ ]; } else { $i += 2 } } print scalar @c } l3(1,[2],3,4); print "\n"; }
{ package T137; no strict; my $x = 1; print 2 unless ref $x eq 'CODE'; my $i = 1; sub z { die "ends" if $i == $#_; 1 } print z(1,2,3); print "\n"; }
{ package T138; no strict; my $v = 1; for (1) { next if ( defined( $v = 2 ) ) ? ( !defined $v or ( $v == 3 ) ) : ( defined $v ); print "a"; } print "\n"; }
{ package T139; no strict; my $v = 1; for (1) { next if ( defined( $v ) ) ? ( !defined $v or ( $v == 3 ) ) : ( defined $v ); print "a"; } print "\n"; }
{ package T140; no strict; my $v = 1; for (1) { next if ( defined $v ) ? ( 0 or 0 ) : 1; print "a"; } print "\n"; }
{ package T141; no strict; my $v = 1; for (1) { next if ( $v ) ? 0 : 1; print "a"; } print "\n"; }
{ package T142; no strict; my $v = 1; my $r = ($v) ? ( 0 or 3 ) : 1; print $r; print "\n"; }
{ package T143; no strict; my $v = 1; my $r = $v ? ( 0 || ( $v == 1 ? 7 : ( ref $v ne "" or 5 ) ) ) : 1; print $r; print "\n"; }
{ package T144; no strict; my $v = 1; my $r = $v ? ( 0 or ( $v == 1 ? 7 : ( ref $v ne "" or 5 ) ) ) : 1; print $r; print "\n"; }
{ package T145; no strict; my $v = 1; my $r = ( ref $v ne "" or lc($v) ne lc( "b" ) ); print $r; print "\n"; }
{ package T146; no strict; my $o = {a=>1}; my $c=["a",1]; my $v; print "k" if ( defined( $v = $o->{ $c->[0] } ) ); print "\n"; }
{ package T147; no strict; my $o = {a=>1}; my $c=["a",1]; my $v; print "k" if ( defined( $v = $o->{a} ) ) ? 1 : 0; print "\n"; }
{ package T148; no strict; my $c=["a",1]; my $v=1; my $r = ( ( $c->[2]||"") eq 'Regexp' ? $v !~ $c->[1] : ( ref $v ne "" or 3 ) ); print $r; print "\n"; }
{ package T149; no strict; my $c=["a",1]; my $v=1; my $r = ( $c->[0] eq 'a' ? $v !~ $c->[1] : 3 ); print $r ? 1 : 0; print "\n"; }
{ package T150; no strict; my $c=["a",1]; my $v=1; my $r = $v ? ( !defined $c->[ 1 ] or 4 ) : 3; print $r; print "\n"; }
{ package T151; no strict; my $q = 1; my @r = (0, $q ? (1,2) : 3, 4); print "@r"; my $s = $q ? (1,2) : 3; print $s; my ($x,$y) = $q ? (5,6) : (7,8); print $x,$y; for my $z ($q ? (1,2) : ()) { print "z$z" } sub f { return $_[0] ? (8,9) : "n" } my @f = f(1); print "@f", scalar(@{[f(0)]}), join("-", $q ? ("a","b") : "c"); print "\n"; }
{ package T152; no strict; my $q = 0; my %h = (a=>1, $q ? (b=>2) : (), $q ? () : (c=>3)); print join ",", map {"$_$h{$_}"} sort keys %h; sub g { scalar @_ } print g($q ? (1,2) : (1,2,3)), g($q ? 1 : 2); print "\n"; }
{ package T153; no strict; if (0 or 1 and 0) { print 1 } else { print 2 } if (1 or 0 and 0) { print 3 } print "\n"; }
{ package T154; no strict; my $x; if (1 or $x = 5 and 0) { print "a" } print defined $x ? 1 : 0; print "\n"; }
{ package T155; no strict; my @a; my $g; if (@a and $g = 5) { print 1 } print 2; print "\n"; }
{ package T156; no strict; my @a; my $g; if (0 or @a and $g = 5) { print 1 } print 2; print "\n"; }
{ package T157; no strict; my @a; my $g; print 1 if 0 or @a and $g = 5; print 2; print "\n"; }
{ package T158; no strict; my @a; my $g; print 1 if @a and $g = 5; print 2; print "\n"; }
{ package T159; no strict; my @a; my $g; print 1 unless @a and $g = 5; print 2; print "\n"; }
{ package T160; no strict; my @a; my $g; print 1 unless 0 or @a and $g = 5; print 2; print "\n"; }
{ package T161; no strict; my @a; my $g; print 1 if 0 or @a and $g; print 2; print "\n"; }
#=> 1
#=> x
#=> 1
#=> 8
#=> 2
#=> 5
#=> 2
#=> 1
#=> 17
#=> 1
#=> 3
#=> 1
#=> xe
#=> John O'Neil
#=> O'Neil XIV
#=> 123
#=> 2
#=> ",',`
#=> 1
#=> 1
#=> / ba\ 27
#=> 1
#=> ab/x
#=> 0
#=> 3d2
#=> 4 54
#=> 9 9
#=> CODE_
#=> 2
#=> 0
#=> 2 4
#=> x
#=> abc
#=> 3
#=> z9
#=> 32 33 34
#=> 4 5 6 7 1
#=> 0 1 2 3
#=> 32 33 34 1
#=> 12
#=> 12
#=> 1
#=> a/
#=> a/
#=> 2
#=> 1
#=> 1
#=> ok
#=> 1
#=> 4
#=> 21
#=> 1 22
#=> f1 2
#=> x 2
#=> 12 34 
#=> 2300
#=> a
#=> 0y
#=> 1
#=> 1
#=> Tx::E2
#=> 3
#=> 11
#=> 1
#=> 1
#=> 1
#=> x
#=> 6
#=> b
#=> 1
#=> 1 2 3
#=> 1 0
#=> xy
#=> 11z
#=> 4 54
#=> 3 43
#=> 1
#=> 1
#=> 1
#=> 1
#=> 6
#=> 6
#=> 6
#=> 1
#=> 2
#=> 1
#=> 4 5
#=> 4 5
#=> 4 5
#=> x1
#=> a
#=> 12
#=> 1
#=> 1
#=> 6
#=> cb
#=> 2
#=> HASH
#=> 2
#=> 1
#=> 1
#=> 2
#=> 1 2 2 4
#=> 12-12
#=> y
#=> s31
#=> 51
#=> 51
#=> x v 31
#=> d3
#=> 2
#=> 56u
#=> s33x
#=> 131
#=> 1 91 210
#=> 12e0
#=> 1
#=> 0517
#=> 03 12 
#=> eq
#=> k v |3
#=> 1
#=> 21
#=> a
#=> a
#=> a
#=> a
#=> 3
#=> 7
#=> 7
#=> 1
#=> k
#=> k
#=> 3
#=> 0
#=> 4
#=> 0 1 2 4256z1z28 91a-b
#=> a1,c331
#=> 23
#=> a0
#=> 2
#=> 2
#=> 2
#=> 2
#=> 12
#=> 12
#=> 2
