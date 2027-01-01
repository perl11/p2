# small syntax forms: quotes, operators, feeds, gather, method call forms
say { $^a + 1 }.(4);
my $x = 5;
say ‘a $x’, “b $x {$x+1}”;
say q{ { foo } };
say Q[a\b];
say q:c/x{$x}$x/;
say q<a<b>c>;
say qw/a b c/;
say q[a\]b\\c\n];
say "\o101\o[102,103]";
my @a = 1,2,3;
for (1,2),(3,4) { say .[1] };
my %h = a=>1;
say %h.<a>;
given %h { say .<a>, .{'a'} };
say 1 ?? 2 ?? 3 !! 4 !! 5;
say 3 before 4, 3 after 4;
say 'b' !before 'a';
say 17 mod 5;
my &f = * + 1;
my &g = * * 2;
say (&f o &g)(5);
say -4 .abs;
say (1 ?| 0), (0 ?| 0), (1 ?& 0), (1 ?^ 1);
say (do 42);
say (gather for 1..3 { take $_ * 2 });
say BEGIN { 8 };
my ($o, $, $t) = 1..3;
say $o, $t;
say ($_ * $_ if $_ % 2 for 0..5);
say ($_ + 1 for 1,2);
say ($_ + 1 given 5);
class C { has $.v = 4; method mm { $.v }; method n(C $s: $k) { $k } };
my $m = C.new;
say mm $m:;
say n($m: 9);
my $i = 0;
$i.++;
say $i;
say 1 [&infix:<+>] 2;
say 4 [R-] 5;
say [+] (1,2,3);
sub plus($a,$b) { $a + $b };
say 1 [&plus] 2;
say (1,2) >>[&plus]<< (3,4);
say infix:<+>(2,3);
say &infix:<<+>>(2,3);
say :16("ff"), " ", :2<101>, " ", :8<17.4>, " ", :10[1,2,3];
say 1.5E3, " ", 1_000.5;
for 1..6 { print $_ if $_ == 2 ff $_ == 4 };
say "";
for 1..6 { print $_ if $_ == 2 ^ff^ $_ == 4 };
say "";
for 1..6 { print $_ if $_ == 2 fff $_ == 2 };
say "";
my @x = (1,2,3);
@x ==> map({ $_ * 2 }) ==> my @y;
say @y;
#=> 5
#=> a $xb 5 6
#=>  { foo } 
#=> a\b
#=> x5$x
#=> a<b>c
#=> (a b c)
#=> a]b\c\n
#=> ABC
#=> 2
#=> 4
#=> 1
#=> 11
#=> 3
#=> TrueFalse
#=> True
#=> 2
#=> 11
#=> 4
#=> TrueFalseFalseFalse
#=> 42
#=> (2 4 6)
#=> 8
#=> 13
#=> (1 9 25)
#=> (2 3)
#=> 6
#=> 4
#=> 9
#=> 1
#=> 3
#=> 1
#=> 6
#=> 3
#=> (4 6)
#=> 5
#=> 5
#=> 255 5 15.5 123
#=> 1500 1000.5
#=> 234
#=> 3
#=> 23456
#=> [2 4 6]
