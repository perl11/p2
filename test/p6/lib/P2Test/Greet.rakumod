unit module P2Test::Greet;

sub hello($name) is export { "hello $name" }
sub secret() is export(:secret) { 42 }
sub both() is export(:DEFAULT, :secret) { "both" }
our sub plain() { "plain " ~ helper() }
sub helper() { "helper" }

class Thing is export {
    has $.v;
    method twice { $.v * 2 }
}
