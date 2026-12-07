# Raku regexes on PCRE (lib/p6/p6regex.c): syntax, captures, $/, named regexes, s///, .subst, .match
say "ab" ~~ /a b/ ?? 1 !! 0;                                 #=> 1
say "a b" ~~ /a ' ' b/ ?? 1 !! 0;                            #=> 1
say "abc" ~~ /<[a..c]>+/ ?? ~$/ !! 0;                        #=> abc
"hello world" ~~ /(\w+) \s+ (\w+)/; say ~$0, "|", ~$1;       #=> hello|world
"2024-12-07" ~~ /$<y>=(\d**4) '-' $<m>=(\d\d)/; say ~$<y>, " ", ~$<m>; #=> 2024 12
say "ABC" ~~ m:i/abc/ ?? 1 !! 0;                             #=> 1
say 'x{y}' ~~ m{ '{' y '}' } ?? 1 !! 0;                      #=> 1
say "aaa" ~~ rx[a**3] ?? 1 !! 0;                             #=> 1
my regex num { \d+ };
"x 42" ~~ /<num>/; say ~$<num>;                              #=> 42
say "1,2,3" ~~ /^ [\d+]+ % ',' $/ ?? 1 !! 0;                 #=> 1
say "foobar" ~~ /foo <?before bar>/ ?? ~$/ !! 0;             #=> foo
"abc" ~~ /a <( b )> c/; say ~$/;                             #=> b
say "ab12" ~~ /<alpha>+ <digit>+/ ?? 1 !! 0;                 #=> 1
my $s = "aXbXc"; $s ~~ s:g/X/-/; say $s;                     #=> a-b-c
say "line" ~~ /^^ line $$/ ?? 1 !! 0;                        #=> 1
"x" ~~ /(y)?/; say $/.defined;                               #=> True
"abcd" ~~ /((a)(b))/; say ~$0, " ", ~$0[0], " ", ~$0[1];     #=> ab a b
say "aaa".subst(/a/, "b");                                   #=> baa
say "a\nb" ~~ /a.b/ ?? 1 !! 0;                               #=> 1
say "aaa".subst("a", "b", :g);                               #=> bbb
say "a.b".subst(".", "-");                                   #=> a-b
my $t = "hello world"; $t ~~ s/(\w+)/[$0]/; say $t;          #=> [hello] world
say ("abc".match(/b./) // "none").Str;                       #=> bc
say "AbC".subst(/b/, "x", :i);                               #=> AxC
my regex word { \w+ }
say "hi there" ~~ /<word> \s <word>/ ?? 1 !! 0;              #=> 1
