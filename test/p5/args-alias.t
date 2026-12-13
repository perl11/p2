#!perl
# @_ aliasing: a sub that assigns $_[N] writes the caller's variable, also through a sub that passes $_[N] on;
# @_ is each sub's own (a nested call does not replace the caller's @_). Cross-checked with perl.
sub set9 { my $old = $_[0]; $_[0] = 9; $old }
my $v = 3;
my $r = set9($v);
print "$v $r\n"; #=> 9 3
sub wrap { return set9($_[0]) }
my $u = 1;
wrap($u);
print "$u\n"; #=> 9
sub app { $_[1] .= "!"; 5 }
my ($a1, $b1) = ("x", "y");
print app($a1, $b1), " $a1 $b1\n"; #=> 5 x y!
sub inner { $_[0] }
sub outer { inner(5); return $_[0] }
print outer(7), "\n"; #=> 7
sub ok1 { scalar(@_) }
sub f {}
print ok1(prototype \&f, undef), "\n"; #=> 2
sub mapargs { my @r = map { $_[0] + $_ } 1..2; "@r" }
print mapargs(10), "\n"; #=> 11 12
sub grepargs { my @r = grep { $_ > $_[0] } 1..5; "@r" }
print grepargs(3), "\n"; #=> 4 5
sub swap2 { @_[0, 1] = @_[1, 0] }
my ($sp, $sq) = (1, 2); swap2($sp, $sq); print "$sp $sq\n"; #=> 2 1
sub dbl { $_ *= 2 for @_ }
my @dv = (1, 2); dbl(@dv); print "@dv\n"; #=> 2 4
sub bang { foreach my $x (@_) { $x .= "!" } }
my $bs = "a"; my @bt = ("b", "c"); bang($bs, @bt); print "$bs @bt\n"; #=> a! b! c!
sub rh { my %h = (a => 1, b => 2); return %h }
my %rg = rh(); print join(",", map {"$_$rg{$_}"} sort keys %rg), "\n"; #=> a1,b2
