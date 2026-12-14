#!perl
# The exit code of an uncaught die: $! (errno), else $? >> 8, else 255. Cross-checked with perl.
for my $c ('die', '$! = 1; die', '$! = 0; $? = 256; die', '$! = 128; $? = 256; die', '$? = 512; die', 'eval { die }; exit 0') {
  system(qq{$^X -e '$c'});
  print $? >> 8, "\n";
}
#=> 255
#=> 1
#=> 1
#=> 128
#=> 2
#=> 0
