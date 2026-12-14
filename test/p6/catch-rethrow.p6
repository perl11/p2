# CATCH: a handled exception (when/default) ends the block, an unhandled one (no when matched)
# propagates to the outer handler; $!/$_.message is the die message. Checked against raku.
sub f { die "boom"; CATCH { when /zzz/ { say "no" } } }
try { f(); CATCH { default { say "outer: ", .message } } }   #=> outer: boom
sub g { die "x"; CATCH { default { say "caught ", .message } } }
g();                                                          #=> caught x
for 1, 2 -> $n {
    die "neg" if $n == 2;
    say "ok $n";                                              #=> ok 1
    CATCH { when 'neg' { say "caught $n" } }                  #=> caught 2
}
try { die "boom" }
say "[{$!.message}]";                                         #=> [boom]
say "end";                                                    #=> end
# `return` in a block with a CATCH leaves the sub, not only that block
sub h { if 1 { return 1; CATCH { default { say "c" } } }; 2 }
say h();                                                      #=> 1
sub kk { for 1..3 -> $i { return $i if $i == 2; CATCH { default { } } }; 9 }
say kk();                                                     #=> 2
sub deep { if 1 { if 1 { return "deep"; CATCH { default { } } }; say "no"; CATCH { default { } } }; "no2" }
say deep();                                                   #=> deep
sub inner { if 1 { my $f = sub { return 5 }; say $f(); CATCH { default { } } }; "inner-end" }
say inner();                                                  #=> 5
                                                              #=> inner-end
sub bare { if 1 { return; CATCH { default { } } }; "no" }
say bare().defined;                                           #=> False
