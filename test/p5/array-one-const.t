# @a = CONSTANT / qw(one) is a one element list
my @g = "x";
print scalar(@g), "\n";                 #=> 1
my @q = qw( a );
print scalar(@q), " @q\n";              #=> 1 a
@g = 5;
print "@g ", scalar(@g), "\n";          #=> 5 1
