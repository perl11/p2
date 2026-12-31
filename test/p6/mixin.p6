my $o = class { method m { 1 } }.new;
say $o.m;                                                   #=> 1
say class { method foo { 42 } }.new.foo;                    #=> 42
my $c = class { has $.x; method dbl { $.x * 2 } };
say $c.new(x => 4).dbl;                                     #=> 8
class Named { method hi { "hi" } }.new.hi.say;              #=> hi
say Named.new.hi;                                           #=> hi
role R { method r { "role-r" } }
class C { has $.v; method me { "C" }; method r0 { "c-r0" } }
my $p = C.new(v => 3);
my $q = $p but R;
say $q.r, " ", $q.me, " ", $q.v;                            #=> role-r C 3
say $p.^name;                                               #=> C
my $t = C.new(v => 1) but role { method me { "mixed" } };
say $t.me, $t.v;                                            #=> mixed1
say C.new(v => 9).me;                                       #=> C
my $b = C.new(v => 0) but False;
say $b.Bool;                                                #=> False
my $s = C.new(v => 0) but "strval";
say $s.Str;                                                 #=> strval
my $d = C.new(v => 7);
$d does R;
say $d.r, $d.v;                                             #=> role-r7
say ::("C").new(v => 5).v;                                  #=> 5
my $n = "Named";
say ::($n).new.hi;                                          #=> hi
say (class :: { method foo { 43 } }).new.foo;               #=> 43
my $ar = role { method z { 26 } };
say (C.new(v => 2) but $ar).z;                              #=> 26
