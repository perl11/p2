#!perl
# a chain of 3 or more list assignments: right to left, each list gets the one to its right
my (%orig) = my (%inc) = my (%dec) = my (%postinc) = my (%postdec)
  = (1 => 1, ab => "ab");
print join(",", map { "$_=$orig{$_}" } sort keys %orig), " ", scalar(keys %postdec), "\n";
                                       #=> 1=1,ab=ab 2
my ($a) = my ($b) = my ($c) = my ($d) = (7, 8);
print "$a$b$c$d\n";                    #=> 7777
($e, $f) = ($g, $h) = ($i, $j) = (3, 4);
print "$e$f$g$h$i$j\n";                #=> 343434
