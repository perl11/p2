unit module P2Test::Shout;
use P2Test::Greet;

sub shout($name) is export { hello($name).uc ~ "!" }
