# open(FH, "cmd |") returns the child pid; kill of a non-numeric pid dies (a handle never becomes 0, the process group). Cross-checked with perl.
my $pid = open(F, "sleep 3 |") or die "open: $!";
print $pid =~ /^\d+$/ && $pid != $$ ? "pid ok\n" : "pid bad [$pid]\n";
print kill(0, $pid), "\n";
print kill("TERM", $pid), "\n";
close F; print $? & 127, "\n";
my $p2 = open(my $w, "| cat >/dev/null") or die; print $p2 > 0 ? "wpid ok\n" : "wpid bad\n"; print $w "x\n"; close $w; print "$?\n";
open(R, "echo hi; exit 3 |") or die; my $l = <R>; close R; print "$l", $? >> 8, "\n";
open(my $f, "<", "/dev/null") or die; print ref(\$f) ? "fh\n" : "";
eval { kill 0, $f }; print $@ =~ /^Can't kill a non-numeric process ID/ ? "non-numeric\n" : "no: $@\n";
eval { kill 0, "abc" }; print $@ =~ /^Can't kill a non-numeric/ ? "non-numeric\n" : "no: $@\n";
print kill(0, " $$ "), "\n";
