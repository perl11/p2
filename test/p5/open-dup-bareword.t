# open(my $fh, ">&", STDOUT): a bareword handle as the dup target
open(my $o, ">&", STDOUT) or die "dup: $!";
print $o "dup ok\n";                   #=> dup ok
close $o;
print "after\n";                       #=> after
# a trailing comma in a call without parentheses, then ||
sub okk { print "okk @_\n"; 0 }
sub diagg { print "diag\n" }
okk 1, "x", ||  diagg "q";             #=> okk 1 x
                                       #=> diag
