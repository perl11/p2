#!perl
# methods of file handles, File::Copy, a list assignment as an operand
use File::Copy; use File::Spec;
my $f = "tmp_fhm_$$";
open(my $h, ">", $f) or die; $h->autoflush(1); $h->print("a", "b", "\n"); $h->printf("%d-%s\n", 3, "x"); $h->say("z"); print $h->opened ? 1 : 0, "\n"; $h->close;
open($h, "<", $f) or die; print $h->getline; print $h->getlines; print $h->eof ? 1 : 0, "\n"; $h->seek(0, 0); print $h->tell, $h->getc, "\n"; $h->close;
STDOUT->autoflush(1); STDOUT->printf("%03d\n", 7); (\*STDOUT)->print("ref\n");
copy($f, "$f.2") or print "copy: $!\n"; print -s "$f.2", "\n"; move("$f.2", "$f.3"); print -e "$f.2" ? 1 : 0, -e "$f.3" ? 1 : 0, "\n";
unlink $f, "$f.3";
my ($x, $y);
print "$x$y\n" if 1 && (($x, $y) = (3, 4, 5)[1, 2]) && $y;
print((($x) = ()) ? "some\n" : "none\n");
print File::Spec->catdir("a", "b") eq File::Spec->canonpath("a/b") ? 1 : 0, "\n";
{ use File::Copy qw(cp mv); my $d = "tmp_fhd_$$"; mkdir $d; open(my $o, ">", $f) or die; binmode $o; print $o join("", map { chr } 0 .. 255) x 300; close $o;
  print cp($f, $d), " ", -s "$d/$f", " "; print mv("$d/$f", "$f.4"), " ", -e "$d/$f" ? 1 : 0, "\n";
  open(my $i, "<", "$f.4") or die; binmode $i; open(my $p, ">", "$f.5") or die; binmode $p; print copy($i, $p), " "; close $p; close $i; print -s "$f.5", "\n";
  print copy("$d/none", "$f.6") ? 1 : 0, $! ? 1 : 0, "\n"; eval { copy("x") }; print $@ =~ /^Usage: copy/ ? 1 : 0, "\n"; unlink $f, "$f.4", "$f.5"; rmdir $d; }
#=> 1
#=> ab
#=> 3-x
#=> z
#=> 1
#=> 0a
#=> 007
#=> ref
#=> 9
#=> 01
#=> 45
#=> none
#=> 1
#=> 1 76800 1 0
#=> 1 76800
#=> 01
#=> 1
