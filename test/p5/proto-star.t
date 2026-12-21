# the * prototype slot: a bareword argument is its name
sub star (*&) { &{$_[1]} }
star FOO, sub { print "[$_[0]]\n" };
star(FOO, sub { print "[$_[0]]\n" });
star "BAR", sub { print "[$_[0]]\n" };
