# cperl native classes: class :native, is repr(CStruct|CUnion|CPointer), ffi::sizeof/offsetof, extern sub with class args
use ffi;
class Point :native { has int $x = 1; has int $y = 2; }
class Mixed is repr(CStruct) { has char $c; has double $d; has int16 $s; }
class Un is repr(CUnion) { has int $i; has double $d; has char $c; }
class Handle is repr(CPointer) {}
class WithPtr :native { has Handle $h; has str $s; has int $n; }
print join(" ", ffi::sizeof("Point"), ffi::offsetof("Point", "x"), ffi::offsetof("Point", '$y'),
  defined ffi::offsetof("Point", "z") ? "def" : "undef", ffi::offsetof("Mixed", "d"), ffi::offsetof("Mixed", "s"),
  ffi::sizeof("Mixed"), ffi::sizeof("Un"), ffi::sizeof("Handle"), ffi::offsetof("WithPtr", "s"), ffi::sizeof(Point->new)), "\n";
print "@Point::ISA @Handle::ISA ", Point->new->x + Point->new->y, "\n";
for ('class E1 :native { has $x; }', 'class E2 :native { has int @x; }', 'class E3 :native { has Point $x; }',
     'class E4 is repr(CPointer) { has int $x; }', 'class E5 :native { }', 'class E6 is repr(CArray) { has int $x; }',
     'class E7 is repr(CUnion) :native { has int $x; }') {
  eval $_; my ($e) = $@ =~ /^(.*?)(?: at | in class E\d|$)/m; print "$e\n";
}
extern sub memset(Point $p, int $c, size_t $n) :ptr;
extern sub memcpy(Point $d, Point $s, size_t $n) :Point;
my $size = ffi::sizeof("Point");
my $q = Point->new(3, 4);
memset($q, 0, $size);
print $q->x, ",", $q->y, "\n";
my $dst = Point->new(0, 0);
my $ret = memcpy($dst, Point->new(7, 9), $size);
print $dst->x, ",", $dst->y, " ", ref $ret, " ", $ret->x, ",", $ret->y, " ", memset(undef, 0, 0), "\n";
eval { memset(bless([], "Mixed"), 0, $size) }; print $@ =~ /^(.*?) at /, "\n"; # (the line of a native die: the last statement that mentions die)
extern sub fopen(str $path, str $mode) :Handle;
extern sub fclose(Handle $h) :int;
my $h = fopen(__FILE__, "r");
print ref $h, " ", defined fopen("/nonexistent/dir/file", "r") ? "def" : "undef", "\n";
extern sub wmemcpy(WithPtr $d, WithPtr $s, size_t $n) :ptr :symbol("memcpy");
my $w = WithPtr->new;
wmemcpy($w, WithPtr->new($h, "abc", 3), ffi::sizeof("WithPtr"));
print $w->s, $w->n, " ", fclose($w->h), "\n";
