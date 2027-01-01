# unicmp and .collate (UTS #10), repeated and typographic quote delimiters
say "a" unicmp "B"; say "a" cmp "B"; say "é" unicmp "f"; say <b A a B é e f>.collate;
say Q««a b»»; say Q<<a b>>; say q『x』; say "co-op" unicmp "coop"; say "a" unicmp "a"; say "ab" unicmp "a"; say q<<a>>;
say "resume" unicmp "résumé"; say <z a Z A>.sort; say <z a Z A>.collate;
#=> Less
#=> More
#=> Less
#=> (a A b B e é f)
#=> a b
#=> a b
#=> x
#=> Less
#=> Same
#=> More
#=> a
#=> Less
#=> (A Z a z)
#=> (a A z Z)
