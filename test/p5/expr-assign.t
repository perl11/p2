#!perl
# subscripts after a method call, assignments inside expressions, odd quote delimiters (from CPAN modules)
package O; sub new { my $c = shift; bless {stash=>{a=>1,l=>[1,2,[5,6]]}, @_}, $c } sub stash { $_[0]{stash} } sub l { $_[0]{stash}{l} } sub id { $_[0] } sub get { $_[0]{$_[1]} } sub code { +{ f => sub { "f(@_)" } } }
package main;
my $o = O->new(x=>7); my ($x,$y,$z,$c,%h,@a);
print $o->stash->{a}, $o->l->[1], $o->l->[2][1], $o->stash->{l}[2]->[0], $o->id->id->stash->{l}->[0], "\n";
$o->stash->{b} = 5; $o->stash->{q}{w} = 6; $o->stash->{b}++; ++$o->stash->{b}; $o->stash->{b} += 10; $o->stash->{n}{m}[2] ||= 4;
print join(",", $o->stash->{b}, $o->stash->{q}{w}, $o->stash->{n}{m}[2], scalar @{$o->stash->{n}{m}}), "\n";
push @{$o->stash->{p}}, 1, 2; push @{$o->stash->{p2} ||= []}, 3; print "@{$o->stash->{p}} @{$o->stash->{p2}}\n";
print exists $o->stash->{zz} ? 1 : 0, exists $o->stash->{a} ? 1 : 0, delete $o->stash->{a}, exists $o->stash->{a} ? 1 : 0, "\n";
print $o->code->{f}->(1,2), $o->code->{f}(3), "\n"; my $m = "stash"; print $o->$m->{b}, $o->$m()->{b}, "\n"; my $mr = \$m; print $o->$$mr()->{b}, "\n";
print O->new(k=>3)->{k}, O->new(k=>4)->get("k"), "\n"; sub sh { shift->stash->{b} } print sh($o), "\n"; sub sh2 { (shift)->l->[0] } print sh2($o), "\n";
my $v = $o->stash->{b} || 1; my $w = $o->stash->{none} || $o->stash->{b}; print "$v $w\n"; my @l = @{$o->l}; my ($p,$q) = @{$o->stash}{qw(b p)}; print scalar(@l), " $p @$q\n";
$x = 1; $y = 5; $x or $y = 9; print $y; $z = 0; $z or $y = 9; print $y; $x and $y = 3; print $y; $z or $y .= "b"; print "$y\n";
($z or $y = 4); print $y; my $r = ($z or $y = 6); print "$r$y"; if ($z or $y = 8) { print "yes$y" } if ($x and $y = 0) { print "bad" } else { print "no$y\n" }
$c = 1; $c ? $x = 11 : 2; print $x; $c ? $x : $y = 12; print "$x$y"; $c = 0; ($c ? $x : $y) = 13; print "$x$y\n"; $c ? $h{a} = 1 : ($h{b} = 2); print join(",", %h), "\n";
$h{c} = $h{d} = 3; my $g = {}; $g->{a} = $h{e} = $x; $g->{b} = $g->{c} = $x = 2; $g->{k}[1] = $a[2] = 8; print join(",", map { "$_=$h{$_}" } sort keys %h), " $g->{a}$g->{b}$g->{c}$g->{k}[1]$a[2] $x\n";
my %s; my @u = grep { !$s{$x = $_}++ } 1,1,2; print "@u $x\n"; $s{$x = 5} = 1; print join(",", sort keys %s), "\n";
my ($m1, $m2); if (($m1) = ("ab" =~ /(z)/) or ($m2) = ("ab" =~ /(b)/)) { print "m2=$m2\n" } if (($m1, $m2) = (1, 2) and $x = 3) { print "$m1$m2$x\n" }
*A1 = *B1 = *C1 = sub { "abc@_" }; print A1(1), B1(2), C1(3), "\n"; my $n = "D1"; $z or *$n = sub { "d" }; $z or *{"E1"} = sub { "e" }; print D1(), E1(), "\n";
print q$a b$, qw$a b$, (qw"x y")[1], "\n"; (my $t = "aXbX") =~ s=X=-=g; print $t; ($t = "a*b") =~ s*a*c*; print "$t\n";
my ($f) = (10-4)/(5-2); print "$f\n"; my ($k1,$k2) = ("a=b" =~ /(.)=(.)/) ? ($1, $2) : (0,0); print "$k1$k2\n"; 
sub rt { my $a = $_[0] ? return "early" : 5; "late$a" } print rt(1), rt(0), "\n"; s/a/b/ for (my $c1 = "aa"), (my $c2 = "ca"); print "$c1 $c2\n";
use constant ROLES => !!(eval { require strict; 1 }); print ROLES, "\n"; sub ::QQ::sp { "sp@_" } print QQ::sp(1), "\n"; { package fl; use warnings } print "end\n";
open my $fh, "<", $0; $h{fh} = $fh; my $io = {fh=>$fh}; print defined fileno($io->{fh}) ? 1 : 0, defined fileno $h{fh} ? 1:0, "\n"; my %sv; $sv{fileno $io->{fh}} = 1; print scalar(keys %sv); close $io->{fh} or die; print "ok\n";
#=> 12651
#=> 17,6,4,3
#=> 1 2 3
#=> 0110
#=> f(1 2)f(3)
#=> 1717
#=> 17
#=> 34
#=> 17
#=> 1
#=> 17 17
#=> 3 17 1 2
#=> 5933b
#=> 466yes8no0
#=> 111201213
#=> b,2
#=> b=2,c=3,d=3,e=12 122288 2
#=> 1 2 2
#=> 1,2,5
#=> m2=b
#=> 123
#=> abc1abc2abc3
#=> de
#=> a baby
#=> a-b-c*b
#=> 2
#=> ab
#=> earlylate5
#=> ba cb
#=> 1
#=> sp1
#=> end
#=> 11
#=> 1ok
