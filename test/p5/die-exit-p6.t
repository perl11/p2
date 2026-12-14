#!perl
# p2-only
# An uncaught p6 exception exits 1, like raku (p5's die: $!, $? >> 8, 255).
system(qq{$^X -6 -e 'die "x"'}); print $? >> 8, "\n"; #=> 1
system(qq{$^X -e 'die "x"'}); print $? >> 8, "\n";    #=> 255
