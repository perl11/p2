# `c ? x : ()` is no element when it is the empty list; print $fh FUNC(..); do FILE of a UTF-16 / BOM file;
# the last (list) value of eval STRING / do FILE in scalar context
my $x;
my @a = ($x ? 1 : (), 5, 6);
print scalar(@a), "\n";
print join(",", ($x ? 1 : ()), 5), "\n";
sub cnt { scalar @_ }
print cnt(($x ? 1 : ()), 5), "\n";
my $y = ($x ? 1 : ());
print defined $y ? "def" : "undef", "\n";
my $t = 1;
my @b = (($t ? () : 1), 7);
print scalar(@b), "\n";

my $fh = \*STDOUT;
print $fh uc("fh word"), "\n";
print $fh pack("C*", 65, 66), "\n";
my $n = 3;
print $n if $n;
print "\n";
print $n x 2, "\n";

my $dir = "p2-tern-$$";
mkdir $dir;
for my $enc (["UTF-16LE", "v", 0], ["UTF-16BE", "n", 0], ["UTF-16LE", "v", 1], ["UTF-8", "C0U", 1]) {
    my ($name, $tpl, $bom) = @$enc;
    open my $o, ">", "$dir/f.pl" or die "open: $!";
    binmode $o;
    print $o pack("$tpl*", ($bom ? 0xFEFF : ()), unpack("U*", "(40 + 2)\n"));
    close $o;
    my $got = do "./$dir/f.pl";
    print "$name bom=$bom: ", defined $got ? $got : "undef", "\n";
}
unlink "$dir/f.pl";
rmdir $dir;

my $e1 = eval "(7)";
my $e2 = eval "(7, 8)";
my @e3 = eval "(1, 2, 3)";
print "$e1 $e2 @e3\n";
