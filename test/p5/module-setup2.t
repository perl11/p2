#!perl
# what modules do when they are loaded, part 2
# POSIX functions, IO::File objects, exported variables, use and BEGIN before the other statements
sub t { use List::Util 'max'; max(1, 5) }
print t(), max(2, 3), "\n";
{ package P1; use POSIX 'floor'; sub f { floor(3.7) } }
use POSIX qw(strftime ceil DBL_DIG :sys_wait_h EINTR);
print strftime("%Y-%m-%d %H:%M:%S %j", 1, 2, 3, 32, 0, 126), " ", ceil(1.2), P1::f(), DBL_DIG, WEXITSTATUS(256), EINTR > 0 ? 1 : 0, "\n";
use IO::File;
my $n = "iofile$$.tmp";
my $f = IO::File->new($n, "w") or die "no $n: $!";
print $f "abc\n"; $f->print("d\n"); $f->printf("%03d\n", 5); $f->close;
my $g = IO::File->new($n);
print ref $g, "\n"; while (my $l = $g->getline) { print $l } print $g->eof ? 1 : 0, "\n"; $g->close;
my $h = IO::File->new; $h->open($n, "<") or print "fail"; print $h->getline; $h->close;
unlink $n;
print defined(IO::File->new("nonexist/x")) ? 1 : 0, "\n";
{ package Mo; our @ISA = 'Exporter'; require Exporter; our @EXPORT_OK = ('foo');
  sub foo { "foo" } sub import { my $c = shift; $c->export_to_level(1, $c, @_) } }
{ package X1; Mo->import("foo"); print foo(), "\n"; }
{ package Mp; use Exporter; our @ISA = 'Exporter'; our %EXPORT_TAGS = (a => ['x1'], b => ['y1']);
  Exporter::export_ok_tags('a'); Exporter::export_tags('b'); our (@EXPORT, @EXPORT_OK); print "@EXPORT|@EXPORT_OK\n"; }
local $ENV{PX} = 5 if 1; print $ENV{PX}, "\n";
our @q = (1, 2); { local $q[0] = 9 unless 0; print "@q\n"; }
my $new = new IO::File "nonexist/x", "r"; print defined $new ? 1 : 0, "\n";
#=> 53
#=> 2026-02-01 03:02:01 032 231511
#=> IO::File
#=> abc
#=> d
#=> 005
#=> 1
#=> abc
#=> 0
#=> foo
#=> y1|x1
#=> 5
#=> 9 2
#=> 0
