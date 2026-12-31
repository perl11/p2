my %s; %s<k>++; %s<k>++; say %s<k>;                              #=> 2
my %t = a => 5; %t<a> += 10; %t<a> *= 2; say %t<a>;              #=> 30
my @a = 1,2,3; @a[1]++; @a[0] += 5; @a[2] -= 1; say @a;          #=> [6 3 2]
my %w; %w{"x"} ~= "ab"; %w{"x"} ~= "cd"; say %w<x>;              #=> abcd
my $v = @a[1]++; say $v, " ", @a[1];                             #=> 3 4
my $u = ++@a[1]; say $u;                                         #=> 5
my %c; %c{$_}++ for <a b a c a>; say %c<a>, %c<b>, %c<c>;        #=> 311
@a[0]--; say @a[0];                                              #=> 5
my $k = "z"; my %z; %z{$k} //= 7; %z{$k} //= 9; say %z<z>;       #=> 7
my $d; $d //= 3; $d //= 4; say $d;                               #=> 3
my $o = 0; $o ||= 5; $o ||= 6; say $o;                           #=> 5
my $n = 1; $n &&= 8; say $n;                                     #=> 8
my $c = 5; say ++$c;                                             #=> 6
{ my $v; given my $gx = 2 { when 2 { $v = $gx + 3; } }; say $v; }   #=> 5
{ my $t; my $c = { $t = 8 }; $c(); say $t; }                        #=> 8
my @l = (my $q = 4);
say @l;                                                             #=> [4]
say $q;                                                             #=> 4
