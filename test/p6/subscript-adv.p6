my %h = a => 1, b => 0;
say %h<a>:exists;       #=> True
say %h<zz>:exists;      #=> False
say %h{'b'}:exists;     #=> True
say (%h<a>:exists);     #=> True
say %h<b>:!exists;      #=> False
my @a = 1, 2, 3;
say @a[1]:exists;       #=> True
say @a[5]:exists;       #=> False
say %h<a>:delete;       #=> 1
say %h<a>:exists;       #=> False
my @b = <x y z>;
my $o = "str";
say "1: @b[0]";         #=> 1: x
say "2: @b[1,2]";       #=> 2: y z
say "3: @b.join(',')";  #=> 3: x,y,z
say "4: $o.uc()";       #=> 4: STR
say "5: $o.chars";      #=> 5: str.chars
say "6: @b";            #=> 6: @b
$_ = "ab";
say "no" if /x/;
say "yes" if /b/;       #=> yes
say $*DISTRO.name.chars > 0;  #=> True
say shell("exit 3").exitcode;    #=> 3
say "a" ~ "b" x 2;      #=> abb
say 1 + 2 ~ 3;          #=> 33
say (1,2,3,4).skip(2);  #=> (3 4)
say (1,2,3).skip;       #=> (2 3)
