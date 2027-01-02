#!perl
# constructs of CPAN modules, part 3
# conditions and localized globs of CPAN modules
for my $f ("a.pm", "b") { my $g = $f; next unless ($g) = ($g =~ /^(\w+)\.pm$/); print "$g\n" }
my ($x, $y); print "n" unless ($x, $y) = (); print "y" if ($x) = (0); print "$x\n";
sub gl { local (*A, *B) = @_; return scalar(@A) . scalar(@B) } my @p = (1, 2); my @q = (3); print gl(\@p, \@q), "\n";
sub pk { my %p = (@_ && ref $_[0] eq 'HASH') ? %{(shift)} : (); join ",", %p } print pk({ a => 1 }), pk(), "\n";
sub not_run { my %c = (a => 1); my $o = `echo \"$c{a}\"
  echo 2`; $o } # cmd.exe runs the first line only
sub hd { my $z = 1;
  return <<'FRAG';
it's a "frag
FRAG
}
print hd();
use File::Spec::Functions qw(abs2rel); print abs2rel("/a/b/c", "/a/d"), "\n";
print join("/", ((map { ".." } 1), ("b", "c"))), " ", scalar(@{[(1, (2, 3)), 4]}), "\n"; my @nl = ((1, 2), (3, (4, 5))); print scalar(@nl), "\n";
#=> a
#=> ny0
#=> 21
#=> a,1
#=> it's a "frag
#=> ../b/c
#=> ../b/c 4
#=> 5
