# <FH> in list context reads all the records: join, map/grep/sort, foreach, call arguments, list assignment.
# scalar(<FH>) and a scalar assignment read one. Cross-checked with perl.
sub nargs { scalar(@_) }
my $first = <DATA>;
print "first: $first";
print "scalar: ", scalar(<DATA>);
print "args: ", nargs(<DATA>), "\n";
my $f = "readline-listctx.tmp";
open(my $o, '>', $f) or die; print $o "c\na\nb\n"; close $o;
open(my $in, '<', $f) or die; print "join: ", join("|", <$in>); close $in;
open($in, '<', $f) or die; print "sort: ", sort <$in>; close $in;
open($in, '<', $f) or die; my @u = map { uc } <$in>; print "map: @u"; close $in;
open($in, '<', $f) or die; my @g = grep { /a|b/ } <$in>; print "grep: ", scalar(@g), "\n"; close $in;
open($in, '<', $f) or die; for (<$in>) { print "for: $_" } close $in;
open($in, '<', $f) or die; my ($p, $q) = <$in>; print "pair: $p$q"; close $in;
open($in, '<', $f) or die; my $n = () = <$in>; print "count: $n\n"; close $in;
unlink $f;
__DATA__
one
two
three
four
five
six
