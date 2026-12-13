#!perl
# x with a boolean count: true is 1, false 0 (string and list repeat). Cross-checked with perl.
print "ok" x !!1, "|", "n" x !1, "|", scalar(my @l = (1, 2) x !!1), "\n"; #=> ok||2
print "a" x (1 == 1), "\n"; #=> a
