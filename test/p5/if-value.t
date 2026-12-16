#!perl
# An if/elsif/else chain is a value (do BLOCK in perl); constant conditions included: the elsif/else
# re-test the condition of the if, which a folded constant left unset.
my $z = 0; my $o = 1;
print do { if ($z) { "x" } else { "y" } }, "\n";                #=> y
print do { if (0) { 1 } elsif (0) { 2 } else { 3 } }, "\n";     #=> 3
print do { if (0) { 1 } elsif (1) { 2 } else { 3 } }, "\n";     #=> 2
print do { if (0) { 1 } elsif ($o) { 2 } else { 3 } }, "\n";    #=> 2
if (0) { print 1 } elsif (1) { print 2 } else { print 3 }
if (1) { print 4 } else { print 5 }
print "\n";                                                     #=> 24
if ($o) { if (1) { print "a" } } else { print "b" }
print "\n";                                                     #=> a
