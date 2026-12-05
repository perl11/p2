#!perl
# a..b / a...b in scalar context: the flip-flop, one state per source site
my @l = qw(a START b c END d START e END f);
my @in;
for (@l) { push @in, $_ if /START/ .. /END/; }
print "@in\n";                         #=> START b c END START e END
my $out = '';
for (@l) { my $r = /START/ ... /END/; $out .= "[$r]"; }
print "$out\n";                        #=> [][1][2][3][4E0][][1][2][3E0][]
@a = (1,2,3,4,5,6,7,8,9,10,11,12);
@b = ();
while ($_ = shift(@a)) {
    if ($x = /4/../8/) { push @b, $x + 0; }
    $y .= /1/../2/;
}
print join("*", @b), " $y\n";          #=> 1*2*3*4*5 12E0123E0
$x = 3.14;
print((($x...$x) eq "1") ? "one\n" : "other\n");   #=> one
my @r; @r = 2 .. 4;
print "@r\n";                          #=> 2 3 4
$. = 15;
print scalar(15..0), "|\n";            #=> 1|
my $n = 0;
for my $i (1 .. 4) { $n += $i }
print "$n\n";                          #=> 10
undef $.;
print scalar(0..2), "|\n";                      #=> 1|
