# hyper operators on hashes, op= as code, nodal methods, WHICH, flat and itemized elements
{ my %a = a=>1,b=>2,c=>3; my %b = b=>10,c=>20,d=>30;
  say %a >>+<< %b; say %a <<+>> %b; say %a >>+>> %b; say %a <<+<< %b; say %a >>+>> 3; say 3 <<+<< %a; say %a >>~<< %b; say %a >>*<< %b; my %c = %a; %c >>+=>> 1; say %c; %c = %a; %c >>+=<< %b; say %c; say (try { %a >>+<< 3 }) // $!.message; say (-<< %a); say %a>>.succ; my $x = 1; $x >>+=<< 5; say $x; my @a = 1,2,3; @a >>+=>> 2; say @a; my &m = &[+=]; say 3 >>+<< 4; my @b = 1,2,3; @b >>[&m]>> 1; say @b; my &op = &[+]; say @b <<[&op]<< (1,2,3); my $q = 1; $q >>[&m]<< 6; say $q; say %a >>[&op]<< %b; my %h = a => [1,2], b => 3; say %h >>+>> 1; }
{ my %a = a=>1,b=>2; say %a>>.succ; say -<< %a; my @a = [1,2],[3,[4]]; say -<<@a; say @a>>.succ; say @a».[0]; say [[2, [3,4]], [4, [5, 6]]]».[1;1]; say (%a>>++); say %a; my @b = 1,2; @b>>++; say @b; say ++<<@b; say @b».Str.raku; say %a».Str; my @h = {a=>1},{a=>2}; say @h».<a>; say @h»<a>; say @h».{"a"}; }
{ say [1,[2,3]].flat; say (1,[2,3]).flat; say (1,[2,[3,4]]).flat; say (1,(2,(3,4))).flat; my @a=1,(2,3); say @a.flat; say flat(1,[2,3],(4,5)); my @b=1,2; say (@b,3).flat; say flat(@b, [3,[4]]); say 4 cmp (5,6), (5,6) cmp 5, "a" cmp ("b","c"), 5 cmp [5]; say [1,2].List.raku, [1,2].eager.raku, [1,2].list.raku; say [[3,1],[2]].map(*.List); say (4,[5,6]).max, [4,[5,6]].sort; say flat(1..3, (4,5)); say (1..3, 5).flat; my @c = 1..3; say flat(@c, @c); sub v(*@x) { @x }; say v([1,[2,3]], (4,(5,6))); }
{ say Int.WHICH ~~ ObjAt, " ", 5.WHICH, " ", "a".WHICH, " ", True.WHICH, " ", 5.WHICH === 5.WHICH, " ", 5.WHICH eq "Int|5", " ", 5.WHICH.^name; say ::("Int").raku, " ", ::("List").gist; say IO::Path.raku, IO::Path.gist; my $n = "IO::Path"; say ::($n).raku; say set(1,2).WHICH eq set(2,1).WHICH; my %z = a => 1; my %y = %z; %y<a> = 2; say %z, %y; say (1, 2, 3, 4) >>~>> <A B>, (1,2) «~« <A B C D>; say (try { (1,2,3) »+« (1,2); 1 }) // "died"; say [[1, [2, 3]], [4]].deepmap(* + 1); say ((1, 2), (3, 4))».join("-"); say <a b>.&{ .elems }; }
#=> {a => 1, b => 12, c => 23, d => 30}
#=> {b => 12, c => 23}
#=> {a => 1, b => 12, c => 23}
#=> {b => 12, c => 23, d => 30}
#=> {a => 4, b => 5, c => 6}
#=> {a => 4, b => 5, c => 6}
#=> {a => 1, b => 210, c => 320, d => 30}
#=> {a => 0, b => 20, c => 60, d => 0}
#=> {a => 2, b => 3, c => 4}
#=> {a => 1, b => 12, c => 23, d => 30}
#=> Lists on either side of non-dwimmy hyperop of infix:<+> are not of the same length while recursing
#=> left: 3 elements, right: 1 elements
#=> {a => -1, b => -2, c => -3}
#=> {a => 2, b => 3, c => 4}
#=> 6
#=> [3 4 5]
#=> 7
#=> [2 3 4]
#=> [3 5 7]
#=> 7
#=> {a => 1, b => 12, c => 23, d => 30}
#=> {a => [2 3], b => 4}
#=> {a => 2, b => 3}
#=> {a => -1, b => -2}
#=> [[-1 -2] [-3 [-4]]]
#=> [[2 3] [4 [5]]]
#=> (1 3)
#=> (4 6)
#=> {a => 1, b => 2}
#=> {a => 2, b => 3}
#=> [2 3]
#=> [3 4]
#=> ["3", "4"]
#=> {a => 2, b => 3}
#=> (1 2)
#=> (1 2)
#=> (1 2)
#=> (1 [2 3])
#=> (1 2 3)
#=> (1 2 [3 4])
#=> (1 2 3 4)
#=> (1 (2 3))
#=> (1 2 3 4 5)
#=> (1 2 3)
#=> (1 2 3 [4])
#=> LessMoreLessSame
#=> (1, 2)[1, 2][1, 2]
#=> ((3 1) (2))
#=> [5 6](4 [5 6])
#=> (1 2 3 4 5)
#=> (1 2 3 5)
#=> (1 2 3 1 2 3)
#=> [1 [2 3] 4 5 6]
#=> True Int|5 Str|a Bool|1 True True ValueObjAt
#=> Int (List)
#=> IO::Path(Path)
#=> IO::Path
#=> True
#=> {a => 1}{a => 2}
#=> (1A 2B 3A 4B)(1A 2B 1C 2D)
#=> died
#=> [[2 [3 4]] [5]]
#=> (1-2 3-4)
#=> 2
