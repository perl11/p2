# backslash escapes in double-quoted strings. Checked against raku.
say "a\$c";                         #=> a$c
say "x\$y\$z";                      #=> x$y$z
say "a\@c a\{c";                    #=> a@c a{c
say "\"q\"\t|";                     #=> "q"	|
