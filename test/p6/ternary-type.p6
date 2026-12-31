my $t1 = 1 ?? Int !! Str;
say $t1.^name;                  #=> Int
say 0 ?? 1 !! Bool::True;       #=> True
say Bool::False;                #=> False
