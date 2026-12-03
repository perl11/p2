# for over an integer range or ^N counts without building the list
my $s = 0; for 1..10 -> $i { $s += $i }; say $s;   #=> 55
$s = 0; for ^5 { $s += $_ }; say $s;               #=> 10
for 'a'..'c' -> $c { print $c }; say "";           #=> abc
for 3..1 { say "never" }
my @f; for 1.5..3 { @f.push($_) }; say @f.join(",");  #=> 1.5,2.5
my $n = 0; for 1..20_000_000 { $n++; last if $_ >= 1_000 }; say $n; #=> 1000
for 1..4 -> $a, $b { print "$a$b" }; say "";       #=> 1234
for 1..5 { next if $_ %% 2; print $_ }; say "";    #=> 135
