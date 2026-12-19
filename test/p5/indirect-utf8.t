# indirect object syntax with non-ASCII method and class names: `nèw Àlìcè`, `nèw Àlìcè(1)`
use utf8;
package Àlìcè;
sub nèw { my $c = shift; bless { n => scalar @_ }, $c }
package main;
my $a = nèw Àlìcè;
print ref($a) eq "Àlìcè" ? "ok 1\n" : "not ok 1\n";
my $b = nèw Àlìcè(1, 2);
print $b->{n} == 2 ? "ok 2\n" : "not ok 2\n";
print $b->isa("Àlìcè") ? "ok 3\n" : "not ok 3\n";
