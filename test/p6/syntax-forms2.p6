# definedness operators, blocks with modifiers, slurpy defaults, user postfix
say (5 andthen $_ + 1); say (Any andthen 3).elems; say (Any notandthen 3); say (Nil andthen 'foo' orelse Nil orelse 'bar'); say (Int // 7);
{ say "b$_" } for 1,2; my $w = 0; say [||] 0, 3; say [===] 1,1; say so not(1 == 2); say -«(1,2); my $dd = { $_ * 2 }; say 4.$dd; given 5 { say .$dd; say .?abs };
sub dflt($a = 5, *@r) { "$a|@r[]" }; say dflt(), dflt(1,2,3); say «a b»; my $q = 3; say «a $q c»; say (sub nn($x) { $x * 3 })(4); sub don't { 5 }; say don't;
say 7 !&& 0; my &ff = sub ($x) { $x + 1 }; say ff(2); say (map { $_ * 2 }, 1, 2);
my $m2 = "uc"; say "abc"."$m2"(); say "abc"."uc"(); my ($e, @r) = 1,2,3; say @r; say “a {“b”} c”; multi sub postfix:<!>($n) { [*] 1..$n }; say 5!; say 4.!;
#=> 6
#=> 0
#=> 3
#=> bar
#=> 7
#=> b1
#=> b2
#=> 3
#=> True
#=> True
#=> (-1 -2)
#=> 8
#=> 10
#=> 5
#=> 5|1|2 3
#=> (a b)
#=> (a 3 c)
#=> 12
#=> 5
#=> True
#=> 3
#=> (2 4)
#=> ABC
#=> ABC
#=> [2 3]
#=> a b c
#=> 120
#=> 24
