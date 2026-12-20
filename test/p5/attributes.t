# attribute lists: built-in attributes, MODIFY_/FETCH_<TYPE>_ATTRIBUTES handlers, perl's errors for
# invalid attributes and malformed lists, attributes::get, use attributes; eval STRING in the site package
sub err { my $e = shift; $e =~ s/ at .*//s; $e }
eval 'sub e1 ($) : plugh ;';                    print "1 ", err($@), "\n";
eval 'sub e2 ($) : plugh(0,0) xyzzy ;';         print "2 ", err($@), "\n";
eval 'sub e3 ($) : plugh(0,0 xyzzy ;';          print "3 ", err($@), "\n";
eval 'sub e4 ($) : plugh + XYZZY ;';            print "4 ", err($@), "\n";
eval 'my ($x,$y) : plugh;';                     print "5 ", err($@), "\n";
eval '{my $x : plugh}';                         print "6 ", err($@), "\n";
eval 'my $x : switch(10,foo(7,3))  :  expensive;'; print "7 ", err($@), "\n";
eval 'my $x : Y2::north;';                      print "8 ", err($@), "\n";
eval 'my $k := 4;';                             print "9 ", err($@), "\n";
eval 'my $x : = 0; my ($a, $b) : ; 1' or print "10 $@";
our $anon1; eval '$anon1 = sub : method { $_[0]++ }';
my @attrs = eval 'attributes::get $anon1';      print "11 @attrs\n";
sub lv : lvalue { 1 } @attrs = attributes::get(\&lv); print "12 @attrs\n";
sub pp :prototype($$) { 1 }                     print "13 ", prototype(\&pp), "\n";
my $s : shared = 3;                             print "14 $s\n";
eval 'use attributes __PACKAGE__, \&lv, "method"'; print "15 [", err($@), "] ", join(",", attributes::get(\&lv)), "\n";
eval 'use attributes __PACKAGE__, \&lv, "bogus"'; print "16 ", err($@), "\n";
our $scalar; eval 'use attributes __PACKAGE__, \$scalar, "-shared"'; print "17 ", err($@), "\n";
sub Z::FETCH_CODE_ATTRIBUTES { return 'Z' }
my $thunk = eval 'bless +sub : method { 1 }, "Z"'; @attrs = attributes::get($thunk); print "18 ", ref($thunk), " @attrs\n";
{ package Tag; sub MODIFY_CODE_ATTRIBUTES { my ($p, $c, @a) = @_; $Tag::seen .= "@a "; grep { $_ ne 'Ok' } @a }
  sub f1 :Ok { 1 }
  eval 'sub f2 :Ok :Bad { 1 }'; print "19 $Tag::seen| ", main::err($@), "\n"; }
{ package ning; sub MODIFY_SCALAR_ATTRIBUTES {} sub MODIFY_ARRAY_ATTRIBUTES {}
  my ($cows, @go) : teapots = qw[ jibber jabber joo ]; print "20 $cows @go\n"; }
sub A::MODIFY_SCALAR_ATTRIBUTES { return }
eval 'my A $x : plugh; 1' and print "21 ok\n";
package X; eval q{print "22 ", __PACKAGE__, "\n"};
