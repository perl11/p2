# junctions: any all none one, | & ^, autothreading of the operators, collapse in a condition; do BLOCK;
# if/elsif/else (the else branch ran never) and (if ..) as a value
say any(1, 2);                          #=> any(1, 2)
say any(1, 2) == 2;                     #=> any(False, True)
say so any(1, 2) == 2;                  #=> True
say (1 | 2) + 1;                        #=> any(2, 3)
say all(1, 2) > 0;                      #=> all(True, True)
say one(1, 2) == 1;                     #=> one(True, False)
say none(1, 2) == 3;                    #=> none(False, False)
say 1 ^ 2;                              #=> one(1, 2)
say (1 & 2) < 3;                        #=> all(True, True)
say so (1 | 2 | 3) == 4;                #=> False
say any(1, 2).WHAT;                     #=> (Junction)
say 2 ~~ any(1, 2);                     #=> True
say 5 ~~ all(1..9);                     #=> False
my @a = 1, 2, 3;
say so @a.any == 2;                     #=> True
say so @a.all > 1;                      #=> False
if 3 == any(1, 2, 3) { say "yes" }      #=> yes
if 5 == any(1, 2, 3) { say "no" } else { say "else" }   #=> else
say do { 5 };                           #=> 5
my $x = do if 0 { 2 } else { 3 };
say $x;                                 #=> 3
sub g($n) { if $n == 1 { "one" } elsif $n == 2 { "two" } else { "many" } }
say g(1), g(2), g(3);                   #=> onetwomany
say (if 0 { 42 } elsif 1 { 43 } else { 44 });   #=> 43
