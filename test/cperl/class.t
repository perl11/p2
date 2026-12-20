# cperl classes (perlclass): has fields, methods, roles, is/does, Mu::new, accessors, fields, C3 and next::method
my %h = (has, 1); # has is no keyword outside a class
class Foo {
  has $a = 0;
  has $b = 1;
  method meth1 { $a + 1 }
  multi method mul1 (Foo $self, Int $x) { $x * $b }
  sub sub1 ($c) { 0 - $c }
}
print __PACKAGE__, "\n";
my $c = new Foo;
print ref $c, " ", ref(Foo->new), "\n";
print $c->meth1, " ", $c->mul1(3), " ", Foo::sub1(1), "\n";
eval "Foo->sub1(1);";   print $@ =~ /Invalid method/ ? "ok invalid method\n" : "not ok: $@\n";
eval "Foo::meth1('Foo');"; print $@ =~ /Invalid subroutine/ ? "ok invalid sub\n" : "not ok: $@\n";
print $c->a, "\n";
$c->a = 5;
print $c->a, " ", $c->meth1, "\n";
class Baz1 is Foo {}
print "@Baz1::ISA\n";
my $b = new Baz1; print ref $b, " ", $b->b, "\n";
role Foo1 { has $r = 7; method rm { "rm $r" } }
class Baz2 is Foo1 {}
my $b2 = Baz2->new; print $b2->r, " ", $b2->rm, "\n";
class Baz3 { has @a; has %h; }
my Baz3 $b3 = new Baz3; $b3->a = (0,1); print scalar($b3->a), "\n";
$b3->h = (has => "field"); print scalar($b3->h), "\n";
role P5 { has $p1 = 1; has $p2 = 2; }
class Two does P5 does Foo1 { method sum { $p1 + $p2 + $r } }
print join(",", map { $_->name } Two->new->fields), " ", Two->new->sum, "\n";
class Def6 { has $x = 1; has @a = (1,2); has $s = "s"; }
my $d6 = Def6->new; $d6->x = 5;
print Def6->new->x, " ", scalar(Def6->new->a), " ", Def6->new(3)->x, "\n";
eval 'class Bad6 { has NoSuchClass6 $x; } 1'; print $@ =~ /^No such class NoSuchClass6/ ? "ok no such class\n" : "not ok: $@\n";
eval q{
class A7 { method m7 { "A" } }
class B7 is A7 { method m7 { "B" . $self->next::method } }
class C7 is A7 { method m7 { "C" . $self->next::method } }
class D7 is B7 is C7 { method m7 { "D" . $self->next::method } }
print mro::get_mro("D7"), " ", D7->new->m7, "\n";
1 } or print $@;
