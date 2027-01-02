#!perl
# functions imported into a package
# calls in a package of functions that are imported, or defined when the program runs
package Z2;
use List::Util qw(sum first max any);
print sum(1,2), sum(@{[1,2,3]}), first { $_ > 1 } 1,2,3;
print "\n";
my @l = (4,9);
print max(@l), max @l;
my $x = any { $_ > 1 } 1,2,3;
print $x, "\n";

package Z5;
use Scalar::Util qw(blessed reftype);
my $o = bless [], "Q";
print blessed($o), reftype $o, blessed $o ? 1 : 0;
print "y" if blessed $o && $o->isa("Q");
print +(blessed $o) ? 1 : 0;
sub g { my ($x) = @_; return blessed($x) ? "b" : "n" }
print g($o), g([]), "\n";

package Z4;
use Fcntl;
my $F = O_CREAT | O_EXCL;
print $F == (Fcntl::O_CREAT() | Fcntl::O_EXCL()) ? "ok" : "not ok", "\n";
use POSIX qw(floor);
print floor(2.5), floor 3.5;
print "\n";

package Z3;
use Carp;
eval { croak "x" };
print $@ =~ /^x at/ ? "croak\n" : "no: $@\n";
use File::Basename;
print basename("/a/b.c"), dirname("/a/b.c"), "\n";

package Z6;
eval { nosuch(1, 2) };
print $@ =~ /^Undefined subroutine &Z6::nosuch called at/ ? "dies\n" : "no: $@\n";

package Z7;
BEGIN { no strict 'refs'; *{"Z7::has"} = sub { "has(" . scalar(@_) . ":$_[0])" }; }
print has(x => 1, y => [1]), " ";
print has x => 5;
print "\n";

package Z8;
sub AUTOLOAD { our $AUTOLOAD; return "auto($AUTOLOAD,@_)" }
print zork(1, 2), "\n";

package Q;
our(@ISA, @EXPORT, $V);
@EXPORT = qw(a b);
$V = 3;
print "@Q::EXPORT $Q::V\n";
my $z = 7;
our ($A, $B, %H) = ($z, 8, k => 9);
$z = 1;
print "$Q::A $Q::B $Q::H{k} $z\n";
#=> 362
#=> 991
#=> QARRAY1y1bn
#=> ok
#=> 23
#=> croak
#=> b.c/a
#=> dies
#=> has(4:x) has(2:x)
#=> auto(Z8::zork,1 2)
#=> a b 3
#=> 7 8 9 1
