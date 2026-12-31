# ~~ and when with a Bool, code or .method on the right side; .so, .not. The expected output:
#=> True
#=> False
#=> False
#=> True
#=> True
#=> False
#=> even
#=> default
#=> long
#=> short
#=> True
#=> True
#=> False
#=> True
#=> False
#=> False
#=> True
#=> False
#=> True
#=> even
say 0 ~~ True; say "a" ~~ False;
say 0 ~~ .so; say "a" ~~ .so; say 0 ~~ .not; say "ab" ~~ .chars == 2;
given 4 { when .is-prime { say "prime" }; when * %% 2 { say "even" }; default { say "other" } }
given 0 { when False { say "no" }; default { say "default" } }
for "abc", "d" { when .chars > 2 { say "long" }; default { say "short" } }
say "a".so; say 0.not; say ().so; say "0".so; say (1,2).not; my %h; say %h.so;
say 4 ~~ (* > 2); say 4 ~~ { $_ > 5 }; my &f = * %% 2; say 4 ~~ &f;
given 4 { when * > 5 { say "gt" }; when { $_ %% 2 } { say "even" } }
