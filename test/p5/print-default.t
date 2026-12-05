#!perl
# print / say with only a handle print $_ (a bareword naming a sub or a constant is a call)
$_ = "a\n";
print STDOUT;                                        #=> a
open(FH, ">&STDOUT") or die;
print FH;                                            #=> a
close FH;
use constant FOO => "const\n";
print FOO;                                           #=> const
sub BAR { "sub\n" }
print BAR;                                           #=> sub
print STDOUT "end\n";                                #=> end
