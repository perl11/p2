# Version objects and literals
my $v = v1.2.3; say $v, " ", Version.new("1.2.3"), " ", $v.parts, " ", $v.raku, " ", $v.^name, " ", $v.plus, " ", $v.Str; my $p = v1.2+; say $p, " ", $p.plus, " ", $p.raku;
say v1.2 cmp v1.10, " ", v1.2 < v1.10, " ", v1.2 == v1.2.0, " ", v1.2 eqv v1.2.0, " ", v1.2 === v1.2, " ", v1.2 <=> v1.1; say v1.2.3 ~~ v1.2, " ", v1.2 ~~ v1.2+, " ", v1.5 ~~ v1.2+, " ", v1.1 ~~ v1.2+, " ", v1.2.3 ~~ v1.*, " ", v2.2 ~~ v1.*;
say Version.new("1.2.1alpha1.0").parts, Version.new("1.2-1+alpha/1").parts, Version.new("1.2.1_01").parts, Version.new("1.2.1α1").parts; say Version.new("1.2.*").raku, " ", Version.new.raku, " ", Version.new("").parts.elems; say Version.new("1.2.*").whatever, $v.whatever; say (Version.new("1.10"), Version.new("1.9"), v1.2).sort; say Version.new("1.2.1a1") cmp Version.new("1.2.1"), " ", v6.c cmp v2, " ", v6.* cmp v2, " ", v1.2 ne v1.3, " ", ~v1.2; say $v ~~ Version;
#=> v1.2.3 v1.2.3 (1 2 3) v1.2.3 Version False 1.2.3
#=> v1.2+ True v1.2+
#=> Less True True True True More
#=> True True True False True False
#=> (1 2 1 alpha 1 0)(1 2 1 alpha 1)(1 2 1 _ 1)(1 2 1 α 1)
#=> v1.2.* Version.new 0
#=> TrueFalse
#=> (v1.2 v1.9 v1.10)
#=> Less More More True 1.2
#=> True
