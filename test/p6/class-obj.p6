# ::?CLASS / $?CLASS in methods, $class.new on a class object in a variable, BEGIN STATEMENT, proto sub f(|)
BEGIN say "begin";                                 #=> begin
class A {
    method m { $?CLASS.^name }
    method n { ::?CLASS.^name }
    method k { 4 }
    method o { ::?CLASS.new.k }
    method p { A.new.k }
}
say A.new.m;                       #=> A
say A.new.n;                       #=> A
say A.new.o;                       #=> 4
say A.new.p;                       #=> 4
proto sub f(|) {*}
multi sub f($x) { $x }
multi sub f($x, $y) { $x + $y }
say f(3);                          #=> 3
say f(1, 2);                       #=> 3
my $c = A; say $c.new.k;                           #=> 4
