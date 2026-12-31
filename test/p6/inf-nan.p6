say Inf > 10;                                               #=> True
say Inf;                                                    #=> Inf
say ∞;                                                      #=> Inf
say 5 < Inf;                                                #=> True
say -Inf < 0;                                               #=> True
my $i = Inf; say $i > 1e300;                                #=> True
say NaN;                                                    #=> NaN
say Inf / Inf;                                              #=> NaN
say -Inf;                                                   #=> -Inf
say 1 / Inf;                                                #=> 0
say Inf == Inf;                                             #=> True
say NaN == NaN;                                             #=> False
say Inf.Str;                                                #=> Inf
say (Inf + 1) == Inf;                                       #=> True
my @a = 1, Inf; say @a.max;                                 #=> Inf
