sub g { state $n = 0; $n++ }
say g(), g(), g();                      #=> 012
sub h { state @seen; @seen.push(1); @seen.elems }
say h(), h();                           #=> 12
sub k { $++ }
say k(), k(), k();                      #=> 012
sub pre { ++$ }
say pre(), pre();                       #=> 12
my @r = (1..3).map({ $++ * 10 });
say @r;                                 #=> [0 10 20]
sub acc($x) { state $total = 100; $total += $x; $total }
say acc(1), acc(2);                     #=> 101103
sub two { state $a = 1; state $b = 5; $a++ + $b++ }
say two(), two();                       #=> 68
my $n = "outer";
sub inner { state $n = 7; $n }
say inner(), $n;                        #=> 7outer
my $i = $[1,2,3];
say $i.elems;                           #=> 3
my @arr = 4,5;
my $j = $@arr;
say $j.elems;                           #=> 2
my %hh = a => 1;
my $hk = $%hh;
say $hk<a>;                             #=> 1
sub cat { state $s = "x"; $s ~= "y"; $s }
say cat(), cat();                       #=> xyxyy
sub cnt { state %seen; %seen<k>++; %seen<k> }
say cnt(), cnt();                       #=> 12
sub f { 7 }
say f;                                  #=> 7
my $x = f;
say $x;                                 #=> 7
