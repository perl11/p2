# Buf and Blob
my $b = Buf.new(1, 2, 255);
say $b; say $b.raku; say $b.elems; say $b[2]; say $b.list;
$b[1] = 300; say $b; $b.push(7, 8); say $b; $b.append(9); say $b.pop; say $b.shift; say $b;
$b.unshift(3); $b.prepend(1, 2); say $b; say $b.subbuf(1, 2); say $b.subbuf(2); say $b.subbuf(1..2);
say $b ~ Buf.new(9); say Blob.new(1, 2) eqv Blob.new(1, 2); say Blob.new(1, 2) eqv Blob.new(1, 3);
say buf8; say Buf.new(1) ~~ Blob; say Blob.new(1) ~~ Buf; say buf8.new(1) ~~ Buf; say blob8.new(5).^name;
say Buf[int16].new(-1, 2); say Buf[int16].new(-1, 2)[0]; say buf16.new(65535).list;
say "héllo".encode; say "héllo".encode("latin-1"); say "héllo".encode.decode; say "héllo".encode("latin-1").decode("latin-1");
say "aé€".encode("utf16"); say "aé€".encode("utf16").decode("utf16"); say "abc".encode.bytes;
my $x = buf8.new; $x.write-int16(0, -2); say $x; say $x.read-int16(0); say $x.read-uint16(0); say $x.read-uint16(0, BigEndian);
$x.write-uint32(0, 0x01020304, BigEndian); say $x; say $x.read-uint32(0, LittleEndian);
$x.write-int128(0, -5); say $x; say $x.read-int128(0); say $x.read-uint128(0); say $x.read-uint64(0); say $x.read-int64(8);
my $w = buf8.write-int32(0, 77); say $w;
say $x.subbuf(0, 2).read-ubits(0, 5); my $z = buf8.new(0, 0); $z.write-ubits(3, 7, 100); say $z; say $z.read-ubits(3, 7); say $z.read-bits(3, 7);
{ $x.read-int16(100); CATCH { default { say "dies" } } }
{ Blob.new(1).write-int8(0, 1); CATCH { default { say "dies" } } }
say Buf.allocate(3); say Buf.allocate(4, 7); say Buf.allocate(5, (1, 2)); say buf8.new(1,2,3).reverse; say +$b; say so Buf.new; say so Buf.new(0);
say Buf.new(1,2) ~& Buf.new(3,1); say Buf.new(1,2) ~| Buf.new(4,1); say Buf.new(1,2) ~^ Buf.new(3,1);
my $s = Buf.new(1..6); say $s.splice(1, 2); say $s; $s.splice(1, 1, (9, 8)); say $s; $s.reallocate(2); say $s;
say Buf.new(1,2).gist; say Blob.new(1,2) cmp Blob.new(1,3); my $t = buf8; say $t.new(4,5); say Buf.new(1,2) eq Buf.new(1,2);
for Buf.new(5,6).list { .say }; say Blob.new("ab".ords); say Blob; say Buf[uint8]; say buf8 === Buf[uint8];
#=> Buf:0x<01 02 FF>
#=> Buf.new(1,2,255)
#=> 3
#=> 255
#=> (1 2 255)
#=> Buf:0x<01 2C FF>
#=> Buf:0x<01 2C FF 07 08>
#=> 9
#=> 1
#=> Buf:0x<2C FF 07 08>
#=> Buf:0x<01 02 03 2C FF 07 08>
#=> Buf:0x<02 03>
#=> Buf:0x<03 2C FF 07 08>
#=> Buf:0x<02 03>
#=> Buf:0x<01 02 03 2C FF 07 08 09>
#=> True
#=> False
#=> (Buf[uint8])
#=> True
#=> False
#=> True
#=> Blob[uint8]
#=> Buf[int16]:0x<FFFF 0002>
#=> -1
#=> (65535)
#=> utf8:0x<68 C3 A9 6C 6C 6F>
#=> Blob[uint8]:0x<68 E9 6C 6C 6F>
#=> héllo
#=> héllo
#=> utf16:0x<0061 00E9 20AC>
#=> aé€
#=> 3
#=> Buf[uint8]:0x<FE FF>
#=> -2
#=> 65534
#=> 65279
#=> Buf[uint8]:0x<01 02 03 04>
#=> 67305985
#=> Buf[uint8]:0x<FB FF FF FF FF FF FF FF FF FF FF FF FF FF FF FF>
#=> -5
#=> 340282366920938463463374607431768211451
#=> 18446744073709551611
#=> -1
#=> Buf[uint8]:0x<4D 00 00 00>
#=> 31
#=> Buf[uint8]:0x<19 00>
#=> 100
#=> -28
#=> dies
#=> dies
#=> Buf:0x<00 00 00>
#=> Buf:0x<07 07 07 07>
#=> Buf:0x<01 02 01 02 01>
#=> Buf[uint8]:0x<03 02 01>
#=> 7
#=> False
#=> True
#=> Buf:0x<01 00>
#=> Buf:0x<05 03>
#=> Buf:0x<02 03>
#=> Buf:0x<02 03>
#=> Buf:0x<01 04 05 06>
#=> Buf:0x<01 09 08 05 06>
#=> Buf:0x<01 09>
#=> Buf:0x<01 02>
#=> Less
#=> Buf[uint8]:0x<04 05>
#=> True
#=> 5
#=> 6
#=> Blob:0x<61 62>
#=> (Blob)
#=> (Buf[uint8])
#=> True
