#!perl
# %$r in every context
# %$r and %{EXPR}: a list of pairs, a count in conditions, a place to store
{ my $r = {a=>1,b=>2}; sub cnt { scalar @_ } print cnt(%$r), cnt(%$r, 1), cnt(1, %{$r}), cnt(%{$r->{x} || {}}); sub g9 { return %$r } print scalar(@{[g9()]}); print scalar(@{[%$r]}), scalar(@{[%$r, 1]}); print "\n"; }
{ my $r = {}; print %$r ? 1 : 0; if (%$r) { print 1 } else { print 0 } print !%$r ? 1 : 0; $r->{a} = 1; print %$r ? 1 : 0; print scalar(%$r); while (%$r) { delete $r->{a}; print "w" } print "x" unless %$r; print((%$r && 1) ? 1 : 0); print "\n"; }
{ my $r = {a=>1}; my %c = %$r; $c{b} = 2; print scalar keys %$r, scalar keys %c; my @l = %$r; print "@l"; %$r = (x=>1, y=>2); print scalar keys %$r; my $s = { %$r }; $s->{q} = 1; print scalar keys %$r; my ($k, $v) = %{{z=>5}}; print $k, $v; print "\n"; }
{ my $r = {a=>1}; for my $x (%$r) { print $x } print join ",", map { $_ } %$r; my $c = \%$r; $c->{n} = 1; print $r->{n}; my @r = (\%$r, 1); print scalar @r; push @r, %$r; print scalar @r; print "k" if exists $$r{a}; delete @$r{qw(a n)}; print scalar keys %$r; while (my ($k, $v) = each %$r) { print 1 } my %x = (%$r, %{{b=>1}}); print keys %x; print "$_" for values %{{a=>7}}; print "\n"; }
{ my $r = {a=>1,b=>2}; print "<", scalar(@{[%{$r}]}), ">"; print "\n"; }
{ my $h = {r=>{a=>1,b=>2}}; print "<", scalar(@{[%{$h->{r}}]}), ">"; my @l = %{$h->{r}}; print scalar @l; @l = (%{$h->{r}}); print scalar @l; print "\n"; }
{ my $r = {a=>1,b=>2}; sub g { return %$r } my @l = g(); print "<", scalar(@l), ">"; print "<", scalar(@{[g()]}), ">"; my %x = g(); print scalar keys %x; print "\n"; }
{ my $r = {a=>1,b=>2}; print "<", scalar(map { $_ } %$r), ">"; my @m = map { $_ } %$r; print scalar @m; my @g = grep { /a/ } %$r; print "@g"; my @s = sort %$r; print "@s"; print "\n"; }
{ my $r = {a=>1}; for my $x (%$r) { print "<$x>" } for (%{$r}) { print "<$_>" } print "$_;" for %$r; my %h = (q=>1); for (%h) { print "<$_>" } print "\n"; }
{ my $r = {}; print((%$r && 1) ? 1 : 0); print 1 if %$r || 0; print 2 if !(%$r); print 3 if %$r and 1; print 4 unless %$r or 0; my %h; print((%h && 1) ? 1 : 0); print "\n"; }
{ my $h = {r=>{a=>1}}; undef %{$h->{r}}; print scalar keys %{$h->{r}}; my $r = {a=>1}; undef %$r; print scalar keys %$r; %$r = (); print scalar keys %$r; print "\n"; }
{ my $y; %$y = (q=>1); print $y->{q}; my $z = {}; %{$z->{n}} = (r=>2); print $z->{n}{r}; sub s1 { my $s = {}; %$s = (@_, x=>1); $s } print s1(a=>5)->{a}; print "\n"; }
{ my $h={r=>{a=>1,b=>2},e=>{}}; sub cnt { scalar @_ } print cnt(%{$h->{r}}), cnt(%{$h->{r}}, 1), scalar(@{[%{$h->{r}}]}), scalar(%{$h->{r}}) ? 1 : 0, %{$h->{e}} ? 1 : 0, !%{$h->{e}} ? 1 : 0, scalar(map { $_ } %{$h->{r}}); print "\n"; }
{ my $h={r=>{a=>1,b=>2}}; print join(",", sort keys %{$h->{r}}), join(",", sort { $a <=> $b } values %{$h->{r}}); while (my ($k,$v) = each %{$h->{r}}) { print "x" } %{$h->{r}} = (c=>3); print keys %{$h->{r}}; my %n = %{$h->{r}}; $n{z}=1; print scalar keys %{$h->{r}}; undef %{$h->{r}}; print scalar keys %{$h->{r}}; print "\n"; }
{ my $h = {a=>1}; my ($x, %r) = (1, %$h); print $r{a}; my %m = (a=>0, %$h); print $m{a}; sub o { my ($s, %o) = @_; $o{a} } print o(1, %$h); print "yes" if %$h && 1; print "no" unless %$h; my $n = %$h ? "t" : "f"; print $n; delete $h->{$_} for keys %$h; print %$h ? 1 : 0; print "\n"; }
{ my $h = {b=>1,a=>2}; for (sort keys %$h) { print } my ($first) = sort keys %$h; print $first; my $c = keys %$h; print $c; print "ok" if keys %$h == 2; print exists $$h{a} ? 1 : 0; my @s = @{$h}{qw(a b)}; print "@s"; my @t = @$h{qw(a b)}; print "@t"; my %q = reverse %$h; print $q{1}; print "\n"; }
{ my $h = {a=>1}; bless $h, 'K'; sub K::new { my ($c, %a) = @_; bless {%a}, $c } my $n = K->new(%$h, b=>2); print ref $n, scalar keys %$n; my $m = K->new(%$n); print scalar keys %$m; sub K::k { my $s = shift; return keys %$s } print scalar(@{[$m->k]}); sub K::c { my $s = shift; my %x = %$s; return \%x } print ref $m->c; { local %$h = (z=>1) if 0; } print "$_" for sort keys %$m; print "\n"; }
{ my @a = ({a=>1},{b=>2}); my %u = map { %$_ } @a; print scalar keys %u; my %v; %v = (%v, %$_) for @a; print scalar keys %v; push @a, {%{$a[0]}, c=>3}; print scalar keys %{$a[2]}; my @f = map { { %$_ } } @a; print scalar @f; print join ",", map { join "", %$_ } @a[0,1]; print "\n"; }
#=> 4550445
#=> 00111wx0
#=> 12a 122z5
#=> a1a,1126k0b7
#=> <4>
#=> <4>44
#=> <4><4>2
#=> <4>4a1 2 a b
#=> <a><1><a><1>a;1;<q><1>
#=> 0240
#=> 000
#=> 125
#=> 4541014
#=> a,b1,2xxc10
#=> 111yest0
#=> aba2ok12 12 1b
#=> K222HASHab
#=> 2223a1,b2
