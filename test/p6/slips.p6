# slips: |LIST, slip(..) and Empty in lists and as the value of a map block
say (1,2).map({ $_ => 1 });
say (1,2).map({ ($_, 1) });
say (1,2).map({ |($_, 1) });
say (1,2).map({ $_, 1 }).elems;
say (1..3).map({ $_ == 2 ?? Empty !! $_ });
say (1..4).map({ next if $_ == 2; $_ * 2 });
my %h = (1,2).map({ $_ => $_ * 2 });
say %h<2>;
my %g = <a b>.map: { $_ => 1 };
say %g.elems;
say map({ $_ + 1 }, 1, 2);
say (1,Empty,2).elems;
my @e = Empty;
say @e.elems;
say ((1,2),(3,4)).map({ .elems });
say (1..2).map({ slip($_, $_) });
say (1..3).map(-> $a { ($a xx 2) }).flat;
say <a b>.map({ .uc, .lc }).flat.elems;
say (1..3).flatmap({ ($_, $_) });
my @y = |(1,2);
say @y.elems;
sub sl { |(1,2,3) };
say (0, |sl(), 9).elems;
my @w = 1, slip(2,3), 4;
say @w;
say (1..3).map({ |(1..$_) }).join(",");
#=> (1 => 1 2 => 1)
#=> ((1 1) (2 1))
#=> (1 1 2 1)
#=> 2
#=> (1 3)
#=> (2 6 8)
#=> 4
#=> 2
#=> (2 3)
#=> 2
#=> 0
#=> (2 2)
#=> (1 1 2 2)
#=> (1 1 2 2 3 3)
#=> 4
#=> (1 1 2 2 3 3)
#=> 2
#=> 5
#=> [1 2 3 4]
#=> 1,1,2,1,2,3
