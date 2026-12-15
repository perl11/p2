# LIST xx N (N copies, a list stays one item) and Int.base(B). Checked against raku.
say 1 xx 3;                         #=> (1 1 1)
say (1, 2) xx 2;                    #=> ((1 2) (1 2))
my @a = 0 xx 3;
say @a;                             #=> [0 0 0]
say ("a" xx 3).join;                #=> aaa
say "ab" x 2;                       #=> abab
say 255.base(16);                   #=> FF
say (-5).base(2);                   #=> -101
say 10.base(36);                    #=> A
