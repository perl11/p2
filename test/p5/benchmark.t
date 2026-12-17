#!perl
# Benchmark (p2's own module, lib: p5_builtin_mods): the parts whose output does not depend on the timing.
# Cross-checked with perl's Benchmark.
use Benchmark qw(:all);
my $t = timeit(200, sub { my $x = 1 });
print $t->iters, "\n";                                         #=> 200
print timestr($t) =~ /^\s*\d+ wallclock secs \(/ ? "ok\n" : "bad\n";   #=> ok
my $s = timeit(50, '$main::cnt = 1');
print $s->iters, "\n";                                         #=> 50
my $r = { a => timeit(20, sub { 1 }), b => timeit(20, sub { 2 }) };
print join(",", sort keys %$r), " ", $r->{a}->iters, "\n";     #=> a,b 20
my $d = timediff(Benchmark->new, Benchmark->new);
print $d->iters, " ", ref($d), "\n";                           #=> 0 Benchmark
my $rows = cmpthese($r, 'none');
print scalar(@$rows), " $rows->[0][1]\n";                      #=> 3 Rate
my $c = countit(0.1, sub { my $s = 0; $s += $_ for 1 .. 100; $s });   # a body with measurable time: perl's countit with sub { 1 } printed nothing on CI hosts
print $c->iters > 0 ? "ok\n" : "bad\n";                        #=> ok
