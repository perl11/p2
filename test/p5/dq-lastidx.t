# "$#..." in double-quoted strings and qq//: every form of the last index
my @a = (1, 2, 3); my $r = \@a; my $h = { l => [1, 2] };
print "$#a $#$r $#{$r} $#{ $r } $#{\@a}\n";
print "lit $#{[1, 2, 3]} $#{ [1] } $#{$h->{l}}\n";
print qq{q $#a $#{$r} $#$r\n}, qq/s $#a\n/, qq(p $#{[1, 2]}\n);
print "plain # and \$# stay\n";
