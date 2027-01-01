# subscript adverbs :exists :delete :k :v :kv :p, also with a slice or Whatever
my %h = a=>1,b=>2; say %h<a>:exists, %h<z>:exists; say %h<z>:!exists; say %h<a b>:v; say %h<a>:p; say %h<a b>:kv; say %h<z>:p; say %h<a>:delete:p; say %h;
my @a = 5,6,7; say @a[1]:kv; say @a[0,5]:k; say @a[]:p; say %h{*}:k; say @a[1]:exists; say %h<b>:delete; say %h.elems; my @m = [1,2],[3,4]; say @m[1][0];
#=> TrueFalse
#=> True
#=> (1 2)
#=> a => 1
#=> (a 1 b 2)
#=> ()
#=> a => 1
#=> {b => 2}
#=> (1 6)
#=> (0)
#=> (0 => 5 1 => 6 2 => 7)
#=> (b)
#=> True
#=> 2
#=> 0
#=> 3
