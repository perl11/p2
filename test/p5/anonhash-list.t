#!perl
# { LIST } with one list item (an array, map, a call) takes its pairs; bare `defined` is defined($_).
# Cross-checked with perl.
my $hr = { map { $_ => $_ ** 2 } 1..3 }; print join(",", map {"$_=$hr->{$_}"} sort keys %$hr), "\n"; #=> 1=1,2=4,3=9
my @l = (a => 1); my $h2 = { @l }; print join(",", %$h2), "\n"; #=> a,1
my %o = (x => 2); my $c = { %o }; $c->{x} = 3; print "$o{x}$c->{x}\n"; #=> 23
my @f = grep { defined } (1, undef, 2); print scalar(@f), "\n"; #=> 2
$_ = undef; print defined ? "d" : "u", "\n"; #=> u
