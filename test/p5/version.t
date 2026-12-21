# the version module and package NAME VERSION (perl's validation: lib/p5/p5version.c)
use version;
package W 1.00;
package main;
print ref($W::VERSION), " $W::VERSION ", ("1.0" eq $W::VERSION ? "veq" : "no"), "\n";
my $v = version->new("1.02_03");
print "$v ", $v->numify, " ", (version->new("1.2.3") > version->new("1.2.0") ? "gt" : "le"), " ",
  version::is_strict("1.00") ? 1 : 0, version::is_lax("01") ? 1 : 0, version::is_strict("01") ? 1 : 0, " ",
  version->new("v1.2")->normal, " ", version->declare("1.2")->normal, " ",
  (version->new("1.10") == version->new("1.1") ? "eq" : "ne"), " ", qv("1.2"), "\n";
for my $bad ("1.a", "bar", "1.2_3.4") { eval { version->new($bad) }; print $@ =~ /^(Invalid version format \([^)]*\))/ ? "$1\n" : "no error\n"; }
for my $p ("01", "1.2.3", ".1", "v1.2") { eval "package Z $p;"; print $@ =~ /^(Invalid version format \([^)]*\))/ ? "$1\n" : "no error\n"; }
