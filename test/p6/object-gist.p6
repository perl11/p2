# say, .gist, .raku, .Str of objects
class A { has $.x = 3; has $!p = 1; has @.l = 1,2 }; say A.new; say A.new.raku; class E1 {}; say E1.new; say E1.new.Str ~~ /E1/ ?? 1 !! 0; class F { has $.a; method Str { "F$!a" } }; my $f = F.new(a => 2); print $f, "\n"; say "$f"; say $f; put $f; say ~$f; say [$f]; say $f ~ "x"; say "x" ~~ F; class G { method gist { "gg" } }; say [G.new, 1]; say G.new.raku;
#=> A.new(x => 3, l => [1, 2])
#=> A.new(x => 3, l => [1, 2])
#=> E1.new
#=> 1
#=> F2
#=> F2
#=> F.new(a => 2)
#=> F2
#=> F2
#=> [F.new(a => 2)]
#=> F2x
#=> False
#=> [gg 1]
#=> G.new
