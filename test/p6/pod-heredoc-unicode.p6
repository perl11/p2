# pod blocks, heredocs with an indented delimiter, unicode operators, Q strings. The expected output:
#=> 16
#=> 2
#=> a\b
#=> [1 2 3 4 5]
#=> [1 2 3 4 5 6 7 8]
#=> True
#=> True
#=> False
#=> 6
#=> 3
#=> 3
#=> after pod
#=> after for
#=> after head
#=> indented
#=>   more
#=> body line
#=> second
#=> 4
#=> line 43
say Q[this is\n raw $x].chars;
say Q{\\}.chars;
say Q/a\b/;
my @a = (1…5); say @a;
my @b = 1, 2 … 8; say @b;
say 0 ≠ 1;
say 1 ≤ 2; say 2 ≥ 3;
say 2 × 3; say 6 ÷ 2; say 5 − 2;

=begin pod

Some pod's text with "quotes
=head1 inside

=end pod

say "after pod";
=for comment
this is ignored
and this

say "after for";
=head2 Title of
  the thing

say "after head";
    =begin code
    not code
    =end code
my $t = q:to/END/;
    indented
      more
    END
print $t;
sub is-like($a, $b) { print $a; say $b }
is-like(q:to/X/, "second");
  body line
  X
say q:to"Z".chars;
abc
Z
say "line ", $?LINE - 20;
=finish
this is not code at all {{{
