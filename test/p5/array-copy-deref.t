#!perl
# @copy = @$ref / @{EXPR} copies the array (a deref is the array itself). Cross-checked with perl.
my $ref = [1, 2, 3]; my @copy = @$ref; push @copy, 4; $copy[0] = 9; print scalar(@$ref), " @$ref | @copy\n"; #=> 3 1 2 3 | 9 2 3 4
my $h = { l => [1, 2] }; my @c = @{$h->{l}}; push @c, 3; print scalar(@{$h->{l}}), "\n"; #=> 2
