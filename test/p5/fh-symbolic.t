#!perl
# open($name, ..) makes a handle of that name: every operation finds it
our $F = "tmp_symfh_$$"; open(W, ">", $F); print W "hello\n"; close W;
sub c1 { my $in; open($in,'<',$F); my $buf; my $n=read($in,$buf,100); print "c1 n=$n buf=$buf\n"; }
sub c2 { my $in=$F; open($in,'<',$F); my $buf=''; my $n=read($in,$buf,100); print "c2 n=$n buf=$buf\n"; }
sub c3 { my $in="xyz"; open($in,'<',$F); my $n=read($in,my $buf,100); print "c3 n=$n buf=$buf\n"; print eof($in)?1:0,"\n"; binmode $in; print defined fileno($in)?1:0,"\n"; seek($in,0,0); my @l=<$in>; print "@l"; seek $in,0,0; print scalar(<$in>); seek $in,0,0; print getc($in),"\n"; sysseek $in,0,0; print sysread($in,$b,3),$b,"\n"; close $in; }
c1(); c2(); c3();
unlink $F;
#=> c1 n=6 buf=hello
#=> 
#=> c2 n=6 buf=hello
#=> 
#=> c3 n=6 buf=hello
#=> 
#=> 1
#=> 1
#=> hello
#=> hello
#=> h
#=> 3hel
