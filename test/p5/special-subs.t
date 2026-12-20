# DESTROY { .. } and AUTOLOAD { .. } without `sub` define the subs (they ran as bare blocks: a return in them left the program)
package X;
DESTROY { return unless $X::d; print "destroy\n" }
AUTOLOAD { my $n = $X::AUTOLOAD; $n =~ s/.*:://; return if $n eq 'DESTROY'; print "auto $n\n" }
package main;
print "after\n";
X->foo;
print defined &X::DESTROY ? "defined\n" : "undefined\n";
