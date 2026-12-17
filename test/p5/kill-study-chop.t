# kill SIGNAL, LIST (numbers, names, lists), study, chop/chomp of an assignment (chops its variable). Cross-checked with perl.
print kill(0, $$) ? "alive" : "dead", "\n";
print kill(0, $$, $$), " ", kill(0, 999999), "\n";
my @pids = ($$, $$); print kill(0, @pids), "\n";
print kill 0, $$; print "\n";
print kill("SIGZERO" =~ /ZERO/ ? 0 : 1, $$), "\n";
eval { kill("BOGUS", $$) }; print $@ =~ /^Unrecognized signal name "BOGUS"/ ? "unrecognized\n" : "no: $@\n";
my $s = "abc"; print study($s), "\n";
my $x = "ab"; my $c = chop($x .= "c"); print "$c $x\n";
my $y = "ab"; my $n = chomp($y .= "\n"); print "$n [", length($y), "]\n";
my $z = "xy"; print ord(chop($z .= "\303\277")), "\n";
my $w = "pq"; chop($w); print "$w\n";
