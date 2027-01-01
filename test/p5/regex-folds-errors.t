#!perl
# multi-character folds, /a and /aa, /ee, verbs, patterns that backtrack forever, compile errors
for my $c ('"ab" =~ /(?PX<n>foo|bar)/', '"ab" =~ m'."'*a'i", '"ab" =~ /(?(1)a|b|c)/', '"ab"=~/[\N{U+}]/', '"ab" =~ /\N{U+4AG3}/', '"ab" =~ /[abc\N]/') {
  my $r = eval $c; my $m = $@; $m =~ s/( in regex;)? marked by.*//s; $m =~ s/ in regex.*| at \(eval.*//s; $m =~ s/ not recognized.*//; print "$c: $m\n";
}
my $b = "Q"; my $s = 'x${b}y'; $s =~ s/(\$\{\w+\})/$1/eeg; print "$s\n";
my $e = "1+2"; (my $t = "a") =~ s/a/$e/ee; print "$t\n";
print "\x{660}" =~ /^\d$/a ? 1 : 0, "\x{17f}" =~ /s/i ? 1 : 0, "\x{17f}" =~ /s/iaa ? 1 : 0, "\x{17f}" =~ /(?aai:s)/ ? 1 : 0, "\n";
print "stra\x{df}e\x{100}" =~ /STRASSE/i ? 1 : 0, "miss" =~ /^MIS+$/i ? 1 : 0, "\x{fb01}rst" =~ /^FIRST$/i ? 1 : 0, "a\x{fb03}" =~ /AFFI/i ? 1 : 0, "\n";
print "first" =~ /(FI)r(ST)/i ? "$1$2" : "-", " ", "x" =~ /(?<=ss)x|x/i ? 1 : 0, "sst" =~ /^(?i:ss)t$/ ? 1 : 0, " ", "office" =~ /(?<o>OFFICE)/i ? $+{o} : 0, "\n";
my $l = "bbbbXcX" . ("a" x 40); print $l =~ /.X(.+)+X/ ? "match $&" : "no", "\n"; print $l =~ /.X(.+)+Y/ ? "match" : "no", "\n";
print "\x{100}" =~ /^[[:lower:]]$/i ? 1 : 0, "\x{3400}" =~ /^\p{L_}/ ? 1 : 0, "\n";
print "a b" =~ /a\N{U+20}b/ ? 1 : 0, "aaa" =~ /^\N{3}$/ ? 1 : 0, "\n";
our $REGMARK; our $REGERROR;
my $w = "foofoo"; $w =~ /foo(*MARK:foo)/; print "$REGMARK|$REGERROR\n"; $w =~ /foo (*MARK:foo) (*FAIL)/x; print "$REGMARK|$REGERROR\n"; $w =~ /fo+(*PRUNE)(*FAIL)/; print "$REGMARK|$REGERROR\n";
#=> "ab" =~ /(?PX<n>foo|bar)/: Sequence (?PX...)
#=> "ab" =~ m'*a'i: Quantifier follows nothing
#=> "ab" =~ /(?(1)a|b|c)/: Switch (?(condition)... contains too many branches
#=> "ab"=~/[\N{U+}]/: Invalid hexadecimal number in \N{U+...}
#=> "ab" =~ /\N{U+4AG3}/: Invalid hexadecimal number in \N{U+...}
#=> "ab" =~ /[abc\N]/: \N in a character class must be a named character: \N{...}
#=> xQy
#=> 3
#=> 0100
#=> 1111
#=> fist 11 office
#=> match bXcX
#=> no
#=> 10
#=> 11
#=> foo|
#=> |foo
#=> |1
