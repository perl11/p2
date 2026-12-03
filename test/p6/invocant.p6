# method invocant markers: ($s:), (A $s: $y), (A:D:), ($_:)
class A {
    has $.x = 3;
    method foo($s:) { $s.x }
    method bar(A $s: $y) { $s.x + $y }
    multi method gist(A:D:) { "[$.x]" }
    method t($_:) { .x }
}
say A.new.foo;                                     #=> 3
say A.new.bar(5);                                  #=> 8
say A.new.gist;                                    #=> [3]
say A.new.t;                                       #=> 3
