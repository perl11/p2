# UTF-8 and uppercase keys, constants, keyword-prefixed names, subs called before their definition
my %h = clé => 1, 'x' => 2;
say %h<clé>;                  #=> 1
my $p = :été;
say $p.key;                   #=> été
my $q = :!naïf;
say $q.value;                 #=> False
sub f(:$café) { $café }
say f(:café(5));              #=> 5
my %g = (über-x => 7);
say %g<über-x>;               #=> 7
my $t = :DEFAULT;
say $t.key;                   #=> DEFAULT

constant LIB = 'lib';
say LIB;                      #=> lib
constant $answer = 42;
say $answer;                  #=> 42

sub my_add($a, $b) { $a + $b }
say my_add(1, 2);             #=> 3
sub e_val { 2 }
say e_val();                  #=> 2

sub caller-first { helper-later() }
sub helper-later { "later" }
say caller-first();           #=> later

sub typed(Int, Str) { "typed" }
say typed(1, "a");            #=> typed
