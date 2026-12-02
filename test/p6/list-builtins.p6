# Str ranges, the list builtins as functions, arrays in boolean context, ~= and x=
say ("aa".."ad").join(" ");               #=> aa ab ac ad
say ("ay".."bb").elems;                   #=> 48
say ("a8".."b1").join(" ");               #=> a8 a7 a6 a5 a4 a3 a2 a1 b8 b7 b6 b5 b4 b3 b2 b1
say ("a".."bc").join(" ");                #=> a b
say ("1".."10").join(" ");                #=> 1
say ("e".."a").elems;                     #=> 0
say ("é".."ë").join(" ");                 #=> é ê ë
say (1.5..3).join(" ");                   #=> 1.5 2.5
say (1.."3").join(" ");                   #=> 1 2 3
my @a = 'b'..'d';
say shift @a;                             #=> b
say @a.join(",");                         #=> c,d
push @a, 'x', 'y';
unshift @a, 1, 2;
say @a.join(",");                         #=> 1,2,c,d,x,y
say pop(@a);                              #=> y
say elems @a;                             #=> 5
my @b = 1, 2, 3;
@b.push(4, 5);
@b.unshift(-1, 0);
say @b.join(",");                         #=> -1,0,1,2,3,4,5
my @e;
say "full" if @e;
say "empty" unless @e;                    #=> empty
say ?@e;                                  #=> False
say !@b;                                  #=> False
my %h;
say %h ?? "keys" !! "none";               #=> none
%h<k> = 1;
say "both" if @b && %h;                   #=> both
my $n = 0;
$n += @b.pop while @b;
say $n;                                   #=> 14
my @w = 'b'..'d';
my $s = 'a';
$s ~= ', ' ~ shift @w while @w;
say $s;                                   #=> a, b, c, d
$s x= 2;
say $s.chars;                             #=> 20
