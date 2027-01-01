# reduce with any operator, op=, zip and cross of several lists, quote forms, placeholders, has lists
# reduce
say [Z](1,2,3;4,5,6;7,8,9);
say [!===] 1,2,1;
say [\<] 1,2,3,1;
say [\**] 2,3,2;
say [+](), [*](), [<](), [max]();
say [\,] 1,2,3;
say [xx] 1,2;
say [x] "a",3;
say (1..3) Z (4..6) Z (7..9);
say <a b> X <c d> X <e f>;
say zip((1,2),(3,4), :with(&[+]));
say cross(<a b>,<c d>);
# op=
my $x; $x or= 3; say $x; $x [+]= 6; say $x; my $u; $u orelse= 5; say $u;
my $m = 5; $m min= 2; say $m; my $s = "ab"; $s ~|= "  "; say $s;
# quotes
say q{{ fo} }}; say q{{ {{ } }} }}; say q<< <<w>> >>; my $w = "W"; say qs"$w @x[] \n"; say Qc|a {1+1} $w|;
say "$($_ * $_ if $_ % 2 for 0..10)"; say "foo $( my $z = 3 + 4; "bar$z" ) baz";
say :2<1.1*2**10>, " ", :16<dead_beef*16**2>, " ", :100[3,'.',14,16];
# destructuring, placeholders
my ($one, *@) = 1..4; say $one;
sub baz(Code $c, *@y) { $c.(@y) }
say (baz { @^x }, 1, 2, 3).elems;
# s and tr with other delimiters
my $t = "abcde"; $t ~~ s!bc!zz!; say $t; $t ~~ tr|a..c|A..C|; say $t;
$_ = "a b c"; s:g[\w] x= 2; say $_;
# has lists, & attributes, stubs with a message
class AA { has ($.this, $.that, ); has &!m = sub { "ok" }; method f { &!m() } }
say AA.new(this => 1, that => 2).that, AA.new.f;
try { !!! "boo"; }; say $!.message;
say :{ :42foo, (True) => False }.elems;
say gather (1,2).map({take $_ * 2});
#=> ((1 4 7) (2 5 8) (3 6 9))
#=> True
#=> (True True True False)
#=> (2 9 512)
#=> 01True-Inf
#=> ((1) (1 2) (1 2 3))
#=> (1 1)
#=> aaa
#=> ((1 4 7) (2 5 8) (3 6 9))
#=> ((a c e) (a c f) (a d e) (a d f) (b c e) (b c f) (b d e) (b d f))
#=> (4 6)
#=> ((a c) (a d) (b c) (b d))
#=> 3
#=> 9
#=> 5
#=> 2
#=> ab
#=>  fo} 
#=>  {{ } }} 
#=>  <<w>> 
#=> W @x[] \n
#=> a 2 $w
#=> 1 9 25 49 81
#=> foo bar7 baz
#=> 1536 956397711104 3.1416
#=> 1
#=> 3
#=> azzde
#=> Azzde
#=> aa bb cc
#=> 2ok
#=> boo
#=> 2
#=> (2 4)
