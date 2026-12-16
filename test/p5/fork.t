#!perl
# fork, waitpid, wait (fork returned undef: only the child branch ran, in the one process)
print "pre ";
my $p = fork;
if ($p) {
  my $r = waitpid($p, 0);
  print "parent ", ($r == $p ? "ok" : "bad"), " ", $? >> 8, "\n";   #=> pre parent ok 3
} else { exit 3 }
$p = fork;
exit 0 unless $p;
print wait() == $p ? "wait ok\n" : "wait bad\n";   #=> wait ok
print wait(), "\n";                                #=> -1
