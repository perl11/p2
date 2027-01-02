#!perl
# the order of use, BEGIN and subs
# what the order of use, BEGIN and subs must keep
package MB1; use strict; our $rm; $rm = 'even';
sub TIESCALAR { my ($c) = @_; bless \$rm, $c; }
sub FETCH { 'x' }
sub STORE { $rm = (ref $_[0])->rm($_[1]); }
our $tied;
BEGIN { tie $tied, 'MB1'; }
package main;
print "$MB1::tied\n";
{ use List::Util 'max'; my $y = max(1, 2); print "$y\n"; }
sub is1 { print "[", join("|", map { defined $_ ? $_ ? 1 : 0 : 'u' } @_), "]\n" }
is1 UNIVERSAL::isa([], "HASH"), 1;
my %S = (x => 1); my @C; push @C => "k" => %S, "u" => 3; print scalar(@C), "\n";
#=> x
#=> 2
#=> [0|1]
#=> 5
