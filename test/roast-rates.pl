#!/usr/bin/env perl
# Pass rates of the spec test corpora test/roast5 (perl 5) and test/roast6 (Raku), as in README.md.
#
# usage: perl test/roast-rates.pl [-j N] [-t SECS] [-p BIN] [-o FILE] [5] [6]
#
# -o FILE: the scores of each file ("rc plan ok notok full file", sorted), to diff two runs for regressions.
#
# Runs every .t file once (roast5 from inside test/roast5 with the test.pl links of
# test/roast5.sh, roast6 with -6) and prints a markdown table per corpus: files that exit 0,
# files that pass fully (exit 0, every planned test ok), and the ok tests of all planned ones.
# Only the first plan line and top-level ok / not ok lines count (subtests are indented). The
# planned tests include those of files that stop early. Run it from the repo root.
use strict;
use warnings;
use Cwd qw(getcwd abs_path);
use File::Find;
use Getopt::Std;
use POSIX ();

my %o;
getopts('j:t:p:o:', \%o) or die "usage: $0 [-j N] [-t SECS] [-p BIN] [-o FILE] [5] [6]\n";
my $jobs = $o{j} || 8;
my $secs = $o{t} || 30;
my $root = getcwd;
my $p2 = abs_path($o{p} || 'bin/p2');
my @corpora = @ARGV ? @ARGV : (5, 6);

my $MAXPLAN = 1_000_000;

# one file: "rc plan ok notok" (rc 124 on timeout)
sub score {
  my ($corpus, $f) = @_;
  my $cmd = $corpus == 5
    ? "cd test/roast5 && timeout $secs '$p2' '" . substr($f, length 'test/roast5/') . "'"
    : "timeout $secs '$p2' -6 '$f'";
  my $out = `$cmd 2>/dev/null </dev/null`;
  my $rc = $? >> 8;
  my ($plan, $ok, $nok, $seen, $skipall) = (0, 0, 0, 0, 0);
  for (split /\n/, $out) {
    if (!$seen && /^1\.\.(\d+)/) { ($plan, $seen) = ($1, 1); $skipall = /SKIP/ ? 1 : 0 }
    elsif (/^not ok\b/) { $nok++ }
    elsif (/^ok\b/) { $ok++ }
  }
  # a garbage plan (a file whose plan argument is misread prints e.g. 1..2026045912) would swamp the totals: it
  # counts as no plan and is reported
  if ($plan > $MAXPLAN) { warn "roast-rates: $f: absurd plan 1..$plan ignored\n"; $plan = 0 }
  my $full = ($rc == 0 && !$nok && (($plan && $ok == $plan) || $skipall)) ? 1 : 0;
  return "$rc $plan $ok $nok $full";
}

sub pct { my ($n, $d) = @_; $d ? sprintf("%.1f%%", 100 * $n / $d) : '-' }

# the tests write temporary files into their working directory (test/roast5, the root for roast6) and do not
# always remove them: the untracked files that are new after the run are removed
sub untracked {
  my ($dir, $top) = @_;
  local $/ = "\0";
  open my $g, '-|', 'git', '-C', $dir, 'ls-files', '--others', '--exclude-standard', '-z', '.' or return ();
  my @f = map { chomp; "$dir/$_" } <$g>;
  close $g;
  @f = grep { !m{^\Q$dir\E/.*/} } @f if $top; # the root: only its own files, not those of the tree below
  return grep { -f $_ || -l $_ } @f;
}
my %before = map { $_ => 1 } untracked('test/roast5'), untracked('.', 1);
my @links;
sub cleanup {
  unlink @links;
  @links = ();
  unlink grep { !$before{$_} } untracked('test/roast5'), untracked('.', 1);
}
$SIG{INT} = $SIG{TERM} = sub { cleanup(); exit 1 };

if (grep { $_ == 5 } @corpora) { # what test/roast5.sh links: the tests require ./test.pl, TEST, t/test.pl
  for (['test.pl', "$root/test/p5/test.pl"], ['TEST', "$root/test/p5/test.pl"], ['t', '.']) {
    my $path = "test/roast5/$_->[0]";
    next if -e $path || -l $path;
    symlink($_->[1], $path) or die "symlink $path: $!\n";
    push @links, $path;
  }
}

print "| corpus | files | exit 0 | files passing | tests ok / planned |\n|---|---|---|---|---|\n";
for my $corpus (@corpora) {
  my @files;
  find({ wanted => sub { push @files, $File::Find::name if /\.t\z/ && -f $_ },
         preprocess => sub { grep { !($File::Find::dir eq 'test/roast5' && $_ eq 't') } @_ } },
       "test/roast$corpus");
  @files = sort @files;
  # $jobs forked workers, each scores every $jobs-th file and writes its lines to a pipe
  my @pipes;
  for my $w (0 .. $jobs - 1) {
    pipe(my $r, my $wr) or die "pipe: $!\n";
    my $pid = fork // die "fork: $!\n";
    if (!$pid) {
      close $r;
      for (my $i = $w; $i < @files; $i += $jobs) { print $wr score($corpus, $files[$i]), " $files[$i]\n" }
      close $wr;
      POSIX::_exit(0); # not exit: END would remove the links of the parent
    }
    close $wr;
    push @pipes, $r;
  }
  my ($n, $ex0, $full, $plan, $ok) = (scalar @files, 0, 0, 0, 0);
  my @lines;
  for my $r (@pipes) {
    while (<$r>) {
      push @lines, $_;
      my ($rc, $p, $k, undef, $f) = split;
      $ex0++ if $rc == 0;
      $full += $f;
      $plan += $p;
      $ok += $k;
    }
    close $r;
  }
  1 while wait != -1;
  if ($o{o}) {
    open my $out, '>', $o{o} . (@corpora > 1 ? ".$corpus" : '') or die "$o{o}: $!\n";
    print $out sort { (split ' ', $a)[5] cmp (split ' ', $b)[5] } @lines;
    close $out;
  }
  my $name = $corpus == 5 ? 'roast5 (perl 5)' : 'roast6 (Raku)';
  printf "| %s | %d | %d (%s) | %d (%s) | %d / %d (%s) |\n",
    $name, $n, $ex0, pct($ex0, $n), $full, pct($full, $n), $ok, $plan, pct($ok, $plan);
}
END { cleanup() }
