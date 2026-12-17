# function AUTOLOAD: a call of a name no sub has runs the package's AUTOLOAD with $AUTOLOAD set;
# also arrays spread over @_, more than 12 arguments, \&name, a sub installed by AUTOLOAD, method AUTOLOAD in main.
print early(1), "\n";
sub AUTOLOAD {
  our $AUTOLOAD; my $n = $AUTOLOAD; $n =~ s/.*:://;
  return if $n eq 'DESTROY';
  if ($n eq 'install') { no strict 'refs'; *{$AUTOLOAD} = sub { "installed(@_)" }; return "first(@_)" }
  "auto[$AUTOLOAD](" . join(",", map { defined $_ ? $_ : "u" } @_) . ")";
}
print with_args(1, "b", undef, 4), "\n";
my @l = (5, 6); print spread(@l, 7), "\n";
print scalar(split /,/, many(1..15)), "\n";
print defined(&many) ? "def" : "undef", "\n";
print install(1), " ", install(2), "\n";
print defined(&install) ? "def" : "undef", "\n";
print real(3), "\n";
sub real { "real(@_)" }
my $r = \&viaref; print $r->(3), "\n";
print main->meth(1), "\n";
package Foo;
sub AUTOLOAD { our $AUTOLOAD; "Foo auto $AUTOLOAD(@_)" }
sub known { "known" }
print hello(9), "\n";
print known(), "\n";
package main;
print Foo::known(), " ", Foo->meth2(2), "\n";
