# Lists and hashes as numbers, reductions in expressions, methods of plain values. The expected output:
#=> 2
#=> 2
#=> 4
#=> 6
#=> 3
#=> True
#=> 7
#=> 3
#=> 3
#=> True
#=> 1
#=> 1.5
#=> 3
#=> 3
#=> True
#=> -3
#=> 3
#=> 3
#=> 3
#=> 10
#=> 20
#=> 20
#=> 6
#=> 7
#=> 9
#=> 4
#=> 4
#=> ab
#=> 12
#=> 33
#=> 2
#=> 180x
#=> 4
#=> 60
#=> True
#=> 3|
#=> 3
#=> 3|
#=> True
#=> True
#=> Int
#=> True
#=> False
#=> (Int)
#=> 1180591620717411303424|
#=> 1180591620717411303424
#=> 1180591620717411303424|
#=> True
#=> True
#=> Int
#=> True
#=> False
#=> (Int)
#=> a|
#=> "a"
#=> a|
#=> True
#=> True
#=> Str
#=> True
#=> False
#=> (Str)
#=> True|
#=> Bool::True
#=> True|
#=> True
#=> True
#=> Bool
#=> True
#=> False
#=> (Bool)
#=> 33434.51True
#=> 111
#=> 3
#=> 3
my @r = 5,6,7; say @r - 1; say (@r-1); say @r + 1; say @r * 2; say +@r; say @r == 3; say 10 - @r; say (0 .. (@r-1)).elems; say (0..^@r).elems; say @r < 4; say 7 % @r; say @r / 2; say (1,2) + 1; my %h = a=>1,b=>2; say %h + 1; say %h == 2; say -@r;
my @s = True ?? (1, 0, -2) !! (1, 0); say +@s; say @s.elems; say (0 .. (@s-1)).elems;
{
say [+](^5); say 2 * [+](^5); say 2 * [+] ^5; say [+] 1,2,3; say 1 + [*] 2,3; say [max](3,9,2); my @b=1,2,3; say 10 - [+] @b; say 10 - [+](@b); say [~] <a b>; say 5 + ([+] @b) + 1;
say [+](1,2), 3; say ([+](1,2), 3).elems; say 4 * [+](^10), "x"; say [+](1,2) + 1; say [*](1..5) / 2; my $n = 4; say [+](^$n) == 6;
}
my @v = 3, 2**70, "a", True;
for @v -> $v { say $v.gist ~ "|"; say $v.raku; say $v.Str ~ "|"; say $v.Bool; say $v.defined; say $v.^name; say $v.so; say $v.not; say $v.WHAT; }
say 3.Int, 3.7.Int, "42".Int + 1, "3.5".Num + 1, True.Int, True.Str;
say 3.elems, "a".elems, 3.list.elems; say "abc".gist.chars; say (3).item;
