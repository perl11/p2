#!perl
# A method call, a postfix dereference or a slice after an element chain ($r->{a}->m, $r->[0]->m). Cross-checked with perl.
package Obj; sub new { bless { v => $_[1] }, $_[0] } sub v { $_[0]{v} } sub add { $_[0]{v} + $_[1] }
package main;
my $r = { a => Obj->new(5), l => [Obj->new(7)], n => { o => Obj->new(9) } };
print $r->{a}->v, "\n";                    #=> 5
print $r->{a}->v > 1 ? "gt\n" : "le\n";    #=> gt
print $r->{l}->[0]->v * 2, "\n";           #=> 14
print $r->{l}[0]->add(3), "\n";            #=> 10
print $r->{n}{o}->v + 1, "\n";             #=> 10
my $m = "v"; print $r->{a}->$m, "\n";      #=> 5
my $d = { a => [1, 2, 3], h => { x => 1, y => 2 } };
print $d->{a}->$#*, " ", scalar($d->{a}->@*), "\n";   #=> 2 3
my @s = $d->{a}->@[0, 1]; print "@s\n";                #=> 1 2
my @hs = $d->{h}->@{qw(x y)}; print "@hs\n";           #=> 1 2
my %h = $d->{h}->%*; print join(",", sort keys %h), "\n";   #=> x,y
