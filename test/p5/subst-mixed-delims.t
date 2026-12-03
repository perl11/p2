# s<PAT>'REPL' (literal replacement), s{PAT}/REPL/, =~ do { qr// }, sub (x) illegal prototype
my $b = 'cd'; my $a;
($a = 'abcdef') =~ s<(b${b}e)>'\n$1';
print "$1 $a\n";                        #=> bcde a\n$1f
my $s = "abc"; $s =~ s{b}/X/;
print "$s\n";                           #=> aXc
$s =~ s(X) (y)g;
print "$s\n";                           #=> ayc
print "m\n" if "a" =~ do { my $p = "a"; qr/$p/ };   #=> m
no warnings;
my $f = sub (x) { 7 };
print $f->(), "\n";                     #=> 7
