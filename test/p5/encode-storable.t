#!perl
# p2's own Encode and Storable
use Encode; use Storable qw(dclone freeze thaw store retrieve);
my $s = "a\x{e9}\x{263a}"; my $b = encode("UTF-8", $s); print length($b), " ", join(",", map { ord } split //, $b), "\n";
print decode("utf8", $b) eq $s ? "same\n" : "diff\n"; print length(encode_utf8("\x{100}")), length(decode_utf8("\xc4\x80")), "\n";
print encode("latin1", "x\x{263a}"), encode("ascii", "x\x{e9}", Encode::FB_PERLQQ), encode("iso-8859-1", "\x{263a}", Encode::FB_XMLCREF), "\n";
print find_encoding("latin1")->name, " ", find_encoding("UTF-8")->name, " ", defined find_encoding("nope") ? 1 : 0, "\n";
print unpack("H*", encode("UTF-16BE", "A\x{10000}")), " ", decode("UTF-16LE", "A\0B\0"), "\n"; eval { decode("UTF-8", "\xff", Encode::FB_CROAK) }; print $@ ? "croak\n" : "none\n"; print length(decode("UTF-8", "a\xffb")), "\n";
my $d = { a => [1, 2, { b => undef }], o => bless({ x => 1 }, 'O') }; $d->{self} = $d; my $c = dclone($d); print $c->{a}[1], ref $c->{o}, $c->{o}{x}, $c->{self} == $c ? 1 : 0, $c->{a} != $d->{a} ? 1 : 0, "\n";
my $t = thaw(freeze([1, { k => 'v' }])); print $t->[0], $t->[1]{k}, "\n"; store({ q => 7 }, "st$$.tmp"); print retrieve("st$$.tmp")->{q}, "\n"; unlink "st$$.tmp";
#=> 6 97,195,169,226,152,186
#=> same
#=> 21
#=> x?x\x{00e9}&#x263a;
#=> iso-8859-1 utf-8-strict 0
#=> 0041d800dc00 AB
#=> croak
#=> 3
#=> 2O111
#=> 1v
#=> 7
