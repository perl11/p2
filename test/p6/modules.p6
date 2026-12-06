# use Module: test/p6/lib/P2Test/*.rakumod / *.pm6, `is export` subs and tags, our subs, exported classes
use lib 'test/p6/lib';
use P2Test::Greet;
say hello("world");                 #=> hello world
say both();                         #=> both
say P2Test::Greet::plain();         #=> plain helper
say Thing.new(v => 21).twice;       #=> 42

use P2Test::Greet :secret;
say secret();                       #=> 42

# a module that uses another one
use P2Test::Shout;
say shout("p2");                    #=> HELLO P2!
