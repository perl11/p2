# \ EXPR of a value, ${\ EXPR} in strings and regexes, m+..+ / s-..-..- delimiters, @?
my $x = "a";
print ${\ uc $x}, "|", ${\ "q"}, "\n";              #=> A|q
my $t = \ "q";
print ref($t), " $$t\n";                            #=> SCALAR q
sub f { [1] }
my $r = \f();
print ref($r), " ", $$r->[0], "\n";                 #=> REF 1
print "s ${\ $x}|${\uc $x}|${\$x}\n";               #=> s a|A|a
print "y\n" if "ba" =~ /b${\ $x}/;                  #=> y
print "z\n" if "ba" =~ m+b${\do { "a" }}+;          #=> z
my $s = "a-b"; $s =~ s+-+X+;
print "$s\n";                                       #=> aXb
print "w\n" if "q" =~ qr-q-;                        #=> w
print "e\n" if ! @?;                                #=> e
