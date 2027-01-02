#!perl
# what modules do when they are loaded
# element defaults, a list of undef targets, use parent, sysopen, user and group databases
$ENV{P2_T1} ||= "a"; $ENV{P2_T1} ||= "b"; $ENV{P2_T2} //= "c";
print "$ENV{P2_T1}$ENV{P2_T2}\n";
sub f { (undef) = shift; return "f@_" }
print f(1, 2), "\n";
{ package Par; sub new { bless {}, shift } sub hi { "hi " . ref shift } }
{ package Kid; BEGIN { $INC{"Par.pm"} = 1 } use parent "Par"; }
{ package Kid2; use parent -norequire, "Par"; }
print Kid->new->hi, " ", Kid2->new->hi, " @Kid::ISA\n";
eval 'package Kid3; use parent "No::Such::Module"; 1' or print $@ =~ /^Can't locate No\/Such\/Module.pm in \@INC/ ? "ok\n" : "no: $@\n";
use Fcntl;
my $n = "sysopen$$.tmp";
sysopen(my $fh, $n, O_CREAT | O_EXCL | O_RDWR, 0600) or die "sysopen: $!";
print $fh "abc\n";
close $fh;
print -s $n, "\n";
print sysopen(my $g, $n, O_CREAT | O_EXCL | O_RDWR) ? "again" : "exists", "\n";
unlink $n;
use File::Temp qw(tempfile);
my ($t, $tn) = tempfile(UNLINK => 1);
print $t "12345";
close $t;
print -s $tn, "\n";
unlink $tn;
my $d = File::Temp->newdir;
print -d "$d" ? 1 : 0, "\n";
#=> ac
#=> f2
#=> hi Kid hi Kid2 Par
#=> ok
#=> 4
#=> exists
#=> 5
#=> 1
