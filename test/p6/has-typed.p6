# typed attributes, traits, attribute names with upper case letters and hyphens
class B { has $.v = 7 }
class A {
    has Int $!a = 3;
    has Str $.Str = "x";
    has B $.b = B.new;
    has Array[Int] @.list;
    has $.rw-attr is rw = 5;
    has Int:D $.d = 9;
    method g { $!a }
}
my $o = A.new;
say $o.g;                                 #=> 3
say $o.Str;                               #=> x
say $o.b.v;                               #=> 7
say $o.rw-attr;                           #=> 5
say $o.d;                                 #=> 9
