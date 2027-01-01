# code points, graphemes, normal forms, case, string methods
say "e\x[301]".chars;
say "e\x[301]" eq "é";
say "e\x[301]".codes;
say Uni.new(0x44, 0x307, 0x323).NFC.list;
say Uni.new(0x1E0A).NFD.list;
say Uni.new(0xFB01).NFKC.list;
say Uni.new(0x61, 0x62).Str;
say "ab".NFC;
say "\r\n".chars;
say "👩\x[200D]👩\x[200D]👧".chars;
say "🇩🇪🇫🇷".chars;
say "🇩🇪🇫🇷".flip.chars;
say "straße".uc;
say "ÄÖÜ".lc;
say "ǆ".tc;
say "ΑΣ".lc;
say "hello wORLD".wordcase;
say "éa".substr(1, 1);
say "ábcá".index("c");
say "ABC".contains("b", :i);
say "ABC".starts-with("ab", :i);
say "abcabc".indices("c");
say "aaa".indices("aa", :overlap);
say "abc".substr-eq("b", 1);
say "  a\n b".indent(2).raku;
say "  a\n b".indent(-1).raku;
say "  a\n b".indent(*).raku;
say "ff".parse-base(16);
say "abcde".comb(2);
say "abc".samecase("AbC");
say "a b c".words(2);
say 12345.substr(1, 2);
say 123.flip;
say 1.5.chars;
#=> 1
#=> True
#=> 1
#=> (7692 775)
#=> (68 775)
#=> (102 105)
#=> ab
#=> NFC:0x<0061 0062>
#=> 1
#=> 1
#=> 2
#=> 2
#=> STRASSE
#=> äöü
#=> ǅ
#=> ας
#=> Hello World
#=> a
#=> 2
#=> True
#=> True
#=> (2 5)
#=> (0 1)
#=> True
#=> "    a\n   b"
#=> " a\nb"
#=> " a\nb"
#=> 255
#=> (ab cd e)
#=> AbC
#=> (a b)
#=> 23
#=> 321
#=> 3
