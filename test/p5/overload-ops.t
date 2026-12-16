#!perl
# use overload: < <= > >= (also <=> as their fallback and NUM < OBJ swapped), neg, abs and '.'
# ("$o" interpolation uses it too). Cross-checked with perl 5.44.
package S;
use overload '""' => sub { "S(" . $_[0]{v} . ")" },
  '<' => sub { my ($a, $b, $s) = @_; my $bv = ref $b ? $b->{v} : $b; $s ? $bv < $a->{v} : $a->{v} < $bv },
  'neg' => sub { S->new(-$_[0]{v}) }, 'abs' => sub { S->new(abs $_[0]{v}) },
  '.' => sub { my ($a, $b, $s) = @_; $s ? "[$b]" . $a->{v} : $a->{v} . "[$b]" };
sub new { bless { v => $_[1] }, $_[0] }
package C;
use overload '<=>' => sub { my ($a, $b, $s) = @_; my $r = $a->{v} <=> (ref $b ? $b->{v} : $b); $s ? -$r : $r };
sub new { bless { v => $_[1] }, $_[0] }
package main;
my $o = S->new(3);
print "str: $o\n";                                          #=> [str: ]3
print $o < 5 ? "lt" : "ge", " ", 1 < $o ? "lt" : "ge", " ", 9 < $o ? "lt" : "ge", "\n";   #=> lt lt ge
print -$o, " ", abs(S->new(-4)), "\n";                      #=> S(-3) S(4)
print $o . "x", " ", "y" . $o, "\n";                        #=> 3[x] [y]3
my $c = C->new(2);
print join(" ", $c < 3 ? 1 : 0, $c > 3 ? 1 : 0, $c <= 2 ? 1 : 0, $c >= 2 ? 1 : 0, 5 > $c ? 1 : 0), "\n";   #=> 1 0 1 1 1
my @s = sort { $a <=> $b } (C->new(3), C->new(1), C->new(2)); print join(",", map { $_->{v} } @s), "\n";   #=> 1,2,3
