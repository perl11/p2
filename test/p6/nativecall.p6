# NativeCall: native subs of test/p6/nctest.c (built by `make test.p6`) and of the C library of the program
use NativeCall;
constant LIB = 'test/p6/nctest';

sub nc_add(int32, int32 --> int32) is native(LIB) { * }
say nc_add(40, 2);                            #=> 42
sub nc_mix(int8, num64, int64, num32, uint16 --> num64) is native(LIB) { * }
say nc_mix(1, 2.5e0, 3, 0.5e0, 4);            #=> 11
sub nc_big(--> int64) is native(LIB) { * }
say nc_big();                                 #=> 9007199254740993
sub nc_ubig(--> uint64) is native(LIB) { * }
say nc_ubig();                                #=> 18446744073709551615
sub nc_wrap8(int32 --> int8) is native(LIB) { * }
say nc_wrap8(200);                            #=> -56
sub nc_half(num32 --> num32) is native(LIB) { * }
say nc_half(5e0);                             #=> 2.5
sub plus(int32, int32 --> int32) is native(LIB) is symbol('nc_add') { * }
say plus(1, 2);                               #=> 3

# is rw: the C function writes through the pointer
sub nc_swap(int32 is rw, int32 is rw) is native(LIB) { * }
my int32 $a = 1;
my int32 $b = 2;
nc_swap($a, $b);
say "$a $b";                                  #=> 2 1
sub nc_divmod(int32, int32, int32 is rw, num64 is rw) is native(LIB) { * }
my int32 $q = 0;
my num64 $r = 0e0;
nc_divmod(17, 5, $q, $r);
say "$q $r";                                  #=> 3 1

# Str in and out, a NULL Str
sub nc_greet(Str --> Str) is native(LIB) { * }
say nc_greet("p2");                           #=> hello p2
sub nc_strlen_or(Str --> int32) is native(LIB) { * }
say nc_strlen_or("héllo");                    #=> 6
say nc_strlen_or(Str);                        #=> -1

# CArray
sub nc_sum(CArray[int32], int32 --> int64) is native(LIB) { * }
my $ints = CArray[int32].new(1, 2, 3, 4);
say nc_sum($ints, 4);                         #=> 10
say $ints.elems;                              #=> 4
$ints[5] = 10;
say $ints.elems;                              #=> 6
say nc_sum($ints, 6);                         #=> 20
sub nc_fill(CArray[num64], int32) is native(LIB) { * }
my $nums = CArray[num64].new;
$nums[2] = 0e0;
nc_fill($nums, 3);
say $nums[2];                                 #=> 3

# Pointer and CArray results
sub nc_ints(--> Pointer[int32]) is native(LIB) { * }
say nc_ints().deref;                          #=> 7
sub nc_ints_array(--> CArray[int32]) is native(LIB) is symbol('nc_ints') { * }
say nc_ints_array()[2];                       #=> 9
sub nc_greet_ptr(Str --> Pointer) is native(LIB) is symbol('nc_greet') { * }
say nativecast(Str, nc_greet_ptr("cast"));    #=> hello cast
sub nc_is_null(Pointer --> int32) is native(LIB) { * }
say nc_is_null(Pointer);                      #=> 1

# CStruct: a struct made by C, changed by C, and one made here
class Point is repr('CStruct') {
    has int32 $.x;
    has num64 $.y;
    has Str $.name;
}
sub nc_point_new(int32, num64 --> Point) is native(LIB) { * }
sub nc_point_len(Point --> num64) is native(LIB) { * }
sub nc_point_move(Point, int32) is native(LIB) { * }
sub nc_point_name(Point --> Str) is native(LIB) { * }
my $p = nc_point_new(3, 1.5e0);
say $p.x;                                     #=> 3
say $p.y;                                     #=> 1.5
say $p.name;                                  #=> origin
nc_point_move($p, 4);
say $p.x;                                     #=> 7
say nc_point_len($p);                         #=> 15.5
my $o = Point.new(x => 1, y => 2e0);
say nc_point_len($o);                         #=> 4
say nc_point_name($o);                        #=> (null)
nc_point_move($o, 10);
say $o.x;                                     #=> 11
say nativesizeof(Point);                      #=> 24

