#!perl
# NUM op OBJ calls the right operand's overloaded operator swapped: (obj, num, 1). Cross-checked with perl.
package N; use overload '+' => sub { "add($_[1],".($_[2]?1:0).")" }, '-' => sub { "sub($_[1],".($_[2]?1:0).")" }, '*' => sub { "mul($_[1],".($_[2]?1:0).")" },
 '/' => sub { "div($_[1],".($_[2]?1:0).")" }, '%' => sub { "mod($_[1],".($_[2]?1:0).")" }, '**' => sub { "pow($_[1],".($_[2]?1:0).")" };
package main; my $o = bless {}, 'N';
print join(" ", 2 + $o, 2 - $o, 2 * $o, 2 / $o, 2 % $o, 2 ** $o), "\n";   #=> add(2,1) sub(2,1) mul(2,1) div(2,1) mod(2,1) pow(2,1)
print join(" ", 2.5 + $o, "3" - $o, $o + 4), "\n";   #=> add(2.5,1) sub(3,1) add(4,0)
my $x = 7; print $x * $o, "\n";   #=> mul(7,1)
