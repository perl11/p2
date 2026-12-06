package ExtUtils::ParseXS;
# Converts a perl XS file (.xs) into C for p2: the C that xsubpp generates for perl, compiled
# against p2's emulation of the perl API (p2xs/p2xs.h, EXTERN.h, perl.h, XSUB.h) instead of perl's
# headers and linked with p2xs/p2xs.c and libp2. XSLoader::load in p2 loads the shared library.
use strict;
use warnings;
use Cwd ();
use File::Basename qw(dirname basename);
use File::Spec;

our $VERSION = '3.59_p2';
our @EXPORT_OK = qw(process_file report_error_count errors);

my $here = dirname(__FILE__);   # .../lib/ExtUtils

sub import {
  my $class = shift;
  my $caller = caller;
  no strict 'refs';
  for my $f (@_) { *{"${caller}::$f"} = \&{"${class}::$f"} if grep { $_ eq $f } @EXPORT_OK }
}

sub new {
  my $class = shift;
  return bless { errors => 0, error_list => [], typemap => {}, input => {}, output => {}, @_ }, $class;
}

my $Singleton;
sub report_error_count { my $self = ref $_[0] ? $_[0] : $Singleton; $self ? $self->{errors} : 0 }
sub errors { my $self = ref $_[0] ? $_[0] : $Singleton; $self ? @{ $self->{error_list} } : () }

# ---- typemaps ----
sub tidy_type {
  my $t = shift;
  $t =~ s/^\s+|\s+$//g;
  $t =~ s|\s*(\*+)\s*|$1|g;
  $t =~ s|(\*+)| $1 |g;
  $t =~ s|\s+| |g;
  $t =~ s/^\s+|\s+$//g;
  return $t;
}

