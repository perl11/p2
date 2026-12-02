# `my class` / `my role` declare a class, `word => value` quotes the word (also e, pi, if)
my role R6 { has %!e; method el() { %!e<a> }; submethod BUILD(:%!e) { }; }
my class C6 does R6 { };
say C6.new(e => { a => 42 }).el;          #=> 42
my class Q { has $.v = 3 }
say Q.new.v;                              #=> 3
say (e => 1).key;                         #=> e
say (pi => 2).value;                      #=> 2
my %h = (if => 1, x-y => 2);
say %h<if> + %h<x-y>;                     #=> 3
