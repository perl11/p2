# test.pl - a small TAP library for the roast5 files, in the subset of Perl
# that both perl and p2 understand (perl's own t/test.pl is far larger than
# what p2 can parse yet). Only the commonly used functions are provided.
#
# Subs using @_ are compiled by p2 with at most 12 arguments. A SKIP: { ... }
# block is really left on skip(): p2's parser sees the skip(..) call in the block
# (p5_loopctl_seen) and turns the labeled bare block into a one-shot loop
# (p5_bare_block), labels it (p5_label_stmt) and appends `last SKIP` after every
# skip(..) statement (p5_skip_walk) — see syn/syntax-p5.y.

$TESTNUM = 0;
$PLANNED = 0;
$NOPLAN = 0;

sub plan {
    my ($a, $b) = @_;
    if ($a eq 'skip_all') {
        print STDOUT "1..0 # SKIP $b\n";
        exit 0;
    }
    if ($a eq 'no_plan') { $NOPLAN = 1; return; }   # the plan 1..N is printed at END
    if ($a eq 'tests') { $a = $b; }
    $PLANNED = $a;
    print STDOUT "1..$a\n";
}

sub skip_all {
    my $why = shift;
    print STDOUT "1..0 # SKIP $why\n";
    exit 0;
}

# The real t/test.pl decides from %Config. p2 is a minimal build: every config option
# the roast5 suite asks about (useithreads, d_getppid, d_pipe, d_fork, d_waitpid,
# d_setpgrp, d_fcntl, usedtrace, mad) is absent, so skip_all_without_config always
# skips, and p2 is never miniperl, so skip_all_if_miniperl skips nothing. It does NOT
# read $Config here: a sub that reads $Config (or a key list) in this inlined test.pl,
# with the program also running a regex, hits a pre-existing p2 GC hazard (a stale
# reference that later fataled in potion_mark_major; repro re/reg_posixcc.t).
sub skip_all_without_config {
    my (@key) = @_;
    skip_all("no " . (defined $key[0] ? $key[0] : "config"));
}
sub skip_all_if_miniperl {
    my ($why) = @_;
}
# p2 has no dynamically loaded (XS) extensions. Encode and Fcntl are approximated natively (strings are
# utf8, the Fcntl constants are absent but harmless), so their tests run; B and Devel::Peek have no
# equivalent and their tests skip.
sub _p2_has_ext { my ($ext) = @_; return $ext eq 'Encode' || $ext eq 'Fcntl'; }
sub skip_all_without_dynamic_extension {
    my ($ext) = @_;
    skip_all("no dynamic extension $ext") unless _p2_has_ext($ext);
}

sub _report {
    my ($pass, $name) = @_;
    $TESTNUM = $TESTNUM + 1;
    my $line = "ok $TESTNUM";
    if (!$pass) { $line = "not ok $TESTNUM"; }
    if (defined $name) { $line = "$line - $name"; }
    if (defined $::TODO && length($::TODO)) { $line = "$line # TODO $::TODO"; }  # a todo test may fail
    print STDOUT "$line\n";   # STDOUT like perl's t/test.pl: not the handle of select(FH)
    return $pass;
}

# the prototypes of perl's t/test.pl: the $ arguments are in scalar context (is(@a, 3) is the count)
sub ok ($@) {
    my ($pass, $name) = @_;
    _report($pass, $name);
}

sub pass {
    my $name = shift;
    _report(1, $name);
}

sub fail {
    my $name = shift;
    _report(0, $name);
}

sub is ($$@) {
    my ($got, $expected, $name) = @_;
    my $pass = 0;
    if (!defined $got && !defined $expected) { $pass = 1; }
    elsif (defined $got && defined $expected && $got eq $expected) { $pass = 1; }
    _report($pass, $name);
    if (!$pass) {
        diag("         got: $got");
        diag("    expected: $expected");
    }
    $pass;
}

sub isnt ($$@) {
    my ($got, $unexpected, $name) = @_;
    my $pass = 1;
    if (defined $got && defined $unexpected && $got eq $unexpected) { $pass = 0; }
    _report($pass, $name);
}

sub skip {
    my ($why, $n) = @_;
    if (!defined $n) { $n = 1; }
    my $i = 0;
    while ($i < $n) {
        $TESTNUM = $TESTNUM + 1;
        print STDOUT "ok $TESTNUM # skip $why\n";
        $i = $i + 1;
    }
}
# the parser ends the SKIP: block after this call (p5_skip_walk), so it is only used with missing extensions
sub skip_without_dynamic_extension {
    my ($ext, $n) = @_;
    skip("extension $ext was not built", $n);
}

