# Digest::MD5 (test/xs/Digest-MD5) converted by lib/p5/ExtUtils-ParseXS: functions, objects, files
use Digest::MD5 qw(md5 md5_hex md5_base64);

my $n = 0;
sub is { my ($got, $want, $name) = @_; $n++;
  if (defined $got && $got eq $want) { print "ok $n - $name\n" }
  else { print "not ok $n - $name\n# got '", (defined $got ? $got : 'undef'), "' want '$want'\n" } }
print "1..14\n";

is(md5_hex("abc"), "900150983cd24fb0d6963f7d28e17f72", "md5_hex");
is(md5_base64("abc"), "kAFQmDzST7DWlj99KOF/cg", "md5_base64 (ALIAS)");
is(length(md5("abc")), 16, "md5 is 16 bytes");
is(md5_hex("abc", "abc"), "440ac85892ca43ad26d44c7ad9d47d3e", "several arguments");
is(md5_hex(""), "d41d8cd98f00b204e9800998ecf8427e", "empty string");
is(md5_hex("\xe9"), "3406877694691ddd1dfb0aca54681407", "a latin-1 character is one byte");
eval { md5_hex("\x{100}") };
is($@ =~ /^Wide character/ ? 1 : 0, 1, "a wide character croaks");
my $ctx = Digest::MD5->new;
is(ref($ctx), "Digest::MD5", "new is a blessed object");
$ctx->add("The quick ");
$ctx->add("brown", " fox");
is($ctx->clone->hexdigest, "a2004f37730b9445670a738fa0fc9ee5", "add in pieces, clone");
is($ctx->hexdigest, "a2004f37730b9445670a738fa0fc9ee5", "the original is unchanged by the clone");
is($ctx->hexdigest, "d41d8cd98f00b204e9800998ecf8427e", "a digest resets the object");
is(Digest::MD5->new->add("abc")->b64digest, "kAFQmDzST7DWlj99KOF/cg", "method chain");
my $file = "md5-$$.tmp";
open(my $out, '>', $file) or die "$file: $!";
print $out "hello world\n";
close($out);
open(my $in, '<', $file) or die "$file: $!";
is(Digest::MD5->new->addfile($in)->hexdigest, "6f5902ac237024bdd0c176cb93063dc4", "addfile");
close($in);
unlink($file);
eval { Digest::MD5::new("Digest::MD5")->addfile(*NO_SUCH_HANDLE) };
is($@ =~ /^Bad filehandle: NO_SUCH_HANDLE at / ? 1 : 0, 1, "addfile of an unopened handle croaks");
