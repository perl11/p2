# list assignment: arrays and hashes after a slurpy target are empty (not undef), so a later push or store works
my (@v, @b) = (1); push @b, 3;
my ($x, @c, %h) = (1); $h{a} = 1; push @c, 2;
my (@d, %g) = (1, 2); $g{z} = 1;
print scalar(@v), " ", scalar(@b), " ", scalar(@c), " ", join(",", keys %h), " ", join(",", keys %g), " ", scalar(@d), "\n";
