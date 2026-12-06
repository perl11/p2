# a module with sub EXPORT: its Map names the symbols to import, the arguments of the `use` are its arguments
class Twice { has $.v; method get { $.v * 2 } }

sub EXPORT($greeting = 'hi') {
    Map.new('&greet' => sub ($n) { "$greeting $n" }, 'Twice' => Twice)
}

sub plain() is export { "plain" }
