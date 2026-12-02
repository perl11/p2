# :{ } hashes, :42a pairs, anonymous `my $ = EXPR`
my $h = :{a => 1, b => 2};
say $h<b>;                                #=> 2
my $p = :42a;
say $p.key ~ " " ~ $p.value;              #=> a 42
my $g = :{:42a, :0b};
say $g<a> + $g<b>;                        #=> 42
say (my $ = "foo");                       #=> foo
