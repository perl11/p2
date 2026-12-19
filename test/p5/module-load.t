# module loading like perl 5: a missing module dies, a failing BEGIN of a module fails the require,
# the bundled Carp/Cwd/Time::HiRes, CORE:: names, =~ precedence, methods defined later in a block
use strict;
use warnings;

# a missing module dies (perl's message), $! is ENOENT
my $ok = eval { require No::Such::Mod; 1 };
print $ok ? "loaded\n" : ($@ =~ m{^Can't locate No/Such/Mod\.pm in \@INC \(you may need to install the No::Such::Mod module\)} ? "missing ok\n" : "bad: $@");
eval "use No::Such::Other; 1" or print $@ =~ /^Can't locate No\/Such\/Other\.pm/ ? "use missing ok\n" : "bad: $@";
eval "no No::Such::Third; 1" or print $@ =~ /^Can't locate No\/Such\/Third\.pm/ ? "no missing ok\n" : "bad: $@";

# a BEGIN block of a module that dies: the require dies with it, an eval catches it
my $dir = "p2-modload-$$"; # relative: native Windows has no /tmp
mkdir $dir;
open my $fh, '>', "$dir/P2BadMod.pm" or die "open: $!";
print $fh "package P2BadMod;\nBEGIN { die \"boom\\n\" }\n1;\n";
close $fh;
unshift @INC, $dir;
$ok = eval { require P2BadMod; 1 };
(my $err = $@) =~ s/\Q$dir\E/DIR/g;
$err =~ s/\Q$0\E/SCRIPT/g;
print $ok ? "loaded\n" : "E: $err";
unlink "$dir/P2BadMod.pm";
rmdir $dir;

# use VERSION / require VERSION
eval "use 5.006; 1" and print "use version ok\n";
eval { require 5.006; 1 } and print "require version ok\n";

# bundled modules
use Carp qw(croak carp);
sub thrower { croak "bad arg" }
eval { thrower() };
print $@ =~ /^bad arg at / ? "croak ok\n" : "bad: $@";
use Cwd qw(getcwd);
print defined(getcwd()) && length(getcwd()) ? "cwd ok\n" : "no cwd\n";
use Time::HiRes ();
my $t = Time::HiRes::time();
print $t > 1000000000 ? "hires ok\n" : "bad time $t\n";

# CORE:: names
print CORE::length("abcd"), " ", CORE::join("-", 1, 2), "\n";

# =~ binds tighter than + and *
my $f = "a!b";
my $x = 0 + $f =~ s/!//;
print "$x $f\n";
my $g = "ab";
print 1 + $g =~ /b/, " ", 2 * $g =~ tr/a//, " ", 1 + 2 * 3, "\n";

# a method defined after its use in the same block (perl defines subs at compile time)
{
    tie my %h, 'LaterTie';
    $h{a} = 1;
    print "tied: ", (tied %h ? "yes" : "no"), " $h{a}\n";
    LaterPkg->hello;
    package LaterTie;
    sub TIEHASH { bless {}, shift }
    sub STORE { $_[0]{$_[1]} = $_[2] * 10 }
    sub FETCH { $_[0]{$_[1]} }
    package LaterPkg;
    sub hello { print "hello from LaterPkg\n" }
}

# &Pkg::name; passes the current @_
sub Other::show { print "args: @_\n" }
sub fwd { &Other::show; }
fwd(1, 2, 3);
