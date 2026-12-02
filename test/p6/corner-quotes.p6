# ｢...｣ is a literal string: no escapes, no interpolation, nested pairs kept
say ｢a $x \n b｣;                         #=> a $x \n b
say ｢x ｢y｣ z｣.chars;                     #=> 7
my $s = ｢multi
line｣; say $s.lines.elems;               #=> 2
EVAL ｢say 42｣;                            #=> 42
