# f LIST, if COND: a trailing comma before a statement modifier (op/array.t: skip "..", 1, if is_miniperl;)
sub sk { print "sk @_\n" } sub mini { 1 } sub maxi { 0 }
sk "a", 1, if mini;
sk "b", 2, unless maxi;
my %h = (if => 1, for => 2); print join(",", sort keys %h), "\n";
