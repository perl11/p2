#!perl
# the -n / -p / -i[ext] / -e switches of the interpreter ($^X), checked through the shell
my $f = "cmdline-np.tmp";
open(my $o, '>', $f) or die; print $o "foo a\nfoo b\n"; close $o;
my $r = readpipe("$^X -ne 'print if /a/' $f");
print $r;                                 #=> foo a
$r = readpipe("$^X -pe 's/foo/bar/' $f");
print join("|", split(/\n/, $r)), "\n";   #=> bar a|bar b
system("$^X -pi.bak -e 's/foo/baz/' $f");
$r = readpipe("cat $f $f.bak");
print join("|", split(/\n/, $r)), "\n";   #=> baz a|baz b|foo a|foo b
$r = readpipe("$^X -e 'print qq(\@ARGV\\n)' x y");
print $r;                                 #=> x y
open($o, '>', $f) or die; print $o "a:b c\nd:e f\n"; close $o;
$r = `$^X -F: -lane 'print \$F[1]' $f`;
print join("|", split(/\n/, $r)), "\n";        #=> b c|e f
$r = qx{$^X -lane 'print \$F[1]' $f};
print join("|", split(/\n/, $r)), "\n";        #=> c|f
$r = `$^X -0777 -ne 'print length(\$_)' $f`;
print $r, "\n";                                #=> 12
$r = `$^X -lpe '\$_ .= "!"' $f`;
print join("|", split(/\n/, $r)), "\n";        #=> a:b c!|d:e f!
my @l = `cat $f`;
print scalar(@l), "\n";                        #=> 2
open($o, '>', $f) or die; print $o "BEGIN { print qq(b1\\n) } CHECK { print qq(b2\\n) } INIT { print qq(b3\\n) } print qq(b4\\n); END { print qq(b5\\n) }\n"; close $o;
$r = `$^X -c $f 2>&1`;
print join("|", sort split(/\n/, $r)), "\n";   #=> b1|b2|cmdline-np.tmp syntax OK
$r = `printf 'x\\0y\\0' | $^X -0 -l -pe 1`;
print length($r), "\n";                        #=> 4
$r = `$^X -e '#!perl -G' 2>&1`; print $r;           #=> Unrecognized switch: -G  (-h will show valid options) at -e line 1.
$r = `$^X -e '#!perl -l
print 7'`; print "[$r]\n";                       #=> [7
#=> ]
$r = `$^X -e 'BEGIN { die "phooey\\n" }' 2>&1`; print $r;   #=> phooey
#=> BEGIN failed--compilation aborted at -e line 1.
unlink($f); unlink("$f.bak");
