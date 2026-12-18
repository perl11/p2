# bless/tie with a bareword class, $SIG{__WARN__} as a sub name, "(eval N)" in eval STRING messages. Cross-checked with perl.
package T; sub x {1} package main;
print ref(bless({}, T)), "\n"; my $o = bless {}, Foo::Bar; print ref($o), "\n"; my $p = bless [], Foo; print ref($p), "\n";
eval q{die "x"}; print $@; eval q{die "y"}; print $@;
eval q{eval q{die "z"}; print $@}; eval q{1 +}; print $@ =~ /^syntax error at \(eval \d+\) line/ ? "syn\n" : "no: $@\n";
sub warnhook { print "WARNHOOK $_[0]" } $SIG{__WARN__} = 'warnhook'; warn "dfsds\n"; $SIG{__WARN__} = 'main::warnhook'; warn "two\n";
$SIG{__WARN__} = "::warnhook"; warn "three\n"; $SIG{__WARN__} = 'DEFAULT'; print "end\n";
package TEST; use overload '""' => \&str; sub str { "STR" } package main; my $b = bless {}, TEST; print "$b\n";
