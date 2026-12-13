# qw( ) with nested brackets and escapes, @$r = LIST in place, (a, => b), $x = $ENV{k} = v,
# =~ s///r . STR, $r = *{"name"} = VALUE, local $Pkg::{name} = sub
print join("|", qw( a (b c) )), "\n";                #=> a|(b|c)
print join("|", qw{ a {b} c }, qw[ [d] ]), "\n";     #=> a|{b}|c|[d]
print join("|", qw( a\) b \\c d\e ), qw/x\/y/), "\n"; #=> a)|b|\c|d\e|x/y
my $r = [1]; my $s = $r;
@$r = (3, 4);
print "@$s ", scalar(@$r), "\n";                     #=> 3 4 2
@{$r} = (0, @$r);
print "@$s\n";                                       #=> 0 3 4
@$r = ();
print scalar(@$s), "\n";                             #=> 0
@$r = 7;
print "@$s\n";                                       #=> 7
my %h; @{$h{k}} = (5, 6);
print "@{$h{k}}\n";                                  #=> 5 6
sub ext { my ($ob, $sz) = @_; return @$ob = $sz; }
ext($r, 9);
print "@$s\n";                                       #=> 9
my @d = ("a", => "b");
print scalar(@d), "@d\n";                            #=> 2a b
my $f = $ENV{P2_ROAST_FORMS} = 3;
print "$f $ENV{P2_ROAST_FORMS}\n";                   #=> 3 3
my $m = "a::b";
print $m =~ s|::|/|gr . ".pm", "\n";                 #=> a/b.pm
sub oonk { 7 }
my $g = *{"awk"} = \&{"oonk"};                       # $g: a CODE ref in perl 5.42, the glob in older perls
print awk(), "\n";                                   #=> 7
package Other; sub f1 { "f1" } package main;
{ local $Other::{"f1"} = sub { "h1" }; print Other::f1(), "\n"; }   #=> h1
print Other::f1(), "\n";                             #=> f1
# a sub defined by a glob assignment inside a sub is seen by other subs; \\&f before f's definition
sub defy { *X::y = sub { 9 + ($_[0] || 0) } }
sub usey { my $r = \&X::y; print X::y(), " ", $r->(1), " ", ref($r), "\n" }
defy(); usey();                                      #=> 9 10 CODE
my $rr = \\&late;
print ref($rr), " ", $$rr->("GOOD"), "\n";           #=> REF good
sub late { lc shift }
package Other; sub f2 { "f2" }
{ local @Other::{qw/ f1 f2 /} = (sub { "j1" }, sub { "j2" }); print f1(), f2(), "\n"; }   #=> j1j2
print f1(), f2(), "\n";                              #=> f1f2
package main;
# `for my $a` ends with its loop: a later sort block reads the globals $a and $b
for my $a ("x") { my $f = sub { $a }; print $f->() } print "\n";   #=> x
print join(" ", sort { $a <=> $b } (3, 1, 2)), "\n"; #=> 1 2 3
# local $Pkg::{name}; / local @Pkg::{NAMES};, local @{"name"}, local *@, <a b> word globs
package F; sub foo { 1 } sub bar { 2 }
{ local $F::{foo}; print defined(&F::foo) ? "d" : "u"; } print foo(), "\n";        #=> u1
{ local @F::{qw(bar)}; print defined(&F::bar) ? "d" : "u"; } print bar(), "\n";    #=> u2
package main;
@nug = (1, 2);
{ local @{"nug"}; print scalar(@nug), " "; } print "@nug\n";                       #=> 0 1 2
$@ = "x"; { local *@; print "[$@]"; } print "[$@]\n";                              #=> [][x]
my @w = <bar baz>; print "@w\n";                                                   #=> bar baz
# local through a reference dies; local @{name} is @name
@la = (1, 2); my $lr = \@la;
eval { local @$lr; }; print $@ =~ /^Can't localize through a reference/ ? "died" : "no", "\n";   #=> died
{ local @{la}; print scalar(@la), " "; } print "@la\n";                            #=> 0 1 2
# a bareword handle opened inside a sub is the global handle
sub openfh { open(RFH, "<", $0) || die "open: $!" }
openfh(); my $first = <RFH>; print close(RFH) ? "closed" : "not closed", " ", length($first) > 0 ? 1 : 0, "\n";   #=> closed 1
# in-memory files: open(FH, MODE, \$buf); read(FH, my $buf, N)
my $ms = "ab\ncd\n"; open my $mfh, "<", \$ms or die "no"; my @ml = <$mfh>; print scalar(@ml), "\n";   #=> 2
open my $mg, "<", \"xy" or die "n2"; read($mg, my $mb, 10) or die "nr"; print "$mb\n";            #=> xy
my $mbuf = ""; open my $mo, ">", \$mbuf; print $mo "hi"; print "[$mbuf]"; print $mo " there"; close $mo; print "[$mbuf]\n";   #=> [hi][hi there]
open $mo, ">>", \$mbuf; print $mo "!"; close $mo; print "$mbuf\n";                               #=> hi there!
# $/ = 3 (a number), $/ = \2 (records); open(our $fh, ..)
my $rsd = "1\n123\n4567"; open our $rfh, "<", \$rsd or die "rs"; my @rsr;
{ local $/ = 3; push @rsr, scalar <$rfh>; local $/ = \2; push @rsr, scalar <$rfh>; }
print join("|", map { s/\n/N/gr } @rsr), "\n";      #=> 1N123|N4
# ($a, @b) = 1..N, my ($x) = (5..9), \&f(ARGS) is a reference to the value of the call
my ($ra, @rb) = 1..4; my ($rx) = (5..9); print "$ra @rb $rx\n";               #=> 1 2 3 4 5
sub rcall { $_[0] } my $rv = 3; my $rr2 = [\&rcall(\$rv)]; print ref($rr2->[0]), " ", ref(\&rcall), "\n";   #=> REF CODE
# times: four CPU second counts (also in a program with @_ subs, where call sites are padded)
my @tms = times; print scalar(@tms), " ", ($tms[0] >= 0 ? "ok" : "no"), "\n";   #=> 4 ok
# [gmtime(T)] is the 9 element list; [f()] of a sub returning an array reference keeps the reference
my $gt = [gmtime(0)]; sub aref2 { [1, 2] } my $ag = [aref2()]; print scalar(@$gt), " ", ref($ag->[0]), "\n";   #=> 9 ARRAY
# "@{[ LIST ]}" in a program that mentions %ENV / %SIG
my $envh = $ENV{HOME}; print "@{[ 1, 2 ]}\n";        #=> 1 2
# list arguments of a method call are spread; File::Spec without a File/Spec.pm in @INC
package Cnt; sub n { my $s = shift; scalar(@_) } package main;
my @margs = (1, 2, 3); print Cnt->n(@margs), Cnt->n(qw(a b)), Cnt->n(@margs, 4), "\n";   #=> 324
require File::Spec; print File::Spec->catfile('a', 'b', 'c.t'), " ", File::Spec->catdir(qw(x y)), " ", File::Spec->canonpath("./a//b/"), "\n";   #=> a/b/c.t x/y a/b
# STMT while <FH> sets $_; a slurp at the end of a file is undef
open(my $rfh, '<', \"r1\nr2\n"); my $rl = ''; $rl .= $_ while <$rfh>; print length($rl), "\n";   #=> 6
{ local $/; open(my $nfh, '<', $0); my $all = <$nfh>; my $more = <$nfh>; print defined($more) ? "d" : "u", "\n"; }   #=> u
# formats: format NAME = .. . and write; formline and $^A
our $fmtv = 'ab'; my $fmtn = 3.14159;
format FMTA =
@<<< @>>> @##.## ^<<<<
$fmtv, 'cd', $fmtn, $fmtv
.
$~ = 'FMTA'; write;   #=> ab     cd   3.14 ab
print "[$fmtv]\n";   #=> []
$^A = ''; formline('@>>> @###.', 'x', 7); print "[$^A]\n";   #=> [   x    7.]
# `f LIST and X`: the word operators end the arguments of a call without parentheses
sub lo { print "[@_]"; 1 } lo 1, 2 and print "x\n";   #=> [1 2]x
# @$r in a condition is its length
my $er = []; print @$er ? "full" : "empty", "\n";   #=> empty
print "none\n" unless @$er;   #=> none
# a \' in a single quoted string before a heredoc with an apostrophe
my $sq = 'a\'s'; my $hd = <<EOT;
it's
EOT
print $hd;   #=> it's
# do FILE returns the last value; an @INC code hook can supply the code
{ my $df = "roastforms_do_$$.pl"; open(my $dfh, '>', $df) or die; print $dfh "6 * 7;\n"; close $dfh;
  my $dv = do "./$df"; unlink $df; print "$dv\n"; }   #=> 42
{ my $hc = '40 + 2'; local @INC = (sub { return unless $_[1] eq 'Virt/X.pl'; open my $hfh, '<', \$hc; $hfh }, @INC);
  print do('Virt/X.pl'), "\n"; }   #=> 42
