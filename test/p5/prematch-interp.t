# "$`" / "$'" interpolate in double quoted strings
"xaby" =~ /ab/;
print "[$`|$&|$']\n";                           #=> [x|ab|y]
