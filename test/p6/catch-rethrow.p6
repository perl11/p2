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
