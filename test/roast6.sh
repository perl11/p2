#!/bin/sh
# Run test/roast6 files from inside test/roast6 with `p2 -6` (the tests `use Test`, a native module of libp6).
# usage: test/roast6.sh [prove-args] [files relative to test/roast6]
root=$(cd "$(dirname "$0")/.." && pwd)

# roast6 files that pass (python3 test/newok6.py --write adds the new ones);
# run when no files are given.
OK_ROAST6="6.d/S32-num/log.t
6.d/S32-str/sprintf-b.t
6.d/S32-str/sprintf-c.t
6.d/S32-str/sprintf-e.t
6.d/S32-str/sprintf-f.t
6.d/S32-str/sprintf-o.t
6.d/S32-str/sprintf-s.t
6.d/S32-str/sprintf-u.t
6.d/S32-str/sprintf-x.t
S01-perl-5-integration/class.t
S01-perl-5-integration/context.t
S01-perl-5-integration/eval_lex.t
S01-perl-5-integration/exception_handling.t
S01-perl-5-integration/import.t
S01-perl-5-integration/isms.t
S01-perl-5-integration/strings.t
S01-perl-5-integration/subs.t
S02-lexical-conventions/bom.t
S02-lexical-conventions/pod-in-multi-line-exprs.t
S02-literals/hex_chars.t
S02-literals/pair-boolean.t
S02-literals/subscript.t
S02-magicals/file_line.t
S02-one-pass-parsing/less-than.t
S02-types/parsing-bool.t
S03-binding/closure.t
S03-operators/assign-is-not-binding.t
S03-operators/comparison-simple.t
S03-operators/custom.t
S03-operators/list-quote-junction.t
S03-operators/spaceship-and-containers.t
S03-operators/spaceship.t
S03-sequence/arity0.t
S03-smartmatch/any-bool.t
S03-smartmatch/any-method.t
S03-smartmatch/scalar-hash.t
S04-exception-handlers/top-level.t
S04-statement-modifiers/until.t
S04-statement-modifiers/values_in_bool_context.t
S04-statement-modifiers/while.t
S04-statements/map-and-sort-in-for.t
S04-statements/next.t
S04-statements/no-implicit-block.t
S04-statements/until.t
S05-metasyntax/null.t
S05-modifier/global.t
S05-transliteration/79778.t
S06-operator-overloading/semicolon.t
S06-signature/closure-over-parameters.t
S06-signature/unpack-object.t
S11-compunit/rt126904.t
S12-class/self-inheritance.t
S12-class/type-object.t
S12-construction/autopairs.t
S12-meta/grammarhow.t
S12-methods/how.t
S12-methods/topic.t
S12-methods/typed-attributes.t
S12-subset/multi-dispatch.t
S14-roles/bool.t
S14-roles/crony.t
S15-nfg/cgj.t
S15-nfg/grapheme-break.t
S17-channel/subscription-drain-in-react.t
S17-lowlevel/thread-start-join-stress.t
S24-testing/0-compile.t
S28-named-variables/cwd.t
S29-any/cmp.t
S29-context/exit-in-if.t
S32-array/bool.t
S32-io/other.t
S32-list/categorize.t
S32-list/map_function_return_values.t
S32-num/abs.t
S32-str/append.t
S32-str/bool.t
S32-str/sprintf-b.t
S32-str/sprintf-c.t
S32-str/sprintf-e.t
S32-str/sprintf-f.t
S32-str/sprintf-o.t
S32-str/sprintf-s.t
S32-str/sprintf-u.t
S32-str/sprintf-x.t
S32-trig/e.t
S32-trig/pi.t
S32-trig/simple.t
integration/advent2009-day03.t
integration/advent2009-day13.t
integration/advent2009-day15.t
integration/advent2010-day23.t
integration/advent2011-day04.t
integration/advent2012-day02.t
integration/advent2013-day22.t
integration/eval-and-threads.t
integration/lexical-array-in-inner-block.t
integration/method-calls-and-instantiation.t
integration/passing-pair-class-to-sub.t
integration/say-crash.t
integration/substr-after-match-in-gather-in-for.t
integration/topic_in_double_loop.t
integration/variables-in-do.t"

. "$root/test/roast-clean.sh"
dir=$root/test/roast6
roast_snap "$dir"
trap 'roast_clean "$dir"' EXIT INT TERM
cd "$dir" || exit 1
[ $# -eq 0 ] && set -- $OK_ROAST6
for a; do shift; set -- "$@" "${a#test/roast6/}"; done
prove -e "$root/bin/p2 -6" "$@"
