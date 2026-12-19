#!/bin/sh
# Run test/roast6 files from inside test/roast6 with `p2 -6` (the tests `use Test`, a native module of libp6).
# usage: test/roast6.sh [prove-args] [files relative to test/roast6]
root=$(cd "$(dirname "$0")/.." && pwd)

# roast6 files that pass (python3 test/newok6.py --write adds the new ones);
# run when no files are given.
OK_ROAST6="S03-operators/assign-is-not-binding.t S17-lowlevel/thread-start-join-stress.t

6.c/S14-roles/attributes.t
S01-perl-5-integration/class.t
S01-perl-5-integration/context.t
S01-perl-5-integration/exception_handling.t
S01-perl-5-integration/import.t
S01-perl-5-integration/isms.t
S01-perl-5-integration/strings.t
S01-perl-5-integration/subs.t
S02-lexical-conventions/bom.t
S02-lexical-conventions/pod-in-multi-line-exprs.t
S02-literals/pair-boolean.t
S02-types/parsing-bool.t
S03-smartmatch/scalar-hash.t
S04-statements/no-implicit-block.t
S04-statements/until.t
S06-signature/closure-over-parameters.t
S14-roles/bool.t
S15-nfg/cgj.t
S15-nfg/grapheme-break.t
S17-channel/subscription-drain-in-react.t
S17-promise/lock-async-stress2.t
S24-testing/0-compile.t
S28-named-variables/cwd.t
S29-context/exit-in-if.t
S32-array/bool.t
S32-io/other.t
S32-trig/pi.t
S32-trig/simple.t
integration/advent2009-day03.t
integration/eval-and-threads.t
integration/lexical-array-in-inner-block.t
integration/method-calls-and-instantiation.t
integration/passing-pair-class-to-sub.t
integration/substr-after-match-in-gather-in-for.t
integration/topic_in_double_loop.t
integration/advent2012-day02.t
integration/say-crash.t
6.c/S32-io/file-tests.t
6.d/S32-str/sprintf-c.t
6.d/S32-str/sprintf-o.t
6.d/S32-str/sprintf-s.t
6.d/S32-str/sprintf-u.t
S01-perl-5-integration/eval_lex.t
S02-names/dynamic-scope.t
S02-types/generics.t
S03-smartmatch/00-sanity.t
S03-smartmatch/any-type.t
S05-modifier/Perl_10.t
S11-compunit/rt126904.t
S11-repository/cur-current-distribution.t
S12-class/rw.t
S24-testing/fails-like.t
S32-str/append.t
S32-str/sprintf-c.t
S32-str/sprintf-o.t
S32-str/sprintf-s.t
S32-str/sprintf-u.t
integration/advent2011-day04.t
6.d/S32-str/sprintf-b.t
6.d/S32-str/sprintf-d.t
6.d/S32-str/sprintf-e.t
6.d/S32-str/sprintf-f.t
6.d/S32-str/sprintf-x.t
S32-str/sprintf-b.t
S32-str/sprintf-d.t
S32-str/sprintf-e.t
S32-str/sprintf-f.t
S32-str/sprintf-x.t
"

. "$root/test/roast-clean.sh"
dir=$root/test/roast6
roast_snap "$dir"
trap 'roast_clean "$dir"' EXIT INT TERM
cd "$dir" || exit 1
[ $# -eq 0 ] && set -- $OK_ROAST6
for a; do shift; set -- "$@" "${a#test/roast6/}"; done
prove -e "$root/bin/p2 -6" "$@"