sub cmp_ok ($$$@) {
    my ($got, $op, $expected, $name) = @_;
    my $pass = 0;
    if ($op eq '==') { $pass = ($got == $expected); }
    elsif ($op eq '!=') { $pass = ($got != $expected); }
    elsif ($op eq '<') { $pass = ($got < $expected); }
    elsif ($op eq '>') { $pass = ($got > $expected); }
    elsif ($op eq '<=') { $pass = ($got <= $expected); }
    elsif ($op eq '>=') { $pass = ($got >= $expected); }
    elsif ($op eq 'eq') { $pass = ($got eq $expected); }
    elsif ($op eq 'ne') { $pass = ($got ne $expected); }
    _report($pass, $name);
    if (!$pass) {
        diag("         got: $got");
        diag("    expected: $op $expected");
    }
    $pass;
}

sub like ($$@) {
    my ($got, $re, $name) = @_;
    my $pass = 0;
    if ((defined $got ? $got : "") =~ $re) { $pass = 1; }   # perl's like: undef matches as ""
    _report($pass, $name);
    if (!$pass) { diag("         got: $got"); }
    $pass;
}

sub unlike ($$@) {
    my ($got, $re, $name) = @_;
    my $pass = 1;
    if ((defined $got ? $got : "") =~ $re) { $pass = 0; }
    _report($pass, $name);
}

sub diag {
    my $msg = shift;
    print STDERR "# $msg\n";
}

sub note {
    my $msg = shift;
    print STDOUT "# $msg\n";
}

# the number of the next test (perl's t/test.pl: $test starts at 1); curr_test(N) sets it, after a
# test printed its own "ok N" lines
sub curr_test {
    if (@_) { $TESTNUM = $_[0] - 1; }
    return $TESTNUM + 1;
}
sub next_test {
    $TESTNUM = $TESTNUM + 1;
    return $TESTNUM;
}

# eq_array(\@a, \@b): the same elements as strings
sub eq_array {
    my ($a, $b) = @_;
    if (scalar(@$a) != scalar(@$b)) { return 0; }
    my $i = 0;
    while ($i < scalar(@$a)) {
        if ($a->[$i] ne $b->[$i]) { return 0; }
        $i = $i + 1;
    }
    return 1;
}

# object_ok($obj, $class): a blessed object of the class
sub object_ok {
    my ($o, $c, $name) = @_;
    return ok(ref($o) && UNIVERSAL::isa($o, $c), $name || "the object is a $c");
}
# isa_ok($obj_or_class, $class): the object's (or class's) own isa method decides; an unblessed
# reference is a $class when ref() names it (perl's t/test.pl)
sub isa_ok {
    my ($o, $c, $name) = @_;
    my $r = 0;
    if (defined $o) {
        $r = eval { $o->isa($c) };
        $r = UNIVERSAL::isa($o, $c) if $@ || !$r;   # p2: a method call on an unblessed reference does not die
    }
    return ok($r ? 1 : 0, $name || "the object is a $c");
}

sub done_testing {
    if ($PLANNED == 0) { print STDOUT "1..$TESTNUM\n"; }
}

sub done { done_testing(); }

# 0 -> A, 25 -> Z, 26 -> AA ..: undef for a negative number or one needing more than MAX_CHAR letters
sub _num_to_alpha {
    my ($num, $max_char) = @_;
    return undef unless defined $num && $num =~ /^\d+$/;
    my $s = "";
    my $n = $num + 1;
    while ($n > 0) { $n--; $s = chr(65 + $n % 26) . $s; $n = int($n / 26); }
    return undef if $max_char && length($s) > $max_char;
    return $s;
}
# unique file names in the current directory (tmpPIDA, tmpPIDB, .. tmpPIDZZ, like perl's), and their removal
$TMPN = 0;
sub tempfile {
    while (1) {
        my $alpha = _num_to_alpha($TMPN, 2);
        last unless defined $alpha;
        my $f = "tmp" . $$ . $alpha;
        $TMPN = $TMPN + 1;
        if (!$TMPFILES{$f} && !-e $f) { $TMPFILES{$f} = 1; return $f; }
    }
    die "Can't find temporary file name starting \"tmp$$\"";
}
tempfile();   # the first name is taken (perl's test.pl reserves it for _fresh_perl)
END { foreach my $f (keys %TMPFILES) { unlink($f); unlink("$f.bak"); } }

sub unlink_all {
    my $n = 0;
    foreach my $f (@_) { if (unlink($f)) { $n = $n + 1; } }
    return $n;
}

