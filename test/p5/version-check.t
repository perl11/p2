#!perl
# Class->VERSION(N), use and no VERSION, $^V
{ package Vm; our $VERSION = '1.25'; }
{ package Vv; our $VERSION = v35.36; }
for my $c ('Vm->VERSION(1.2)', 'Vm->VERSION(1.3)', 'Vm->VERSION("v1.300")', 'Vm->VERSION("v1.250.0")', 'Vv->VERSION("v100.105")', 'Vv->VERSION(100.105)', 'Vv->VERSION(33.55)', 'Nope->VERSION(1)',
           'use 6.000', 'no 6.000', 'no 5.000', 'use 5.6', 'use 5.010', 'use v5.10', 'use List::Util 1.0') {
  eval "$c; 1"; my $e = $@; $e =~ s/ at \(eval.*| at \S+ line.*//s; $e =~ s/this is (only )?v5\.\d+\.\d+/this is $1PERL/;
  print "$c: $e\n";
}
print $^V =~ /^v5\.\d+\.\d+$/ ? "ok" : "no", " ", "x$^V" eq "x" . $^V ? "ok" : "no", " ", sprintf("v%vd", $^V) eq "$^V" ? "ok" : "no", " ", $^V ge v5.10.0 ? 1 : 0, $^V lt v5.8 ? 1 : 0, "\n";
printf "%vd %vd\n", "1.22.333", v1.2;
#=> Vm->VERSION(1.2): 
#=> Vm->VERSION(1.3): Vm version 1.3 required--this is only version 1.25
#=> Vm->VERSION("v1.300"): Vm version v1.300.0 required--this is only version v1.250.0
#=> Vm->VERSION("v1.250.0"): 
#=> Vv->VERSION("v100.105"): Vv version v100.105.0 required--this is only version v35.36.0
#=> Vv->VERSION(100.105): Vv version 100.105 required--this is only version v35.36
#=> Vv->VERSION(33.55): 
#=> Nope->VERSION(1): Nope defines neither package nor VERSION--version check failed
#=> use 6.000: Perl v6.0.0 required--this is only PERL, stopped
#=> no 6.000: 
#=> no 5.000: Perls since v5.0.0 too modern--this is PERL, stopped
#=> use 5.6: Perl v5.600.0 required (did you mean v5.6.0?)--this is only PERL, stopped
#=> use 5.010: 
#=> use v5.10: 
#=> use List::Util 1.0: 
#=> ok ok ok 10
#=> 49.46.50.50.46.51.51.51 1.2
