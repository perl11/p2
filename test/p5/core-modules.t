#!perl
# p2's pure-perl stand-ins for perl's XS core modules: List::Util, Scalar::Util, POSIX (subset), Data::Dumper.
# Imported subs take spread arguments (f(1..4), f(@a)) and block syntax (first { .. } LIST). Cross-checked with perl.
use List::Util qw(sum max min first reduce uniq any all maxstr pairs shuffle);
use Scalar::Util qw(blessed reftype looks_like_number);
use POSIX qw(floor ceil fmod);
use Data::Dumper;
print sum(1..4), " ", max(3,9,2), " ", min(3,1), " ", first { $_ > 2 } (1..5); print "\n"; #=> 10 9 1 3
my $p = reduce { $a * $b } 1..5; print "$p ", join(",", uniq(1,1,2,"a","a")), "\n"; #=> 120 1,2,a
print((any { $_ == 2 } 1,2,3) ? "any" : "none", " ", (all { $_ } 1,0) ? "all" : "notall", " ", maxstr("a","c","b"), "\n"); #=> any notall c
my $o = bless {}, "X"; print blessed($o), " ", reftype($o), " ", (looks_like_number("1e3") ? 1 : 0), (looks_like_number("x") ? 1 : 0), "\n"; #=> X HASH 10
print floor(2.7), ceil(2.1), floor(-2.5), ceil(-2.5), " ", fmod(7,3), "\n"; #=> 23-3-2 1
my @pr = pairs(a => 1, b => 2); print scalar(@pr), " $pr[1][0]$pr[1][1] ", $pr[0]->key, "\n"; #=> 2 b2 a
my @s = shuffle(1..10); print scalar(@s), " ", sum(@s), "\n"; #=> 10 55
$Data::Dumper::Sortkeys = 1;
$Data::Dumper::Indent = 1;
print Dumper({ a => 1, b => [1, 'x'] });
#=> $VAR1 = {
#=>   'a' => 1,
#=>   'b' => [
#=>     1,
#=>     'x'
#=>   ]
#=> };
use POSIX qw(locale_h);
print defined(setlocale(LC_ALL)) ? "locale" : "-", " ", LC_ALL == LC_ALL() ? "c" : "-", "\n"; #=> locale c
sub zz { "Z" } *{"main::yy"} = \&zz; print yy(1), yy(), "\n"; #=> ZZ
$Data::Dumper::Indent = 0; my @dl = (1, [2]); print Dumper(@dl), "\n"; #=> $VAR1 = 1;$VAR2 = [2];
