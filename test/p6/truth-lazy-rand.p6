# the truth of 0 and "", lazy/eager lists, @a[lazy ..], random numbers, NaN and Inf strings. The expected output:
#=> False
#=> False
#=> True
#=> False
#=> False
#=> True
#=> False,True
#=> 0
#=> 4
#=> 5
#=> (1 2 3)
#=> (1 2)
#=> [0 1 2 3]
#=> (1 2)
#=> [1 1 1 2]
#=> True
#=> True
#=> True
#=> NaN
#=> -Infx
#=> NaNy
say so 0; say ?""; say ?3; say so ""; say ?0.0; say so "a";
say (0,1).map({ so $_ }).join(",");
say [&&] 1,0,3; say [||] 0,0,4; say (0 ^^ 5);
my @a = 1..5;
say @a[lazy ^3]; say @a[eager ^2]; my @l = eager ^4; say @l; say eager 1,2;
my $i = 0;
my @r = ({ (++$i == 4) ?? 2 !! 1 } ... 2)[lazy ^100];
say @r;
say 0 <= rand < 1; say 0 <= 10.rand < 10;
say (1..1000).pick(20).join(",") ne (1..1000).pick(20).join(",");
say log10(-Inf); say -Inf ~ "x"; say NaN ~ "y";
