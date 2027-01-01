#!perl
# pack/unpack templates: groups, counts from data, positions, checksums, errors
sub h { my $x = unpack("H*", $_[0]); $x }
for my $t (['n/a*', 'abc'], ['C/(a)*', 'a', 'b'], ['@4 C', 1], ['a2 @1 a', 'xy', 'z'], ['(a @3)2', 'p', 'q'],
           ['C x!4 N', 1, 5], ['C N X!4 C', 1, 5, 7], ['A5 Z5 a5', 'ab', 'cd', 'ef'],
           ['w', '123456789012345678901234567890'], ['s>l<', -2, -3], ['(sl)>', 1, 2], ['x[N] C', 1], ['H3', "abc"],
           ['B3', "111"], ['u', 'hello world'], ['Z*', 'ab'], ['N/Z*', 'ab'], ['f', 1.5], ['C . C', 1, 3, 9]) {
  my ($f, @v) = @$t;
  print "$f: ", h(pack($f, @v)), "\n";
}
print join("|", unpack('C/a C', "\3abcd")), "\n";
print join("|", unpack('(a2)*', "aabbc")), "\n";
print join("|", unpack('(A)2 @0 a .', "xyz")), "\n";
print join("|", unpack('%8C*', "abc")), "|", join("|", unpack('%32b*', "abc")), "\n";
print join("|", unpack('a/a a', "3abcx")), "\n";
my @e = unpack('N', 'ab'); print scalar(@e), "\n";
print join("|", unpack("W*", pack("W*", 300, 200))), "\n";
print unpack('u', pack('u', "some text")), " ", unpack("p", pack("p", "ptr")), "\n";
for my $t ('y', 'a(', 'n/', 'n/3a', 'a<', 's<>', 'X', '(3a)', 's[a', 'x[a*]') {
  eval { my $x = pack($t, 1) }; print "$t: ", $@ =~ s{ at .*}{}sr, "\n";
  eval { my @x = unpack($t, "abc") }; print "$t: ", $@ =~ s{ at .*}{}sr, "\n";
}
print "\xc8" eq pack("C", 200) ? "eq" : "ne", "\n";
#=> n/a*: 0003616263
#=> C/(a)*: 026162
#=> @4 C: 0000000001
#=> a2 @1 a: 787a
#=> (a @3)2: 700000710000
#=> C x!4 N: 0100000000000005
#=> C N X!4 C: 0100000007
#=> A5 Z5 a5: 616220202063640000006566000000
#=> w: b1eec8bfedc3b9f89de4f1fc9552
#=> s>l<: fffefdffffff
#=> (sl)>: 000100000002
#=> x[N] C: 0000000001
#=> H3: abc0
#=> B3: e0
#=> u: 2b3a26354c3b265c403d565d523b2630600a
#=> Z*: 616200
#=> N/Z*: 00000003616200
#=> f: 0000c03f
#=> C . C: 01000009
#=> abc|100
#=> aa|bb|c
#=> x|y|x|1
#=> 38|10
#=> abc|x
#=> 0
#=> 300|200
#=> some text ptr
#=> y: Invalid type 'y' in pack
#=> y: Invalid type 'y' in unpack
#=> a(: No group ending character ')' found in template
#=> a(: No group ending character ')' found in template
#=> n/: Code missing after '/' in pack
#=> n/: Code missing after '/' in unpack
#=> n/3a: '/' does not take a repeat count in pack
#=> n/3a: '/' does not take a repeat count in unpack
#=> a<: '<' allowed only after types sSiIlLqQjJfFdDpP( in pack
#=> a<: '<' allowed only after types sSiIlLqQjJfFdDpP( in unpack
#=> s<>: Can't use both '<' and '>' after type 's' in pack
#=> s<>: Can't use both '<' and '>' after type 's' in unpack
#=> X: 'X' outside of string in pack
#=> X: 'X' outside of string in unpack
#=> (3a): ()-group starts with a count in pack
#=> (3a): ()-group starts with a count in unpack
#=> s[a: No group ending character ']' found in template
#=> s[a: No group ending character ']' found in template
#=> x[a*]: Within []-length '*' not allowed in pack
#=> x[a*]: Within []-length '*' not allowed in unpack
#=> eq
