#!perl
# the $ slots of a prototype give their argument scalar context (perl's t/test.pl: sub is ($$@))
sub is ($$@) { my ($g, $e, $n) = @_; print "[$g][$e][", defined $n ? $n : "-", "]\n" }
sub ok ($@) { print "ok[$_[0]]\n" }
sub cnt { print scalar(@_), "\n" }
my @a = (5, 6, 7);
is(@a, 3, "count");                                  #=> [3][3][count]
is reverse("abc"), "cba";                            #=> [cba][cba][-]
is(reverse("abc"), "cba", "r");                      #=> [cba][cba][r]
my @e = ();
ok(@e);                                              #=> ok[0]
ok(@a, "m");                                         #=> ok[3]
cnt(@a, 1);                                          #=> 4
is((1, 2), 3);                                       #=> [2][3][-]
is((not 1), "", "not");                              #=> [][][not]
is(qw(foo bar baz)[2], "baz");                       #=> [baz][baz][-]
is(unpack("n", pack("n", 300)), 300);                #=> [300][300][-]
my @b = (1, 2);
is(@b, @a, "two arrays");                            #=> [2][3][two arrays]
is("a", "b", @b);                                    #=> [a][b][1]
sub cmp_ok ($$$@) { print "cmp[$_[0]][$_[1]][$_[2]]\n" }
cmp_ok(@a, '==', 3);                                 #=> cmp[3][==][3]
sub lst ($$) { print ref($_[0]), " ", scalar(@{$_[0]}), "\n" }
lst(\@a, \@b);                                       #=> ARRAY 3
print scalar(0..2) ? "flip\n" : "flop\n";            #=> flip
$_ = "foobar";
is(reverse(), "raboof");                             #=> [raboof][raboof][-]
