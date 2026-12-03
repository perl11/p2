# a bare * value: .pick(*), @a[*]; .end
my @a = <a b c>;
say @a.end;                         #=> 2
say @a.pick(*).sort.join(",");       #=> a,b,c
say @a[*].join(",");                #=> a,b,c
