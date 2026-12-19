#!perl
# p2-only: uses p2 extensions or p2 semantics that differ from perl; not cross-checked
# p2-specific regression test: 'package Foo::Bar;', 'use Module' of a missing
# module (dies like perl) and punctuation special variables such as $|,
# compared by test/runtests.sh -p5.
use vars qw($x);
use strict;
eval "use Foo::Bar; 1"; say $@ =~ /^Can't locate Foo\/Bar.pm in \@INC/ ? "missing" : "loaded"; #=> missing
$| = 1;
package Foo::Bar;
say "after package"; #=> after package
package Other { say "in block"; } #=> in block
say "done"; #=> done
sub fwd;
SKIP: { say "in label"; } #=> in label
$::g = 3; $Foo::h = 4;
say $::g + $Foo::h; #=> 7
say ord "A" == 65 ? "ascii" : "other"; #=> ascii