sub which_perl { return $^X; }

# runperl(prog => CODE, args => [..], stderr => 1, stdin => TEXT): the output of a new
# interpreter running CODE with -e; an arg like '>' or a file name goes to the shell as is.
# Like real perl's _create_runperl: switches/progfile come between $^X and -e, each
# switch element is one shell word (it may carry its own quoting).
sub runperl {
    my %a = @_;
    my $cmd = $^X;
    if (defined $a{switches}) {
        die "runperl(): 'switches' must be an ARRAYREF"
            unless ref $a{switches} eq "ARRAY";
        # each element goes to the shell as is (like real perl's _quote_args):
        # an element may carry its own quoting, e.g. "-nE", q("} END {..}")
        foreach my $sw (@{$a{switches}}) { $cmd .= " " . $sw; }
    }
    if (defined $a{prog}) {
        my $prog = $a{prog};
        $prog =~ s/'/'\\''/g;
        $cmd .= " -e '" . $prog . "'";
    } elsif (defined $a{progfile}) {
        $cmd .= " \"" . $a{progfile} . "\"";
    }
    if (defined $a{stdin}) { # perl's test.pl prints it with qq(): \n \0 \t are escapes; printf's format has the same ones
        my $in = $a{stdin};
        $in =~ s/%/%%/g;
        $in =~ s/'/'\\''/g;
        $cmd = "printf '" . $in . "' | " . $cmd;
    }
    if (defined $a{args}) {
        foreach my $arg (@{$a{args}}) { $cmd = $cmd . " " . $arg; }
    }
    if ($a{stderr}) { $cmd = $cmd . " 2>&1"; }
    return readpipe($cmd);
}
sub run_perl { runperl(@_) }   # perl's t/test.pl: *run_perl = \&runperl

