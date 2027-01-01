#!perl
# Unicode properties: perl's names, blocks, user defined ones
sub InKana { "3040\t309F\n30A0\t30FF\n" } sub InKanaA { "+utf8::InHiragana\n+utf8::InKatakana\n-utf8::IsCn\n" } sub InNotKana { "!utf8::InHiragana\n-utf8::InKatakana\n" } sub IsCons { "0061 007a\n-0061\n-0065\n" }
sub Other::IsClass { "0040 005F\n" } sub IsBoth { "+main::IsCons\n+Other::IsClass\n" } sub IsUp { my $i = shift; "+utf8::" . ($i ? "Cased_Letter" : "Lu") . "\n" }
for my $c (0x3040, 0x3041, 0x61, 0x62, 0x41) { my $s = chr $c; print map({ $s =~ $_ ? 1 : 0 } qr/\p{InKana}/, qr/\P{InKana}/, qr/\p{InKanaA}/, qr/\p{InNotKana}/, qr/\p{IsCons}/, qr/\p{IsBoth}/, qr/[\p{IsCons}A]/, qr/[^\p{IsCons}A]/, qr/\p{IsUp}/, qr/\p{IsUp}/i), " "; }
print "\n";
for my $p ('IsLl', 'InBasicLatin', 'in-latin1_SUPPLEMENT', ' ^ In Latin 1 Supplement ', 'Block=LatinExtendedA', 'Category=UppercaseLetter', 'IsAlnum', 'PosixAlpha', 'InGreek', 'BidiClass: ArabicLetter', 'Script=Latin', 'L_', '^Lu', 'Assigned') {
  print "$p:"; for my $c (0x21, 0x41, 0x62, 0xe9, 0x100, 0x3b1, 0x5bf, 0x710) { my $s = chr $c; print " ", $s =~ /\p{$p}/ ? 1 : 0, $s =~ /\P{$p}/ ? 1 : 0 } print "\n";
}
for my $p ('foo', 'Isfoo=3') { eval { "a" =~ /x?\p{$p}/ }; print $@ =~ /^(Can't find Unicode property definition "[^"]*" in regex)/ ? "$1\n" : "no error\n" }
#=> 1000000100 1010000100 0101000101 0101111001 0101011011 
#=> IsLl: 01 01 10 10 01 10 01 01
#=> InBasicLatin: 10 10 10 01 01 01 01 01
#=> in-latin1_SUPPLEMENT: 01 01 01 10 01 01 01 01
#=>  ^ In Latin 1 Supplement : 10 10 10 01 10 10 10 10
#=> Block=LatinExtendedA: 01 01 01 01 10 01 01 01
#=> Category=UppercaseLetter: 01 10 01 01 10 01 01 01
#=> IsAlnum: 01 10 10 10 10 10 10 10
#=> PosixAlpha: 01 10 10 01 01 01 01 01
#=> InGreek: 01 01 01 01 01 10 01 01
#=> BidiClass: ArabicLetter: 01 01 01 01 01 01 01 10
#=> Script=Latin: 01 10 10 10 10 01 01 01
#=> L_: 01 10 10 10 10 10 01 01
#=> ^Lu: 10 01 10 10 01 10 10 10
#=> Assigned: 10 10 10 10 10 10 10 10
#=> Can't find Unicode property definition "foo" in regex
#=> Can't find Unicode property definition "Isfoo=3" in regex
