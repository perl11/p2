# LIST.pairs / .kv, .fmt, Int(..)/Num/Str/Bool coercer calls, X.Bool, .split(SEP, LIMIT). Checked against raku.
say (1, 2, 3).pairs;                #=> (0 => 1 1 => 2 2 => 3)
say <a b>.kv;                       #=> (0 a 1 b)
my %h = a => 1;
say %h.pairs;                       #=> (a => 1)
say 10.fmt("%03d");                 #=> 010
say (1, 2).fmt("%02d");             #=> 01 02
say (1, 2).fmt("%d", ",");          #=> 1,2
say Int("42") + 1;                  #=> 43
say Str(5) ~ "x";                   #=> 5x
say Bool(0), "0".Bool, "".Bool;     #=> FalseTrueFalse
say "aXbXc".split("X", 2);          #=> (a bXc)
