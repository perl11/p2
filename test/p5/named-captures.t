# %- (all the groups of each name), duplicate group names, $- {name}; %+ is the leftmost set one
if ('1234' =~ /(?<A>1)(?<B>2)(?<A>3)(?<B>4)/) {
    my @res;
    foreach my $name (sort keys(%-)) {
        my $ary = $- {$name};
        foreach my $idx (0 .. $#$ary) { push @res, "$name:$idx:$ary->[$idx]"; }
    }
    print "@res\n";                                #=> A:0:1 A:1:3 B:0:2 B:1:4
    print "$+{A} $+{B}\n";                         #=> 1 2
}
"ac" =~ /(?<un>a)(?<deux>b)?/;
print join(",", sort keys %-), "\n";              #=> deux,un
print join(",", sort keys %+), "\n";              #=> un