sub add_typemap_text {
  my ($self, $text, $from) = @_;
  my $section = 'TYPEMAP';
  my ($cur, $code);
  my $flush = sub {
    return unless defined $cur;
    $code =~ s/\s+$//;
    $self->{ $section eq 'INPUT' ? 'input' : 'output' }{$cur} = $code;
    undef $cur;
  };
  for my $line (split /\n/, $text) {
    if ($line =~ /^(INPUT|OUTPUT|TYPEMAP)\s*$/) { $flush->(); $section = $1; next }
    if ($section eq 'TYPEMAP') {
      next if $line =~ /^\s*(?:#|$)/;
      if ($line =~ /^(.*?\S)\s+(\S+)\s*$/) { $self->{typemap}{ tidy_type($1) } = $2 }
      else { $self->warn_msg("bad TYPEMAP line in $from: $line") }
      next;
    }
    if ($line =~ /^\S/ && $line !~ /^#/) { $flush->(); ($cur = $line) =~ s/\s+$//; $code = ''; next }
    next unless defined $cur;
    $code .= "$line\n";
  }
  $flush->();
}

sub add_typemap_file {
  my ($self, $file) = @_;
  open my $fh, '<', $file or die "Can't read typemap $file: $!\n";
  local $/;
  my $text = <$fh>;
  close $fh;
  $self->add_typemap_text($text, $file);
}

# ---- messages ----
sub warn_msg { my ($self, $msg) = @_; print STDERR "$msg\n" }
sub blurt {
  my ($self, $msg) = @_;
  $self->{errors}++;
  my $where = defined $self->{line_no} ? " in $self->{filename}, line $self->{line_no}" : '';
  push @{ $self->{error_list} }, "$msg$where";
  print STDERR "$msg$where\n";
}
sub death { my ($self, $msg) = @_; $self->blurt($msg); die "ExtUtils::ParseXS: giving up\n" }

# ---- output with #line bookkeeping ----
sub out {
  my $self = shift;
  my $s = join '', @_;
  $self->{out_lines} += ($s =~ tr/\n//);
  $self->{out_text} .= $s;
}
sub xs_line { my ($self, $n) = @_; $self->out(qq{#line $n "$self->{xs_name}"\n}) if $self->{linenumbers} }
sub c_line { my $self = shift; $self->out(sprintf qq{#line %d "%s"\n}, $self->{out_lines} + 2, $self->{c_name}) if $self->{linenumbers} }

# ---- the input: lines with their numbers, POD removed ----
sub read_lines {
  my ($self, $file) = @_;
  open my $fh, '<', $file or die "Can't open $file: $!\n";
  my (@lines, $pod);
  my $n = 0;
  while (my $l = <$fh>) {
    $n++;
    $l =~ s/\r?\n\z//;
    if ($l =~ /^=(?:cut)\b/) { $pod = 0; next }
    if ($l =~ /^=\w/) { $pod = 1; next }
    next if $pod;
    push @lines, [$l, $n];
  }
  close $fh;
  return \@lines;
}

my $KEYWORDS = qr/(?:REQUIRE|BOOT|CASE|PREINIT|INPUT|INIT|CODE|PPCODE|OUTPUT|CLEANUP|ALIAS|ATTRS|PROTOTYPES|PROTOTYPE|VERSIONCHECK|INCLUDE|INCLUDE_COMMAND|SCOPE|INTERFACE|INTERFACE_MACRO|C_ARGS|POSTCALL|OVERLOAD|FALLBACK|EXPORT_XSUB_SYMBOLS|TYPEMAP|NOT_IMPLEMENTED_YET)/;
my $CPP_COND = qr/^#\s*(?:if|ifdef|ifndef|elif|else|endif)\b/;

sub process_file {
  my $self = ref $_[0] ? shift : ExtUtils::ParseXS->new;
  $self = ExtUtils::ParseXS->new if !ref $self;
  shift if !ref $_[0] && defined $_[0] && $_[0] eq __PACKAGE__;
  my %args = (prototypes => 0, versioncheck => 1, linenumbers => 1, typemap => [], @_);
  $Singleton = $self;
  my $file = $args{filename} or die "process_file: no filename\n";
  $self->{filename} = $file;
  $self->{xs_name} = basename($file);
  $self->{linenumbers} = $args{linenumbers};
  $self->{prototypes} = $args{prototypes};
  $self->{out_lines} = 0;
  $self->{out_text} = '';
  my $outname = $args{output};
  ($self->{c_name} = defined $outname && !ref $outname ? basename($outname) : $self->{xs_name}) =~ s/\.xs$/.c/;

  # typemaps: perl's default one (shipped here), the given ones, a typemap next to the .xs file
  $self->add_typemap_file("$here/typemap") if -f "$here/typemap";
  for my $tm (@{ $args{typemap} || [] }) { $self->add_typemap_file($tm) }
  my $local = File::Spec->catfile(dirname($file), 'typemap');
  $self->add_typemap_file($local) if -f $local && !grep { Cwd::abs_path($_) eq Cwd::abs_path($local) } @{ $args{typemap} || [] };

  my $lines = $self->read_lines($file);
  $self->out("/*\n * This file was generated automatically by ExtUtils::ParseXS version $VERSION (p2) from the\n",
             " * contents of $self->{xs_name}. Do not edit this file, edit $self->{xs_name} instead.\n",
             " *\n *    ANY CHANGES MADE HERE WILL BE LOST!\n *\n */\n\n");

  # the C part up to the first MODULE line
  my $i = 0;
  my $c_src = '';
  $self->xs_line(1);
  while ($i < @$lines && $lines->[$i][0] !~ /^MODULE\s*=/) {
    $self->out("$lines->[$i][0]\n");
    $c_src .= "$lines->[$i][0]\n";
    $i++;
  }
  die "$file: no MODULE line\n" if $i >= @$lines;
  $self->c_line;

  $self->{boot} = [];        # registration lines of the boot XSUB
  $self->{boot_code} = [];   # BOOT: sections
  $self->{seen_c} = {};
  $self->{xs_src} = '';
  my @para;
  my $flush = sub { $self->do_paragraph([@para]) if @para; @para = () };
  while ($i < @$lines) {
    my ($l, $n) = @{ $lines->[$i] };
    if ($l =~ /^MODULE\s*=\s*([\w:]+)(?:\s+PACKAGE\s*=\s*([\w:]+))?(?:\s+PREFIX\s*=\s*(\S+))?\s*$/) {
      $flush->();
      $self->{Module} = $1;
      $self->{Package} = defined $2 ? $2 : '';
      $self->{Prefix} = defined $3 ? $3 : '';
      ($self->{Packid} = $self->{Package}) =~ s/\W/_/g;
      $i++;
      next;
    }
    if ($l =~ /^\s*$/) { # a blank line ends a paragraph when the next line starts in column 0
      my $j = $i + 1;
      $j++ while $j < @$lines && $lines->[$j][0] =~ /^\s*$/;
      if ($j >= @$lines || $lines->[$j][0] =~ /^\S/) { $flush->(); $i = $j; next }
      push @para, $lines->[$i] if @para;
      $i++;
      next;
    }
    if (!@para && $l =~ /^#/) { # a cpp line between XSUBs: passed through, conditionals also into the boot code
      $self->out("$l\n");
      push @{ $self->{boot} }, "$l\n" if $l =~ $CPP_COND;
      $self->{xs_src} .= "$l\n";
      $i++;
      next;
    }
    if (!@para && $l =~ /^\s*TYPEMAP\s*:\s*<<\s*(["']?)(\w+)\1\s*;?\s*$/) {
      my $end = $2;
      my $text = '';
      $i++;
      while ($i < @$lines && $lines->[$i][0] !~ /^\Q$end\E\s*$/) { $text .= "$lines->[$i][0]\n"; $i++ }
      $i++;
      $self->add_typemap_text($text, "$file TYPEMAP");
      next;
    }
    if (!@para && $l =~ /^\s*INCLUDE\s*:\s*(.+?)\s*$/) {
      my $inc = File::Spec->rel2abs($1, dirname($file));
      splice @$lines, $i + 1, 0, @{ $self->read_lines($inc) };
      $i++;
      next;
    }
    push @para, $lines->[$i];
    $i++;
  }
  $flush->();

  $self->gen_boot;
  $self->report_api($c_src . $self->{xs_src});

  if (defined $outname && !ref $outname) {
    open my $o, '>', $outname or die "Can't write $outname: $!\n";
    print $o $self->{out_text};
    close $o;
  } else {
    my $o = ref $outname ? $outname : \*STDOUT;
    print $o $self->{out_text};
  }
  return $self->{errors} ? 0 : 1;
}

# a top level directive or an XSUB
sub do_paragraph {
  my ($self, $para) = @_;
  # file level keywords before the XSUB
  while (@$para) {
    my ($l, $n) = @{ $para->[0] };
    $self->{line_no} = $n;
    if ($l =~ /^\s*PROTOTYPES\s*:\s*(\w+)/) { $self->{prototypes} = $1 =~ /^(?:ENABLE|1)$/i ? 1 : 0; shift @$para; next }
    if ($l =~ /^\s*(?:VERSIONCHECK|REQUIRE|SCOPE|EXPORT_XSUB_SYMBOLS|FALLBACK)\s*:/) { shift @$para; next }
    if ($l =~ /^\s*BOOT\s*:\s*(.*)$/) {
      shift @$para;
      my $code = length $1 ? "$1\n" : '';
      $code .= "$_->[0]\n" for @$para;
      push @{ $self->{boot_code} }, [$n + 1, $code];
      $self->{xs_src} .= $code;
      return;
    }
    last;
  }
  return unless @$para;
  $self->do_xsub($para);
}

sub split_params {
  my $s = shift;
  my (@p, $cur, $depth, $q);
  $cur = ''; $depth = 0;
  for my $ch (split //, $s) {
    if ($q) { $cur .= $ch; $q = undef if $ch eq $q && substr($cur, -2, 1) ne '\\'; next }
    if ($ch eq '"' || $ch eq "'") { $q = $ch; $cur .= $ch; next }
    $depth++ if $ch eq '(';
    $depth-- if $ch eq ')';
    if ($ch eq ',' && !$depth) { push @p, $cur; $cur = ''; next }
    $cur .= $ch;
  }
  push @p, $cur if $cur =~ /\S/;
  s/^\s+|\s+$//g for @p;
  return @p;
}

sub do_xsub {
  my ($self, $para) = @_;
  my @lines = @$para;
  my $first = $lines[0][1];
  $self->{line_no} = $first;
  # the return type and the name(params) line
  my ($ret, $decl);
  my $l0 = shift(@lines)->[0];
  if ($l0 =~ /\(/) { # "type name(params)" on one line
    $l0 =~ /^\s*(.*?)\s*\b([\w:]+)\s*(\(.*)$/ or return $self->blurt("Cannot parse XSUB declaration '$l0'");
    ($ret, $decl) = ($1, "$2$3");
  } else {
    $ret = $l0;
    return $self->blurt("Missing XSUB name after return type '$l0'") unless @lines;
    $decl = shift(@lines)->[0];
  }
  $decl =~ s/^\s+//;
  while ($decl !~ /\)/ && @lines) { $decl .= ' ' . shift(@lines)->[0] }   # a parameter list over several lines
  $ret =~ s/^\s+|\s+$//g;
  my $static = $ret =~ s/^(?:static|STATIC)\s+//;
  my $no_output = $ret =~ s/^NO_OUTPUT\s+//;
  $ret = tidy_type($ret);
  $decl =~ /^([\w:]+)\s*\((.*)\)\s*(const)?\s*;?\s*$/s or return $self->blurt("Cannot parse XSUB declaration '$decl'");
  my ($name, $plist) = ($1, $2);
  my $pname = $name;
  my $class;
  if ($name =~ /^(.*)::(\w+)$/) { ($class, $name) = ($1, $2) }   # Class::method: an implicit THIS (C++), not supported
  return $self->blurt("C++ XSUB '$decl' is not supported") if defined $class;
  my $perl_name = $name;
  $perl_name =~ s/^\Q$self->{Prefix}\E// if length $self->{Prefix};
  my $full_name = length $self->{Package} ? "$self->{Package}::$perl_name" : $perl_name;
  my $c_name = "XS_$self->{Packid}_$perl_name";
  $c_name .= '_' while $self->{seen_c}{$c_name}++;

  # parameters
  my (@args, %arg, $ellipsis);
  for my $p (split_params($plist)) {
    next if $p eq '' || $p eq 'void';
    if ($p eq '...') { $ellipsis = 1; next }
    my $inout = $p =~ s/^(IN_OUTLIST|OUTLIST|IN_OUT|IN|OUT)\s+// ? $1 : 'IN';
    my ($decl_part, $default) = $p =~ /^(.*?)\s*=\s*(.*)$/s ? ($1, $2) : ($p, undef);
    my ($type, $var, $addr);
    if ($decl_part =~ /^(.*?)\s*(&?)\s*\b(\w+)\s*$/ && length $1) { ($type, $addr, $var) = (tidy_type($1), $2, $3) }
    elsif ($decl_part =~ /^(&?)(\w+)$/) { ($addr, $var) = ($1, $2) }
    elsif ($decl_part =~ /^(?:.*\s)?length\s*\(\s*(\w+)\s*\)$/) { return $self->blurt("length($1) parameters are not supported") }
    else { return $self->blurt("Cannot parse parameter '$p'") }
    return $self->blurt("$inout parameters are not supported ($var)") if $inout =~ /OUTLIST/;
    my $a = { name => $var, type => $type, default => $default, num => scalar @args, addr => $addr, inout => $inout };
    push @args, $a;
    $arg{$var} = $a;
  }
  # parameter declaration lines and sections
  my %sec;
  my @order;
  my $cur;
  my @aliases;
  my ($proto, $c_args);
  for my $ln (@lines) {
    my ($l, $n) = @$ln;
    $self->{line_no} = $n;
    if ($l =~ /^\s*($KEYWORDS)\s*:\s*(.*?)\s*$/) {
      my ($kw, $rest) = ($1, $2);
      if ($kw eq 'PROTOTYPE') { ($proto = $rest) =~ s/^\s+|\s+$//g; $proto = undef if $proto =~ /^(?:DISABLE|0)$/i; $proto = '' if defined $proto && $proto =~ /^ENABLE$/i; $cur = undef; next }
      if ($kw eq 'PROTOTYPES') { $self->{prototypes} = $rest =~ /^(?:ENABLE|1)$/i ? 1 : 0; $cur = undef; next }
      if ($kw =~ /^(?:SCOPE|VERSIONCHECK|REQUIRE|EXPORT_XSUB_SYMBOLS|ATTRS)$/) { $cur = undef; next }
      if ($kw =~ /^(?:INTERFACE|INTERFACE_MACRO|OVERLOAD|CASE|INCLUDE_COMMAND)$/) { return $self->blurt("$kw: is not supported in $full_name") }
      if ($kw eq 'NOT_IMPLEMENTED_YET') { $sec{NOT_IMPLEMENTED_YET} = 1; $cur = undef; next }
      $cur = $kw;
      push @order, $kw unless exists $sec{$kw};
      $sec{$kw} .= '';
      $sec{"$kw:line"} = defined $sec{"$kw:line"} ? $sec{"$kw:line"} : ($rest =~ /\S/ ? $n : $n + 1);
      if ($rest =~ /\S/) {
        if ($kw eq 'ALIAS') { push @aliases, $rest }
        elsif ($kw eq 'C_ARGS') { $c_args = $rest }
        else { $sec{$kw} .= "$rest\n" }
      }
      next;
    }
    if (!defined $cur) { # a parameter declaration: "type name", "type name = init", "type &name"
      next if $l =~ /^\s*$/;
      if ($l =~ /^\s*(.*?)\s*(&?)\s*\b(\w+)\s*(?:([=;+])\s*(.*?))?\s*;?\s*$/ && length $1) {
        my ($type, $addr, $var, $how, $init) = (tidy_type($1), $2, $3, $4, $5);
        my $a = $arg{$var};
        unless ($a) { $a = { name => $var, num => -1 }; $arg{$var} = $a; push @args, $a if 0 }
        $a->{type} = $type;
        $a->{addr} ||= $addr;
        $a->{declared} = 1;
        if (defined $how) { $a->{init} = $init; $a->{init_how} = $how }
        if ($a->{num} < 0) { $a->{local} = 1; push @{ $self->{_locals} ||= [] }, $a }
      } else {
        $self->blurt("Cannot parse parameter declaration '$l'");
      }
      next;
    }
    if ($cur eq 'ALIAS') { push @aliases, $l if $l =~ /\S/; next }
    if ($cur eq 'C_ARGS') { $c_args = defined $c_args ? "$c_args $l" : $l; next }
    $sec{$cur} .= "$l\n";
  }
  my @locals = @{ delete($self->{_locals}) || [] };
  for my $a (@args) { return $self->blurt("No type for parameter '$a->{name}' of $full_name") unless defined $a->{type} }
  $self->{xs_src} .= join('', map { "$_\n" } grep { defined } map { $sec{$_} } qw(PREINIT INIT CODE PPCODE CLEANUP POSTCALL OUTPUT));
  $self->{xs_src} .= join(' ', map { $_->{type} } @args) . "\n";

  my $min = grep { !defined $_->{default} } @args;
  $min = 0 + ($min > 0 ? (grep { !defined $_->{default} } @args)[-1]{num} + 1 : 0);
  my $max = $ellipsis ? -1 : scalar @args;
  my $is_ppcode = exists $sec{PPCODE};
  my $has_code = exists $sec{CODE} || $is_ppcode;
  my $void = $ret eq 'void';
  my $retval_out = !$void && !$no_output && (!$has_code || ($sec{OUTPUT} || '') =~ /^\s*RETVAL\b/m);
  my $usage = join(', ', (map { defined $_->{default} ? "$_->{name}= $_->{default}" : $_->{name} } @args), $ellipsis ? '...' : ());
  $usage =~ s/"/\\"/g;

  local $self->{pname} = $full_name;
  local $self->{func_name} = $perl_name;
  local $self->{ALIAS} = @aliases ? 1 : 0;
  $self->out("\nXS_EUPXS($c_name); /* prototype to pass -Wmissing-prototypes */\nXS_EUPXS($c_name)\n{\n    dVAR; dXSARGS;\n");
  $self->out("    dXSI32;\n") if @aliases;
  my $check = $max < 0 ? "items < $min" : $min == $max ? "items != $min" : "items < $min || items > $max";
  $self->out("    if ($check)\n       croak_xs_usage(cv,  \"$usage\");\n") unless $max < 0 && $min == 0;
  $self->out("    PERL_UNUSED_VAR(cv); /* -W */\n    PERL_UNUSED_VAR(items); /* -W */\n") if $max < 0 && $min == 0;
  $self->out("    PERL_UNUSED_VAR(ax); /* -Wall */\n    SP -= items;\n") if $is_ppcode;
  $self->out("    {\n");
  if ($sec{NOT_IMPLEMENTED_YET}) {
    $self->out("\tPerl_croak(aTHX_ \"$full_name: not implemented yet\");\n    }\n}\n");
    return $self->register($full_name, $c_name, \@aliases, $proto, \@args, $ellipsis);
  }
  # declarations with their typemap conversion
  my @deferred;
  for my $a (@args) {
    my $arg = "ST($a->{num})";
    my $init = $self->input_code($a, $arg);
    return unless defined $init;
    my $type = c_type($a->{type});
    if ($a->{inout} eq 'OUT') { $self->out("\t$type\t$a->{name};\n"); next }
    if (defined $a->{init_how}) { # an explicit initialization replaces the typemap
      my $iv = $a->{init};
      if ($iv eq 'NO_INIT') { $self->out("\t$type\t$a->{name};\n"); next }
      if ($a->{init_how} eq '=') { $self->out("\t$type\t$a->{name} = $iv;\n"); next }
      $self->out("\t$type\t$a->{name};\n");
      push @deferred, $a->{init_how} eq ';' ? "\t$iv;\n" : "\t$init\n\t$iv;\n";
      next;
    }
    if (defined $a->{default}) {
      $self->out("\t$type\t$a->{name};\n");
      if ($a->{default} eq 'NO_INIT') { push @deferred, "\tif (items >= " . ($a->{num} + 1) . ") {\n\t    $init\n\t}\n" }
      else { push @deferred, "\tif (items < " . ($a->{num} + 1) . ")\n\t    $a->{name} = $a->{default};\n\telse {\n\t    $init\n\t}\n" }
      next;
    }
    if ($init =~ /^\s*\Q$a->{name}\E\s*=\s*(.*?)\s*;?\s*$/s && $1 !~ /;/) { $self->out("\t$type\t$a->{name} = $1\n;\n") }
    else { $self->out("\t$type\t$a->{name};\n"); push @deferred, "\t$init\n" }
  }
  for my $a (@locals) { $self->out("\t" . c_type($a->{type}) . "\t$a->{name}" . (defined $a->{init} && $a->{init_how} eq '=' ? " = $a->{init}" : '') . ";\n") }
  if (defined $sec{PREINIT}) { $self->xs_line($sec{'PREINIT:line'}); $self->out($sec{PREINIT}); $self->c_line }
  $self->out("\t" . c_type($ret) . "\tRETVAL;\n") if !$void && !$is_ppcode;
  $self->out("\tdXSTARG;\n") if $retval_out && $self->output_uses_targ($ret);
  $self->out(@deferred) if @deferred;
  if (defined $sec{INIT}) { $self->xs_line($sec{'INIT:line'}); $self->out($sec{INIT}); $self->c_line }
  if ($is_ppcode) {
    $self->xs_line($sec{'PPCODE:line'}); $self->out($sec{PPCODE}); $self->c_line;
  } elsif (exists $sec{CODE}) {
    $self->xs_line($sec{'CODE:line'}); $self->out($sec{CODE}); $self->c_line;
  } else { # call the C function of the same name
    my $call_args = defined $c_args ? $c_args : join(', ', map { ($_->{addr} ? '&' : '') . $_->{name} } @args);
    my $cfunc = $name;
    $self->out($void ? "\t$cfunc($call_args);\n" : "\tRETVAL = $cfunc($call_args);\n");
  }
  if (defined $sec{POSTCALL}) { $self->xs_line($sec{'POSTCALL:line'}); $self->out($sec{POSTCALL}); $self->c_line }
  # OUTPUT
  my @outvars;
  if (defined $sec{OUTPUT}) {
    for my $ol (split /\n/, $sec{OUTPUT}) {
      next unless $ol =~ /\S/;
      next if $ol =~ /^\s*SETMAGIC\s*:/;
      $ol =~ /^\s*(\w+)\s*(.*?)\s*$/ or next;
      push @outvars, [$1, $2];
    }
  }
  for my $a (grep { $_->{inout} =~ /OUT/ } @args) { push @outvars, [$a->{name}, ''] unless grep { $_->[0] eq $a->{name} } @outvars }
  for my $ov (@outvars) {
    my ($var, $code) = @$ov;
    next if $var eq 'RETVAL';
    my $a = $arg{$var} or do { $self->blurt("OUTPUT $var is not a parameter of $full_name"); next };
    if (length $code) { $self->out("\t$code\n") }
    else {
      my $o = $self->output_code($a->{type}, $var, "ST($a->{num})");
      next unless defined $o;
      $self->out("\t$o\n\tSvSETMAGIC(ST($a->{num}));\n");
    }
  }
  if ($retval_out) {
    my ($custom) = map { $_->[1] } grep { $_->[0] eq 'RETVAL' && length $_->[1] } @outvars;
    if (defined $custom) { $self->out("\t$custom\n") }
    else { $self->out($self->retval_code($ret)) }
  }
  if (defined $sec{CLEANUP}) { $self->xs_line($sec{'CLEANUP:line'}); $self->out($sec{CLEANUP}); $self->c_line }
  if ($is_ppcode) { $self->out("\tPUTBACK;\n\treturn;\n    }\n}\n") }
  else { $self->out("    }\n    " . ($retval_out ? "XSRETURN(1);" : "XSRETURN_EMPTY;") . "\n}\n") }
  $self->register($full_name, $c_name, \@aliases, $proto, \@args, $ellipsis);
}

sub register {
  my ($self, $full_name, $c_name, $aliases, $proto, $args, $ellipsis) = @_;
  if (!defined $proto && $self->{prototypes}) { # the prototype from the parameters
    $proto = '';
    my $opt = 0;
    for my $a (@$args) { if (defined $a->{default} && !$opt) { $proto .= ';'; $opt = 1 } $proto .= '$' }
    $proto .= ';@' if $ellipsis && !$opt;
    $proto .= '@' if $ellipsis && $opt;
  }
  my $reg = sub {
    my $n = shift;
    defined $proto ? qq{newXSproto_portable("$n", $c_name, file, "$proto")} : qq{newXS_deffile("$n", $c_name)};
  };
  if (@$aliases) {
    my %al;
    for my $line (@$aliases) {
      for my $item (split /\s+(?=[\w:]+\s*=)/, $line) {
        next unless $item =~ /^\s*([\w:]+)\s*=\s*(.+?)\s*$/;
        my ($n, $v) = ($1, $2);
        $n = "$self->{Package}::$n" if $n !~ /::/ && length $self->{Package};
        $al{$n} = $v;
      }
    }
    $al{$full_name} = 0 unless exists $al{$full_name};
    for my $n (sort keys %al) { push @{ $self->{boot} }, "        cv = " . $reg->($n) . ";\n        XSANY.any_i32 = $al{$n};\n" }
  } else {
    push @{ $self->{boot} }, "        (void)" . $reg->($full_name) . ";\n";
  }
}

# ---- typemap code ----
sub type_info {
  my ($self, $type) = @_;
  my $t = tidy_type($type);
  my $xstype = $self->{typemap}{$t};
  if (!defined $xstype) {
    (my $nc = $t) =~ s/^const\s+//;
    $xstype = $self->{typemap}{$nc};
  }
  return $xstype;
}
sub eval_typemap {
  my ($self, $code, %v) = @_;
  my ($var, $type, $arg, $num, $ntype, $subtype) = @v{qw(var type arg num ntype subtype)};
  my ($Package, $ALIAS, $func_name, $Full_func_name, $pname) = @{$self}{qw(Package ALIAS func_name pname pname)};
  my $argoff = $num;
  my $init;
  my $r = eval "qq\a$code\a";
  if ($@) { $self->blurt("Error in typemap code for $type: $@"); return undef }
  return $r;
}
sub ntypes { my $t = shift; (my $nt = $t) =~ s/\s*\*/Ptr/g; (my $st = $nt) =~ s/(?:Array)?(?:Ptr)?$//; ($nt, $st) }
# the C name of a type: Foo::Bar is Foo__Bar (xsubpp's convention; $ntype keeps the perl class name)
sub c_type { my $t = shift; $t =~ s/::/__/g; $t }
sub input_code {
  my ($self, $a, $arg) = @_;
  my $type = $a->{type};
  my $xstype = $self->type_info($type);
  if (!defined $xstype) { $self->blurt("Could not find a typemap for C type '$type' (parameter $a->{name})"); return undef }
  my $code = $self->{input}{$xstype};
  if (!defined $code) { $self->blurt("No INPUT definition for type '$type', typekind '$xstype' found"); return undef }
  my ($nt, $st) = ntypes($type);
  my $r = $self->eval_typemap($code, var => $a->{name}, type => c_type($type), arg => $arg, num => $a->{num}, ntype => $nt, subtype => $st);
  return undef unless defined $r;
  $r =~ s/^\s+|\s+$//g;
  return $r =~ /;\s*$/ || $r =~ /\}\s*$/ ? $r : "$r;";
}
sub output_code {
  my ($self, $type, $var, $arg) = @_;
  my $xstype = $self->type_info($type);
  if (!defined $xstype) { $self->blurt("Could not find a typemap for C type '$type'"); return undef }
  my $code = $self->{output}{$xstype};
  if (!defined $code) { $self->blurt("No OUTPUT definition for type '$type', typekind '$xstype' found"); return undef }
  my ($nt, $st) = ntypes($type);
  my $r = $self->eval_typemap($code, var => $var, type => c_type($type), arg => $arg, num => 0, ntype => $nt, subtype => $st);
  return undef unless defined $r;
  $r =~ s/^\s+|\s+$//g;
  return $r;
}
sub output_uses_targ { 0 }
sub retval_code {
  my ($self, $type) = @_;
  my $xstype = $self->type_info($type);
  return '' unless defined $xstype;   # reported by output_code below
  my $raw = $self->{output}{$xstype};
  if (defined $raw && $raw =~ /^\s*\$arg\s*=\s*\$var\s*;\s*$/) { # T_SV: the SV itself, mortal
    return "\tRETVAL = sv_2mortal(RETVAL);\n\tST(0) = RETVAL;\n";
  }
  if (defined $raw && $raw =~ /^\s*\$arg\s*=/ && $raw !~ /\$arg\b.*\$arg\b/s) { # $arg = newXX(...): a new SV, mortal
    my $o = $self->output_code($type, 'RETVAL', 'RETVALSV');
    return '' unless defined $o;
    return "\t{\n\t    SV * RETVALSV;\n\t    $o\n\t    RETVALSV = sv_2mortal(RETVALSV);\n\t    ST(0) = RETVALSV;\n\t}\n";
  }
  my $o = $self->output_code($type, 'RETVAL', 'RETVALSV');
  return '' unless defined $o;
  $o =~ s/\n/\n\t    /g;
  return "\t{\n\t    SV * RETVALSV = sv_newmortal();\n\t    $o\n\t    ST(0) = RETVALSV;\n\t}\n";
}

# ---- the boot XSUB ----
sub gen_boot {
  my $self = shift;
  (my $mod = $self->{Module}) =~ s/\W/_/g;
  $self->out("\n#ifdef __cplusplus\nextern \"C\" {\n#endif\n",
             "XS_EXTERNAL(boot_$mod); /* prototype to pass -Wmissing-prototypes */\n",
             "XS_EXTERNAL(boot_$mod)\n{\n    dVAR; dXSBOOTARGSXSAPIVERCHK;\n    const char* file = __FILE__;\n\n",
             "    PERL_UNUSED_VAR(file);\n    PERL_UNUSED_VAR(cv); /* -W */\n    PERL_UNUSED_VAR(items); /* -W */\n\n");
  $self->out(@{ $self->{boot} });
  if (@{ $self->{boot_code} }) {
    $self->out("\n    /* Initialisation Section */\n\n");
    for my $b (@{ $self->{boot_code} }) { $self->xs_line($b->[0]); $self->out($b->[1]); $self->c_line }
    $self->out("\n    /* End of Initialisation Section */\n\n");
  }
  $self->out("    Perl_xs_boot_epilog(aTHX_ ax);\n}\n\n#ifdef __cplusplus\n}\n#endif\n");
}

# ---- what the module uses of the perl API that p2 does not emulate ----
sub provided_api {
  my $self = shift;
  return $self->{_provided} if $self->{_provided};
  my %p;
  for my $h (map { File::Spec->catfile($here, '..', '..', 'p2xs', $_) } qw(p2xs.h p2xs_vars.h)) {
    open my $fh, '<', $h or next;
    local $/;
    my $src = <$fh>;
    close $fh;
    $p{$1} = 1 while $src =~ /^\s*#\s*define\s+(\w+)/mg;
    $p{$1} = 1 while $src =~ /\b(\w+)\s*\(/g;
    $p{$1} = 1 while $src =~ /\b(\w+)\s*;/g;
    $p{$1} = 1 while $src =~ /\b(\w+)\s*[\[,=]/g;
  }
  # the C library (p2xs.h includes the standard headers perl.h does)
  $p{$_} = 1 for qw(assert errno memcpy memmove memset memcmp memchr strlen strcmp strncmp strchr strrchr strstr strcpy
    strncpy strcat strerror malloc calloc realloc free abort exit getenv printf fprintf sprintf snprintf vsnprintf
    fopen fclose fread fwrite fflush fileno stdin stdout stderr isalpha isdigit isspace isupper islower toupper tolower
    isprint isxdigit isalnum ispunct atoi atol strtol strtoul strtod qsort time localtime gmtime read write open close
    lseek stat fstat unlink getpid sleep signal raise setjmp longjmp floor ceil pow sqrt fabs fmod log exp sin cos tan
    atan2 isnan isinf);
  return $self->{_provided} = \%p;
}
sub report_api {
  my ($self, $src) = @_;
  my $api = eval { require ExtUtils::ParseXS::PerlAPI; \%ExtUtils::ParseXS::PerlAPI::API } or return;
  my $have = $self->provided_api;
  my %own;
  $own{$1} = 1 while $src =~ /^\s*#\s*define\s+(\w+)/mg;
  $own{$1} = 1 while $src =~ /\b(\w+)\s*\([^;{)]*\)\s*\{/g;
  (my $code = $src) =~ s{/\*.*?\*/}{}gs;
  $code =~ s{//[^\n]*}{}g;
  $code =~ s/"(?:\\.|[^"\\])*"//g;
  $code =~ s/'(?:\\.|[^'\\])*'//g;
  my %missing;
  while ($code =~ /\b([A-Za-z_]\w*)\b/g) {
    my $n = $1;
    next if $have->{$n} || $own{$n} || !$api->{$n};
    $missing{$n}++;
  }
  return unless %missing;
  $self->{missing_api} = [sort keys %missing];
  $self->warn_msg("$self->{xs_name}: uses perl API that p2 does not emulate: @{ $self->{missing_api} }");
}

1;
__END__

=head1 NAME

ExtUtils::ParseXS - convert perl XS code into C for p2

=head1 SYNOPSIS

  use ExtUtils::ParseXS;
  my $pxs = ExtUtils::ParseXS->new;
  $pxs->process_file(filename => 'Foo.xs', output => 'Foo.c', typemap => ['typemap']);
  exit 1 if $pxs->report_error_count;

  # or: perl lib/p5/ExtUtils-ParseXS/bin/xsubpp -typemap typemap Foo.xs > Foo.c
  #     perl lib/p5/ExtUtils-ParseXS/bin/p2xs Foo-1.0/        (convert, compile, install into blib/)

=head1 DESCRIPTION

The C generated from an XS file has the shape xsubpp gives it for perl (the XSUB functions, the
boot function registering them), but it is compiled against p2's emulation of the perl API
(F<p2xs/p2xs.h>; F<EXTERN.h>, F<perl.h>, F<XSUB.h>, F<ppport.h> include it) and linked with
F<p2xs/p2xs.c> and libp2. C<XSLoader::load> and C<DynaLoader::bootstrap> in p2 load
F<auto/Mod/Name/Name.so> from @INC and run the boot function.

Supported: MODULE/PACKAGE/PREFIX, PROTOTYPES, PROTOTYPE, BOOT, INCLUDE, TYPEMAP heredocs, the
XSUB sections PREINIT, INIT, CODE, PPCODE, OUTPUT, CLEANUP, POSTCALL, ALIAS, C_ARGS,
NOT_IMPLEMENTED_YET, NO_OUTPUT, static XSUBs, default values, C<...>, C<&var>, IN/OUT
parameters, typemaps (perl's default typemap is included). Not supported: INTERFACE, OVERLOAD,
CASE, OUTLIST, C<length(var)> parameters, C++ classes.

The perl API names (functions, macros, PL_ variables) the module uses that p2xs does not emulate
are reported; F<lib/ExtUtils/ParseXS/PerlAPI.pm> lists the API of perl 5.42, generated by
F<tools/gen-perlapi.pl> from the headers of an installed perl.

=cut
