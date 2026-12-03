# s/x//e with an empty replacement, tie VAR, Class => ARGS / tie VAR => Class, tied(VAR)->[i] = v,
# s/// and tr on a tied scalar (FETCH then STORE), @h{A..B} = C..D
{
  $_ = "abc\n";
  s!.!!eg;
  print length($_), "\n";               #=> 1
}
package T; our $s = ""; sub TIESCALAR { bless [pop], 'T' } sub FETCH { $s .= "F"; $_[0][0] } sub STORE { $s .= "S($_[1])"; $_[0][0] = $_[1] }
package main;
tie my $k, T => 'abc';
my $n = ($k =~ s/b/X/);
print "$n $T::s\n";                      #=> 1 FS(aXc)
$k =~ tr/a/z/;
print "$T::s\n";                         #=> FS(aXc)FS(zXc)
tie my $j => 'T', 'j';
{ package other; tied($j)->[0] = __PACKAGE__ }
print "$j\n";                            #=> other
my %l; @l{'a'..'c'} = 'A'..'C';
print join(",", map { $l{$_} } sort keys %l), "\n";   #=> A,B,C
# a tied scalar as a list assignment target: STORE
my $b7 = 7;
($j, $b7) = ($b7, $j);
print "$j $b7\n";                        #=> 7 other
# tied(VAR)->method(..)
sub T::name { "T obj" }
print tied($j)->name, "\n";              #=> T obj
