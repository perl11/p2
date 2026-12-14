# X.WHAT: the type object (printed "(Int)"), identical to the type name where p2 has one
# (`1.WHAT === Int`, a user class); a Pair is a Pair. Checked against raku.
say 1.WHAT;                         #=> (Int)
say "x".WHAT;                       #=> (Str)
say (1, 2).WHAT;                    #=> (List)
say { a => 1 }.WHAT;                #=> (Hash)
say (a => 1).WHAT;                  #=> (Pair)
say (a => 1).^name;                 #=> Pair
say Nil.WHAT;                       #=> Nil
say 1.WHAT === Int;                 #=> True
class D { }
say D.new.WHAT;                     #=> (D)
say D.new.WHAT === D;               #=> True
say Int;                            #=> (Int)
my $f = sub { 1 };
say $f.WHAT;                        #=> (Sub)
