package XSTest;
use strict;
use warnings;

our $VERSION = '0.01';

require Exporter;
our @ISA = qw(Exporter);
our @EXPORT = qw(sum unary_len hop_back);
our @EXPORT_OK = qw(greet join_av make_list);
our %EXPORT_TAGS = (lists => [qw(join_av make_list)]);

require XSLoader;
XSLoader::load('XSTest', $VERSION);

# a call of an XSUB of the package by its short name
sub twice { my $x = shift; return sum($x, $x) }

1;
