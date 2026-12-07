# qw( ) with nested brackets and escapes, @$r = LIST in place, (a, => b), $x = $ENV{k} = v,
# =~ s///r . STR, $r = *{"name"} = VALUE, local $Pkg::{name} = sub
print join("|", qw( a (b c) )), "\n";                #=> a|(b|c)
print join("|", qw{ a {b} c }, qw[ [d] ]), "\n";     #=> a|{b}|c|[d]
print join("|", qw( a\) b \\c d\e ), qw/x\/y/), "\n"; #=> a)|b|\c|d\e|x/y
my $r = [1]; my $s = $r;
@$r = (3, 4);
print "@$s ", scalar(@$r), "\n";                     #=> 3 4 2
@{$r} = (0, @$r);
print "@$s\n";                                       #=> 0 3 4
@$r = ();
print scalar(@$s), "\n";                             #=> 0
@$r = 7;
print "@$s\n";                                       #=> 7
my %h; @{$h{k}} = (5, 6);
print "@{$h{k}}\n";                                  #=> 5 6
sub ext { my ($ob, $sz) = @_; return @$ob = $sz; }
ext($r, 9);
print "@$s\n";                                       #=> 9
my @d = ("a", => "b");
print scalar(@d), "@d\n";                            #=> 2a b
my $f = $ENV{P2_ROAST_FORMS} = 3;
print "$f $ENV{P2_ROAST_FORMS}\n";                   #=> 3 3
my $m = "a::b";
print $m =~ s|::|/|gr . ".pm", "\n";                 #=> a/b.pm
sub oonk { 7 }
my $g = *{"awk"} = \&{"oonk"};                       # $g: a CODE ref in perl 5.42, the glob in older perls
print awk(), "\n";                                   #=> 7
package Other; sub f1 { "f1" } package main;
{ local $Other::{"f1"} = sub { "h1" }; print Other::f1(), "\n"; }   #=> h1
print Other::f1(), "\n";                             #=> f1
