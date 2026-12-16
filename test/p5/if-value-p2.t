#!perl
# p2-only
# p2: `if` is an expression, the whole if/elsif/else chain is its value (the elsif/else part was dropped)
my $z = 0;
my $t = if (0) { 1 } elsif (1) { 2 } else { 3 };
print "$t\n";                                    #=> 2
$t = if ($z) { "x" } else { "y" };
print "$t\n";                                    #=> y
$t = unless (1) { "x" } else { "y" };
print "$t\n";                                    #=> y
