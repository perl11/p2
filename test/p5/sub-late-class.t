# a class defined at the end of the file is there when the program starts (perl defines subs at compile time)
tie my $lc, 'LateTie';
print "$lc\n";                       #=> fetched
print LateObj->hello, "\n";           #=> hello from LateObj
package LateTie;
sub TIESCALAR { bless {}, shift }
sub FETCH { "fetched" }
package LateObj;
sub hello { "hello from " . shift }
