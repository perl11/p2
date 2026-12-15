# The undefined value (Nil/Any): Str is "", say prints "(Any)" (an unset variable or element).
# Checked against raku (which also warns about the Nil in string context).
my $x;
say $x;                 #=> (Any)
say "a{$x}b";           #=> ab
my @a;
say @a[5];              #=> (Any)
my %h;
say %h<x>;              #=> (Any)
say Any;                #=> (Any)
print $x; say "|";      #=> |
