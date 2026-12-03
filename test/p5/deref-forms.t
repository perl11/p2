# shift->[i], &{$name} as a list item, package Name::; Name::::sub, (LIST)[0]{k}, (LIST)[0](ARGS), *$name
sub f { print shift->[0], " ", 1 + shift->{a}, "\n" }
f([5], {a => 2});                                    #=> 5 3
sub g { pop->[1] }
print g(0, [3, 4]), "\n";                            #=> 4
sub one { "One" }
my $n = "one";
print &{$n}, "|", join(",", &{$n}, 2), "\n";         #=> One|One,2
{ package Bear::; sub baz { 1 } package main; print Bear::::baz(), "\n"; }   #=> 1
print( ({foo => "bar"})[0]{foo}, "\n");              #=> bar
print( (sub { "x@_" })[0](1), (sub { "y@_" })[0]->(2), "\n");   #=> x1y2
my $gn = "foo";
my $gl = *$gn;
print "$gl\n";                                       #=> *main::foo
my $x = 3; my $y = 2;
print $x *$y, "\n";                                  #=> 6
