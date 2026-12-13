#!perl
# %h = EXPR evaluates EXPR in list context: a m//g match gives all its groups, unpack all its values.
# Cross-checked with perl.
my $str = "x=1,y=2";
my %kv = $str =~ /(\w)=(\d)/g;
print join(",", map {"$_$kv{$_}"} sort keys %kv), "\n"; #=> x1,y2
my %u = unpack("A1 A1", "kv"); print join(",", %u), "\n"; #=> k,v
sub f { return (a => 1) } my %g = f(); print "$g{a}\n"; #=> 1
