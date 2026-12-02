#!perl
# extra parentheses around a list add nothing in list context
my @a = (((1,2)));
print scalar(@a), "\n";                #=> 2
my %h = ((map {$_ => 1} 1,2));
print scalar(keys %h), "\n";           #=> 2
my @b = (4,5);
my @c = ((@b));
print "@c\n";                          #=> 4 5
my @d = ((1,2),3);
print scalar(@d), "\n";                #=> 3
my @e = ([1,2]);
print scalar(@e), "\n";                #=> 1
