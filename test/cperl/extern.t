# cperl extern subs and :native declarations (subset of cperl t/op/extern.t without B)
use ffi;
extern sub labs2(int $i) :int :symbol("labs");
extern sub labs(int $i) :int;
sub llabs2(int $i) :native :symbol("labs") :int;
sub abs2(int $i) :native("c") :int :symbol("abs");
sub gv_labs(int $i) :native :int :symbol("labs");
print labs(-1), " ", labs2(-2), " ", llabs2(-3), " ", abs2(-4), " ", gv_labs(-5), "\n";
extern sub strchr(str $s, int $i) :str;
extern sub strlen(str $s) :int;
my $neg = -3; print labs2($neg), " $neg\n";
my $str = "abcd"; print strchr($str, ord "c"), " $str ", defined strchr($str, ord "q") ? "def" : "undef", "\n";
{ package StrOvl; use overload '""' => sub { "abcd" }; }
print strchr(bless({}, "StrOvl"), ord "c"), "\n";
my $nan = "abc"; eval { labs2($nan) }; print $@ =~ /^(Type of arg \$i to labs2 must be int \(not str\))/ ? "$1\n" : "not ok $@\n";
my $undef; eval { strchr($undef, 1) }; print $@ =~ /^(Type of arg \$s to strchr must be str \(not undef\))/ ? "$1\n" : "not ok $@\n";
eval { strchr(bless({}, "NoOvl"), 1) }; print $@ =~ /^(Type of arg \$s to strchr must be str \(not NoOvl\))/ ? "$1\n" : "not ok $@\n";
for ("labs2(\"0\")", "labs2()", "labs2(0,1,2)", "labs2(-1)") {
  my $r = eval $_;
  print "[$r] [", ($@ =~ /^(.*?)(?: at |$)/ ? $1 : ""), "]\n";
}
