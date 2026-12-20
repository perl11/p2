# attributes of cperl methods besides the combinations: built-ins, MODIFY_CODE_ATTRIBUTES handlers, errors
class K {
  sub MODIFY_CODE_ATTRIBUTES { my ($p, $c, @a) = @_; $K::seen .= "@a;"; grep { $_ ne 'Mine' } @a }
  method m :Mine { "m" }
  method n :lvalue :method { "n" }
  method o :before :Mine { push @main::l, "o:b" }
  method o { "o" }
}
print K->new->m, K->new->n, K->new->o, " $K::seen @main::l\n";
my @a = attributes::get(\&K::n); print "@a\n";
eval q{ class K2 { method q :Bogus { 1 } } 1 } or print $@ =~ /^Invalid CODE attribute: Bogus/ ? "ok bogus\n" : "not ok $@\n";
eval q{sub foo :before { 1 }}; print $@ =~ /^The :before attribute is only allowed for named methods in a class or role/ ? "ok plain sub\n" : "not ok $@\n";
