#!perl
# %h = %other / %$ref copies the hash without a "Reference found" warning. Cross-checked with perl.
use warnings;
my %h = (a => 1); my %c = %h; $c{a} = 9; print "$h{a}\n"; #=> 1
my $hr = \%h; my %d = %$hr; $d{z} = 1; print scalar(keys %h), "\n"; #=> 1
