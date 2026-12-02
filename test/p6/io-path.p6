# IO::Path ("f".IO, $*PROGRAM) and file handles from open(): get, lines, eof, print, say, close
my $io = "a/b/c".IO;
say $io.parent ~ " " ~ $io.parent(2) ~ " " ~ $io.add("z") ~ " " ~ $io.sibling("z") ~ " " ~ $io.basename;   #=> a/b a a/b/c/z a/b/z c
say "c".IO.parent ~ " " ~ "c".IO.parent(2) ~ " " ~ "c".IO.sibling("z");   #=> . .. z
say "/a".IO.parent ~ " " ~ "/".IO.parent ~ " " ~ "a/b/".IO.parent;      #=> / / a
say "t/x.t".IO.extension ~ "|" ~ "t/x".IO.extension ~ "|";               #=> t||
say $*PROGRAM.basename;                   #=> io-path.p6
say $*PROGRAM.e;                          #=> True
say "p6-no-such-file".IO.e;               #=> False
my $f = "p6-io-path.tmp";
spurt $f, "a\nb\nc\n";
say $f.IO.lines.elems;                    #=> 3
say $f.IO.s;                              #=> 6
my $fh = open($f);
my $count = 0;
while !$fh.eof {
    my $x = $fh.get;
    $count++ if $x.defined;
}
say $count;                               #=> 3
$fh.close;
$fh = open($f);
say $fh.lines.join("|");                  #=> a|b|c
$fh.close;
$fh = open($f, :w);
$fh.print("+");
$fh.say("x");
$fh.close;
$fh = open($f, :a);
$fh.print("y");
$fh.close;
$fh = open($f, :r);
say $fh.get ~ " " ~ $fh.get;              #=> +x y
say $fh.get.defined;                      #=> False
$fh.close;
$f.IO.unlink;
say $f.IO.e;                              #=> False
try { open("p6-no-such-dir/x") };
say $! ?? "died" !! "lived";              #=> died
for "a" -> $p { say $p }                  #=> a
say 1 ~ 2 ~ 3 ~ 4 ~ 5 ~ 6 ~ 7 ~ 8 ~ 9 ~ 10 ~ 11 ~ 12;   #=> 123456789101112
