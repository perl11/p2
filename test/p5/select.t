#!perl
# select: the previous handle (the name main::STDOUT, a lexical handle itself), a bareword is a
# handle, print STDOUT is not redirected by select
my $tmp = "p2-select-$$.tmp";                       # the working directory: no /tmp on windows
print select, "\n";                                  #=> main::STDOUT
open my $fh, ">", $tmp or die;
my $p = select($fh);
print STDOUT "$p\n";                                 #=> main::STDOUT
print "to the file\n";
my $q = select;
print STDOUT ref($q), " ", ($q == $fh ? "same" : "diff"), "\n";   #=> GLOB same
my $r = select(STDOUT);
print(($r == $fh ? "same" : "diff"), "\n");          #=> same
print select, "\n";                                  #=> main::STDOUT
print ref(\select), "\n";                            #=> SCALAR
close $fh;                                           # perl buffers: flush before the append
open FH, ">>", $tmp or die;
select FH;
print "to FH\n";
select STDOUT;
close FH;
open my $in, "<", $tmp or die;
print <$in>;                                         #=> to the file
                                                     #=> to FH
close $in; unlink $tmp;
