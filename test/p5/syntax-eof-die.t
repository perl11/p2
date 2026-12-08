# a syntax error at the end of the file reaches a $SIG{__DIE__} of a BEGIN block
BEGIN { $SIG{__DIE__} = sub { print $_[0] =~ /\Asyntax error at \S+ line 3, at EOF/ ? "ok\n" : "not ok\n"; exit 0; }; }
print 1+
