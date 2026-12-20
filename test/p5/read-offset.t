# read(FH, BUF, LEN, OFFSET): OFFSET counts characters of a UTF-8 buffer, past the end it pads with NUL, negative from the end
open my $f, ">", "read-offset.tmp"; print $f "ABCDE"; close $f;
my $b = join "", map { chr } 166..175;
open $f, "<", "read-offset.tmp"; my $g = read($f, $b, 2, 3); close $f;
print "$g ", length($b), " ", join(",", map { ord } split //, $b), "\n";
my $c = "ab"; open $f, "<", "read-offset.tmp"; read($f, $c, 2, 5); close $f; print join(",", map { ord } split //, $c), "\n";
my $d = join "", map { chr } 166..170; open $f, "<", "read-offset.tmp"; read($f, $d, 1, -2); close $f; print join(",", map { ord } split //, $d), "\n";
unlink "read-offset.tmp";
