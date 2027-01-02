#!perl
# list results of subs, barewords, constants in BEGIN
# list results, barewords, constants in BEGIN, grep EXPR
sub h1 { 3 }
my $y = 1;
use constant UC => 5;
BEGIN { if (UC) { print UC, h1(), "\n" } }
sub ctx { wantarray ? "L" : "S" }
my (@r, %h); $r[0] = ctx(); $h{x} = ctx(); my $s = {}; $s->{a} = ctx();
print $r[0], $h{x}, $s->{a}, "\n";
sub two { return (1, 2) }
my $a1 = [two()]; my $a2 = { k => [two()] };
print scalar(@$a1), scalar(@{$a2->{k}}), "\n";
sub e { return () }
print e() || "alt", (e() && 1) ? "yes" : "no", scalar(grep { e() } 1, 2), "\n";
sub m1 { return $_[0] =~ /^(\w)(\w)/ }
my ($p, $q) = m1("cd"); print $p, $q, scalar(grep { m1($_) } "ab", "-", "cd"), m1("-") ? 1 : 0, "\n";
sub fam { "f@_" }
print fam(Foo), fam(Foo::Bar, 2), "\n"; my $b = Foo; print $b, "\n";
sub CGI::new { shift; "c@_" } sub FG::H::new { shift; "n@_" }
my $c1 = new CGI; my $c2 = new CGI 'x' => 2; my $c3 = new FG::H a => 1; print $c1, $c2, $c3, "\n";
sub B1::new { 1 }
print join(",", grep +(defined &{$_ . '::new'}), qw(A1 B1)), join(",", grep exists &{"main::$_"}, qw(nosub two)),
  join(",", grep !/^a/ && !/^b/, qw(a b c)), "\n";
print "$y\n";
#=> 53
#=> SSS
#=> 22
#=> altno0
#=> cd20
#=> fFoofFoo::Bar 2
#=> Foo
#=> ccx 2na 1
#=> B1twoc
#=> 1
