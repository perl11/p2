sub cnt(*@b) { @b.elems }
say cnt(1,2,3);                             #=> 3
say cnt();                                  #=> 0
my $v = 4;
say cnt($v, 5);                             #=> 2
sub show(*@b) { @b.join("-") }
say show(1,2,3);                            #=> 1-2-3
my @x = 7,8;
say cnt(|@x, 9);                            #=> 3
say show(@x, 9);                            #=> 7-8-9
say show((1,2),(3,(4,5)));                  #=> 1-2-3-4-5
sub first-and($f, *@rest) { "$f: " ~ @rest.join(",") }
say first-and("a", 1, 2);                   #=> a: 1,2
say first-and("b");                         #=> b: 
sub noflat(**@a) { @a.elems }
say noflat((1,2),(3,4));                    #=> 2
sub single(+@a) { @a.elems }
say single((1,2,3));                        #=> 3
say single(1,2);                            #=> 2
sub cap(|c) { c.elems }
say cap(1,(2,3));                           #=> 2
sub named(*@a, :$sep = "+") { @a.join($sep) }
say named(1,2,3);                           #=> 1+2+3
say named(1,2,3, :sep<|>);                  #=> 1|2|3
my $blk = -> *@a { @a.elems };
say $blk(1,2,3,4);                          #=> 4
class C { method m(*@a) { @a.elems } }
say C.new.m(1,2);                           #=> 2
sub sum-all(*@n) { my $t = 0; for @n -> $x { $t += $x }; $t }
say sum-all(1..4);                          #=> 10
say sum-all(1,2,3,4,5,6,7,8,9,10,11);       #=> 66
sub namedp(*@a, :$sep) { @a.join($sep) }
say namedp(1,2,3, :sep<|>);                  #=> 1|2|3