# fresh_perl($prog, $opt): run $prog in a fresh interpreter, return its output. Like perl's t/test.pl
# the program is a temporary file ($^X SWITCHES FILE): a BOM or a #! line at its start is the file's.
# $opt: { stderr => 1, stdin => TEXT, switches => [...] } (all optional)
sub fresh_perl {
    my ($prog, $opt) = @_;
    my $stderr = (ref($opt) eq 'HASH' && exists $opt->{stderr}) ? $opt->{stderr} : 1; # perl: stderr unless asked otherwise
    my $stdin  = (ref($opt) eq 'HASH') ? $opt->{stdin} : undef;
    my $sw = "";
    if (ref($opt) eq 'HASH' && defined $opt->{switches}) { $sw = join ' ', @{$opt->{switches}}; }
    my $tmp = "tmp_fresh_perl_$$";
    open(my $pf, ">:raw", $tmp) or die "fresh_perl: can't write $tmp: $!";
    print $pf $prog;
    close $pf;
    my $cmd = $^X;
    if (length($sw)) { $cmd = $cmd . " " . $sw; }
    $cmd = $cmd . " " . $tmp;
    if ($stderr) { $cmd = $cmd . " 2>&1"; }
    if (defined $stdin) { $stdin =~ s/'/'\\''/g; $cmd = "printf '%s' '" . $stdin . "' | " . $cmd; }
    my $out = readpipe($cmd);
    unlink $tmp;
    $out =~ s/\n+$//;                       # perl's t/test.pl cleans the output up like this
    $out =~ s/at\s+\Q$tmp\E\s+line/at - line/g;
    $out =~ s/of\s+\Q$tmp\E\s+aborted/of - aborted/g;
    return $out;
}
# fresh_perl_is($prog, $expected, $opt_or_label, $name): run $prog fresh, output must equal $expected
# fresh_perl_like($prog, $re, $opt_or_label, $name): run $prog fresh, output must match the regex $re
# the 3rd arg is the options hashref, or the test label when the 4th arg is the name
sub fresh_perl_is {
    my ($prog, $expected, $a3, $a4) = @_;
    my $opt; my $name;
    if (ref($a3) eq 'HASH') { $opt = $a3; $name = $a4; }
    elsif (defined $a3) { $name = $a3; }
    else { $name = $a4; }
    $expected =~ s/\n+$//;
    is(fresh_perl($prog, $opt), $expected, $name);
}
sub fresh_perl_like {
    my ($prog, $re, $a3, $a4) = @_;
    my $opt; my $name;
    if (ref($a3) eq 'HASH') { $opt = $a3; $name = $a4; }
    elsif (defined $a3) { $name = $a3; }
    else { $name = $a4; }
    like(fresh_perl($prog, $opt), $re, $name);
}
# warning_is(CODE, EXPECTED, NAME): CODE warns exactly EXPECTED (undef: no warning at all)
# warning_like(CODE, RE, NAME): the warning of CODE matches RE
sub warning_is {
    my ($code, $expect, $name) = @_;
    my @w = ();
    local $SIG{__WARN__} = sub { push @w, $_[0] };
    $code->();
    if (!defined $expect) { return ok(scalar(@w) == 0, $name); }
    return is(scalar(@w) == 1 ? $w[0] : join('', @w), $expect, $name);
}
sub warning_like {
    my ($code, $re, $name) = @_;
    my @w = ();
    local $SIG{__WARN__} = sub { push @w, $_[0] };
    $code->();
    return like(join('', @w), $re, $name);
}
# warnings_like(CODE, [EXPECTED, ..], NAME): one test for the number of warnings, one per expected warning
# (a regex is matched, a string compared), as perl's t/test.pl
sub warnings_like {
    my ($code, $expect, $name) = @_;
    my @w = ();
    local $SIG{__WARN__} = sub { push @w, $_[0] };
    $code->();
    my @e = @$expect;
    cmp_ok(scalar(@w), '==', scalar(@e), $name);
    foreach my $e (@e) {
        my $got = shift @w;
        if (ref $e) { like($got, $e, $name) } else { is($got, $e, $name) }
    }
}
# run_multiple_progs(UP, \*DATA or LIST): the programs after __END__, separated by ######## lines, each
# "[-SWITCH] PROG\nEXPECT\nOUTPUT", are run in a fresh interpreter (stderr into stdout, empty stdin) and their output
# compared, one test each, as perl's t/test.pl. PROG may start with "# SKIP reason", "# TODO reason" (a reason
# starting with ? is code to eval) and "# NAME name"; OUTPUT with "OPTIONS regex|random|fatal|nonfatal".
# --FILE-- programs of several files are skipped.
sub run_multiple_progs {
    my $up = shift;
    my @prgs;
    # \*DATA: a GLOB reference in perl, the glob itself (it stringifies as *main::DATA) in p2
    if (ref $_[0] eq 'GLOB' || (!ref $_[0] && "$_[0]" =~ /^\*\w+(?:::\w+)*$/)) {
        my $fh = shift;
        local $/ = undef;
        my $data = <$fh>;
        @prgs = split /^########[^\n]*\n/m, $data;
    } else {
        @prgs = @_;
    }
    my $tmpfile = tempfile();
    foreach my $p (@prgs) {
        next unless $p =~ /\S/;
        my $switch = '';
        if ($p =~ s/^(\s*-\w+)//) { $switch = $1; }
        my ($prog, $expected) = split /\nEXPECT(?:\n|$)/, $p, 2;
        $expected = '' unless defined $expected;
        my %reason;
        foreach my $what ('skip', 'todo') {
            my $W = uc $what;
            if ($prog =~ s/^#\s*$W\s*(.*)\n//m) {
                my $r = $1;
                if ($r =~ s/^\?//) { $r = eval $r; die "# In $W code reason:\n$@" if $@; }
                $reason{$what} = $r;
            }
        }
        my $name = '';
        if ($prog =~ s/^#\s*NAME\s+(.+)\n//m) { $name = $1; }
        if ($reason{skip}) { skip($name ? "$name - $reason{skip}" : $reason{skip}, 1); next; }
        if ($prog =~ /--FILE--/) { skip("p2: --FILE-- programs of several files are not supported", 1); next; }
        open(my $pf, '>', $tmpfile) or die "run_multiple_progs: can't write $tmpfile: $!";
        print $pf $prog, "\n";
        close $pf;
        my @sw = length($switch) ? ($switch) : ();
        unshift @sw, "-I$up/lib" if $up;
        my $results = runperl(stderr => 1, progfile => $tmpfile, stdin => '', switches => [@sw]);
        my $status = $?;
        $results =~ s/\Q$tmpfile\E/-/g;
        $results =~ s/^(syntax|parse) error/syntax error/mig;
        $results =~ s/\n+$//;
        $expected =~ s/\n+$//;
        my ($regex, $random, $fatal) = (0, 0, 0);
        if ($expected =~ s/^OPTIONS? (.+)\n?//) {
            foreach my $o (split ' ', $1) {
                if ($o eq 'regex') { $regex = 1 }
                elsif ($o eq 'random') { $random = 1 }
                elsif ($o eq 'fatal') { $fatal = 1 }
                elsif ($o eq 'nonfatal') { $fatal = 0 }
                else { die "$0: Unknown OPTION '$o'\n" }
            }
        }
        my $ok;
        if ($results =~ s/^SKIPPED\n//) { print "$results\n"; $ok = 1; }
        elsif ($random) { $ok = join("\n", sort split /\n/, $results) eq join("\n", sort split /\n/, $expected); }
        elsif ($regex) { $ok = $results =~ /^$expected/ ? 1 : 0; }
        else { $ok = $results eq $expected ? 1 : 0; }
        $ok = 0 if $ok && $fatal && !($status >> 8);
        local $::TODO = $reason{todo};
        unless ($ok) {
            print STDERR "# PROG: $switch\n$prog\n# EXPECTED:\n$expected\n# GOT:\n$results\n";
        }
        ok($ok, $name);
    }
    unlink $tmpfile;
}
# require_ok(MODULE) / use_ok(MODULE): $@ of the require / use is empty
sub require_ok {
    my ($m) = @_;
    eval "require $m; 1";
    return is($@, '', "require $m");
}
sub use_ok {
    my ($m) = @_;
    eval "use $m; 1";
    return is($@, '', "use $m");
}

# an ASCII platform: the native code points are the Latin-1 / Unicode ones (perl's t/test.pl)
sub latin1_to_native { $_[0] }
sub native_to_latin1 { $_[0] }
sub uni_to_native { $_[0] }
sub native_to_uni { $_[0] }

sub ord_latin1_to_native { $_[0] }

# p2 is no miniperl and has PerlIO-style layers; the watchdog has no timer to set
sub is_miniperl { 0 }
sub skip_if_miniperl { }
sub skip_all_without_perlio { }
sub watchdog { }
sub skip_all_without_errno { } # p2 is never miniperl: Errno is there (a builtin module)
sub set_up_inc { @INC = (); unshift @INC, @_; }

sub todo_skip { skip(@_) }
sub BAIL_OUT { print "Bail out!  $_[0]\n"; exit 255; }

# eq_hash(\%a, \%b): the same keys with the same (or both undef) values
sub eq_hash {
    my ($orig, $suspect) = @_;
    my $fail = 0;
    foreach my $key (keys %$suspect) {
        if (!exists $orig->{$key}) { $fail = 1; next; }
        my $o = $orig->{$key}; my $s = $suspect->{$key};
        if (defined($o) != defined($s) || (defined($s) && $o ne $s)) { $fail = 1; }
    }
    foreach my $key (keys %$orig) { $fail = 1 unless exists $suspect->{$key}; }
    return !$fail;
}
# eq_set(\@a, \@b): the same elements in any order
sub eq_set {
    my ($a, $b) = @_;
    return 0 unless @$a == @$b;
    my @_es1 = sort @$a; my @_es2 = sort @$b;
    return eq_array(\@_es1, \@_es2);
}
# within($got, $expected, $range, $name): a number near the expected one
sub within ($$$@) {
    my ($got, $expected, $range, $name) = @_;
    my $pass = defined $got && defined $expected && defined $range && $expected + $range >= $got && $expected - $range <= $got;
    _report($pass ? 1 : 0, $name);
    if (!$pass) { diag("    got: " . (defined $got ? $got : "undef")); diag("    expected: $expected (within $range)"); }
    $pass;
}
# can_ok($class_or_obj, @methods)
sub can_ok ($@) {
    my ($proto, @methods) = @_;
    my $class = ref $proto || $proto;
    my @nok = grep { !$proto->can($_) } @methods;
    _report(@nok ? 0 : 1, "$class->can(...)");
}
# display(LIST): the strings with the characters beyond ASCII and the control characters escaped
sub display {
    my @_dres;
    foreach my $_dx (@_) {
        if (defined $_dx && !ref $_dx) {
            my $_dy = '';
            foreach my $_dc (split //, $_dx) {
                my $_do = ord($_dc);
                if ($_do > 255) { $_dy .= sprintf "\\x{%x}", $_do; }
                elsif ($_do < 32 || $_do > 126) { $_dy .= sprintf "\\%03o", $_do; }
                else { $_dy .= $_dc; }
            }
            $_dx = $_dy;
        }
        push @_dres, $_dx;
    }
    return wantarray ? @_dres : join "", @_dres;
}
sub _qq { my $x = shift; return defined $x ? '"' . display($x) . '"' : 'undef'; }
# capture_warnings(CODE): the warnings the code gives
sub capture_warnings {
    my $code = shift;
    my @_cw;
    local $SIG{__WARN__} = sub { push @_cw, $_[0] };
    $code->();
    return @_cw;
}
END { if ($NOPLAN) { done_testing(); } }

1;
