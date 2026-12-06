# use lib with a computed path, sub EXPORT (test/p6/lib/P2Test/Exp.rakumod) with and without arguments
use lib $?FILE.IO.parent.add('lib');
use P2Test::Exp 'hello';
say greet("world");                 #=> hello world
say Twice.new(v => 21).get;         #=> 42
{
    # no arguments: the default of EXPORT's parameter, and the `is export` subs too
    use P2Test::Exp;
    say greet("you");               #=> hi you
    say plain();                    #=> plain
}
my %m = Map.new('a' => 1, 'b', 2);
say %m<a> + %m<b>;                  #=> 3
