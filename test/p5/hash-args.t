#!perl
# hash references and hashes in lists
# hash references in lists, a hash as the arguments of a method, constructs of CPAN modules
my %h = (a => 1);
sub f { scalar @_ }
my $o = bless {}, 'Q'; sub Q::m { scalar @_ }
print f(\%h, 1), f(1, \%h), f(\%h), f(%h), f(%h, 1), " ", $o->m(\%h, 1), $o->m(%h), "\n";
my @r = (\%h, 1); my $l = [\%h, \%h]; print scalar(@r), scalar(@$l), ref($r[0]), "\n";
my @v = (\%Foo::bar, 1); print scalar(@v), ref($v[0]), "\n";
print "", (1 && require Carp) ? "req" : "no", "\n";
use mro; my $mf = \&mro::get_linear_isa; print ref $mf->("HE"), "\n";
my $s = sprintf('%d: %s', 3, qq#param outside# ); print "$s\n";
for my $m (qw(a b), (map { ("I".$_, "D".$_) } qw(x y)), qw( c )) { print $m } print "\n";
our $CRLF; sub lc1 { local($CRLF) = "x" if $_[0]; $CRLF || "u" } print lc1(1), lc1(0), "\n";
sub Z::members { ($_[0], 5) } sub Z::lm { "lm" } my $z = bless {}, 'Z'; print(($z->members)[0]->lm(), "\n");
my $fh = \*STDOUT; print($fh 'c', "d\n"); print(STDOUT "e\n");
my @l = (1); sub al { my $c = shift; (@l = (@l, 2)) and return 1 if $c; 0 } print al(1), al(0), "@l\n";
sub ar { my $r = shift; @$r = (@$r, 2) and return 1 if @_; 0 } print ar([1], 1), ar([1]), "\n";
#=> 22123 33
#=> 22HASH
#=> 2HASH
#=> req
#=> ARRAY
#=> 3: param outside
#=> abIxDxIyDyc
#=> xu
#=> lm
#=> cd
#=> e
#=> 101 2
#=> 10
