# unpack %N checksums, N* on short data, one-digit octal escapes, \1 in a replacement
my $x = unpack("%32B*", "\001\002\004\010\020\040\100");
print "$x\n";                                    #=> 7
$x = unpack("%32C*", "abc");
print "$x\n";                                    #=> 294
$x = unpack("%8C*", "abc");
print "$x\n";                                    #=> 38
my @a = unpack("N*", "\0\0\0\1\0\0\0\2\0");
print "@a\n";                                    #=> 1 2
print join(",", map ord, split //, "\0\1\12"), "\n";   #=> 0,1,10
my $s = "abab";
$s =~ s/(b)/<\1>/g;
print "$s\n";                                    #=> a<b>a<b>
