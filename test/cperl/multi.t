# cperl multi dispatch: multi subs and methods, coretypes, classes, roles, arity, errors
multi sub mf (Int $x) { "Int" }
multi sub mf (Str $x) { "Str" }
multi mf (Num $x)     { "Num" }
multi mf ($x, $y)     { "AnyAny" }
print mf(42), " ", mf("x"), " ", mf(1.5), " ", mf(1, 2), "\n";
{ my $u = 42; my $s = "x"; my $n = 2.25; print mf($u), " ", mf($s), " ", mf($n), "\n"; }
print defined &mf ? "proto " : "", &{"mf(Int)"}(0), "\n";
my $r = \&mf; print $r->(5), " ", $r->("z"), "\n";
multi num1 (Num $x) { "Num" } multi num1 (Str $x) { "Str" } print num1(3), "\n";
multi uin1 (UInt $x) { "UInt" } multi uin1 (Int $x) { "Int" } print uin1(3), " ", uin1(-3), "\n";
multi opt1 (Int $x) { "one" } multi opt1 (Int $x, Int $y?) { "two" } multi slu1 (Int $x, @rest) { "slurpy" }
print opt1(1), " ", opt1(1, 1), " ", slu1(1, 2, 3), "\n";
eval { mf([]) }; print $@ =~ /^No matching multi subroutine for main::mf\(ARRAY\)/ ? "ok\n" : "not ok $@\n";
eval 'multi mf (Int $z) { "dup" }'; print $@ =~ /^Duplicate multi candidate mf\(Int\)/ ? "ok\n" : "not ok $@\n";
eval 'sub mf { "plain" }'; print $@ =~ /^Cannot redefine the multi subroutine main::mf as non-multi/ ? "ok\n" : "not ok $@\n";
eval 'sub plain1 { 1 } multi plain1 (Int $x) { 2 }'; print $@ =~ /^Cannot add multi candidate plain1\(Int\) to the non-multi subroutine (main::)?plain1/ ? "ok\n" : "not ok $@\n";
class MA { has $va = 1; multi method m (Int $a) { "MA::m(Int)" } multi method m (Str $a) { "MA::m(Str)" } }
class MB is MA { multi method m (Int $a) { "MB::m(Int)" } multi method m (Num $a) { "MB::m(Num)" } }
my ($ma, $mb) = (MA->new, MB->new);
print $ma->m(1), " ", $ma->m("x"), " ", $mb->m(1), " ", $mb->m(2.5), " ", $mb->m("x"), " ", MB->m(1), "\n";
eval { $ma->m(2.5) }; print $@ =~ /^No matching multi method for MA::m\(MA, Num\)/ ? "ok\n" : "not ok $@\n";
class MC { multi method t (MA $x) { "t(MA)" } multi method t (MB $x) { "t(MB)" } multi method t (Mu $x) { "t(Mu)" } }
my $mc = MC->new; print $mc->t($mb), " ", $mc->t($ma), " ", $mc->t(42), "\n";
role MR { multi method r (Int $a) { "MR::r(Int)" } multi method r (Str $a) { "MR::r(Str)" } }
class MD does MR { multi method r (Num $a) { "MD::r(Num)" } }
my $md = MD->new; print $md->r(1), " ", $md->r("x"), " ", $md->r(2.5), "\n";
{ package Stringy; use overload '""' => sub { "stringy" }, fallback => 1; sub new { bless {}, shift } }
multi ov1 (Str $x) { "Str:$x" } multi ov1 (Int $x) { "Int" } my $o = Stringy->new; print ov1($o), "\n";
multi lr1 (Int $x, Str $y) { "IS" } multi lr1 (Num $x, Int $y) { "NI" } print lr1(1, "s"), " ", lr1(1, 1), "\n";
multi gt1 (Int $x) { "goto-Int" } multi gt1 (Str $x) { "goto-Str" } sub relay { goto &gt1 } print relay(42), " ", relay("s"), "\n";
my @two = (1, 2); my @one = (7); print mf(@two), " ", mf(@one), " ", ov1(Stringy->new), "\n";
eval 'multi nobody (Int $x);'; print $@ =~ /syntax error|Missing body/ ? "ok body\n" : "not ok $@\n";
multi un1 (Int $x) { "un1" } print un1(1), "\n"; undef &un1;
{ my $i = 1; eval { un1($i) }; } print $@ =~ /^Undefined subroutine &main::un1 called/ ? "ok undef\n" : "not ok $@\n";
