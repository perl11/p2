#!perl
# Unicode identifiers as bareword file handles and attribute names. Cross-checked with perl.
use utf8;
my $f = "uni-fh-attr.tmp";
open(Ạ, '>', $f) or die; print Ạ "one\ntwo\n"; close Ạ;
open ᕝ, '<', $f or die; my $l = <ᕝ>; chomp $l; print "$l\n";   #=> one
my @rest = <ᕝ>; print scalar(@rest), "\n";                       #=> 1
close ᕝ; unlink $f;
sub MODIFY_SCALAR_ATTRIBUTES { () }
sub MODIFY_ARRAY_ATTRIBUTES { () }
my ($c, @g) : テa퐅Š = qw[jibber jabber joo];
print "$c @g\n";                                                  #=> jibber jabber joo
sub MODIFY_CODE_ATTRIBUTES { () }
sub f : ᕘb { 3 }
print f(), "\n";                                                  #=> 3
