#!perl
# a call result stored into a register beyond 15 (the x86-64 JIT encoded it as an 8 bit
# displacement and wrapped around: deeply nested calls returned the callee instead of the result)
sub c { return $_[0] . $_[1] }
print c(c(c(c(c(c(c(c(c(c(c(c(1,2),3),4),5),6),7),8),9),10),11),12),13), "\n";
                                       #=> 12345678910111213
sub add { return $_[0] + $_[1] }
print add(1, add(2, add(3, add(4, add(5, add(6, add(7, add(8, add(9, add(10, 11)))))))))), "\n";
                                       #=> 66
