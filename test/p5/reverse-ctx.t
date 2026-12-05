#!perl
# reverse: the list backwards in list context (one scalar is a one element list), the
# concatenation reversed as a string in scalar context
my @a = reverse(9); print scalar(@a), ":@a\n";       #=> 1:9
my @b = reverse("ab"); print "@b\n";                 #=> ab
my @c = reverse(1,2); print "@c\n";                  #=> 2 1
print reverse("xy"), "\n";                           #=> xy
my $n = 9; my @d = reverse $n; print "@d\n";         #=> 9
my $s = reverse "abc"; print "$s\n";                 #=> cba
print scalar(reverse("ab", "cd")), "\n";             #=> dcba
my @e = (1,2,3); print scalar(reverse @e), "\n";     #=> 321
sub f { join ",", @_ }
print f(reverse 1, 2, 3), "|", f(reverse 7), "|", f(scalar reverse "xyz"), "\n";   #=> 3,2,1|7|zyx
my %h = (a => 1); my %i = reverse %h; print join(",", %i), "\n";               #=> 1,a
my @w = map { $_ * 2 } reverse 1, 2; print "@w\n";   #=> 4 2
for (reverse 1..3) { print } print "\n";             #=> 321
my $u = reverse "ab\x{e9}c";                         # characters, not bytes, backwards
print length($u), " ", ($u eq "c\x{e9}ba" ? "chars" : "bytes"), "\n";   #=> 4 chars
