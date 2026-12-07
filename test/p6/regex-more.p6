# more Raku regex features (lib/p6/p6regex.c): interpolation, code blocks and assertions, match adverbs, s/// forms, tr, .comb/.split/.trans
my $v = "b"; say "abc" ~~ /a $v c/ ?? 1 !! 0;                #=> 1
my @alts = <x b z>; say "abc" ~~ /a @alts c/ ?? 1 !! 0;      #=> 1
my $re = rx/\d+/; say ~("x12y" ~~ /<$re>/);                  #=> 12
my $str = 'b+'; say ~("abbbc" ~~ /a <$str> c/);              #=> abbbc
say ~("abc" ~~ / <{ "b" ~ "c" }> /);                         #=> bc
say "5" ~~ m/ (\d) <?{ $0 > 3 }>/ ?? 1 !! 0;                 #=> 1
say "2" ~~ m/ (\d) <?{ $0 > 3 }>/ ?? 1 !! 0;                 #=> 0
say "7" ~~ m/ (\d) <!{ $0 > 3 }>/ ?? 1 !! 0;                 #=> 0
my $n = 0; "aaa" ~~ /[a { $n++ }]+/; say $n;                 #=> 3
say ("a1b22c333" ~~ m:g/\d+/).elems;                         #=> 3
say ~("a1b22c333" ~~ m:2nd/\d+/);                            #=> 22
say ~("a1b22c333" ~~ m:nth(3)/\d+/);                         #=> 333
say ("abab" ~~ m:2x/ab/) ?? 1 !! 0;                          #=> 1
say ("abab" ~~ m:3x/ab/) ?? 1 !! 0;                          #=> 0
say ~("abcabc" ~~ m:c(2)/a../);                              #=> abc
say ("abcabc" ~~ m:p(1)/a/) ?? 1 !! 0;                       #=> 0
say ("aaaa" ~~ m:ov/aa/).elems;                              #=> 3
say "a\nb" ~~ m/\c[LINE FEED]/ ?? 1 !! 0;                    #=> 1
say ("foo" ~~ /<[f] #`[comment] + [o]>+/).Str;               #=> foo
say "can't" ~~ /can\'t/ ?? 1 !! 0;                           #=> 1
$_ = "Now Now"; say +s:g/Now/Wow/;                           #=> 2
my $e1 = "a.b"; $e1 ~~ s/\./{ "!" x 2 }/; say $e1;           #=> a!!b
say "a1b2c3".comb(/\d/).join(",");                           #=> 1,2,3
say "a, b;c".split(/<[,;]> \s*/).join("|");                  #=> a|b|c
say "aXbXc".split(/X/, 2).join("|");                         #=> a|bXc
say "hello".trans('lo' => 'LO');                             #=> heLLO
say "hello".trans('a..z' => 'A..Z');                         #=> HELLO
my $t = "meows"; $t ~~ tr/eox/EOX/; say $t;                  #=> mEOws
my $q = "a b c"; $q ~~ ss/b c/X Y/; say $q;                  #=> a X Y
my $w = "hello"; say S/l/L/ given $w;                        #=> heLlo
my $c = "abc"; $c ~~ s{b} = "B" ~ "!"; say $c;               #=> aB!c
my $d = "a-b-c"; $d ~~ s:g/(\w)/<$0>/; say $d;               #=> <a>-<b>-<c>
my $e = "aaa"; $e ~~ s:2nd/a/X/; say $e;                     #=> aXa
"hello world" ~~ /o\s(w)/; say $/.prematch, "|", $/.postmatch, "|", $/.list.elems, "|", $/.from, "|", $/.to; #=> hell|orld|1|4|7
say "foo bar".subst(/(\w+)/, -> $m { $m.uc }, :g);           #=> FOO BAR
say "foo bar".subst(/(\w)(\w+)/, { $0.uc ~ $1 }, :g);        #=> Foo Bar
say "a\x[0a]b".chars;                                        #=> 3
say "\x[263A,41]";                                           #=> ☺A
my @l = 1, 2, 3; say +@l;                                    #=> 3
my @a = 1..5; my @r = @a.splice(1, 2); say @r.join(","), " ", @a.join(","); #=> 2,3 1,4,5
my @b = 1..5; @b.splice(1, 1, 9, 8); say @b.join(",");       #=> 1,9,8,3,4,5
my @f = 1..3; @f.splice(1, 0, <x y>); say @f.join(",");      #=> 1,x,y,2,3
