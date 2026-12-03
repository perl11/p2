# chained element assignments: $h{a}{m} = $h{b}{m} = v
my %w;
$w{U}{m} = $w{P}{m} = sub { 1 };
print ref($w{U}{m}), ref($w{P}{m}), "\n";      #=> CODECODE
my %h;
$h{a}{x} = $h{b}{y} = 5;
print "$h{a}{x} $h{b}{y}\n";                   #=> 5 5
my $r = {};
$r->{a} = $r->{b} = 3;
print "$r->{a}$r->{b}\n";                      #=> 33
