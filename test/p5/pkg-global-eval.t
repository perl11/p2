#!perl
# $Pkg::x is the package variable everywhere: an eval STRING, a sub and the main program share it;
# $main::x in an eval STRING is the main program's $x. Cross-checked with perl.
eval q{$Foo::q = 3}; print "$Foo::q\n";              #=> 3
$Foo::r = 1; eval q{$Foo::r = 4}; print "$Foo::r\n";  #=> 4
package Foo; our $c = 0; sub inc { $c++ } package main;
Foo::inc() for 1 .. 3; print "$Foo::c\n";             #=> 3
$Foo::n = 1; sub bump { $Foo::n++ } bump(); bump(); print "$Foo::n\n";   #=> 3
my $o = $Foo::m++; print "$o $Foo::m\n";              #=> 0 1
$Foo::s = "az"; $Foo::s++; print "$Foo::s\n";         #=> ba
$w = 1; eval q{$main::w = 5}; print "$w\n";           #=> 5
eval q{$::u = 6}; print "$u\n";                       #=> 6
