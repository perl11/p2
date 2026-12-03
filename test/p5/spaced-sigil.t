# perl allows blanks between the $ sigil and the name: $ i
my $i = 1;
$ i++;
print "$i\n";                          #=> 2
my $s = 0;
for (my $j = 0; $j < 3; $ j++) { $s += $ j }
print "$s\n";                          #=> 3
my @c = (5, 6);
print $c [1], "\n";                    #=> 6
