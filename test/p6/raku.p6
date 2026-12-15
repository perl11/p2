# .raku / .perl: the value as raku source. Checked against raku.
say 1.raku;                         #=> 1
say "a\"b\$c\n".raku;               #=> "a\"b\$c\n"
say (1, 2).raku;                    #=> (1, 2)
say (1,).raku;                      #=> (1,)
say ().raku;                        #=> ()
say [1, 2].raku;                    #=> [1, 2]
my @a = 1, 2;
say @a.raku;                        #=> [1, 2]
say (a => 1).raku;                  #=> :a(1)
say ("x" => True).raku;             #=> :x
say ("a b" => 1).raku;              #=> "a b" => 1
my %h = b => 2, a => 1;
say %h.raku;                        #=> {:a(1), :b(2)}
say True.raku;                      #=> Bool::True
say Int.raku;                       #=> Int
say 1.perl;                         #=> 1
say (1, "a", (2, 3)).raku;          #=> (1, "a", (2, 3))
