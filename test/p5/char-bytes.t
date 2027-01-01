#!perl
# strings are characters, bytes are U+00..U+FF: files, :utf8 layers, use utf8, use bytes, pack
#=> 2 200 1 1 adde 6 173 1
#=> 222,173 deade9 3 222.173 2
#=> 5
#=> 5 c3a9e9dead
#=> 4
#=> 2 233
#=> 1 256
#=> 3 3
#=> 2112
#=> 31962
#=> 00c8 233
#=> 3
#=> é
#=> é
my $f = "char-bytes.tmp";
sub h { unpack("H*", $_[0]) }
my $p = pack("n", 0xdead); my $q = chr(200); my %h = ($p => 1);
print length($p), " ", ord($q), " ", $p eq "\xde\xad" ? 1 : 0, " ", $h{"\xde\xad"}, " ", h(scalar reverse $p), " ", length($p x 3), " ", $p =~ /(.)$/ ? ord($1) : "no", " ", index($p, "\xad"), "\n";
print join(",", map ord, split //, $p), " ", h($p . "\xe9"), " ", length($p . "\x{100}"), " ", sprintf("%vd", $p), " ", ($p =~ tr/\x80-\xff//), "\n";
open(my $o, ">", $f) or die; binmode $o; print $o "é", chr(233), $p; close $o;
print -s $f, "\n";
open(my $i, "<", $f); binmode $i; my $l = <$i>; close $i; print length($l), " ", h($l), "\n";
open($o, ">:utf8", $f); print $o "\xe9\x{100}"; close $o; print -s $f, "\n";
open($i, "<:encoding(UTF-8)", $f); $l = <$i>; print length($l), " ", ord($l), "\n"; seek $i, 0, 0; read($i, $l, 1); print length($l), " ", ord(getc $i), "\n"; close $i;
open($i, "<", $f); print read($i, $l, 3), " ", length($l), "\n"; close $i; unlink $f;
print length("é"), "é" eq "\xc3\xa9" ? 1 : 0; { use utf8; print length("é"); } print length("é"), "\n";
my $s = "\x{100}a"; { use bytes; print length($s), ord($s); } print length($s), "\n";
my $v = ''; vec($v, 1, 8) = 200; print h($v), " ", vec("\xe9", 0, 8), "\n";
my $d = <DATA>; $d =~ s{\s+\z}{}; print length($d), "\n";
print "é\n"; binmode STDOUT, ":utf8"; print "\xe9\n";
__DATA__
dä
