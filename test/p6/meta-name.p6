# X.^name: the type name of a value or of a class (and of its objects)
class Foo { }
say 5.^name;                              #=> Int
say "x".^name;                            #=> Str
say True.^name;                           #=> Bool
say Foo.new.^name;                        #=> Foo
say Foo.^name;                            #=> Foo
my %h; say %h.^name;                      #=> Hash
given 5 { say .^name }                    #=> Int
for "a" { say .^name }                    #=> Str
