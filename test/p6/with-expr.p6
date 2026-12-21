# (EXPR with COND) / (EXPR without COND) as a value; a bare call of a `my &t` / `&c` parameter; subtest "d" => { .. }
say (1 with 0);          #=> 1
say (1 without 0).defined;   #=> False
say (1 with Nil).defined;    #=> False
say (($_ with 5) + 1);   #=> 6
say 3 + 2*2 + ($_ with 4);   #=> 11
sub h(&c) { c }
h({ say "h" });          #=> h
h({ say "h2" });         #=> h2
sub g(Pair $p) { my &t = $p.value; t }
g 1 => { say "ran" };    #=> ran
my $n = 3; my $i = 1;
sub f(\n) { for ^n -> $i { say ?(n-$i) } }
f(1);                    #=> True
