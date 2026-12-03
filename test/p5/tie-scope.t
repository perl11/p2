# `tie my VAR` ends with its block; a later `my VAR` is a new, untied variable
my $y = 5;
{ package cf; sub TIESCALAR { bless {} } sub FETCH { 18 } package main; tie my $y, "cf"; print "$y\n"; }   #=> 18
$y = 0;
print "$y\n";                                            #=> 0
our $g; tie $g, "cf";
{ print "$g\n"; }                                        #=> 18
print "$g\n";                                            #=> 18
{ package bar; sub TIEHASH { bless {}, $_[0] } sub FETCH { "F" } package main; tie my %h, "bar"; print $h{x}, "\n"; }   #=> F
{ my %h = (a => 1); print $h{a}, "\n"; }                 #=> 1