# open "NAME", ..: a string names the handle; do $fh through an @INC hook that returns the handle
{ open "RF12", "<", \"line12\n" or die; my $l = <RF12>; print $l; }   #=> line12
{ local @INC = (sub { ref $_[1] ? $_[1] : () }, @INC); open my $dfh2, "<", \'5 + 5;'; print do($dfh2), "\n"; }   #=> 10
# "a${name}b" and "${1}" interpolate; map over `my (..) = LIST` maps the declared list; an assignment in a value list
my $intp = "x"; "q7" =~ /(\d)/; print "a${intp}b ${1}\n";   #=> axb 7
my @mapl = map { $_ . "!" } my ($mq, $mr) = ("a", "b"); print "@mapl\n";   #=> a! b!
my $slv = (5, $intp = "y")[0]; print "$slv $intp\n";   #=> 5 y
# *NAME{FORMAT}, *OTHER = *NAME{FORMAT}; $~ belongs to the selected handle
format FMTB =
b @<<
"ok"
.
$^A = ''; *FMTC = *FMTB{FORMAT}; { local $~ = 'FMTC'; write; }   #=> b ok
# a NUL byte in program text (an eval of "q(a\0b)")
my $nulb = "\0"; my $nulv = eval "q(a${nulb}b)"; print length($nulv), "\n";   #=> 3
my $lax; my @lal = (1, $lax = 5); print "$lax @lal\n";   #=> 5 1 5
# $s =~ NUMBER; a # comment on a format argument line
my $numm = "ok 12"; print(($numm =~ 12 ? "y" : "n"), ($numm =~ 13 ? "y" : "n"), "\n");   #=> yn
format FMTD =
@<<
"cm" # a comment
.
$^A = ''; { local $~ = 'FMTD'; write; }   #=> cm
sub gxa { "g@_" } sub gxb { goto &gxa } print gxb(1, 2), "\n";   #=> g1 2
{ package GXP; sub h { "h@_" } my $hn = 'h'; sub k { goto &$hn } sub kq { goto &GXP::h } } print GXP::k(3), GXP::kq(4), "\n";   #=> h3h4
sub gxd { die @_ } eval { gxd("x", "y\n") }; print $@;   #=> xy
use Fcntl qw(:mode :seek); print S_IMODE(0100644), " ", SEEK_END, " ", Fcntl::S_IMODE(0755), " ", (S_ISDIR(040755) ? 1 : 0), "\n";   #=> 420 2 493 1
use feature 'current_sub';
sub cursf { return 7 if @_; __SUB__ } print ref(cursf()), " ", (cursf() == \&cursf ? 1 : 0), " ", cursf()->(1), "\n";   #=> CODE 1 7
my @cursubs; for my $x (1..3) { push @cursubs, sub { return $x if @_; __SUB__ } } print $cursubs[0]->()->(0), $cursubs[2]->()->(0), "\n";   #=> 13
sub cursg { my @r = sort { print CORE::__SUB__ == \&cursg ? "s" : "n"; 0 } 1, 2; } cursg(); print "\n";   #=> s
my @grs = (1, 0, 3); my $grn = grep { $_ } @grs; my $mpn = map { ($_, $_) } @grs; print "$grn $mpn ", join(",", map { $_ * 2 } 4), "\n";   #=> 2 6 8
my $gvx = *main::gvfoo; *$gvx = sub { 42 }; my $gvn = "gvbar"; *$gvn = sub { 41 }; print gvfoo(), gvbar(), "\n";   #=> 4241
my $dsr = 5; my $dsq = \$dsr; my @dsa = (\$dsq); $${$dsa[0]} = 7; print $${$dsa[0]}, $dsr, "\n";   #=> 77
my $dsym = "DSYM1"; print defined &{$dsym} ? 1 : 0; *{$dsym} = sub { 1 }; print defined &{$dsym} ? 1 : 0, defined &$gvx ? 1 : 0, "\n";   #=> 011
my $rrx = 5; my $rrr = \\$rrx; print ref($rrr), " ", $$$rrr, "\n";   #=> REF 5
my $gti = 0; GTAGAIN: $gti++; goto GTAGAIN if $gti < 3; goto GTSKIP; print "not reached\n"; GTSKIP: print "gt$gti\n";   #=> gt3
sub gtf { my $n = shift; goto GTDONE if $n; print "body "; GTDONE: return "f$n"; } print gtf(0), " ", gtf(1), "\n";   #=> body f0 f1
use feature "switch"; no warnings;
for my $gwv (1, "two", 3, "x") { $_ = $gwv; given ($gwv) { when ("two") { print "two " } when ([1, 3]) { print "in$_ " } default { print "def$_ " } } } print "\n";   #=> in1 two in3 defx 
given ("abc") { when (/b/) { print "b" } default { print "no" } } given (5) { when ($_ > 3) { print "gt3" } } print "\n";   #=> bgt3
my %smh = (k => 1); print 3 ~~ [1, 2, 3] ? 1 : 0, "a" ~~ "b" ? 1 : 0, "k" ~~ %smh ? 1 : 0, undef ~~ undef ? 1 : 0, "\n";   #=> 1011
my @acall = (sub { "a@_" }); my $fcall = sub { sub { "in@_" } }; my %hcall = (x => sub { "h@_" }); my $rcall = {a => [sub { "q@_" }]};
print $acall[0](1), $fcall->()(2), $hcall{x}(3), $rcall->{a}[0](4), "\n";   #=> a1in2h3q4
print v5.5.640 eq "\x{5}\x{5}\x{280}" ? 1 : 0, 5.5.1 gt v5.5 ? 1 : 0, length(v1.22.333), "\n";   #=> 113
eval { require 10.0.2; }; print $@ =~ /^Perl v10\.0\.2 required/ ? "rv1" : "rv0"; my $rqv = 10.2; eval { require $rqv; }; print $@ =~ /^Perl v10\.200\.0 required/ ? "rv1" : "rv0"; eval { require 5.005 }; print $@ ? "rv0\n" : "rv1\n";   #=> rv1rv1rv1
open(my $rqf, ">", "./rqtest_$$.pm"); print $rqf "1;\n"; close $rqf; require "./rqtest_$$.pm"; print exists $INC{"./rqtest_$$.pm"} ? "inc" : "noinc"; open($rqf, ">", "./rqfalse_$$.pm"); print $rqf "0;\n"; close $rqf; eval { require "./rqfalse_$$.pm" }; print $@ =~ /did not return a true value/ ? " false\n" : " nf\n"; unlink "./rqtest_$$.pm", "./rqfalse_$$.pm";   #=> inc false
print sprintf("%vd", 1.22.333.4444), " ", sprintf("%vd", v1.2_3), "\n";   #=> 1.22.333.4444 1.23
print <<HDE1 eq "foo\n\n" ? "hd1 " : "hd0 ";
@{[ <<HDE2 ]}
foo
HDE2
HDE1
print <<HDE3;   #=> hd1 xy
@{[ "x" . "y" ]}
HDE3
my %dqfoo = (BAR => "BAZ"); my $dqbar = "BAR"; my @dqary = ("ABC"); print "${dqfoo{$dqbar}}|${dqary[0]}\n";   #=> BAZ|ABC
open(my $swo, ">", "sysio_$$.tmp"); print syswrite($swo, "abcdef", 3, 1), " "; eval { syswrite($swo, "x", 1, 5) }; print $@ =~ /^Offset outside string/ ? "off " : "nooff "; close $swo;
open(my $swi, "<", "sysio_$$.tmp"); my $swb = "xy"; eval { sysread($swi, $swb, -1) }; print $@ =~ /^Negative length/ ? "neg " : "noneg "; print sysread($swi, $swb, 2, 1), " $swb ", sysseek($swi, 1, 0), " ", sysseek($swi, 0, 0), "\n"; close $swi; unlink "sysio_$$.tmp";   #=> 3 off neg 2 xbc 1 0 but true
my @semiblk = @{; [1, 2, 3] }; my $stg = **; print "@semiblk $stg ", 2 ** 3, "\n";   #=> 1 2 3 *main::* 8
sub symsub { "s@_" } my $symn = "symsub"; my $symc = sub { "c@_" }; print &$symn (1, 2), &{$symn}(3), &$symc(4), "\n";   #=> s1 2s3c4
{ package TiedCnt; my $c = 0; sub TIESCALAR { bless [5] } sub FETCH { $c++; $_[0][0] } sub STORE { $_[0][0] = $_[1] } sub count { $c } }
tie my $tcv, "TiedCnt"; my $tca = $tcv++; my $tcb = ++$tcv; $tcv--; print "$tca $tcb $tcv\n";   #=> 5 7 6
my $gms = {values => [1, 2, 3]}; my $gmr = [4, 5]; my $gmq = \$gmr; ${ (), $$gmq }[0] = 73; print $#{ $gms->{values} }, " ", $gms->{values}[$#{ $gms->{values} }], " @$gmr ", sub { [6, 7, 8] }->()->[2], "\n";   #=> 2 3 73 5 8
sub lowlf { print "f@_ " } sub lowlg { $_[0] == 0 and lowlf(1), return; print "after " } lowlg(0); lowlg(1); my $lowx = 0; $lowx or print("a"), print("b\n");   #=> f1 after ab
print prototype("CORE::abs"), " ", defined(prototype "CORE::and") ? 1 : 0, " "; eval { prototype "CORE::CORE" }; print $@ =~ /^Can't find an opnumber for "CORE"/ ? "die\n" : "nodie\n";   #=> _ 0 die
$_ = "abs (_;) x"; (my $mlk, my $mlp) = split " ", $_; print "[$mlk][$mlp]\n";   #=> [abs][(_;)]
my @mlraw, @mlup; push @mlraw, 1; sub mlg { my @q, $mlz; push @q, 2; "@q" } print "@mlraw ", mlg(), "\n";   #=> 1 2
my $u8 = "\x{1F4A9}"; print utf8::upgrade($u8), " "; utf8::encode($u8); print length($u8), " ", ($u8 eq "\x{1F4A9}" ? "eq":"ne"), " "; my $u8ok = utf8::decode($u8); print length($u8), " $u8ok "; my $u8b = "\xff"; print utf8::decode($u8b) ? "y":"n", length($u8b), "\n";   #=> 4 4 ne 1 1 n1
push @pushviv, 1; print scalar(@pushviv), "\n";   #=> 1
my $mlx = 666; { ("const", my $mlx) ||= 1; print "$mlx "; } { my $mlv = *mlfoo; (my $mld, *$mlv) = (2, []); $_ = *mlhon; *$_ = undef; print "$mld $_\n"; }   #=> 1 2 *main::mlhon
my $mcx = my $mcy = 3; sub mcf { scalar(@_) } my $mcok = 0; $mcok = 1 while my $mcv = glob("0"); my $mcn = mcf(my $mcz = 2, 3);
print "$mcx$mcy $mcn $mcz $mcok\n";   #=> 33 2 2 1
${^Quixote} = 5; $ {sspx} = 3; sub sspf::::::bar { "q" } print "$ {^Quixote} $ {sspx} ", $ {^Quixote} + $ {sspx}, " ", sspf::::::bar(), "\n";   #=> 5 3 8 q
my @pfa; push @pfa => {A => "x\n"}; chomp $pfa [-1] {A}; my $pfm = (0 x 4) !~ m 0^\0?$|^(\0\0+?)\1+$0 ? "p" : "c"; my @pfe; eval { $pfe[-1]{A} .= "x"; }; print scalar(@pfa), " [$pfa[0]{A}] $pfm ", ($@ =~ /^Modification of non-creatable/ ? "die" : "no"), "\n";   #=> 1 [x] c die
sub ulf3 { 'a'; unless ($_[0]) { 'b'; } } sub ulf6 { 'a'; 'b' unless $_[0]; } print ulf3(0), ulf3(1), ulf6(0), ulf6(5), "\n";   #=> b1b5
my $iobj = bless [], "IPack"; sub IPack::meth { shift; join(",", "m", @_) } package IFoo; sub new { bless {}, shift } package main; my $ifo = new IFoo; my $imx = (meth $iobj); print((meth IPack ("a","b")), " ", (meth IPack "c"), " $imx ", ref($ifo), " ", IPack->${ \"meth" }(1), "\n");   #=> m,a,b m,c m IFoo m,1
package IAmaj; sub t { "A@_" } package IBmin; our @ISA = ('IAmaj'); package main; sub IBmin::t { $_[0]->IBmin::SUPER::t('x') } print IBmin->t, "\n";   #=> AIBmin x
{ my $sbw = 0; local $SIG{__WARN__} = sub { $sbw++ if $_[0] =~ /^substr outside of string at / }; use warnings; my $sba = "54321"; my $sbb = substr($sba, 999, 1); eval { substr($sba, 7, 0) = "" }; print defined $sbb ? "d" : "u", " $sbw ", ($@ =~ /^substr outside of string/ ? "die" : "no"), " ", substr($sba, -7, 3), "|", substr($sba, 2, -4), "|\n"; }   #=> u 1 die 5||
{ use warnings; my $spw = ""; local $SIG{__WARN__} = sub { $spw .= $_[0] =~ /^Invalid conversion in sprintf: "%y" at / ? "I" : "?" }; my $sps = sprintf("%y|%d", 5); print "$sps $spw\n"; }   #=> %y|5 I
printf("%s|%s|%s|%s|%s|%s|%s|%s\n", sprintf("%*vX", ":", "012"), sprintf("%v02x", "\x66\x6f\x6f\012"), sprintf("%#v.0o", "\001\000\002\000"), sprintf("%+-v3d", "\01\02\03"), sprintf("%010c", 65), sprintf("%#3.0o", 0), sprintf("%D %U %O", 5, 6, 8), sprintf("%#*v.2x", "][", "\141\017\142"));   #=> 30:31:32|66.6f.6f.0a|01.0.02.0|+1 .2  .3  |000000000A|  0|5 6 10|0x61][0x0f][0x62
printf("[%s][%s][%s]\n", sprintf('%*2$d', 12, 3), sprintf('%2$*3$d %d', 12, 34, 3), sprintf('%-*2$s|', "ab", 4));   #=> [ 12][ 34 12][ab  |]
binmode STDOUT, ":utf8"; printf("[%1.1s][%5s][%-4.1s][%.2s]\n", "\x{20ac}\x{20ac}", "\x{20ac}b", "\x{20ac}\x{20ac}", "abc");   #=> [€][   €b][€   ][ab]
print join(" ", unpack("U0 (H2)*", chr(0x100))), "|", join(",", unpack("(A2)3", "aabbccdd")), "|", join(",", unpack("(a1 x)*", "a-b-c-")), "|", (chr(-1) eq "\x{FFFD}" ? 1 : 0), (chr("-2.5") eq chr(-1) ? 1 : 0), ord(chr(66.7)), "\n";   #=> c4 80|aa,bb,cc|a,b,c|1166
my $ixa = "foo \x{1234}bar"; print index($ixa, "\x{1234}"), index($ixa, "bar"), rindex($ixa, "\x{1234}"), "|", index("a\0b\0c", "\0"), rindex("a\0b\0c", "\0"), "|", index("abc", "", 5), rindex("abc", "", -1), rindex("abcabc", "b", 3), "\n";   #=> 454|13|301
binmode STDOUT, ":utf8"; my $sus = "a\x{1234}b\x{5678}c"; print substr($sus, 1, 1) eq "\x{1234}" ? "ok" : "no", substr($sus, -2), "|"; substr($sus, 2, 1) = "XY"; print $sus, "|", length($sus), "\n";   #=> ok噸c|aሴXY噸c|6
{ local $/ = "\xd4"; my $chs = "N\xd4"; my $chr = chomp($chs); print "$chr ", length($chs), "\n"; }   #=> 1 1
use feature "fc"; binmode STDOUT, ":utf8"; print uc("\x{e9}\x{101}\x{3b1}"), lc("\x{c9}\x{100}\x{391}"), ucfirst("\x{e9}x"), uc("\x{df}"), "|", "\U\x{DF}aB\x{149}cD", "|", fc("\x{100}\x{df}A"), "|", ucfirst("\x{1c6}ab\x{100}"), "|", lc("ABC"), uc("abc"), lcfirst("ABC"), "\n";   #=> ÉĀΑéāαéxß|SSABʼNCD|āssa|ǅabĀ|abcABCaBC
my $shi = 1; sub shf { $shi = shift if @_; $shi } print shf(), "|"; shf(2); print shf(), "|"; sub shg { my $j = 9; $j = shift if 0; $j } print shg(3), "\n";   #=> 1|2|9
print UNIVERSAL::isa([], "ARRAY") ? 1 : 0, UNIVERSAL::isa(\42, "SCALAR") ? 1 : 0, UNIVERSAL::isa({}, "ARRAY") ? 1 : 0, UNIVERSAL::isa(sub {}, "CODE") ? 1 : 0, "\n";   #=> 1101
{ my $evx = 5; my @eva = (1); my %evh = (k => 1); eval q{$evx = $evx + 1; push @eva, 3; $evh{z} = 2;}; my $evv = eval '$evx * 2'; print "$evx @eva ", join(",", sort keys %evh), " $evv ", eval(q{my $evx = 42; $evx}), " $evx [$@]\n"; }   #=> 6 1 3 k,z 12 42 6 []
{ my %hdh = (k => 1); my $hdr = \%hdh; %$hdr = (z => 2); print join(",", keys %hdh), "|"; %{$hdr} = (q => 3, w => 4); print join(",", sort keys %hdh), "|"; %$hdr = (); print scalar(keys %hdh), "\n"; }   #=> z|q,w|0
{ my $nen = 0; eval q{ eval q{$nen++}; $nen++ }; my @nea = (1); eval q{ @nea = (7, 8); push @nea, 9 }; sub nef { my $l = shift; return $l if $l > 3; eval q{nef($l + 1)} } print "$nen @nea ", nef(0), "\n"; }   #=> 2 7 8 9 4
{ my @tfo = (); my $tfn = eval q{$tfo[-1] =~ tr/N/N/}; my $tfa = "abcab"; my $tfc = ($tfa =~ tr/ab//); my $tfe = "x"; eval q{substr($tfe, 0, 0, "") = "abc"}; print "[$@]" =~ /Can't modify substr/ ? "e" : "-", scalar(@tfo), " $tfc $tfe ", join("-" => 1, 2), "\n"; }   #=> e0 4 x 1-2
{ my $bgi; my $bgk = 5; BEGIN { $bgi = 7; $bgk = 9 } print "$bgi $bgk ", ("bbbbXXaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" =~ /.X(.+)+[X]/ ? "y" : "n"), "\n"; }   #=> 7 5 n
{ my @rme; for my $rmp ('a[', 'x**', '*a', '(a)\2', 'b)', '[[:foo:]]', '(a)\g{0}') { eval { "x" =~ /$rmp/ }; push @rme, $@ =~ /^(.*?) in regex/ ? $1 : "-"; } print join("|", @rme), "\n"; }   #=> Unmatched [|Nested quantifiers|Quantifier follows nothing|Reference to nonexistent group|Unmatched )|POSIX class [:foo:] unknown|Reference to invalid group 0
{ my $prx = 1; my $prq = \($prx); $$prq = 9; my $prr = \ (7); "1" =~ /^(?:(\d)x)?\d$/; my @prc = map { "za-9z" =~ /([a-\d]+)/ ? $1 : "n" } 1; "ab" =~ /(a)(b)?/; print ref($prq), "$prx $$prr ${\(defined($1)?1:0)} @prc $+|$^N ", ("b" =~ m'$b' ? "y" : "n"), "\n"; }   #=> SCALAR9 7 1 a-9 b|b n
{ my @ech = ("A", "b"); my %ehh = (k => "c"); my $ehr = { k => ["e"] }; my $ei = 1; print "xAb" =~ /\Q$ech[0]\E$ech[$ei]/i ? "y" : "n", "c" =~ /^$ehh{k}$/ ? "y" : "n", "e" =~ /$ehr->{k}[0]/ ? "y" : "n", (open(EFH, "<", "/nonexistent/x") ? "o" : "f"), "\n"; open EFH, "<", "/nonexistent/x" or print "died\n"; }   #=> yyyf
#=> died
{ my $fa = "A"; print $fa !~ qr/ (?d: \W ) /x ? "y" : "n", "ab" =~ /(?u)a(?aa:b)/ ? "y" : "n", "Ab" =~ /(?id:a)b/ ? "y" : "n", "x" =~ /(?^u:x)/ ? "y" : "n", "\n"; }   #=> yyyy
sub _bnd($) { $_[0] & "+0" }
{ my @bq = (_bnd "waf", "x"); my $bx = ~"abc"; print scalar(@bq), "[$bq[0]]", join(",", map { ord } split //, $bx), "|", "ok \xFF\xFF\n" & "ok 19\n"; print sprintf("%vd", v10.v257), "|", v65, "\n"; }   #=> 2[# ]158,157,156|ok 19
#=> 10.257|A
sub sw_w { print $_ }
{ $| = 1; $_ = 5; for (1, 2) { sw_w() } my $su = ""; my @sa = ("a", 9); for (@sa) { my $v; eval { $v = $_++ }; $su .= "[$v][$_]" } print "|$_|$su|"; local $_ = sub { "<@_>" }; print $_->(1, 2), "\n"; }   #=> 12|5|[a][b][9][10]|<1 2>
my $dmi = 1; sub dmt { my $dmi = 7; $dmi } sub dmu { my $dmi = 5; my $dmi2 = $dmi; sub { $dmi = shift if @_; $dmi } }
{ dmt(); my $dmf = dmu(); my $dmg = dmu(); $dmf->(8); my @dmq; my $dmk = "1"; $dmq[$dmk] = 5; print "$dmi ", $dmf->(), $dmg->(), " ", scalar(@dmq), "$dmq[1]\n"; }   #=> 1 85 25
{ my $shx = 10; { my $shx = $shx + 1; print "$shx "; } my @shc; for my $shx (1, 2) { push @shc, sub { $shx } } print "$shx ", $shc[0]->(), $shc[1]->(), " "; my $shh = "y"; sub shrd { open(my $h, "<", \$shh); my $l = <$h>; close $h; return $l; } print shrd(), "\n"; }   #=> 11 10 12 y
{ package OvFt; use overload fallback => 1, -X => sub { "-$_[1]" }; }
{ my %fk = (-X => 1, -foo => 2); my $oft = bless [], "OvFt"; print join(",", sort keys %fk), " ", -r $oft, " ", eval("-r -w \$oft"), " [", do { open(my $ez, ">", "rf_empty.tmp"); close $ez; my $es = -s "rf_empty.tmp"; unlink "rf_empty.tmp"; $es }, "]\n"; }   #=> -X,-foo -r -r [0]
sub srt_bk { $a lt $b ? 1 : $a gt $b ? -1 : 0 }
sub srt_bs($$) { my ($x, $y) = @_; $x lt $y ? 1 : -1 }
{ my @sh = ("dog", "cat", "x"); print join("", sort( srt_bk @sh)), "|", join("", sort srt_bs @sh), "|", join(",", sort( { $b <=> $a } 1, 3, 2)), "\n"; }   #=> xdogcat|xdogcat|3,2,1
{ @slv_bar[2..4] = ("c","d","e"); @slv_h{"a","b"} = (1,2); print join(":",@slv_bar[1..5]), " ", join(",", sort keys %slv_h), "\n"; }   #=> :c:d:e: a,b
sub pkv_foo { ($pkv_x, $pkv_y) = (1, 2); $pkv_z = 3; }
{ pkv_foo(); print "$pkv_x $pkv_y $pkv_z\n"; }   #=> 1 2 3
sub lcl_g { local($lcl_e, @lcl_d); $lcl_e = 3; @lcl_d = (1); $lcl_e, scalar(@lcl_d) }
sub lcl_f2 { @lcl_c = ("c 3"); %lcl_h = (k => 1); }
{ $lcl_e = 7; @lcl_d = (5, 6); my @r = lcl_g(); lcl_f2(); print "@r $lcl_e @lcl_d $lcl_c[0] ", join(",", keys %lcl_h), "\n"; }   #=> 3 1 7 5 6 c 3 k
{ my @cl1; for my $n (0..2) { 1 } for my $n (0..2) { $cl1[$n] = sub { $n }; } print $cl1[1]->(), "\n"; }   #=> 1
sub hs_outer { my $v = 5; sub hs_inner { 7 } sub hs_cap { $v } hs_cap() }
{ print hs_inner(), " ", defined(hs_cap()) ? "d" : "u", " ", hs_outer(), " ", hs_cap(), "\n"; }   #=> 7 u 5 5
{ my $lfv = 5; my @lfs; for $lfv (1..3) { push @lfs, sub { $lfv } } print join(",", map { $_->() } @lfs), " $lfv\n"; }   #=> 1,2,3 5
{ package OvlNm; use overload (qw("" str 0+ num fallback 1)); sub new { bless [$_[1], $_[2]], $_[0] } sub str { $_[0]->[0] } sub num { $_[0]->[1] } }
{ my $ovc = 0; my @ovl = map { new OvlNm $_, $ovc++ } qw(A B); print "$ovl[1] ", 0 + $ovl[1], " ", $ovl[1] + 1, "\n"; }   #=> B 1 2
sub srt_rt { "one", "two" }
{ my @sra = sort(srt_rt(1)); my $sro = reverse sort qw(a c b); my $srp = reverse("ab", "cd"); print "@sra $sro $srp\n"; }   #=> one two cba dcba
{ my $gvr = *main::gvx; print ref(\$gvr), " $gvr\n"; }   #=> GLOB *main::gvx
sub clr_f { my @c = caller(0); my @d = clr_g(); "$c[0] " . ($c[2] > 2 ? "L" : "-") . " $c[3] @d" }
sub clr_g { my @c = caller(1); @c[0, 3] }
{ package ClrP; print main::clr_f(), "\n"; }   #=> ClrP L main::clr_f ClrP main::clr_f
{ my $qre = qr/ab/i; my $qrx = qr/a#b/x; print qr/x/, " ", qr/x/xism, " ", qr/$qre/, " ", ("AB" =~ /^$qre$/ ? 1 : 0), " ", length($qrx), "\n"; }   #=> (?^:x) (?^msix:x) (?^i:ab) 1 10
{ print ref(qr/x/), "|", ref("x"), "\n"; }   #=> Regexp|
{ my @cfa = (1, 2); my @cfb = ("x", "y"); my $cfd = sub { my $p = shift; scalar(@_) . "/" . scalar(@$p) }; print $cfd->(\@cfa, @cfb), " ", $cfd->([], @cfb, "z"), "\n"; }   #=> 2/2 3/0
{ local $/ = "x"; local $, = "-"; print qq{[$/]}, qq([$/ $,]), "\n"; }   #=> [x]-[x -]-
{ my @aac = ("c1", "c2"); my ($aax, $aay, $aaz) = ("A", @aac); my %aad = ("" => 4, a => 5); print "$aax $aay $aaz [$aad{'a'}] [$aad{''}]\n"; }   #=> A c1 c2 [5] [4]
{ @LIa::ISA = "LIb"; @LIb::ISA = "LIc"; sub LIc::d {"c"} sub LIb::d {"b"} my $r = LIa->d; { local @LIa::ISA = qw(LIc); $r .= LIa->d; $#LIa::ISA = -1; $r .= eval { LIa->d } || "-"; } print $r, LIa->d, "\n"; }   #=> bc-b
{ my $rcx = 0; "cabd" =~ /a(?{ $rcx = 5 })b/; my $rcc = join "", map { "a" =~ /^(?(?{$_})a|b)$/ ? "y" : "n" } 0, 1; "AB" =~ /^(A)(?{"xyz"})B$/; print "$rcx $rcc $^R\n"; }   #=> 5 yy xyz
{ my $sgt = "aXbY"; $sgt =~ s/([XY])//g; my $m1 = "$& $1"; "abcd" =~ /(b)(?{ $m1 .= " [$1]" })c/; print "$m1\n"; }   #=> Y Y [b]
use feature "switch";
{ no warnings; my $gvx = "foo"; my $gok = ""; given (my $gvx = "c") { when ("c") { $gok = "C$gvx"; continue } when ("c") { $gok .= "2" } } print "$gok $gvx\n"; }   #=> Cc2 foo
use feature "switch";
sub wbt_f {"bar"}
{ no warnings; my $wok = ""; given (25) { when ($_ < 10) { $wok = "ten" } when ($_ < 30) { $wok = "thirty" } } given ("foo") { when (wbt_f()) { $wok .= "+sub" } } print "$wok\n"; }   #=> thirty+sub
sub evg_f { my ($evg_a, @evg_r) = @_; $evg_a = "inner"; eval q{$evg_z = 7}; }
{ eval "\$evg_q\n = q{ok};"; $evg_a = "outer"; evg_f(1, 2); my ($ch1, $ch2) = ("ab", "cd"); chop($ch1, $ch2); print "$evg_q $evg_a $evg_z $ch1$ch2\n"; }   #=> ok outer 7 ac
{ my ($spp, $spl) = split(" ", "1 2"); my @spx = (0..5); my @spg = splice(@spx, $spp, $spl, "a"); print "@spg | @spx\n"; }   #=> 1 2 | 0 a 3 4 5
{ my @nsa = (1..5); print substr("abcdef", "2", "3"), " ", index("abcabc", "c", "3"), " ", rindex("abcabc", "a", "2"), " ", join(",", @nsa[1, "2"]), " ", "x" x "3", " ", join(",", (1, 2) x "2"), "\n"; }   #=> cde 5 0 2,3 xxx 1,2,1,2
{ my %hnk = (1 => "a"); $hnk{2} = "b"; my $hnr = {3 => "c"}; my $hnd = delete $hnk{"2"}; print "$hnk{'1'} $hnk{1.0} $hnr->{'3'} $hnd ", (exists $hnk{"1"} ? 1 : 0), " ", scalar(gmtime("0")), "\n"; }   #=> a a c b 1 Thu Jan  1 00:00:00 1970
{ my $lrh = {t => [1,2]}; sub lr_a { @{ $_[0]->{t} } } sub lr_b { my @x = (3,4); return @x } sub lr_c { return [5,6] } sub lr_d { return (7, 8) } sub lr_n { scalar(@_) } my @lrq = (lr_b(), 9); my %lrh = (lr_d(), a => 1); print join(",", lr_a($lrh)), " ", join(",", 0, lr_b()), " ", ref(lr_c()), " ", scalar(@lrq), " ", join(",", sort keys %lrh), " ", lr_n(lr_d(), 1), " ", lr_b(), "\n"; }   #=> 1,2 0,3,4 ARRAY 3 7,a 3 34
{ my $wcr = sub { return wantarray ? "list" : "scalar" }; my @wcl = $wcr->(); my $wcs = $wcr->(); sub wc_a { my @x = (4,5,6); return @x } sub wc_b { return (4, 5, 9) } my $wca = wc_a(); my $wcb = wc_b(); my @wcm = map { [$_, 2] } 1..3; my %wci = reverse(a => 1); my $wcref = [1..4]; print "$wcl[0] $wcs $wca $wcb ", scalar(wc_a()), " ", scalar(@wcm), " $wci{1} @{$wcref}[1..2]\n"; }   #=> list scalar 3 9 3 3 a 2 3
{ my $mra = \my @mrarr; push @$mra, 1, 2; my $mrh = \my %mrhh; $mrh->{a} = 1; print "@mrarr ", join(",", keys %mrhh), " ", 0o17, " ", oct("o17"), "\n"; }   #=> 1 2 a 15 15
{ sub ecl_s { my $c = caller; my ($p) = caller; "$c$p" } my $ecx = 'xyz'; 'cde' =~ /[^ab]*/; $ecx =~ //; my $ecs = 0; $ecs += $_ for ((10, 2..4, 1)); print ecl_s(), " $& $ecs ", join(",", unpack("C*", pack("U0a*", "ab"))), "\n"; }   #=> mainmain xyz 20 97,98
{ my ($ela, $elb) = eval { map { $_ * 2 } 1, 2 }; my $epk = eval { pack "h<" }; my @eup = unpack("C # a comment
  C", "AB"); print "$ela $elb ", ($@ =~ /^'<' allowed only after types/ ? "err" : "no:$@"), " @eup\n"; }   #=> 2 4 err 65 66
{ ($lva, $lvb[1], $lvc{2}, $lvd) = (1, 2, 3, 4); @lvh = 1+2+3; print "$lva $lvb[1] $lvc{2} $lvd @lvh\n"; }   #=> 1 2 3 4 6
{ my $pku = pack('U', 0xF1); print length($pku), " ", ord($pku), " ", join(",", unpack("U*", pack("U*", 0x391, 65))), "\n"; }   #=> 1 241 913,65
{ no warnings; my %smh = (foo => 1, bar => 2); my @smf = qw(foo or); print join(",", (\@smf ~~ sub { $_[0] =~ /^(foo|or)$/ }) ? 1 : 0, (0 ~~ sub { shift }) ? 1 : 0, ({a => 1} ~~ {a => 2}) ? 1 : 0, (\%smh ~~ ["foo"]) ? 1 : 0, (qr/^ba/ ~~ \%smh) ? 1 : 0, (eval '{} ~~ {}') ? 1 : 0), "\n"; }   #=> 1,0,1,1,1,1
{ my $lvs; my @lva = (1, 2, 3); sub lv_s :lvalue { $lvs } sub lv_n : lvalue { $#lva } lv_s = 7; ++lv_s; lv_s() += 2; lv_n()--; print "$lvs ", scalar(@lva), " ", lv_s, "\n"; }   #=> 10 2 10
{ my $dre = "x+"; print join(",", ("aa" =~ /^(??{"a+"})a/) ? 1 : 0, ("zxxy" =~ /z(??{$dre})y/) ? 1 : 0, ("ab" =~ /^a(??{"(?!)"})b/) ? 1 : 0), " ", ("abcd" =~ /^(.)(??{"(.)(.)"})(.)$/ ? "$1-$2" : "no"), "\n"; }   #=> 1,1,0 a-d
{ print join(",", ("b" =~ /^(?(1)a|b)$/) ? 1 : 0, ("A" =~ /^\101$/) ? 1 : 0, ("aa" =~ /^(a)\1$/) ? 1 : 0), "\n"; }   #=> 1,1,1
{ print "ABC" =~ /((def){37,17})?ABC/ ? "$&\n" : "no\n"; }   #=> ABC
{ sub sh_s { wantarray ? 1 : 2 } sub sh_i { my $a = wantarray ? sh_s() : sh_s(); $a } sub sh_f { my $x = shift(); my $y = pop(); "$x$y" } my @shb = sh_i(); print sh_f(1, 2, 3), " @shb\n"; }   #=> 13 2
{ sub el_g { return () } sub el_h { return } sub el_e {} my @elx = el_h(); my @ely = el_e(); print join(",", (el_g() ? "t" : "f"), scalar(@elx), scalar(@ely), (defined(el_h()) ? "d" : "u"), (el_h() // "dor"), "x" . el_h()), "\n"; }   #=> f,0,0,u,dor,x
{ my @gmr = (map({a => $_}, ("chobb")))[0]->{a}; my @gm2 = map({a => $_}, 1, 2); print scalar(@gmr), " $gmr[0] ", scalar(@gm2), " ", ref($gm2[0]), "\n"; }   #=> 1 chobb 2 HASH
{ printf("%e %s %s\n", .1234567E-101, .5_5, .25e1); }   #=> 1.234567e-102 0.55 2.5
{ my @sw = (1, 2, 3); my @sv = (5, 6); @sw[1, 2] = @sw[2, 1]; my %sh; @sh{qw(a b)} = @sv; my $scnt = (($sa, $sb) = ("x" =~ /(y)(z)/)); my $sc2 = (($sa, $sb) = (7, 8, 9)); print "@sw $sh{a}$sh{b} $scnt $sc2\n"; }   #=> 1 3 2 56 0 3
{ use feature 'state'; sub stl_f { state ($stt) //= 3; return $stt++ } my @stl = (stl_f(), stl_f(), stl_f()); print "@stl\n"; }   #=> 3 4 5
{ my $rfu = \undef; my $rfz = \$0; my @rfa = (1); my $rfs = \scalar @rfa; my $rfr = \\1; print join(",", ref($rfu), ref($rfz), ref($rfs), ref($rfr), ("$rfr" =~ /^REF\(0x[0-9a-f]+\)$/ ? "s" : "n"), ($rfr + 0 > 0 ? "a" : "z"), ($rfr == $rfr ? "e" : "d")), "\n"; }   #=> SCALAR,SCALAR,SCALAR,REF,s,a,e
{ my $ecn = () = eval "1"; my $ecz = () = eval "die"; my %ech = (a => 1, b => 2); my $ecp = () = %ech; print "$ecn $ecz $ecp\n"; }   #=> 1 0 4
{ my $ewq = q[wantarray ? "L" : defined(wantarray) ? "S" : "V"]; my @ewl = eval $ewq; my $ews = eval $ewq; print "@ewl $ews\n"; }   #=> L S
{ my @clc; eval { @clc = caller(0) }; my $cl1 = $clc[3]; sub { @clc = caller(0) }->(); sub cl_f { my $x = eval { (caller(0))[3] }; my @d = caller(0); "$x|$d[3]" } print "$cl1 $clc[3] ", cl_f(), "\n"; }   #=> (eval) main::__ANON__ (eval)|main::cl_f
{ my @rgb = eval "0x7ffffffffffffffe..0x7fffffffffffffff"; my @rgs = ("-2\n".."0\n"); my @rgu = (undef.."B"); my $rgd = eval { my @x = (1 .. 1e20); 1 } ? "ok" : "died"; print "@rgb|@rgs|", scalar(@rgu), "[$rgu[0]]|$rgd\n"; }   #=> 9223372036854775806 9223372036854775807|-2 -1 0|1[]|died
{ "7" =~ /(.+)/; my $rgl; { local $1; "3" =~ /(.+)/; $rgl = $1; } print "$rgl\n"; }   #=> 3
sub srt_bs($$) { my ($x, $y) = @_; $y cmp $x }
{ my $srt_r = \&srt_bs; my @srt1 = sort $srt_r 1, 3, 2; my @srt2 = sort ::srt_bs 1, 3, 2; sub srt_rev { reverse sort @_; } my $srt_s = srt_rev(qw(b a c)); print "@srt1|@srt2|$srt_s\n"; }   #=> 3 2 1|3 2 1|cba
{ my $s4 = "abcxyz"; my $s4a = substr($s4, 0, 3, ""); my $s4b = substr($s4, 1, undef, "Q"); print "$s4a|$s4b|$s4\n"; }   #=> abc||xQyz
{ our @lsa = (1, 2, 3); { local($lsa[5]) = "z"; $lsa[4] = "y"; } my $lsn = scalar(@lsa); { local(@lsa[0, 1]) = ("p", "q"); print "@lsa[0,1] "; } my ($lsx, @lsb); ($lsx, @lsb[0..1], my $lsy) = (7, 8, 9, 10); print "$lsn @lsa[0,1] $lsx @lsb $lsy\n"; }   #=> p q 5 1 2 7 8 9 10
{ my $nrh = bless {}, "NR"; my ($nra) = "$nrh" =~ /\(0x([0-9a-f]+)\)/; my $nrx = []; my $nry = []; print +(hex($nra) == $nrh ? "eq" : "ne"), " ", ($nrx == $nry ? "eq" : "ne"), " ", ($nrx + 0 == hex(("$nrx" =~ /0x([0-9a-f]+)/)[0]) ? "eq" : "ne"), "\n"; }   #=> eq ne eq
{ my $bso = bless {}, "BsA"; my $bsr = bless \$bso, "BsF"; my $bss = bless \(my $bsx = 1), "BsC"; my ($bs1) = "$bsr" =~ /^(\w+=\w+)/; my ($bs2) = "$bss" =~ /^(\w+=\w+)/; print "$bs1 $bs2 ", ref($bsr), "\n"; }   #=> BsF=REF BsC=SCALAR BsF
sub dor_ary { do { return (1,2,3); (3,2,1); }; 0; }
sub dor_v { my $v = do { return 9 if $_[0]; 4 }; $v + 1 }
{ my $dra = join(":", &dor_ary); my $drb = &dor_ary eq 3 ? "three" : "other"; print "$dra $drb ", dor_v(1), dor_v(0), "\n"; }   #=> 1:2:3 three 95
{ our @dra7 = (7, 8); my $drx = sub { do { return do { @dra7 } }; 2 }->(); my @dry = sub { return do { @dra7 } }->(); print "$drx @dry\n"; }   #=> 2 7 8
{ my $gq = "aaa"; pos($gq) = 1; my @gqa = ($gq =~ /\Ga/g); my $gs = "abcde"; pos($gs) = 2; my $gm = ($gs =~ /\G../) ? $& : "no"; my $gt = "xyz"; pos($gt) = 1; my @gtc = ($gt =~ /./g); print scalar(@gqa), " $gm ", pos($gs), " @gtc ", (defined pos($gt) ? "def" : "undef"), "\n"; }   #=> 2 cd 2 y z undef
{ my $sru; my $srb = $sru =~ s/left/right/r; local $_ = "david"; my @srl = s/david/rules/r; my @sru = uc("ab"); print defined $srb ? "def" : "undef", " ", scalar(@srl), " $srl[0] ", scalar(@sru), "\n"; }   #=> undef 1 rules 1
{ my $scf = "lskjdf"; my ($sc1, $sc2, $scn); my $scr = !($scn = (($sc1, $sc2) = ($scf =~ /^(x)(y)/))); my $scs = ("a", "b", "c", "d")[0, 2]; my @sca = (1, 2, 3); my $sct = @sca[0, 1]; print "$scr $scn $scs $sct\n"; }   #=> 1 0 c 2
{ my $rpx = "a" x (2); chop(my $rpc = "abc"); my $rps = 0 + (0, 5, 1, 2)[1]; my @rpm = map int rand 10, 1..4; my $rpr = rand 3; my $rpz = srand(0) ? "t" : "f"; print "$rpx $rpc $rps ", scalar(@rpm), " ", ($rpr < 3 ? "lt" : "ge"), " $rpz\n"; }   #=> aa ab 5 4 lt t
{ my @spw; local $SIG{__WARN__} = sub { push @spw, $_[0] }; use warnings; my $spx = sprintf("%s-%s", "a"); my $spr = [1]; my $sps = sprintf("%s", $spr); print "$spx ", scalar(@spw), " ", ($sps =~ /^ARRAY/ ? "ref" : "no"), "\n"; }   #=> a- 1 ref
{ my @spl = (1 .. 4); my @spr = splice(@spl, @spl, 0, 5, 6); my @spq = splice(@spl, -1); print "@spl|@spq|", join(",", -"foo", -"-bar", -"+baz", -"10x", -(3 + 4)), "\n"; }   #=> 1 2 3 4 5|6|-foo,+bar,-baz,-10,-7
{ my $qlu = "\L\upERL"; my $qul = "\U\lPerl"; print "$qlu $qul\n"; }   #=> Perl pERL
{ local $_ = "ref \$wxr"; my ($wo, $wv) = /^(\w+) \$(\w+)/ or die "mis"; my $wr = 0 or my $wl = "low"; my ($wa) = (0) or $wl .= "2"; my $ws = 0 || 7; print "$wo $wv $wr $wl $wa $ws\n"; }   #=> ref wxr 0 low 0 7
use feature "state";
sub stv_pug { my $x = state $stv_y = 42; $stv_y++; $x; }
{ my @stv = (stv_pug(), stv_pug()); my %stvh = (state => 1); print "@stv ", join(",", keys %stvh), "\n"; }   #=> 42 43 state
{ my $hkf = "./p2hook_test_$$.pl"; open(my $hkw, ">", $hkf) or die; print $hkw "package HkMod; sub v { 7 } 1;\n"; close $hkw;
  my $hka = [ sub { my ($self, $f) = @_; return undef unless $f eq "HkMod.pm"; open(my $fh, "<", $hkf) or return; return $fh }, 1 ];
  push @INC, $hka; my $hkok = eval { require HkMod; 1 } ? "loaded" : "failed"; my $hknf = eval { require HkNope; 1 } ? "found" : "missing"; pop @INC; unlink $hkf;
  print "$hkok ", HkMod::v(), " ", (ref($INC{"HkMod.pm"}) eq "ARRAY" ? "aref" : "no"), " $hknf\n"; }   #=> loaded 7 aref missing
{ package UvAl; sub new { bless {} } package main; my $uva = "main::UvAl"->new; print ref($uva), " ", ($uva->isa("main::UvAl") ? 1 : 0), ($uva->isa("HASH") ? 1 : 0), ($uva->isa("ARRAY") ? 1 : 0), "\n"; }   #=> UvAl 110
{ my @fco; for my $fci (1..4) { next if $fci == 2; last if $fci == 4; push @fco, "b$fci"; } continue { push @fco, "c$fci"; } print "@fco\n"; }   #=> b1 c1 c2 b3 c3
sub cas_f { join(",", @_) }
{ my $cas; my $casr = cas_f($cas = 5, 6); print "$casr $cas\n"; }   #=> 5,6 5
{ my @eaa = qw(x y z); my ($eak) = each @eaa; my @eak = keys @eaa; my @eav = values @eaa; my ($eak2, $eav2) = each @eaa; print "$eak|@eak|@eav|$eak2 $eav2\n"; }   #=> 0|0 1 2|x y z|0 x
{ eval "\n#line 7 \"ld_fake.pl\"\ndie 'ldx'"; print $@; }   #=> ldx at ld_fake.pl line 7.
{ my @wfw; local $SIG{__WARN__} = sub { push @wfw, $_[0] }; my $wfa = [1]; warn $wfa; local $@ = "WE\n"; warn; print ref($wfw[0]), " ", ($wfw[1] =~ /^WE\n\t\.\.\.caught at / ? "caught" : "no"), "\n"; }   #=> ARRAY caught
{ "I like pie" =~ /(I) (like) (pie)/; my $mms = "@- | @+"; my %mmh; { local $; = "x"; $mmh{"foo", "bar"} = 1; } print "$mms | ", join(",", keys %mmh), "\n"; }   #=> 0 0 2 7 | 10 1 6 10 | fooxbar
{ my $evi = 0; my $evs = "a{b}c{d}"; while (eval $evs =~ /(.*?)\{(.*?)\}/g) { $evi++; last if $evi > 5 } print "$evi ", eval(2 + 3), "\n"; }   #=> 2 5
{ local $_ = "ababacadaea"; my $gca = join ":", /b./gc; my $gcb = join ":", /a./gc; my $gcc = pos; print "$gca $gcb $gcc\n"; }   #=> ba:ba ad:ae 10
{ local $_ = "abcdef\n"; my @glx = m/./g; my $glp = $`; my @gly = ("a1b2" =~ /(\d)/g); print "$glp $1\n"; }   #=> abcde 2
our $olf = "orig"; my $olfile = "./p2_openlocal_$$"; my $olb;
{ open(local $olf, "+>", $olfile) or die; print $olf "SomeData\n"; seek($olf, 0, 0); $olb = <$olf>; close $olf; } unlink $olfile; chomp $olb; print "$olb $olf\n";   #=> SomeData orig
{ my $fhn = "./p2_fhlabel_$$"; open(my $fhw, ">", $fhn) or die; print $fhw "a\nb\n"; close $fhw; our @fhla; open($fhla[0], "<", $fhn) or die; my $fhl = readline($fhla[0]); eval { die "fhm" }; my $e1 = $@; close $fhla[0]; eval { die "fhm" }; unlink $fhn; print $e1 =~ /, <\$fhla\[\.\.\.\]> line 1\.$/ ? "label " : "nolabel ", $@ =~ /fhm at .* line \d+\.$/ ? "closed\n" : "?\n"; }   #=> label closed
{ my $shv = 1; sub shpar { $shv = shift; } shpar(5); our $shg; sub shpar2 { $shg = shift; } shpar2(6); local $SIG{__WARN__} = sub { $@ = shift }; warn "shw\n"; print "$shv $shg $@"; }   #=> 5 6 shw
sub DpErr::PROPAGATE { bless [$_[0][0] + 2], "DpOut" }
{ eval { eval { die "dpH\n"; }; die if $@; }; my $dpa = $@ =~ /^dpH\n\t\.\.\.propagated at / ? "prop" : "?"; eval { eval { die [5]; }; die if $@; }; my $dpb = $@->[0]; eval { eval { die bless [7], "DpErr"; }; die if $@; }; print "$dpa $dpb ", ref($@), " $@->[0]\n"; }   #=> prop 5 DpOut 9
sub DpErr::PROPAGATE { bless [$_[0][0] + 2], "DpOut" }
{ eval { eval { die "dpH\n"; }; die if $@; }; my $dpa = $@ =~ /^dpH\n\t\.\.\.propagated at / ? "prop" : "?"; eval { eval { die [5]; }; die if $@; }; my $dpb = $@->[0]; eval { eval { die bless [7], "DpErr"; }; die if $@; }; print "$dpa $dpb ", ref($@), " $@->[0]\n"; }   #=> prop 5 DpOut 9
mfp_call(3);   #=> mfp 3
sub main::mfp_call { print "mfp @_\n" }
our %dlh = (a => 1, b => 2, c => 3); our @dla = qw(a b c);
{ my $dlv = delete local $dlh{b}; my $dlc = delete local $dla[2]; print scalar(keys %dlh), " $dlv ", (exists $dlh{b} ? "e" : "ne"), " ", scalar(@dla), " $dlc | "; } print join(",", map {"$_=$dlh{$_}"} sort keys %dlh), " @dla\n";   #=> 2 2 ne 2 c | a=1,b=2,c=3 a b c
our %dls = (a => 1, d => 4); { my ($dsd, $dsz) = delete local @dls{qw/d zzz/}; print scalar(keys %dls), " $dsd ", (defined $dsz ? "def" : "undef"), " | "; } print join(",", map {"$_=$dls{$_}"} sort keys %dls), "\n";   #=> 1 4 undef | a=1,d=4
print "a" =~ /^(?(?{0})b|a)$/ ? "y" : "n", "Axyz" =~ /^(A)((?(?{0})abc|xyz))$/ ? " $1-$2" : " n", "Aabc" =~ /^(A)((?(?{1})abc|xyz))$/ ? " $2" : " n", "\n";   #=> y A-xyz abc
{ my $cgf = sub { $cgx }; $cgx = 5; my $cgg = sub { $cgy++ }; $cgy = 5; $cgg->(); print $cgf->(), " $cgy\n"; }   #=> 5 6
sub cgab { my $h = sub { ++$b }; $b = 7; $h->(); my $q = qr/(?{++$b})/; "x" =~ $q; my @s = sort { $a <=> $b } 3, 1, 2; print "$b @s\n" } cgab();   #=> 9 1 2 3
{ my $vcx = ""; my $vcr = (vec($vcx, 1, 64) = 12345678901); my $vcy = "abc"; vec($vcy, 0, 8) = 65; my $vcz = ""; vec($vcz, 3, 4) = 15; print "$vcr ", length($vcx), " ", vec($vcx, 1, 64), " ", vec("abc", 1, 16), " ", vec("abc", 3, 4), " $vcy ", unpack("H*", $vcz), "\n"; }   #=> 12345678901 16 12345678901 25344 6 Abc 00f0
{ $a = 9223372036854775807; my $pqc = $a++; print unpack("q", pack("q", 12345678901)), " ", unpack("Q", pack("Q", "18446744073709551615")), " ", unpack("q>", pack("q>", -2)), " $a $pqc\n"; }   #=> 12345678901 18446744073709551615 -2 9223372036854775808 9223372036854775807
{ local $_ = "123x123"; my @emr = /(\d*|x)/g; my $emc = 0; $emc++ while "123x123" =~ /(\d*|x)/g; local $" = "|"; my $emq = q{v="f"}; $emq =~ /(\")/; print "@emr $emc ", ($emq =~ /$1/ ? "q" : "-"), "\n"; }   #=> 123||x|123| 5 q
{ our $rrx = $^R = 67; "foot" =~ /foo(?{$rrx = 12; 75})[t]/; my $rr1 = $^R; $^R = 67; "foot" =~ /foo(?{$rrx = 13; 75})[xy]/; print "$rr1 $^R $rrx\n"; }   #=> 75 67 13
{ package RxPkg; our $rxc = 2; $::rxc = 3; "" =~ /(?{ $rxc = 4 })/; print "$rxc $::rxc\n"; }   #=> 4 3
{ our ($pcf, $pcb); my $pcs = "abcde"; my $pcm = $pcs =~ /b(?{$pcf = $_; $pcb = pos})c/ ? 1 : 0; print "$pcm $pcf $pcb ", (defined pos($pcs) ? "d" : "u"), "\n"; }   #=> 1 abcde 2 u
{ my $gps = 'abcde'; pos $gps = 2; my $gp1 = $gps =~ /\G../ ? $& : "-"; my $gp2 = $gps =~ /.\G./ ? $& : "-"; print $gps =~ /^\G/ ? 1 : 0, $gps =~ /^.\G/ ? 1 : 0, $gps =~ /^..\G/ ? 1 : 0, " $gp1 $gp2\n"; }   #=> 001 cd bc
{ my $chf = "./p2_chomp_$$"; open(my $chw, ">", $chf) or die; print $chw "a\nb\nc\n"; close $chw; open(my $chr, "<", $chf) or die; chomp(my @chl = <$chr>); close $chr; unlink $chf; print join(":", @chl), "\n"; }   #=> a:b:c
{ package RfMeth; sub new { bless {}, shift } package main; eval { RfMeth->new->nosuch }; print $@; my @mia = (1, main->can("nope") ? 1 : 0); print "@mia\n"; }   #=> Can't locate object method "nosuch" via package "RfMeth" at test/p5/roast-forms.t line 345.
#=> 1 0
{ local $_ = "pff"; printf(STDOUT "%s|", $_); printf("%d\n", 7); }   #=> pff|7
{ my $sut; substr($sut, 0, 1) = "X"; my $suu; substr($suu, 0, 0, "ab"); my $sun = 12345; substr($sun, 1, 2) = "x"; print "$sut $suu $sun\n"; }   #=> X ab 1x45
{ my %eah = (a => 1); my @eau = each %eah; @eau = each %eah; my $eac = @eau; eval q{@eau = (3, 4)}; print "$eac ", scalar(@eau), "\n"; }   #=> 0 2
{ my %hsa; my $hsr = [ %hsa = (1,2,1,3,1,4,1,5) ]; print join(":", %hsa = qw(a 1 a 2 b 3 c 4 d 5 d 6)), " $#$hsr @$hsr ", join(":", %hsa = (1..3)), "\n"; }   #=> a:2:b:3:c:4:d:6 1 1 5 1:2:3:
sub ptra () { 1 } sub ptrb ($$) { 1 } sub ptrc { 1 }
print "[", prototype(\&ptra), "] ", prototype(\&ptrb), " ", (prototype(\&ptrc) // "u"), " ", prototype("ptrb"), "\n";   #=> [] $$ u $$
@lcb = qw(a b); { local @lcb = local(@lcb) = qw(foo bar baz); my $lc1 = "@lcb"; { local (@lcm) = local(@lcb) = qw(x y); $lc1 .= "|@lcb|@lcm"; } print "$lc1|@lcb"; } print "|@lcb\n";   #=> foo bar baz|x y|x y|foo bar baz|a b
{ my @clc; eval { @clc = caller(0) }; my $cl1 = "$clc[3]/" . ($clc[4] ? 1 : 0); eval q{ @clc = caller(0) }; print "$cl1 $clc[3]/", ($clc[4] ? 1 : 0), "\n"; }   #=> (eval)/0 (eval)/0
sub cl11 { my @s = caller(0); scalar @s } print cl11(), " ", eval q< my @s = caller(0); return scalar @s; >, "\n";   #=> 11 11
{ package BlF; sub mk { bless {} } } { my $bo = bless [], ""; my $be = eval { bless {}, $bo } ? "" : "die"; print ref(bless []), " ", ref(BlF::mk()), " ", ref($bo), " $be\n"; }   #=> main BlF main die
{ my (%sh, $sx); my $c1 = scalar(%sh = (1,2,1,3,1,5)); my $c2 = scalar(($sx,%sh) = (0,1,2,3)); print "$c1 $c2 $sx ", join(",", map {"$_=" . ($sh{$_} // "u")} sort keys %sh), " ", scalar(%sh = (1..3)), "\n"; }   #=> 6 4 0 1=2,3=u 3
{ local $_ = "aXbX"; s/X/pos/ge; my $so = "ab"; $so =~ s/(a)/\101\1/; print "$_ $so\n"; }   #=> a1b3 Aab
{ local $_ = "aaaaa"; pos = 3; my $gn = s/\Ga/x/g; my $g1 = "$_ $gn"; $_ = "aaaaa"; $gn = s/\Ga/y/g; print "$g1 $_ $gn\n"; }   #=> aaaxx 2 yyyyy 5
{ local $_ = "xx"; my $en = s/(\d*|x)/<$1>/g; print "$en $_\n"; }   #=> 5 <><x><><x><>
sub LTQ::TIESCALAR { bless [], "LTQ" } sub LTQ::FETCH { "F" } sub LTQ::STORE {}
{ local $_ = "out"; my $lt = ""; { local *_; $_ = "in"; } $lt .= $_; { local *_; tie $_, "LTQ"; $lt .= $_; } $_ = "ab"; s/a/A/; print "$lt $_\n"; }   #=> outF Ab
{ my %dk = (g => "G", 2 => "two"); "g" =~ /(.)/; print "$dk{lc $1}|$dk{ uc($1) }|$dk{1+1}\n"; }   #=> G||two
{ my $pr = []; print sprintf("%p", $pr) =~ /^[0-9a-f]+$/ ? "ok" : "no", sprintf("%-20p|", $pr) =~ /^[0-9a-f]+ +\|$/ ? "ok" : "no", "\n"; }   #=> okok
{ my $bm = "a" =~ /a/; print sprintf("%d %.1f %x|%-3p|", $bm, 1 == 1, 2 > 1, 1) =~ /^1 1\.0 1\|[0-9a-f]+ *\|$/ ? "ok" : "no", "\n"; }   #=> ok
{ local $@ = "foo"; eval undef; my $eu = "[$@]"; my @ea = qw(a b c); my @eb = eval @ea; print "$eu @eb\n"; }   #=> [] 3
{ eval q{$sp = /}; print $@ =~ /^Search pattern not terminated/ ? "ok" : "no:$@", "\n"; }   #=> ok
{ my @ra = (7, 8); my @rb = (1, 2, 3); my $rf = sub { return (@ra, @rb) }; my @rr = $rf->(); print scalar(@rr), " @rr\n"; }   #=> 5 7 8 1 2 3
{ my @la = (7, 8); my $ly = 1; my $l1 = sub { if ($ly) { @la } }->(); my $l2 = sub { return $ly ? do { 1; @la } : 0 }->(); my $l3 = sub { if (!$ly) { 1 } else { @la, 9 } }->(); my @l4 = sub { if ($ly) { @la } }->(); print "$l1 $l2 $l3 @l4\n"; }   #=> 2 2 9 7 8
{ use utf8; my $qm = quotemeta("a.\x{263A}\x{D7}\x{D8}"); print length($qm), " ", ($qm eq "a\\.\\\x{263A}\\\x{D7}\x{D8}" ? "ok" : "no"), "\n"; }   #=> 8 ok
{ my $fa = "HeLLo.*"; print "\F$fa\E|", (defined(lc(undef)) ? 1 : 0), uc(5), CORE::fc("AB"), "\n"; }   #=> hello.*|15ab
{ use feature "state"; my @sr = map { state $sx = $_; } qw(a b c); my $sf = sub { state $sy = shift; }; print "@sr ", $sf->(1), $sf->(2), "\n"; }   #=> a a a 11
{ my $cw; local $SIG{__WARN__} = sub { $cw = shift }; open(my $cf, "<", $0); my $cl = <$cf>; { local $/ = undef; warn "w"; } print $cw =~ /, <\$cf> chunk 1\.$/ ? "ok" : "no:$cw", "\n"; close $cf; }   #=> ok
{ my $bf = eval { open my $bfh, "<&", "no_such_handle_x"; 1 } ? "no" : $@; print $bf =~ /^Bad filehandle: no_such_handle_x at / ? "ok" : "no:$bf", "\n"; }   #=> ok
{ open(CLU, "<", $0) or die; my $cu = <CLU>; print join("|", close CLU, "x"), "\n"; }   #=> 1|x
require mro;
{ package MroA; our @ISA = (); package MroB; our @ISA = qw(MroA); package MroC; our @ISA = qw(MroB); package main; eval { mro::get_linear_isa("MroC", "C3") }; my $mi = $@ =~ /^Invalid mro name: 'C3'/ ? "inv" : "no"; my $mu = mro::is_universal("MroA") ? 1 : 0; @UNIVERSAL::ISA = qw(MroC); $mu .= mro::is_universal("MroA") ? 1 : 0; @UNIVERSAL::ISA = (); print join(",", sort @{mro::get_isarev("MroA")}), " $mi $mu\n"; }   #=> MroB,MroC inv 01
{ package PqProg; sub pw { "w" } package main; push @PqFoo::list, 1, 2; push @PqCed::ISA, "PqProg"; print "@PqFoo::list ", PqCed->pw, " ", (PqCed->isa("PqProg") ? 1 : 0), "\n"; }   #=> 1 2 w 1
{ my @sf = split " ", "\x{3000}a\x{1680}b c"; print scalar(@sf), " ", join(",", @sf), "\n"; }   #=> 3 a,b,c
{ my $wl = ""; my $wt = sub { my $g = wantarray; $wl .= defined $g ? $g : "u"; 1 }; my $wc = sub { sort { $a <=> $b } $wt->() }; $wc->(); my @wg = grep { 1 } $wt->(); print "$wl\n"; }   #=> 11
{ local $_ = "12-345-6789"; /345/p; my $pm = "${^PREMATCH}|${^MATCH}|${^POSTMATCH}"; /(345)/; print "$pm ", (defined ${^MATCH} ? "d" : "u"), "\n"; }   #=> 12-|345|-6789 u
{ my @rq = (1, 2); "abc" =~ /(.)(.)/; my $ra = "A@{+}B" eq "A2 1 2B" ? "d" : "-"; $ra .= "A2 1 2B" =~ /^A@{+}B$/ ? "c" : "-"; print ("1 2" =~ /^@rq$/ ? "a" : "-", "1 2" =~ /^@{rq}$/ ? "b" : "-", "$ra\n"); }   #=> abdc
{ package QmT; sub qg { $::qmc++; $main::qmd += 2 } package main; QmT::qg(); QmT::qg(); my @qa = (1); my $qn = push @qa; print "$::qmc $main::qmd $qn\n"; }   #=> 2 4 1
{ my %uh = (foo => "hi"); undef $uh{foo}; my @ua = (1, 2); undef $ua[0]; my $ur = {a => 1}; undef $ur->{a}; print defined($uh{foo}) ? "d" : "u", exists $uh{foo} ? "e" : "n", defined $ua[0] ? "d" : "u", scalar(@ua), defined $ur->{a} ? "d" : "u", "\n"; }   #=> ueu2u
{ my $wz = sub { while (0) { } }; my $we = sub { while ("") { } }; print "[", scalar($wz->()), "][", scalar($we->()), "]\n"; }   #=> [0][]
{ my $SFH = "SFHX"; open($SFH, "<", $0) or die; my $s1 = <$SFH>; my $s2 = <SFHX>; print((length($s1) && length($s2)) ? "ok" : "no", " $SFH ", eof(SFHX) ? 1 : 0, "\n"); close $SFH; }   #=> ok SFHX 0
{ my $SKF = "SKFX"; open($SKF, "<", $0) or die; my $k1 = <$SKF>; my $kp = tell($SKF); seek($SKF, 0, 0); my $k2 = <SKFX>; print(($k1 eq $k2 && $kp > 0) ? "ok" : "no", " ", tell(NO_SUCH_FH), "\n"); close $SKF; }   #=> ok -1
{ my ($pin, $pout); pipe($pin, $pout) or die "pipe"; syswrite $pout, "pi\n"; close $pout; my $pl = "a"; $pl .= readline $pin; pipe PRD, PWR or die; print PWR "x\n"; close PWR; my $pm = <PRD>; chomp $pl; chomp $pm; print "$pl $pm\n"; }   #=> api x
if ($^O eq "MSWin32") { print "t=1 u abort\n" } else { my ($ai, $ao); pipe $ai, $ao; my $at = 0; my $ar = eval { local $SIG{ALRM} = sub { $at = 1; die "abort\n" }; alarm 1; my $x = readline $ai; alarm 0; 1 }; print "t=$at ", (defined $ar ? "r" : "u"), " $@"; }   #=> t=1 u abort
{ use warnings; my @hw; local $SIG{__WARN__} = sub { push @hw, $_[0] }; my %hh = (1 .. 3); my $hr = { 1, 2, 3 }; my %hk = (a => 1); print scalar(@hw), " ", ($hw[0] =~ /^Odd number of elements in hash assignment at / ? 1 : 0), ($hw[1] =~ /^Odd number of elements in anonymous hash at / ? 1 : 0), "\n"; }   #=> 2 11
{ my %he = (); my %hf = (a => 1); my %hu; print !%he ? "e" : "n", %hf ? "y" : "-", %hu ? "y" : "-", "\n"; }   #=> ey-
{ open(STFH, "<", $0) or die; my @st = stat(STFH); my ($snl) = (stat(STFH))[3]; my @sg = stat(*STFH); print scalar(@st), " $snl ", scalar(@sg), "\n"; close STFH; }   #=> 13 1 13
{ my $ftn = "./p2-ft-$$.txt"; open(my $fw, ">", $ftn) or die; print $fw "text line\n" x 5; close $fw; open(FTFH, "<", $ftn) or die; unlink $ftn; my $ft = (-T FTFH ? "T" : "-") . (-B FTFH ? "B" : "-"); my @fa = <FTFH>; print "$ft", (-T FTFH ? "T" : "-"), (-B FTFH ? "B" : "-"), "\n"; close FTFH; }   #=> T-TB
{ my @sa = stat "Makefile"; my @sb = stat _; eval { lstat _ }; my $le = $@ =~ /^The stat preceding lstat\(\) wasn't an lstat at / ? 1 : 0; lstat "Makefile"; eval { lstat _ }; print scalar(@sb), " ", ($sa[7] == $sb[7] ? 1 : 0), " $le [$@]\n"; }   #=> 13 1 1 []
{ my $mtn = "./p2-mt-$$.txt"; $^T -= 1000; open(my $mw, ">", $mtn) or die; close $mw; my $mneg = (-M $mtn) < 0 ? 1 : 0; $^T += 2000; my $mpos = (-M $mtn) > 0 ? 1 : 0; unlink $mtn; print "$mneg $mpos\n"; }   #=> 1 1
if ($^O eq "MSWin32") { print "1 / /\n" } else { my $cdo = `pwd`; chomp $cdo; local $ENV{HOME} = "/"; my $cda = chdir() ? 1 : 0; my $cdp = `pwd`; chomp $cdp; chdir $cdo; chdir; my $cdq = `pwd`; chomp $cdq; chdir $cdo; print "$cda $cdp $cdq\n"; }   #=> 1 / /
{ my @rda = (7, 8); my @rdb = (11 .. 13); my @rdx = sub { do { return do { 1; @rda }, do { 2; @rdb } }; 3 }->(); my @rdy = sub { return do { 1; @rda, @rdb } }->(); print "@rdx|@rdy\n"; }   #=> 7 8 11 12 13|7 8 11 12 13
{ my $rsc = sub { 1 }; my $rs1 = $rsc->(); $rsc = sub { 2 }; print $rs1, $rsc->(), "\n"; }   #=> 12
{ use Errno qw(ENOENT EISDIR); open(my $ef, "<", "/nonexistent/p2-x") ? 0 : 1; print ENOENT() > 0 ? 1 : 0, " ", ($! == ENOENT ? 1 : 0), " ", ($!+0 == ENOENT() ? 1 : 0), " ", ($! == EISDIR ? 1 : 0), "\n"; }   #=> 1 1 1 0
{ use File::Spec::Functions qw(catdir splitdir); print catdir("a", "b"), " ", join("|", splitdir("x/y")), "\n"; }   #=> a/b x|y
{ $! = 0; print NOSUCHFH "x"; my $eb = $!+0; open(my $df, "<", "."); my $dl = <$df>; my $de = $!+0; print $eb > 0 ? 1 : 0, " ", defined $dl && $^O ne "netbsd" ? "d" : "u", " ", $de > 0 || $^O eq "netbsd" ? 1 : 0, "\n"; }   #=> 1 u 1
{ open(RDFH, "<", $0) or die; my $rdb; my $rdn = read RDFH, $rdb, 3; read RDFH, $rdb, 2, 3; print "$rdn ", length($rdb), "\n"; close RDFH; }   #=> 3 5
{ sub dsn { 1 } eval q{do dsn("arg")}; my $dse = $@ =~ /\Asyntax error/ ? 1 : 0; $@ = "x"; $! = 0; my $dsr = do "/nonexistent/p2-do-file"; print "$dse [$@] ", defined $dsr ? "d" : "u", " ", ($!+0 > 0 ? 1 : 0), "\n"; }   #=> 1 [] u 1
{ my @lrb = (21, 22); my @lrx = ((do { @lrb }) x 2); my @lry = (5, (do { my $z; @lrb }) x 0); print "@lrx|@lry\n"; }   #=> 21 22 21 22|5
{ my @tpa = (11, 12); my $tps = sub { return do { 1; (wantarray ? reverse(@tpa) : '99') }; }; my @tpl = $tps->(); my $tpv = $tps->(); my $tpu = sub { return do { (0 ? @tpa : "98") } }->(); print "@tpl $tpv $tpu\n"; }   #=> 12 11 99 98
{ my @cla = (7, 8); my @clb = (11 .. 15); my $cl1 = sub { return do { 1; @cla, @clb } }->(); my $cl2 = sub { return do { 1; @cla }, do { 2; @clb } }->(); my $cl3 = sub { 1; @cla, @clb }->(); my @cl4 = sub { @cla, @clb }->(); print "$cl1 $cl2 $cl3 ", scalar(@cl4), "\n"; }   #=> 5 5 5 7
{ my @rpa = (11, 12); my @rpb = (21, 22, 23); my $rpc = sub { my ($y) = @_; return (do { my $z; @rpa }, (do { my $z; @rpb }) x $y); }; my $rp0 = $rpc->(0); my $rp2 = $rpc->(2); my @rpl = $rpc->(1); print "[$rp0] [$rp2] @rpl\n"; }   #=> [] [33] 11 12 21 22 23
{ my $bsr = bsfunc(3); print "$bsr\n"; { package BSPkg; sub main::bsfunc { return $_[0] * 2 . __PACKAGE__ } } }   #=> 6BSPkg
{ package MD; sub d { "MD::d" } package MB; sub d { "MB::d" } package main; @MA::ISA = ("MB", "MD"); my @md = (MA->d); delete $MB::{d}; push @md, MA->d, (exists $MB::{d} ? 1 : 0), (exists $MD::{d} ? 1 : 0); sub MB::e { "e" } undef &MB::e; push @md, (defined(&MB::e) ? 1 : 0), scalar((eval { MB->e }, ($@ =~ /^Undefined subroutine &MB::e called/))); { local *MD::d; push @md, eval { MA->d } || "nope"; } push @md, MA->d; print "@md\n"; }   #=> MB::d MD::d 0 1 0 1 nope MD::d
{ my $sax; my $sar = substr($sax = "ab", 0, 0, "XY"); substr(my $sbx = "ab", 1, 0, "Q") if 0; print "$sax [$sar]\n"; }   #=> XYab []
{ my $evh = eval q{ evhoisted(2) }; print "$evh\n"; } sub evhoisted { $_[0] * 3 }   #=> 6
