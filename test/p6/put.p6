# put / print: the Str of each argument (a list joined by spaces, a Pair "k\tv", a hash one pair per line,
# keys sorted here). Checked against raku.
put (1, 2);                         #=> 1 2
put 5;                              #=> 5
my @a = 1, 2;
put @a;                             #=> 1 2
put 1, 2;                           #=> 12
print (1, 2); print "\n";           #=> 1 2
put (a => 1);                       #=> a	1
my %h = b => 2, a => 1;
put %h;                             #=> a	1
                                    #=> b	2
say ~(1, 2);                        #=> 1 2
