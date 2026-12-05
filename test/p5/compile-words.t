#!perl
# __LINE__ / __FILE__ / __PACKAGE__ are compile time constants and take no arguments
print __LINE__, "\n";                                #=> 3
print __LINE__ + 2, "\n";                            #=> 6
my @l = (__LINE__, __LINE__ + 1);
print "@l\n";                                        #=> 5 6
print "x" . __LINE__ . "\n";                         #=> x7
sub f { __LINE__ }
print f(), "\n";                                     #=> 8
print __FILE__ =~ /compile-words\.t$/ ? "file\n" : "no\n";   #=> file
package Foo;
print __PACKAGE__ . "!\n";                           #=> Foo!
package main;
my $err = "line " . ( __LINE__ + 2 ) . "\n";
print $err;                                          #=> line 16
my @w = split /,/ => "a,b,c";                        # the fat comma after a pattern
print scalar(@w), "\n";                              #=> 3
my @v = split(/,/ => "d,e");
print "@v\n";                                        #=> d e
