# a BEGIN block that calls a sub of a file an earlier BEGIN block requires runs in program order, after it
BEGIN { require "./test/p5/begin-deferred.pm"; }
BEGIN { helper_from_file("second BEGIN"); }
print "main\n";
