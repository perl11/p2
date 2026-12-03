# (1, 2), 3 keeps the inner list, permutations, >>.method, multi-arity map, append, |slip in calls,
# a statement modifier on the next line
say (("a","b"),("c","d")).elems;                       #=> 2
say <a b c>.permutations.map(*.join).join(",");        #=> abc,acb,bac,bca,cab,cba
say (("a","b"),("c","d"))>>.join.join(",");            #=> ab,cd
say (1,2,3,4).map(-> $a, $b { $a * $b }).join(",");    #=> 2,12
my @a = 1; @a.append((2,3)); @a.append(4, (5,6)); say @a.elems; #=> 5
sub f($x, $y) { $x + $y }
my @x = 1, 2;
say f(|@x);                                            #=> 3
say sprintf("%d-%d", |@x);                             #=> 1-2
say sprintf("%s %s %s", 1, |(2, 3));                   #=> 1 2 3
my @s;
@s.push("a" ~ $_)
  for 1..2;
say @s.join(",");                                      #=> a1,a2
say first { $^a % 2 }, |@x, :end, :k;                  #=> 0
say first * > 1, @x;                                   #=> 2
