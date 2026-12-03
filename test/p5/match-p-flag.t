# the /p flag; ${^PREMATCH} ${^MATCH} ${^POSTMATCH}; s/// sets the match variables
print "y\n" if "ab" =~ /a/p;                     #=> y
$_ = "ab"; /b/p;
print "${^PREMATCH}|${^MATCH}\n";                #=> a|b
$_ = "12-345"; s/(\d)-/x/p;
print "$_ ${^PREMATCH}|${^MATCH}|${^POSTMATCH} $1\n";   #=> 1x345 1|2-|345 2
$_ = "12-345"; s/-/x/;
print "[$`|$&|$']\n";                            #=> [12|-|345]
