# a type name in front of a block (if $x ~~ Int { .. }), return in given and for. The expected output:
#=> A
#=> B
#=> C
#=> E
#=> S
#=> after
#=> int
sub ga($x) { given $x { when 1 { return "A" } }; "after" }
say ga(1);
sub gb($x) { for $x { if $_ == 1 { return "B" } }; "after" }
say gb(1);
sub gc($x) { given $x { return "C" }; "after" }
say gc(1);
sub gd($x) { given $x { when Int { return "E" }; when Str { return "S" } }; "after" }
say gd(1); say gd("a"); say gd(2.5);
sub gh($x) { if $x ~~ Int { return "int" }; "after" }
say gh(1);
