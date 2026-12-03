# %h in list assignment: @l = %h, @l = (%h), ($k, $v) = %h, ($k) = %h; sub() without a space
my %h = (a => 1);
my @l = %h;
print scalar(@l), " $l[0] $l[1]\n";          #=> 2 a 1
my @m = (%h);
print scalar(@m), "\n";                      #=> 2
my ($k, $v) = %h;
print "$k $v\n";                             #=> a 1
my ($kk) = %h;
print "$kk\n";                               #=> a
my %c = (%h, b => 2);
print join(",", sort keys %c), "\n";         #=> a,b
my $f = sub() { 0 };
print $f->(), "\n";                          #=> 0
