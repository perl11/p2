# | & ^ are numeric when an operand is a number, else string-wise: undef is "", a reference its stringification
my $u;
print "[", $u | "x", "] [", "x" ^ $u, "] [", substr([] | "x", 0, 1), "] [", "7" & 11, "] [", "ab" | "  ", "] [", 3 | undef, "] [", (1 == 1) | "2", "]\n";
my $n = $u; $n |= "ok"; print "$n\n";