# CPointer: an opaque handle, also behind methods
class Counter is repr('CPointer') {
    sub nc_counter_new(int32 --> Counter) is native(LIB) { * }
    sub nc_counter_inc(Counter) is native(LIB) { * }
    sub nc_counter_get(Counter --> int32) is native(LIB) { * }
    method new(Int $start) { nc_counter_new($start) }
    method inc { nc_counter_inc(self) }
    method get { nc_counter_get(self) }
}
my $c = Counter.new(41);
$c.inc;
say $c.get;                                   #=> 42

# the C library of the program
sub labs(long --> long) is native { * }
say labs(-5);                                 #=> 5
say nativesizeof(int16), nativesizeof(num32), nativesizeof(int64); #=> 248


# callbacks: a p6 closure for a C function pointer
sub nc_apply(&f (int32 --> int32), int32 --> int32) is native(LIB) { * }
say nc_apply(-> $x { $x * 10 }, 4);           #=> 90
sub nc_applyd(&f (num64, int32, num32 --> num64), num64 --> num64) is native(LIB) { * }
say nc_applyd(sub ($x, $i, $h) { $x * $i + $h }, 2e0); #=> 6.5
sub nc_each3(&f (Str, int64)) is native(LIB) { * }
nc_each3(-> $s, $n { say "$s $n" });          #=> a 1
                                              #=> bb 2
                                              #=> ccc 3
sub nc_with_point(&f (Point --> num64), int32 --> num64) is native(LIB) { * }
say nc_with_point(-> $p { $p.x + $p.y }, 7);  #=> 7.5
sub nc_cb_strlen(&f (int32 --> Str) --> int32) is native(LIB) { * }
say nc_cb_strlen(-> $n { "ab" x $n });        #=> 6
# more closures than trampolines: the dead ones give theirs back
my $t = 0;
for ^100 -> $i { $t += nc_apply(-> $x { $x + $i }, 1) }
say $t;                                       #=> 10200

# HAS: a struct and an array in place
class Inner is repr('CStruct') { has int32 $.a; has int32 $.b; }
class Outer is repr('CStruct') { has int8 $.tag; HAS Inner $.in; has num64 $.d; HAS int32 @.arr[3] is CArray; }
sub nc_outer_new(--> Outer) is native(LIB) { * }
sub nc_outer_sum(Outer --> int32) is native(LIB) { * }
sub nc_sizeof_outer(--> int32) is native(LIB) { * }
my $out = nc_outer_new();
say $out.in.a, " ", $out.in.b, " ", $out.d, " ", $out.arr[2]; #=> 2 3 1.5 6
say nc_outer_sum($out);                       #=> 21
say nativesizeof(Outer) == nc_sizeof_outer(); #=> True
sub nc_outer_bump(Outer) is native(LIB) { * }
my $in = $out.in;
nc_outer_bump($out);
say $in.a, " ", $out.in.a, " ", $out.arr[1];  #=> 12 12 6
$out.arr[0] = 40;
say nc_outer_sum($out);                       #=> 68

# Buf / Blob: passed as a pointer to the bytes
sub nc_bufsum(Buf, int32 --> int64) is native(LIB) { * }
sub nc_bufinc(Buf, int32) is native(LIB) { * }
my $buf = Buf.new(1, 2, 3, 250);
say nc_bufsum($buf, 4);                       #=> 256
nc_bufinc($buf, 4);
say $buf;                                     #=> Buf:0x<02 03 04 FB>
say $buf.elems, " ", $buf[3];                 #=> 4 251
say nc_bufsum(Blob.new(10, 20), 2);           #=> 30
say "héllo".encode;                           #=> utf8:0x<68 C3 A9 6C 6C 6F>
say "héllo".encode.decode;                    #=> héllo
say buf8.new(65, 66).decode;                  #=> AB
