# method combinations :before :after :around of cperl classes, C3 order, next::method, roles, errors
our @log;
sub logged { my $l = join " ", @log; @log = (); $l }
class A {
  method m ($x) { push @main::log, "A::m($x)"; "A$x" }
  method m ($x) :before { push @main::log, "A:before($x)"; "ignored" }
  method m ($x) :after  { push @main::log, "A:after($x)"; "ignored" }
}
print A->new->m(1), " ", logged(), "\n";
class B is A {
  method m ($x) :before { push @main::log, "B:before($x)" }
  method m ($x) :around { push @main::log, "B:around>"; my $r = "[" . $self->next::method($x) . "]"; push @main::log, "B:around<"; $r }
}
print B->new->m(2), " ", logged(), "\n";
class C is B { method m ($x) { push @main::log, "C::m"; "C" . $self->next::method($x) } }
print C->new->m(3), " ", logged(), "\n";
class DA { method m { push @main::log, "DA"; "DA" } method m :before { push @main::log, "DA:b" } method m :after { push @main::log, "DA:a" } }
class DB is DA { method m :before { push @main::log, "DB:b" } method m :around { push @main::log, "DB:r"; $self->next::method } }
class DC is DA { method m { push @main::log, "DC"; "DC" . $self->next::method } }
class DD is DB is DC { method m :after { push @main::log, "DD:a" } }
print join(",", @{mro::get_linear_isa("DD")}), " ", DD->new->m, " ", logged(), "\n";
class EX { method m { push @main::log, "prim"; 1 } method m :before { die "before died\n" } }
print eval { EX->new->m; 1 } ? "lived" : "died: $@", logged(), "\n";
class AN { method m { "prim" } method m :around { "short" } method m :before { push @main::log, "b" } }
print AN->new->m, " [", logged(), "]\n";
class NC { method m { "nc" } method m :around { my $c = $self->next::can; ref($c) . ":" . $self->$c() } }
print NC->new->m, "\n";
class RR { method m ($n) { $n ? $n + $self->m($n - 1) : 0 } method m ($n) :before { push @main::log, $n } }
print RR->new->m(3), " ", logged(), "\n";
role R { method m :before { push @main::log, "R:b" } method m :after { push @main::log, "R:a" } }
class RC does R { method m { push @main::log, "RC"; "RC" } }
print RC->new->m, " ", logged(), "\n";
class FA { has $x = 5; method x :before { push @main::log, "x:b" } }
print FA->new->x, " ", logged(), "\n";
eval { class NP { method nn :before { 1 } } NP->new->nn; 1 }; print $@ =~ /^Can't locate object method "nn" via package "NP"/ ? "ok\n" : "not ok $@\n";
eval { class NB { method m { 1 } method m :before { $self->next::method } } NB->new->m }; print $@ =~ /^next::method cannot be called from the :before method NB::m:before/ ? "ok\n" : "not ok $@\n";
eval q{ sub foo :before { 1 } }; print $@ =~ /^The :before attribute is only allowed for named methods in a class or role/ ? "ok\n" : "not ok $@\n";
eval q{ class E1 { method m :before :after { 1 } } }; print $@ =~ /^Too many method combination attributes for E1::m/ ? "ok\n" : "not ok $@\n";
# contexts: the primary and around see the caller's, before/after methods are void
class CX {
  method m { wantarray ? "list" : defined(wantarray) ? "scalar" : "void" }
  method m :before { push @main::clog, defined(wantarray) ? "def" : "void" }
}
{ my @l = CX->new->m; my $s = CX->new->m; print "@l $s @main::clog\n"; }
class CY { method m { return (1, 2, 3) }
  method m :around { my @r = $self->next::method; my $n = $self->next::method; (@r, "n=$n") } }
print join(",", CY->new->m), "\n"; { my $s = CY->new->m; print "$s\n"; }
eval q{ class E2 { multi method m (Int $x) :around { 1 } } }; print $@ =~ /^A multi method cannot have the :around attribute/ ? "ok\n" : "not ok $@\n";
class CL { method m { "CL::m" } method m :before { push @main::cl2, "b" } }
print ref(CL->can("m")), " ", CL->can("m")->(CL->new), " @main::cl2\n";
class GA { method m ($x) { "GA($x)" } method m ($x) :before { push @main::ga, "b" } method g ($x) { goto &m } }
print GA->new->g(5), " [@main::ga]\n";
