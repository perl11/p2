# private methods: method !name, self!name(args)
class A {
    has $.x = 5;
    method !p { 18 }
    method !twice($y) { $y * 2 + $!x }
    method q { self!p }
    method r { self!twice(4) }
    method s { self!p + self!twice(1) }
}
say A.new.q;                                        #=> 18
say A.new.r;                                        #=> 13
say A.new.s;                                        #=> 25
my $a = 3; say $a != 4;                             #=> True
