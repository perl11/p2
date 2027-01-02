# AGENTS.md — p6/pvip and p5/P2-mode work notes

Guidance for continuing work on this repo's two spec-test corpora:
`test/roast6/` (915-file Raku/p6 spec tests, see the "p6/roast6" section)
and `test/roast5/` (482-file plain-Perl-5 spec tests, native p5/P2 mode, see
the "p5/roast5" section below it). TODO items only — for what's already
been fixed, read `git log`, not this file.

`python3 test/sweep5.py` runs every roast5 file and buckets the failures (pass count, top messages).
Pass rates: the README.md table, recalculated with `/usr/bin/perl test/roast-rates.pl -j 4 -t 60 5 6` (`-o FILE` writes the per-file scores: diff two runs to find the file that moved; op/smartmatch.t and op/hashassign.t flap) (not `perl` from a PATH where p2 is installed as perl); about 660 roast6 files stop on a p6 parse error, a long tail of constructs; (a full roast5 sweep takes ~45s since the
parser memo below). `sub { $a, $b }` comma-body fix was reverted — it broke `eval "{ 'a', 1 }"` (hash ref with comma parsed as block stmt).
The p5 grammar memoizes the `block` and `eqs` rules (packrat, `p5_bm_*` in `syn/syntax-p5.y`): without it nested blocks and
brackets were exponential (op/do.t took 18s to parse). GOTCHA: a new parse-time state read by a predicate (`&{ }`) inside
those rules must become part of the memo key (now `p5_lb_depth`, `p5_quasi_depth`), else a replay returns a stale result.
Tie CLEAR is optional (guarded by tie_can); FETCH/STORE remain required.
eval EXPR (no parens) uses bitshift precedence (same as other named unaries): `eval $x and die` is `(eval $x) and die`.
qr '...' single-quote delimiter works standalone; `=~ qr '...'` still fails (regexp rule not reached in that context).
keys/values/each BAREWORD (uppercase) works in standalone expressions, not inside function call args.
`test/roast5/TEST` (100 lines) and `test/roast5/test.pl` (symlink to ../p5/test.pl) are required support files.
Run roast5 files via `test/roast5.sh [-e bin/p2] test/roast5/op/foo.t` (it runs from inside
test/roast5 and links the p2-repo `test/p5/test.pl`, which the files `require "./test.pl"`).
`prove` works (`TAP::Harness v3.52`, confirmed via `prove --version`) — use
it for real pass/fail counts instead of the exit-code-only scanners below
where convenient, e.g. `prove -e './bin/p2' test/roast5/base/`. The
exit-code scanners are still useful for fast corpus-wide triage sweeps
(finding *which* files to bisect) since `prove` runs serially and is much
slower across 482/915 files; `xargs -P` parallelism matters at this scale.
- `front/p2.c`'s exec-mode bugs (fixed this session, see `git log`) mean
  exit-code scans taken BEFORE that fix undercounted real failures:
  runtime errors (not just parse errors) are now correctly propagated as
  a non-zero exit code where they used to be silently swallowed (JIT
  mode discarded the executed result, always returning the compiled
  Proto to the caller regardless of what actually happened at runtime).
  If your scan's nonzero-exit count looks substantially different from
  a prior session's, check whether both were taken on the same side of
  that fix before assuming a regression — diff the actual per-file
  pass/fail set, not just the aggregate count.

## p6/roast6

### How to triage efficiently (read before bisecting by hand)

The naive "split file on blank lines, add segments one at a time" bisector
**gives false failures** on any file containing a `=begin pod ... =end pod`
block (pod bodies contain blank lines) or any construct with a blank line
inside balanced braces. Use a brace-depth + pod-aware segmenter instead:

```python
def bisect(path):
    lines = open(path).readlines()
    segs, cur, depth, in_pod = [], [], 0, False
    for line in lines:
        cur.append(line)
        s = line.strip()
        if s.startswith('=begin'): in_pod = True
        if s.startswith('=end'): in_pod = False
        if not in_pod: depth += line.count('{') - line.count('}')
        if depth == 0 and not in_pod and s == '':
            segs.append(cur); cur = []
    if cur: segs.append(cur)
    acc = ""
    for i, seg in enumerate(segs):
        acc += "".join(seg)
        open('/tmp/bsect.pl','w').write(acc)
        r = subprocess.run(['./bin/p2','-6','/tmp/bsect.pl'],
                            cwd='/home/rurban/Software/p2',
                            capture_output=True, timeout=3, text=True)
        if r.returncode != 0:
            print(f"FAIL at segment {i} (rc={r.returncode})"); print("".join(seg)); return
    print("all segments ok")
```

Run it via `eval(language="py", ...)`. A parse error prints the line and the furthest character
the parser looked at (`Syntax error at line 9 near: my $x =<HERE> ..`, `p6_furthest`): usually the construct that does not
parse, sometimes a comment or string the parser ran through while it tried another alternative.

For crashes, `gdb -batch -ex run -ex "bt 8" --args ./bin/p2 -6 file.pl`
almost always lands either in `pvip_to_pn()` (translator bug — check the
grammar rule's actual `PVIP_node_new_childrenN(...)` call in
`syn/syntax-p6.y` against what the translator's `case` assumes about child
count/order) or in `core/compile.c`'s `potion_source_asmb`/
`potion_sig_compile` (AST shape doesn't match what the compiler expects —
cross-reference against how `syntax-p5.y` builds the equivalent AST, since
that's the "known good" producer compile.c was written against).

**Recurring bug pattern, check for it reflexively**: `PVIPNode` is a
tagged union (`pvip.h`): `->pv` (string-leaf nodes, from
`PVIP_node_new_string`) and `->children` (branch nodes, from
`PVIP_node_new_childrenN`) occupy the *same memory*. Reading `->pv` on a
children-node (or vice versa) is a garbage-pointer deref, not a safe
NULL — it crashes, often confusingly deep in unrelated code. Any time you
add/touch a `pvip_to_pn.c` case, check `syntax-p6.y` for how that node
type is actually constructed before assuming `->pv` or `->children` is
valid.

Corpus-wide sweep (run after any batch of fixes to measure impact):

```bash
# -6 is required: without it the files are parsed as perl 5 and every "parse error" is bogus.
# 20s: the 2000-8000 statement generated files (S15-*) take seconds; load makes 2s timeouts lie.
find test/roast6 -name '*.t' | xargs -P 16 -I{} sh -c '
  out=$(timeout 20 ./bin/p2 -6 "{}" 2>&1 >/dev/null </dev/null); rc=$?
  if [ $rc -eq 124 ]; then echo "TIMEOUT :: {}";
  elif [ $rc -ne 0 ]; then echo "rc=$rc $(echo "$out" | head -1 | cut -c1-110) :: {}"; fi
' > /tmp/roast6_errs.txt
wc -l /tmp/roast6_errs.txt   # nonzero-exit count
grep -c '^rc=139' /tmp/roast6_errs.txt   # segfaults: translator crashes, fix these first
```

**Caveat**: this only counts process exit code. A file that parses and runs
but prints wrong values (`not ok N` in TAP) still exits 0 and is invisible
to this metric — it undercounts remaining semantic bugs. Prefer `prove`
(see top of file) for a real count when feasible.

### TODO (in rough priority order)

- **Sprintf:** the S32-str/sprintf-{b,c,d,e,f,o,s,u,x}.t files (6.c and 6.d) pass: `p6c_f_zprintf`
  (`lib/p6/p6core.c`) follows rakudo's flag rules, cross-checked format by format (test/p6/sprintf-flags.p6,
  the comments of `p6c_fmt_int`), including the `%-08.2f` quirk the roast data pins. Open: the main
  S32-str/sprintf.t (`enum Str (..)`, `.FatRat`, `Pair.new`), `%g` with `-` and `0` (rakudo pads oddly).
  A bare `*` value is the string "*" (`p6_whatever`, `p6_is_whatever`: `.pick(*)`, `@a[*]`); `.roll(*)` is a lazy list.
- **p6 loop control, truth and slips** (test/p6/{loop-control,truth,slips,do-values}.p6): `p6_lp` in `syn/pvip_to_pn.c` is the stack of loops, givens and
  routine borders around the statement being translated; a `next`/`last`/`redo` that crosses a given or an inner loop names its loop (marker
  `__label_L<id>`), the `next` that ends a `when` (flag `PVIP_IS_WHEN`) leaves the innermost given. `next` in a `map` block gives an empty slip.
  `if E -> $x`, `with`/`without`/`orwith`, `while E -> $x` are rewritten in the grammar (`p6_condblock`: the value goes to a hidden variable).
  Truth: every condition that is not a Bool already (`p6_isbool`) goes through `p6_jb` (empty list/hash and type objects are false, "0" is true),
  `||`/`&&` keep the operand (`p6_logical`). A Slip is a tuple with the uniq `P6_SLIPUNIQ`; `potion_tuple_push_skipnil` splices it, `p5aslist`
  unmarks it. `do for` / `(for ..)` is `.map`. Open: labels on
  a `do for`, `return` inside `do` belongs to the closure.
- **p6 syntax batch** (test/p6/{syntax-forms,syntax-forms2,subscript-adverbs,rw-accessors,role-does,catch-loops}.p6). Quotes: `qform`
  takes every `q qq Q qw qqw qx` form with adverbs and any delimiter; an interpolating one becomes a `QTEXT` node, p6 code that the
  translator parses (`p6_snippet`), also used for `f o g`. `gather`/`take` (`p6_gather`) are eager: an endless gather never returns.
  `.=`-style `$o.x = v` is `p6_setattr`, allowed for `is rw` attributes (`p6_rw_tab`). `p6_does_tab` has the roles of a class (keyed by
  PNType, like `p6_mro_tab`), `p6_isa` looks there. A `next`/`last` in a CATCH-wrapped body (a closure) returns a box with the number
  of the jump (`p6_cj`, `p6_jbox`). GOTCHAS (greg): a brace or quote in a string literal of an action breaks the action parser (use a C
  helper); a variable assigned in an action must also be the label of some rule reference; `&{ }` predicates have no `yyleng`.
  GOTCHA (prefix operators nest: `symbolic_unary`): `+` must not eat `++`, `~` not `~~`. Parsed but without effect: shapes `my @a[3]`, key
  types `%h{Any}`, `is default`, role parameters `role R[::T]`, `where` on a variable. Open: Signature literals `:(..)`, Set operators,
  `42i` after `)`, version literals, phasers ENTER/LEAVE, `let`/`temp`, `{..} while COND` runs the block (raku never calls it).
- **p6 modules: unparseable chunks are left out.** A `.rakumod`/`.pm6` file that does not parse as a whole is retried chunk by
  chunk (blank line separated, brace balanced, pod aware; each chunk alone, `p6_load_module`): the chunks that parse are
  kept and the rest reported on stderr. That is how `Test::Util` (roast6/packages/Test-Helpers, `use lib` takes a
  distribution root and finds `lib/` in it) loads: 14 of its 25 chunks parse; `fails-like`, `is_run`, `run`,
  `make-temp-file`, `no-fatal-throws-like`, `doesn't-hang`... are among the 11 dropped (CORE::<&run>, CALLER::, callframe,
  CONTROL, sub-signatures `Pair (Int :key($plan), ..)` - p6_cb_type ignores a `Type (..)` sub-signature, so `group-of`
  imports but binds nothing). A `.pm` file (perl 5) is never retried (use Carp would parse perl's Carp.pm for minutes).
  GOTCHA: a grammar rule must not offer several alternatives that start with the same `'(' expr`: each re-parses the
  expression, exponential in the nesting depth (the `( EXPR if|unless|with|without COND )` term is one rule).
  `subtest "d" => { .. }` (a Pair) runs the block as a subtest since this; roast6 files that "passed" with the block
  never executed were taken off OK_ROAST6 (their subtests fail for real: `.WHAT` of a smartmatch, generics, captures).
- **p6 variables: `my` is local to its sub** (`p6_decl`/`p6_local` in syn/pvip_to_pn.c, test/p6/my-scope.p6, loop-topic.p6): the
  assignment of a `my` declaration carries the p5 marker `a[2] == PN_NUM(2)` (core/compile.c AST_ASSIGN: a local of this proto,
  not the upvalue of the same name). Loop variables (also `$_`) are saved before and restored after the loop, with marker
  3 (always a new variable, never the box a closure of the last round took). Open: a `my` in a bare or `if` block is still
  visible after the block (one proto).
- **p6 `when`/`default`/`given` as values** (`p6_tailwhen` in syn/syntax-p6.y, flag `PVIP_IS_WHEN`, test/p6/when-value.p6): in the
  block of a sub, method, closure, `do` or bare block, `when E {A}; REST` becomes `if $_ ~~ E {A} else {REST}` and a last
  `given X {B}` becomes `my $_ = X; B`. In a `for`, or a `given` that is not last, it stays `if .. {A; next}`. No `proceed`/`succeed`.
  `CONTROL {..}` is parsed and never run (no control exceptions).
- **p6 topic of a block:** `{ .meth }` takes `$_` as its parameter like `{ $_ }`; the blocks of `lives-ok`, `dies-ok`, `throws-like`,
  `subtest` are called without an argument and see the outer `$_` (`PVIP_OUTER_TOPIC`). Open: `my &g = { $_ }; g()` gets undef.
- **p6 truth:** use `P6_TRUTH(v)` in lib/p6, never `PN_TEST` (potion's: 0 and "" are true); numbers of user values with
  `p6c_dbl`, not `PN_DBL` (a segfault on a non-number). `rand`, `.rand`, `.pick`, `.roll`, `srand` use potion's generator, seeded at
  startup: a roast file with random numbers must pass many runs (`for i in $(seq 200)`) before it goes into `OK_ROAST6`.
  (arity0.t was listed after 12 identical runs of an unseeded generator and failed on FreeBSD and Windows.) `.iterator` is missing.
- **p6 `x.&f(args)`, hyper `@a»[i]` `»<k>` `».&f`, `-« @a`** (`p6_ampcall`, `p6_hypermap`): translated to `.map`. `<a b>` is one item in a list
  (`<a b>, <c d>` has two), `<a>` the string. GOTCHA: a type name takes no block argument (`if $x ~~ Int { .. }` was `Int({ .. })`).
- **p6 `.=`** (`p6_dotassign` in syn/syntax-p6.y; test/p6/dot-assign.p6): `a .= m`, `a .= m(args)`, `a .= m: args`, `.=m` (the
  topic) are `a = a.m(args)` (an INPLACE_EXPR, so elements work); `my T $x .= new(..)` and `has T $.a .= new(..)` call the
  type. `state $n++`. GOTCHA (greg): a predicate `&{ }` cannot read the rule's variables, only `yytext`.
- **p6 Pod and heredocs are handled before the parse** (`p6_expand_heredocs`, `p6_pod_extent` in syn/pvip_to_pn.c;
  test/p6/pod-heredoc-unicode.p6): a line that starts with `=begin NAME` (up to its `=end NAME`), `=finish` / `=END` (the rest
  of the file), `=for NAME` or an abbreviated block `=head1`, `=item`, `=comment`, `=TITLE`.. (up to the next blank line) is
  replaced by empty lines, unless the scanner is inside a quoted string that spans lines (its `'`/`"` tracking is crude: the
  grammar's `pod` rule stays as the fallback). A heredoc delimiter may be indented (the indent is taken off the body lines),
  delimiters `/ | " < [ ( {`; the delimiter line leaves a blank line (line numbers). `$=pod`, `$=finish` are missing.
  `Q[..]` (also `{} // || <> !! ""`) is the raw string (`raw_string`); `… ≠ ≤ ≥ × ÷ −` are the ASCII operators.
  Open: `Q:q`, `q:w`, `qw:v`, `q:x` adverbs, nested brackets in `q[..]`/`Q[..]`.
- **p6 multi with `*%o` and a named argument between the positionals** (`is_run $code, {..}, :args[..], 'name'` of
  Test::Util: 94 of the 466 is_run calls in roast): no candidate matches and nothing happens (no error). The merged multi
  sub strips only the pairs of declared names from the positional slots (`p6_named` mode 1) and does not close the gap.
- **p6 binding `:=` / `::=` is assignment** (no containers: the variable gets the value, a later change of the source is not
  seen; it was a no-op that left the variable undef). `Inf`, `NaN`, `∞` are grammar terms (reserved, else `-Inf < 0` was the
  call `Inf(<..>)`). `LIST(..)` in syn/pvip_to_pn.c wraps a bare assignment (`p6_wrap_assigns`: for the compiler it is a named
  argument); `LISTRAW` is for the one place that wants named arguments. `next`/`last` need a word boundary (`nextwith`).
- **p6 mixins, class terms, indirect names** (`p6_but`, `p6_indirect`, `p6_class_new` in lib/p6/libp6.c, `pkg_block` in
  syn/syntax-p6.y; test/p6/mixin.p6): `$obj but Role` / `but role {..}` / `but True|"s"|5` is a copy of the object whose class
  is a fresh subclass with the role's methods (or a Bool/Str/Int/Num method returning the value); `$x does R` stores it.
  Only objects of p6 classes: a number, string or list is returned unchanged (no class to derive from), role attributes are
  not added, `~~ Role` is false. `class {..}`, `class :: {..}`, `role {..}` are terms (the declaration's value is the class;
  a block followed by `.` is no class body for the plain `block` rule, hence `pkg_block`). `::('Name')` finds the class by its
  vtable name (`potion_class_find`), `$::('x')` / `&::('f')` only lobby globals and natives (lexicals are not reachable).
  `$class.new(x => 4)` on a class the translator cannot name maps the Pairs to the constructor parameters at run time.
- **p6 state variables and bare sub names** (`p6_states`, `p6_state_decl`, `PVIP_NODE_STATE`, `p6_subnames` in syn/pvip_to_pn.c;
  test/p6/state.p6): `state $x [= INIT]` (also `@a`, `%h`) is a local of the outermost statement list of the translation unit
  (`$__stN_x`, declared there, `p6_sthoist`) that closures see as an upvalue, with an init flag `$__siN`; inside the declaring
  block the name maps to it (`strip_sigil`). One variable per declaration, not per closure clone. The anonymous `$` (`$++`,
  `++$`, `$ = x`, `$ ~= x`) is such a variable per occurrence. `$[..]`, `$@a`, `$%h` are the value itself (no item containers).
  A bare word that names a sub declared in the file (`say f;`, `my $x = f;`) calls it (`p6_subnames`, never reset: a later
  sigilless variable or enum value of the same name is taken for the call). `Less`/`Same`/`More` are the
  core enum Order (`p6_ocmp`, `p6_oleg`, `p6_ncmp` in `lib/p6/p6enum.c`); the natives `p6_cmp`/`p6_leg` give -1/0/1.
- **p6 runtime files** (all included by `lib/p6/libp6.c`, test/p6/{unicode,ranges,list-methods,sets,buf,core-types,order-enum,increment,class-methods,object-gist,datetime,sub-hoist,multislice,complex,failures,slices-items,for-rw,metaops-quotes,collate}.p6):
  - `p6uni.c`: a string is UTF-8 in NFC (literals, decoded and joined text from U+0300 on go through `p6u_nfc`), positions count graphemes
    (`p6u_gnext`, UAX #29); Uni/NFC/NFD/NFKC/NFKD objects, full case mappings. Tables `p6uni.h`: `tools/gen-p6uni.py` (python and raku of the
    same Unicode version). `unicmp`/`.collate` use `p6coll.h` (`tools/gen-p6coll.pl` from the UCA allkeys.txt).
    Open: `uniname`/`uniprop`/`unival`, graphemes in regexes, file contents are not normalized (`slurp`).
  - `p6range.c`: `a..b` is the eager list of its elements, marked as Range by its uniq (`P6_RNG0` + a slot of end points); an endless or huge one is
    the counting range `(mark, first, count)`, `.map`/`.grep`/`.roll(*)` on it the lazy list `P6_LAZY_FN` (`p6_lazyat` computes on demand): natives
    must test `p6_is_lazy` before they read a tuple. An Array has the uniq `P6_ARRUNIQ` (`[..]`, `@a = LIST` copies, `@a := @b` does not).
    `p6z` (libp6.c) is every `Z`/`X`/zip/cross, lazy when all its lists (or one of a cross) are endless.
    Open: `lazy`, `1, 2 ... *` (10000 elements) and `gather` are eager, arithmetic on ranges (`(1..3) + 1`).
  - `p6list.c` list and number methods with adverbs (named arguments arrive as pairs: `p6l_pair`), `p6set.c` Set/Bag/Mix and their operators (the
    grammar makes `p6_setop(OP, (A, B))`; open: hyper operators, `%h is SetHash`, `Set[Int]`, Failure operands), `p6native.c` Buf/Blob (a class
    per kind, `p6n_buf_class`; `buf8` is `Buf[uint8]`), `p6types.c` the type objects of the other core classes, made when mentioned.
  - `p6complex.c`: a Complex is an object of two ivars; the number methods + - * / ** and the functions of one number (`P6C_NUM1`) go there when an
    operand is one. An operand that is an object counts as its `Numeric`/`Bridge` (`p6_nv`), a string as the number in it (`p6c_strnum`, dies if none).
    There is no Rat type: `1/3` and `.Rat` are doubles printed with 15 digits (Num literals print 15 digits too, raku 17).
  - `p6exc.c`: `$!` is always an object (an X::.. of `p6ty`, chosen by the text of a p2 error: `p6e_typeof`); `die`/`fail` are `p6_dief`/`p6_failure`. A Failure is
    undefined and false, `p6_nv`/`string` throw it. Open: `use fatal`, `.resume`, `CX::Warn`, backtraces, a Failure sunk by a statement is not thrown,
    throws-like does not check the type.
  - `@a[0; 1, *]`, `%h{'a'; 'b'}`, `@a[|| @i]` are `p6_multi_at(OBJ, DIMS, ADVERBS, KEYED)` / `p6_multi_put` (libp6.c, `p6_md_walk`); a subscript adverb is one
    string, computed when it has a value (`:$delete`, `:k($x)`: `p6_advv`). Open: a subscript passed to a `\target` parameter is no container
    (`target = 999`), shaped arrays (`my @a[2;2]`: `.shape`, bounds).
  - GOTCHA: a sub named like a sigilless parameter anywhere in the file (`sub h`, `-> \h { h<a> }`) makes `h<a>` a call of the sub.
  - `p6time.c`: Date, DateTime, Instant, Duration: two ivars, the fields (a tuple) and the formatter; the ivars of a subclass come first, use `P6D_IV`.
    Seconds are an integer and a fraction (9 digits), Instants TAI. Open: a daylight saving change (`$*TZ` is a fixed offset), years
    beyond 64-bit seconds, `BarDate.today` with computed attribute defaults.
  - Hypers: `a >>op<< b` is `p6_metaop("h><", ..)` -> `p6_hyper` (lists, nested lists, hashes by key); `a>>.m`, `-<<a` are `p6_hymap(LIST, CLOSURE, NODAL)`:
    a method of the list in `p6_is_nodal` (syn/syntax-p6.y) is called on the elements, any other one also inside nested lists. `&[+=]` is a closure
    (`p6_asgop`) only a hyper assigns with (`p6_hkeep`); a sub cannot assign to a `\a` parameter. Open: `(1, *) >>op>> ..` (the star makes a closure).
  - `p6which.c`: `.WHICH`; `p6names.h` the core type names `::("Name")` knows. Nil and Any are one value: `Nil.raku` is Any.
  - The items of an Array are containers: `.flat`, `*@rest` and `join` do not go into a list that is one (`p6_isarr`), a List's items are flattened.
  - `our $x` (`@x`, `%x`) in a package, module or class is the lobby global `$Pkg::x`: `p6_our_walk` (syn/pvip_to_pn.c) renames the variables in the
    parse tree, core/compile.c stores names with `::` as globals. Open: `our` outside of a package (`$OUR::x`), the pseudo packages (`MY::`, `CALLER::`, `::<$x>`).
  - `p6version.c`: Version, the literal `v1.2.3` (any `v` and digit is one: no sub or term `v1`).
  - A named sub that uses no variable, constant, class or enum of its scope is defined before the first statement (`p6_scope_used`): it can be called
    above its text. One that does is only defined where it stands.
  - Dynamic variables (`$*x`, `@*x`, `&*x` is `$*x`) are lobby globals (core/compile.c AST_ASSIGN); a block that declares one (`my`, `temp`) saves the hidden
    value (`p6_dynmark`) and puts it back at its end, at a `return` and after a die (`p6_dynpop`, `p6_eval`). `$*OUT`, `$*CWD` .. are the global when
    the program set it, else the built-in value (`p6_dynb`); say/print go through `p6_outfn` only when the source assigns `$*OUT`/`$*ERR`. Open: a
    block left by `next`/`last` keeps its value until an outer block ends, `temp` of other variables and elements, `$*x` as a parameter.
  - List context (`p6_is_item`): a scalar declared with `my $x` or a sub parameter is one item for `for $x` and `@a = $x`; the `-> $x` of a block and a `:=`
    binding are not. `for @a { $_++ }` stores the variable back in the loop test (`p6_for_wb`), only for `@a`, `@a.values` and a list of scalars.
  - GOTCHA: a named argument in front of a positional one shifts the slots: `p6_named_last` reorders literal pairs, computed ones (`|%h`) are not.
  - GOTCHA: `long` has 32 bits on win64: integers of p6 values go through `int64_t` (`PN_NUM((int64_t)d)`), `long` is only for sizes and counts.
  - GOTCHA: in the grammar `< 'a' | 'b' >` closes the capture only for the last alternative: write `< ( 'a' | 'b' ) >`.
  - GOTCHA: a native may take at most 7 parameters besides P, cl, self: a call site pads 10 C arguments, more read garbage.
  - A method sent to a type object finds the methods of its class written in p6 (`potion_bind`); natives are only found on the
    metaclass (they expect an instance): a native class for which `T.meth` must work registers them on both (`p6_set_init`).
  - `$i++` is an inline addition only for a `my $i` that never gets anything but numbers (`p6_tree_numv`), else `p6_succ`/`p6_pred`.
  - There is no Rat: `0.1 + 0.2` and `1/3` are doubles printed with 15 digits, so `.nude`, `.Rat` and the last digits of Num differ.
- **p6 metaoperators** (`PVIP_NODE_METAOP`, `p6_metaop_fn` in syn/pvip_to_pn.c, `p6_metaop`/`p6_hyper`/`p6_reduce_fn` in
  lib/p6/libp6.c; test/p6/metaop.p6): `Xop`, `Zop`, `Rop`, `>>op<<` (also `»op«`, `>>op>>`, `<<op<<`), `[op]`, `[\op]`: the base
  operator is a closure made from the p6 text `-> $__ia, $__ib { $__ia OP $__ib }`. Open: hyper operators have the precedence
  of `+`, prefix/postfix hypers (`-<< @a`, `@a>>++`, `@a»[0]`), assigning forms, user-defined base operators, `[x]`/`[xx]`.
- **p6 slurpy parameters** (`p6_param_slurpy_pos`, `p6_slurpy_hidden`, the prologue in `p6_with_defaults_x`, syn/pvip_to_pn.c;
  `p6_slurpy` in lib/p6/libp6.c; test/p6/slurpy.p6): `*@a` (flattens), `**@a`, `+@a` and the capture `|c` (the sigilless list `c`)
  are the parameter's own optional slot plus hidden ones `$__sv1..` (12 parameters in all, what a call site is padded to with
  the missing-argument sentinel), the prologue collects the given ones. Open: more than 12 arguments are dropped, slurpies of
  multi candidates, `c.hash` / named arguments of a capture, `is rw` slurpies. A parenthesized list is one argument
  (`f((1, 2, 3))`, `paren_args` tests `PVIP_PAREN_LIST`); `sum sort elems unique flat squish` have function forms (`p6_listfn`).
  GOTCHA: in a program with optional parameters (`P->p5args`) the x86 JIT pads every call site with `PN_P5NOARG`, a number:
  a native reached by a *method send* gets it for an omitted argument (function calls are padded with undef by `p6_pad`).
  `X.skip: "foo"` printed 710 million lines that way; natives with a numeric optional argument must test for it, or get a
  method arity in `p6_pad`.
- **p6 test helper module** (`test/roast6/packages/Test-Helpers/lib/Test/Util.rakumod`, 123 roast6 files call `is_run`): the module is
  parsed chunk by chunk (`P2_P6_DROPDEBUG=1` prints the chunks that are left out); `is_run`/`get_out` run through (`shell`
  runs a command that starts with `$^X` as `p2 -6`, `$*EXECUTABLE` is an IO path, `$*DISTRO.name/.is-win`, `:exists`/`:delete`
  on subscripts, `"@a[0]"` / `"@a.join(',')"` / `"$o.uc()"` in strings, `CORE::<&run>`). Still dropped: `is-eqv`, `doesn't-hang`,
  `doesn't-warn`, `no-fatal-throws-like`, `run-with-tty`, `throws-like-any`, `make-rand-path` (8 chunks); `group-of` and
  `fails-like` need sub-signatures (`Pair (Int :key($plan), ..)`) that bind nothing; `$*IN`, `Proc` objects, Rat (`10 / 0`) are missing.
- **p6 modules** (`p6_use`, `p6_load_module` in `syn/pvip_to_pn.c`, `p6_modinit`/`p6_modget` in `lib/p6/p6native.c`;
  doc/p6.md "Modules", test/p6/modules.p6 + test/p6/lib/P2Test): the module file is parsed and translated when the
  `use` is, as a closure returning (name, value, ..) of its exports; the first `use` site carries the closure, every
  site assigns the imported names. The export list is collected from the parse tree (`p6_collect_exports`). Its
  parse tree lives until the end of `syntax_parse` (`p6_mod_pvip`: class default expressions point into it).
  `use lib EXPR` (not a literal) is run at translation time (`p2_eval` of the expression text: `$?FILE` there is
  the file being translated). `sub EXPORT` is an export entry tagged `,__EXPORT__,` (never imported itself); each
  use site calls `p6_modexport(__p6mod, (positional args))`, which defines the keys of the returned Map as lobby
  globals (`&f` -> `f`); with positional args the `is export` subs need `:DEFAULT` (Rakudo). Roast's
  `Test::Util.rakumod` is found now but does not parse yet. Open: `require`, exported variables/constants (also
  `$x` keys of EXPORT), EXPORT names are globals instead of lexicals, a later `use` site that runs before the first
  one at run time (it gets no exports), unexported classes are visible too.
- **NativeCall** (`p6_native_sub` and friends in `syn/pvip_to_pn.c`, runtime `lib/p6/p6native.c`, the call engine
  `core/ffi.c`; doc/p6.md "NativeCall", test/p6/nativecall.p6 with its C library test/p6/nctest.c, built by `make
  test.p6`). `use NativeCall` (`p6_nativecall`) makes the native type names values (`p6_ntype`); a sub with the
  trait `is native` becomes `p6_native(lib, ver, sym, ret type, ret class, (param types), (classes), rw mask)`.
  `is rw` call sites are rewritten by the translator (`p6_nsubs`, `p6_native_rwcall`): the native returns
  (result, rw values..). `CArray[T].new(a, b)` is `p6_carray_new(type, (a, b))` because a native *method* cannot
  count its optional arguments (the x86 JIT fills omitted ones of a method send with 0/garbage, not the sig
  default). repr classes get the hidden ivars `__cptr` (the C address) and `__cowner` (the object whose memory an
  embedded `HAS` struct shares) and `p6_repr(..)` (layout; `HAS` fields are the type names `HAS:Inner` /
  `HAS:int32:3`, chars 'H'/'A'). Callback params (`&f (int32 --> Str)`, type text `&(int32-->Str)`) get a
  trampoline per closure+signature (`p6n_callback`; the entry holds the closure weakly, a finalizer releases the
  trampoline; when all 32 are taken a full GC runs first). Memory made by p6 (struct memory, CArray/Buf buffers,
  strings stored into fields) is freed by GC finalizers (`potion_gc_finalizer`, core/gc.c; an overwritten string
  is freed only if `potion_gc_finalizer_cancel` finds it, i.e. p2 made it). The class lists the translator
  emits use `false` for "no class" (`p6_type_class`). Open: CUnion writes of several fields, `CArray.allocate`, a
  NULL return of a class type is nil (Raku: the type object), arrays of structs in place, `$obj.attr = v` (no rw
  accessors in p2 classes at all).
  `core/ffi.c` (also `ffi(lib, name, sig)` and `extern` in potion): one call shape `R f(int64 x16, double x8)`
  for x86-64 System V and AArch64 (separate register files; Apple arm64 packs stack arguments, so there only
  8 integer arguments), 16 positional prototypes for the 4 Win64 register slots; a float is a double register
  with the float's bits in the low half. Checked with a harness under wine (Win64) and qemu-aarch64; macOS
  arm64 only by CI. Missing: struct values, variadics (except integer-only ones on x86-64), other CPUs.
- **greg gotcha: `$$` is the global `G->ss`**: after a sub-rule call (`a:expr`) it holds that sub-rule's value, so an
  action that pushes into `$$` after a sub-rule modifies the sub-rule's node. Build the node in the last action from
  bound variables (`use_stmt`, `sub_traits`).
- **p6 enums** (`lib/p6/p6enum.c`, `p6_enum_decl` in `syn/pvip_to_pn.c`, test/p6/enum*.p6): `enum Day <Mon Tue>` makes a class whose
  parent is `Enumeration`; each value is one object (key, value, position), so `===` is the identity. A native that wants a
  number or string unwraps it with `p6_ev` / `p6_strval` (`p6c_dbl` does): do that in new natives. The literal keys and the type are
  locals of the declaring scope; a computed list (`enum E (@a)`), an anonymous enum and one with more than 40 keys make
  lobby globals. The parser learns constant and literal enum key names from a text scan (`p6_tn_scan`): they are terms, so
  `Mon + 1` is no call `Mon(+1)`; a name that is also a `sub` stays a listop. An enum in a class or grammar body is declared in front
  of it. Open: `$x but Day::Mon` / `does Day`, the values of `||` and `&&` with a 0 value, a key and a sub of the same name,
  computed keys followed by an operator (`s1b + 1`), Order (`<=>` gives -1, 0, 1), `.antipairs`, `.invert`.
- **p6 multi dispatch without a match** dies like raku (`p6_nomulti`: "Cannot resolve caller"), after a Junction argument threaded
  over the candidates, a multi method tried the next class, and a user `infix:<==>` fell back to the builtin operator
  (`p6_builtin_infix`); before it returned the lobby. Named arguments may stand anywhere, `*%o` works, undef is an argument of a
  sub (`p6_passed`; a method send cannot tell it from a missing one). Optional parameters and
  `*@list` work in candidates. Open: merging imported candidates with own ones, candidates of one name in several scopes (one file
  wide list).
- **p6 block scope** (`p6_rn` in `syn/pvip_to_pn.c`, test/p6/block-scope.p6): a VM local lives for the whole sub, so a `my $x` that hides another
  `$x` of the same sub gets an alias (`$x__s3`) until its block ends; `strip_sigil` resolves the names, `p6_rn_enter` starts a routine, whose
  parameters keep their names. Use `strip_sigil` for a variable of the program, never `node->pv` directly. The variables of a block
  with a CATCH are declared in front of its two closures. Open: EVAL of a string that names an aliased variable, `my &f`, constants.
- **p6 sub-signatures** (`p6_param_ss` in `syn/syntax-p6.y`: the 6th child of a PARAM; `p6_subsig_bind`): `($a, $b)`, `[$x, *@r]`, `Pair $p (:$key, :$value)`,
  `:key($k)` (a named slot `$key` whose value is bound to `$k`), nested, in subs, methods, pointy blocks, `for` and as conditions of multi
  candidates. Too few or many elements die. In greg rules do not name a variable `ss` (it is a macro of the generated parser).
- **p6 numbers of lists**: `p6_nv` (`lib/p6/p6enum.c`) is the numeric operand of any value: a list or hash counts its elements, a match its
  text, an enum its value. `p6c_dbl`, `==`, `<` and the operator methods use it.
- **p6 `subtest`** (`p6t_subtest`): a subtest fails when a test in it fails, its body dies (raku stops the program there, p2 goes on), the
  number of tests is not the planned one, or no test ran. Until this `subtest "name", { .. }` never ran its body and was ok. A file
  that passes with `# Subtest:` lines and no indented tests below them is a false pass. 
- **p6 subsets and type checks** (`PVIP_NODE_SUBSET`, `p6_subset*`, `p6_tfits` in `lib/p6/p6enum.c`, test/p6/subset.p6): `subset NAME of T where V`
  puts NAME into a run time table (names are global, the last declaration that ran wins) that `p6_isa` asks, so `~~`, `when`,
  signatures and multis know it. `my T $x` (`p6_tv`, the types by scope at translation time) and `sub f(T $x)` check their value
  only for types the run time is sure of: subsets, Int, Str, T:D (a Num that is integral may be an Int in p2, so Num is not
  checked). Open: `my $x where ..`, `my (.. where ..)`, typed arrays and hashes, enum and class typed variables, attributes, a `Bool` or
  object is let through for Int. Coercion types `Int()`, `Str(Cool)` coerce parameters (`p6_coerceto`).
- **p6 regexes** (`lib/p6/p6regex.c`, test/p6/regex-raku.p6): a regex literal (`/../`, `m:i{..}`, `rx[..]`, `regex {..}`;
  the grammar takes the body as raw text, `regexp_q`) is translated from Raku syntax to PCRE when it is evaluated
  (`p6_rx_translate`, the list of supported syntax is the file comment). Each PCRE group the translation makes
  is recorded as (parent group, key: positional index per nesting level, a name, or nil for a helper group);
  after a match `p6_rx_match` builds `$/` (`$*MATCH`) from `@^M`/`@-`/`@+` as nested tables ("$text", "$from",
  "$to", integer keys, names). `$0` is the text unless the capture has captures itself. `my regex/token/rule
  NAME {..}` (`p6_rx_decl`) is inlined into later regexes as `<NAME>`. `.subst`/`.match` are rewritten by the
  translator to `p6_substm`/`p6_matchm` with one argument list (`:g`/`:i` arrive as pairs); `s///` maps Raku's
  `$0` in the replacement to PCRE's `${1}`. GOTCHA: a helper group that opens before groups already recorded
  (the `%` separator's subroutine target) must be inserted at its position (`rx_insert_group`), PCRE numbers
  groups by their opening parenthesis. Interpolation: the translator (`p6_rx_scan` in `syn/pvip_to_pn.c`) replaces
  `$x`, `@a`, `<$x>`, `<@a>`, `<{..}>` and the code blocks `{..}`, `<?{..}>`, `<!{..}>` by `\001K N\001` placeholders
  and passes their values (parsed from the text with `p6_snippet`, a failed parse is undef) as a list:
  `p6_regexpv(src, vals)`; code blocks are PCRE2 callouts (`(?C"q3")`, `potion_regex_exec` in core/regex.c, which
  matches a malloc'ed copy of the subject because a callout allocates and the GC moves strings). The adverbs
  `:g :ov :x(N) :nth(N) :c(N) :p(N)` (`rx_adverb` in lib/p6/p6regex.c), `s:g:2nd///`, `s{..} = EXPR`, `ss///`,
  `S///`, `tr///`, `TR///`, `.trans`, `.comb(/re/)`, `.split(/re/)` (only with a regex literal argument) work, a
  replacement closure gets the match. A Match is a table: a few Cool methods (`uc`, `Int`, ..) forward to its
  text (`p6_match_fwd`). Open: `&` conjunctions, LTM (`|` is the first match), `:ex` (= `:ov`), `$0` as a list
  for quantified captures, `\c[NAME]` knows only a few names, grammar rules still use the greg path (`p6_grammar`).
- **p6 control (done subset):** `[op] LIST` reduce, `try`/`$!`, `X`/`Z`, `given`/`when`/`default` (desugared to `for`/`if`+`next`),
  `repeat {} while/until`, `$*PROGRAM-NAME` (the running script's full path or -e/-E: `PVIP_NODE_TW_PROGRAM_NAME`, a lobby global stored by front/p2.c at parse time, read by `p6_program_name`; `my $*PROGRAM-NAME` in a block shadows it — test/p6/progname.p6).
  `test/p6/given-when.p6` and `when-for.p6` are separate files because one combined file failed only
  in the Windows CI run (not reproducible, cause unknown).
- **Class gaps** (`class`/`has`/`method`/`Foo.new(k => v)`/`$.x`, multiple
  inheritance `class C is A is B` and roles `role R {..}` / `class C does R` work,
  see `PVIP_NODE_CLASS`/`PVIP_NODE_ROLE` in `syn/pvip_to_pn.c`). The translator
  keeps a registry (`p6_class_t`: attributes, `is` parents, `does` roles), computes
  the C3 order with `potion_c3_linearize` (`core/objmodel.c`, shared with p5's
  `use mro 'c3'` in `lib/p5/p5oo.c`) and flattens the constant `has` attributes
  of the ancestors (base first) and roles into the ctor signature. The Potion
  class chain is single (first `is` class), so `p6_compose` (`lib/p6/libp6.c`)
  copies the methods of the other C3 classes and of the roles into the class
  at runtime: own method > role method > first class in C3 order. Limits: the
  parents and roles must be translated earlier in the same process (a parent's
  non-constant `has` default is then not inherited: it is undef), no parametric roles
  (`role R[::T]`), no role conflict errors (the first role wins), no `does`
  type checks (`$x ~~ R`). `callsame`/`nextsame`/`callwith(..)`/`nextwith`/`self.SUPER::m(..)` and
  `obj.Class::m(..)` work inside class methods (`p6_callnext`/`p6_calldirect` in `lib/p6/libp6.c`: the
  translator knows the class and method name, `p6_mro` registers each class's C3 order at runtime;
  the next method is the next class's *own* table entry, so methods copied by `p6_compose` can run
  twice; bare `SUPER::m(..)`, `callsame` inside nested closures of a method and `samewith` are not
  done). `has $.x` also
  defines the accessor `x`, `self` and `$!x` work, `submethod BUILD(:$y)` runs at
  the end of the ctor (own BUILD only: no BUILD chain along the MRO, and the
  attributes are still auto-initialized from the ctor args first). A non-constant
  `has` default is computed unless `new` passes the attribute (ctor param defaults to
  the `PN_P5NOARG` sentinel, `p6_noarg_init`). Still open: `BUILDALL`/`TWEAK`,
  `$!x` writes from outside methods,
  `Foo.new(k => v)` named args only map positionally when the class was
  translated earlier in the same process, otherwise the VM `NAMED` op is used,
  which leaves attributes before the first named one unset (the VM default fill
  in `core/vm.c` CALL starts at `numargs`, not at the first unsupplied slot).
  Method sends now compile to real messages, which exposes crashes in natives
  that expect p5-style padded args (e.g. `$s.rindex(..)` -> `p5_rindex`,
  S32-str/rindex.t).
- **The large "parse error" bucket has no single common cause** — it's a
  long tail of individual advanced constructs. Confirmed NOT "parenless
  Test.pm calls" (those work fine standalone). Known constructs seen
  during sampling that don't parse:
  - `grammar NAME { token|rule|regex RULE { ... } }` now parses and compiles (see
    `p6_grammar` in `lib/p6/libp6.c`, `PVIP_NODE_GRAMMAR` in `syn/pvip_to_pn.c`): each
    declaration is translated to a greg `.y`, written to `.p2-syntax/NAME-<hash>.{y,c,so}` by
    `potion_syntax_compile` (`core/syntaxobj.c`, uses `bin/greg` + `POTION_CC`, cached by source
    hash) and bound to `NAME` as a `Syntax` object; `NAME.parse(str)` is a full-string match
    returning false or the match object (a table: `$m<rule>` is the submatch, a list when the rule
    matched several times, `~$m` the matched text, `"$text"` / `"$name"` its keys; every terminal is a
    leaf via `gm_leaf`, every rule `gm_begin`/`gm_end` in the generated header of `p6_grammar`;
    `<.rule>` still captures; `%h<a>`, `%h{'a'}`, `%h<a> = v` and `{k => v}` work in p6 mode: a `my %h = (..)` is a list of pairs, `{..}` a table).
    Subset only: quoted literals, `<rule>`, `<[a..z]>` classes, `[ ]`
    groups, `| *  + ? .`, `\d \w \s \h`; `rule` inserts `ws` where the source has whitespace.
    Done on top of that: `<.rule>` (text counts, no submatch), `<?before X>` / `<!before X>`,
    `Grammar.subparse(str)` (prefix match, rule `substart`), `parse($s, :actions(Obj))` (after the
    parse `core/syntaxobj.c` calls `Obj.RULE($/)` for every rule node, children first; `make X` stores
    `"$made"`, `.made` reads it), `$/` and `$<name>` (the global `$*MATCH`: the match being handled / the
    last parse), `+$m` numifies by the matched text. A `:` ratchet marker is ignored and `<?[..]>` / `<![..]>` are
    class lookaheads, and the `~` goal operator (`p6_goal` rewrites `A ~ B C` to `A C B`, so a missing goal is a plain
    mismatch, not a goal-failure exception). Missing: other lookaheads, rule bodies containing `}`, `*.made` whatever-star code,
    `proto token op {*}` with `token op:sym<+> {..}` alternatives (rule `op_sym_N`, node named `op`) and
    `slurp`/`spurt`/`unlink`, `.IO`, `.chars`/`.lines`/`.words` on strings exist in p6 mode (`lib/p6/libp6.c`,
    `test/p6/io.p6`). `grammar B is A` works for a parent translated earlier in the same process (its rules that
    B does not define are prepended, `p6_grammars` in `syn/pvip_to_pn.c`). p5 code reaches the objects with `Syntax->p5`,
    `Syntax->get(NAME)` (`Class->method` on a string that names a potion global class, `p5_meth`; the
    `potion` syntax is not part of bin/p2) and can match their `parse` ast (`test/p5/syntax-obj.p2`).
  - p6 `multi sub` / `multi method` / `proto` / `only` and `where` clauses work (`p6_multi_proto` in `syn/pvip_to_pn.c`): the
    candidates of a name are merged into one sub with optional parameters (`$__m0..`, default the p5 missing
    sentinel, so `P->p5args`) whose body is an if/elsif chain in specificity order (type 2, where 1 per
    parameter, ties by declaration). Compile time work: a `where * > 5` WhateverCode is inlined with the star
    replaced by the argument, not a closure (`p6_where_cond`), and a call of a multi sub whose arguments are all
    literals is bound at once to the candidate sub `NAME:cN` when arity, types and foldable where clauses
    (`* OP int`) decide it (`p6_multi_static`). A where clause of a plain sub or method is a check at the top of
    its body. `{ $_ * 2 }` blocks take the topic, `* + 1`, `*.chars > 2` chains are one WhateverCode closure.
    `where` also takes ranges, regexes (smartmatch) and `X ~~ Type`. Named parameters `:$x` (also in multi
    subs/methods, `p6_nget`/`p6_nstrip`) are optional slots after the positionals: a named argument arrives as a
    pair `(key, value)` in whatever slot it lands in, the prologue collects the pairs of all slots into the hidden
    `$__nt` and binds them by name. `:$x!` is required (a multi candidate needs it given, a plain sub dies); `*%rest` collects the pairs no named parameter took (`p6_named` mode 2, plain subs; multi: `p6_multi_proto`); a pair passed positionally is
    taken for a named argument, named-ness is no part of the multi candidate ordering.
    A `proto sub` body wraps the dispatch (`{*}` is the chain, `p6_star`; calls are then not bound statically);
    only `proto sub`, not `proto method`, and the proto's own signature is ignored.
  - p6 macros work: `macro NAME($a, ..) { quasi { ... {{{ $a }}} ... } }` is run when a call `NAME(args)` is
    translated (`PVIP_NODE_MACRO/QUASI/UNQUOTE` in `syn/pvip_to_pn.c`, same design as the p5 macros: the
    arguments are asts, every expansion splices into a copy of the quasi block). `quasi` and `macro` are
    reserved words in `syn/syntax-p6.y`. Open: macros as method calls or without parentheses,
    hygiene, `:COMPILING`. Test: `test/p6/macro.p6` (checked against raku).
  - `sub infix:<op>` / `prefix:<op>` / `postfix:<op>` definitions work (word or symbol operators; the parser learns them from a
    text scan, `p6_uops_scan`, and matches them character by character, `p6_uop_mark/step/done`, so that the rules consume
    input and the buffer is refilled: a predicate that advances `G->pos` by itself made `power` "possibly left recursive"
    in the p5 grammar and could not see past the buffered input in the p6 one). A user infix has the precedence of `+`.
    `infix:<;>` is excluded from the scan (Rakudo issue #2408: the statement separator wins; learning `;`
    made the sub's own body `$marker = 1; 0, 0` parse `;` as the operator and recurse until a stack
    overflow, S06-operator-overloading/semicolon.t). semicolon.t: 2/3 ok; the remaining `not ok 1`
    is `+@a` (numeric coercion of a list — Raku's `+(1,2,3)` gives the first element; p2 has no
    `plus` for tuples). `@a = EXPR` wraps a non-list RHS in a one-element list (the LIST_ASSIGNMENT
    fallback in syn/pvip_to_pn.c sends the RHS through `p5aslist` when the LHS has an `@` sigil:
    `my @a = 1` / `@a = (1)` / `@a = "x"` → 1 element, checked against raku; test/p6/list.p6).
  - p6 `grep` / `map` list methods with a block **or a non-Code matcher**, and the function forms
    `grep(MATCHER, LIST...)` / `map(MATCHER, LIST...)` (`p6_list_grep`/`p6_list_map` + the lobby natives
    `p6_grep_fn`/`p6_map_fn` in `lib/p6/libp6.c`): the matcher is resolved once per call by
    `p6_match_setup` — a closure is called with each element (it is the topic `$_`), a type (a bare `Int`
    is the class's vtable object; or its name string) is an `p6_isa` test per element, any other value a
    conservative `p6_smartmatch`; calling a non-Code matcher used to crash (`potion_call` on a vtable,
    S32-list/grep-{v,p,kv}.t segfaulted). The function forms are varargs like Raku: `p6_wrap_matcher_args`
    (syn/pvip_to_pn.c) wraps the trailing items in a tuple for the (matcher, list) natives, decodes a
    trailing `:k`/`:kv`/`:p` (a pair whose value is the bare true/false node only the colon rules
    produce; `:v`/other → 0) into `*flag_out`, and passes a single remaining item as the list as is (a
    bare array stays a nested element when mixed with other items, as in Raku); a bare scalar list
    (`grep(Int, 2)`) is a one-element list. The `:k`/`:kv`/`:p`/`:v` flags work in both forms
    (`p6_grep_flag` decodes the int or the `(key, true)` pair; `:k`→indices, `:kv`→flat index,value,
    `:p`→(index=>value) pairs, `:v`/none→values): the flag function form is emitted as the list method
    send `@l.grep(M, :k)` (the proven `EXPR(TUP2(recv, MSG))` shape) with the flag a `p6_pair` CALL node,
    not a hand-rolled (matcher, list, flag) lobby tuple (that clobbered an adjacent GC tuple: deterministic
    compile-time segfault) nor a bare runtime tuple in the AST arg list (that mis-binds the named flag).
    Open: `:p` pair *stringification* (p2 prints `(0, 1)`, raku `0 1`), mutating `$_` in the block
    (it is a copy, `@array.grep({ $_ ~= "c"; 1 })` does not write back), junction matchers
    (`@a.grep(any(@b))`), the method form on a non-tuple (`42.grep({ 1 })`), the adverbial-block syntax
    `grep():{...}` (parse error; blocks S32-list/grep-k.t, `#?rakudo skip` there too), and `throws-like`
    Bool matchers. Roast (plan 17 each): S32-list/grep-v.t 9 ok, grep-kv.t 9 ok, grep-p.t 8 ok
    (the rest hit the gaps above, e.g. `:p` pair stringification and the non-Code matchers).
  - compile-time "magic" variables: `$?LINE` (line number) and `$?FILE` (file
    name) now work (both in the `twvars` rule of syn/syntax-p6.y; `$?FILE` reads
    the source filename threaded into the parser via `pvip_set_filename` /
    `pvip_get_filename` in syn/pvip_node.c, set in `syntax_parse`). Test:
    `test/p6/magicvars.p6`. Still stubbed: `$?MODULE`/`$?PACKAGE`/`&?ROUTINE`
    (need a module/routine object). The `$*` (dynamic) forms are not pre-defined
    in raku ("not found"), so they stay parse errors here, matching raku.
    Gotcha: the `$*`/`&?` TW-node natives (`$*PID`, `$*PROGRAM-NAME`, ...) return
    the right value at top level but empty inside a sub — a pre-existing bug in
    the native-call path under a closure, not specific to any one node (repro
    `sub f { say $*PID }; f`).
  - ternary `?? !!` as a *value* now works (`PVIP_NODE_CONDITIONAL` in
    syn/pvip_to_pn.c, emits `EXPR(TUP(if(c){a}, else{b}))`): the condition is
    wrapped in an `EXPR` (`PN cond = EXPR(CHILD(0))`) so it is not a bare
    constant `VALUE` — a bare constant trips the compiler's constant-if folding
    (core/compile.c), which compiles only the chosen branch and drops the
    condition register, while the paired `else` is a separate node that re-tests
    a stale condition register (`ifconst` is not shared across the if/else pair),
    returning the wrong branch value (and JIT garbage for a falsy constant).
    Wrapping forces the dynamic path (condition loaded to reg+1, else re-tests
    it), the same shape as the p5 `? :` condition. Test: `test/p6/ternary.p6`.
  - `(EXPR if COND)` / `(EXPR unless COND)` as a *value* now work (the
    parenthesized statement-modifier form): `PVIP_NODE_IF_EXPR` /
    `PVIP_NODE_UNLESS_EXPR` (syn/syntax-p6.y `term` rule, before the plain
    `( e )`), translated to the ternary's if/else value shape with a Nil
    else-branch (syn/pvip_to_pn.c). The chosen branch is the value, else Empty (a slip
    without items, `p6_empty`), which a list literal splices to nothing
    (`potion_tuple_push_skipnil`, core/table.c, OP_SETTUPLE in every backend); undefined
    values stay in a list. The last `if`/`unless` of a routine, closure or `{..}` in a string
    without an else gives Empty too (`p6_tailif`). In p6 mode the undefined value stringifies as "" and `say`
    prints "(Any)" (`p6_nil_string`/`p6_nil_say`; p2 has one value for Nil and Any, so `say Nil` gives "(Any)", raku "Nil").
    Test: `test/p6/if-expr.p6`.
  - heredocs now work: `q:to|DELIM|` / `q:to<DELIM>` (no interpolation) and
    `qq:to|DELIM|` / `qq:to<DELIM>` (interpolation); the body runs from the line
    after the introducer to the line that is exactly DELIM (trailing newline kept).
    Implemented as a pre-parse rewrite of each introducer to a quoted string literal
    (`p6_expand_heredocs` in syn/pvip_to_pn.c, called from `syntax_parse` before the
    PVIP parse — same approach as the p5 `<<EOT` heredoc). A `;` is needed after the
    DELIM line to end the statement (raku requires it). Test: `test/p6/heredoc.p6`.
  - POD edge cases
  - `goto` (raku's `goto` takes a Label; `goto &sub` is not spec-conformant)
  - done (test/p6/grammar-misc.p6): `..^` / `^..` / `^..^` (a RANGE node with a third child, `p6_range_x`),
    `$0`/`$1` (`p6_capture`: the `@^M` groups of core/regex.c), anonymous `$`/`@`/`%` parameters,
    `{ .. } if/unless COND;`, `orelse` (as `//`), `!<` `!>` `!<=` `!>=` `!==` `!eq` `!ne` (their
    complements), `proto`/`multi` without `sub` (`funcdef_nosub`, only after those words), literal multi
    parameters (`multi fib(1)`: a where-condition with the literal's type, so it sorts before `Int $n`).
    Seen and still open: `::('Name')`, `role R[::T]`, `»+«` / `-«` hypers, `==>` feeds,
    `has ($.a, $.b)`, `BEGIN { }` as a value, `(x with $y)`, `$=pod`, `--> 2` return
    constants, `Any` type objects as undefined (`Any // 2` works, `Any orelse 2` parses too now).
  Pick one at a time via the sampling+bisect loop above; don't try to
  find "the" fix, there isn't one. Localizing: binary-search the longest prefix of top-level
  segments that `p2 -6 -c` accepts, then descend into the failing `{ }` block by statement chunks;
  the 744 parse failures cut this way are a long tail (no construct in more than ~10 files).
- **`** Invalid tuple cmp type` fatal is fixed** — it was in
  `potion_tuple_cmp` (the list's `cmp` method, core/table.c), whose
  `default:` case fataled when a list was compared with the `.cmp` method
  to a non-bool/nil/list value: repro `my $a=(1,2,3); $a.cmp(42)` (also
  `$a.cmp("x")`). The `default:` case now compares the stringified forms,
  as raku does for the `cmp` operator ((1,2,3) is "1 2 3", so
  `$a.cmp("!")` is 1 and `$a.cmp("9")` is -1) and as `potion_any_cmp` does
  for non-list receivers: two `potion_send(.., PN_string)` then `cmp` into
  temp vars (a `potion_send` macro name inside its own args is not
  re-expanded by the preprocessor, so they must be separate calls). The
  infix `cmp` on a list uses a different path (not this method), so only a
  direct `.cmp` call hit the fatal — no roast6 file did (they fail earlier
  on `use Test`). Guard test: `test/p6/cmp.p6` (list cmp number/string/
  same-list, cross-checked with raku).
- **"unhandled node type N" pops up after each round of fixes** (different
  N each time) — the default case in `pvip_to_pn()`'s switch still returns
  raw `PN_NIL`, which is itself latently crash-prone (NULL used as a tree
  node). Consider hardening the `default:` case itself to return a safe
  no-op `EXPR(SRC(VALUE, PN_NIL))` instead of bare `PN_NIL`, as a blanket
  defense — would turn future "forgot to implement node type X" bugs into
  silent no-ops instead of crashes. Tradeoff: might mask bugs that are
  better left loud. Flagged for a decision, not just "do it".
- **Timeouts under a 2-3 second limit**: most were not loops. The 500-8000 statement generated files
  (S15-normalization/nf*, S15-nfg/mass-*, emoji-test) took seconds because the JIT assembly buffer
  grew linearly (fixed: `PN_FLEX_NEEDS` doubles) and one crashed in a 10 argument call (fixed:
  `potion_jit_proto` reserves the widest call). Those files still take 1-3 s to parse+compile and fail
  at run time (`Uni`, `.NFC`, `.chars` are not implemented). Use `timeout 20` when sweeping and rerun
  the TIMEOUT list serially before assuming a hang; none of the 48 files hangs any more.
- **`CATCH { default {..} }`** (`p6_catch_wrap` in `syn/pvip_to_pn.c`, `p6_catch` in `lib/p6/libp6.c`): the other statements of
  the block run as a closure under an eval frame, the handler (a once-loop, so `when`/`default` `next` works) gets `$!`/`$_`.
  A handler that no `when`/`default` leaves rethrows (its unhandled flag, `p6_catch`); `$!` is the message without the
  newline p6's die appends, `.message` of a string is itself. A `return` in a wrapped body returns a box (`p6_retbox`, translator depth `p6_catchd`) that the code after the
  `p6_catch` call returns from the routine. Open: `return` in the handler itself. An uncaught exception exits 1 like raku (`p5_die`, the p6 mode test).
- **`PVIP_NODE_PERL`** node type is entirely unhandled (falls to
  `default:`, returns bare `PN_NIL`). `perl:5<...>`-style embedding, rare.
- GOTCHA (C linking only): libp6.so has no link-time dependency on libp5.so, and libp5 is dlopen'ed without
  RTLD_GLOBAL (`p5_load` in `front/p2.c`), so a *direct C reference* from libp6 to a libp5 symbol
  (`p5_call_method(...)`) made the dlopen of libp6 fail (`potion_dlopen_find` prints the dlerror now). This is
  no limit on what p6 can use: libp5 is loaded at startup and registers its natives as lobby/vtable methods,
  so p6 code and libp6 reach every p5 function at run time by message (`potion_send(x, PN_STR("p5readline"))`),
  and p6 code can load and run the p5 syntax dynamically.
- `make test.roast6` runs `OK_ROAST6` (in test/roast6.sh) with `prove` via `test/roast6.sh`; `python3 test/newok6.py [--write]` lists/adds the
  roast6 files that really pass (plan met, no failure). The Test functions (plan ok is isnt is-deeply like cmp-ok skip todo lives-ok
  dies-ok ...) are natives in `lib/p6/p6test.c` (`use Test` itself is a no-op). 70 of 1463 files pass (`OK_ROAST6`; S06-signature/scalar-type.t passed only as `undef is undef` before `.WHAT`: p2 has no Array/Hash type objects).
  `S24-testing/line-numbers.t` passed only because the old regex translation matched undef: p6 has no `run`
  (a Proc with `:out`/`:err` capture) and no `$*EXECUTABLE`, so its child's stderr is always undef. Open.
  Gotcha: `OK_ROAST6` must only list files that pass on **every** CI platform
  (Linux/macOS/NetBSD/OpenBSD), not just the local one. `S32-list/are.t`
  (`.are`/`is-deeply`) and `integration/advent2012-day24.t` pass on Linux but
  die early (bad plan) on macOS/NetBSD, so they are kept out of the list
  (a `--write` of `newok6.py` on Linux will re-add them and break CI).

## p5/roast5

### Orientation

- No `-6`/mode-switch involved: `test/roast5/` is plain Perl 5
  (`#!./perl` shebang), runs through the native `syn/syntax-p5.y` grammar
  and `core/compile.c`, no `pvip`/p6 machinery at all.
- Same build/regression commands as the p6/roast6 section above
  (`make -j8 bin/p2`, which regenerates `syntax-p5.c` from `syntax-p5.y`;
  gate on `make test.p6 && make test.p2 && make test.p5`).
- `test/runtests.sh` had a long-standing bug (since `d4522c3`, an
  earlier p6-session commit, predates all p5/roast5 work): the
  `look=` variable — meant to hold each `.pn`/`.pl` file's `#=>
  EXPECTED` comment, extracted via `sed` — was accidentally deleted
  rather than kept alongside a new `case $f in */p6/*) continue ;;`
  line added in the same hunk, leaving `look` permanently unset/empty
  for the rest of the script's life. Every `test.pn`/`test.p2`
  comparison silently became `"" != "$actual"`, so EVERY test
  "failed" with the exact same uninformative `expected <>, but got
  <...>` message — fixed by restoring the missing `look=` line.
  Consequence for this document: the previously-recorded `test.p2`
  "4 pre-existing failures" baseline was itself a symptom of this bug
  (comparing "nothing" against output, not a real pass/fail signal) —
  diffing the FULL failure text against a `git stash` baseline (as
  this document instructed) still correctly caught zero regressions
  throughout the p5/roast5 session despite the broken baseline, since
  that method only needs the comparison to be *consistent*, not
  *correct*. With `look=` restored, test.p2's real count is ~37
  failures, ALL in the native (non-p5, non-p6) `syn/syntax.y`-backed
  `test/*.pl`/`test/*.pn` suite — confirmed pre-existing and unrelated
  to any p5/roast5 commit (that grammar file was never touched this
  session). Not triaged further here; a `syntax.y`-focused
  investigation is its own separate body of work, out of scope for
  p5/roast5.
- TAP-aware scanner (better than roast6's exit-code-only sweep — counts
  actual `ok`/`not ok` lines against the `1..N` plan, so it can tell "ran
  clean but got wrong answers" apart from "crashed/didn't parse"):

```python
import subprocess, glob, re
def tap_score(stdout):
    planned = None; passed = failed = 0
    for line in stdout.splitlines():
        m = re.match(r'1\.\.(\d+)', line.strip())
        if m: planned = int(m.group(1)); continue
        m = re.match(r'(not )?ok\b', line.strip())
        if m:
            if m.group(1): failed += 1
            else: passed += 1
    return planned, passed, failed

results = []
for f in sorted(glob.glob('test/roast5/**/*.t', recursive=True)):
    try:
        r = subprocess.run(['./bin/p2', f], capture_output=True, timeout=3, text=True)
        rc = r.returncode
    except subprocess.TimeoutExpired:
        rc = 'TIMEOUT'; r = None
    planned, passed, failed = tap_score(r.stdout) if r else (None, 0, 0)
    results.append((f, rc, planned, passed, failed, r.stderr[:200] if r else ''))
```

Bucket `results` by normalized `stderr` (strip quoted literals/line numbers
via regex) to find the highest-frequency distinct failure, same idea as the
roast6 bisector above — just run it directly instead of the brace-depth
bisector (roast5 files are much shorter and p5 error messages, while still
imprecise about *location*, at least correctly distinguish "didn't parse"
(`Syntax error near token 'X' before text "Y"` / `Internal parser error:
Couldn't parse all statements before text "Y"`) from real runtime bugs).

- `python3 test/bisect5.py FILE...` finds the statement that breaks a roast5 parse: it bisects top-level chunks with
  `p2 -c`, then descends into the failing block and reports the inner statements that still fail alone. p2's own
  "near token X before text {" message names the start of the enclosing block, not the failing construct. It can
  false-positive on statements that need earlier context (`use constant`, predeclared subs); confirm with a 3-line repro.

### TODO

- **`p2 -d` loop variables are done by the p5 parser** (`$P2::repl` set by the loop, `p5_vn` and `p5_repl` in `syn/syntax-p5.y`;
  `front/p2.c` only reads lines: `repl_open` decides when an input continues; `doc/debugger.md`; `test/repl.sh` = `make
  test.repl`, part of `make test` and so of CI, it skips itself where `script` is not util-linux, i.e. on the BSDs and macOS).
  A parse of `<eval>` (and the nested `<@{[]}>`/`<s///>` ones) with the flag set maps every `$x`/`@a`/`%h` that the input does
  not declare with `my` to the lobby global `$REPL::x`; `core/compile.c` stores such names with `OP_GLOBAL` (an element store
  `$REPL::a[i] = v` reads the global through `OP_SELF`/`OP_LOADK`/`OP_BIND`/`OP_CALL` and then goes the callset way, `sess_elem`),
  arrays and hashes are created at the first mention (`p5_see`, no program-start vivification), `$x++` is assign and adjust
  (`p5_sess_var`), the input is one `local` scope (`repl-mark`, `p5_local_depth > 1` means a block), `for my` is `MYFOR`
  (always lexical), `p5defsub` also defines a `main::` sub as a lobby global (so later inputs call it), the sub names persist in
  `p5_subnames`. Heredocs: `p2_parse` expands them itself, `repl_open` returns 2 until the terminator. Open: nested
  auto-vivification, a sub named like an interpreter method, the `potion` loop (one program per line).

- **tie (lib/p5/p5tie.c):** `tie VAR, CLASS, LIST` (also `tie(my $x, ..)`, `tie my @a`, `tie my %h`), `tied VAR`,
  `untie VAR`. The variable holds a Tie object (TieScalar/TieArray/TieHash, one ivar: the object TIE*
  returned) that forwards to FETCH/STORE/FETCHSIZE/PUSH/POP/SHIFT/SPLICE/DELETE/EXISTS/CLEAR/FIRSTKEY/NEXTKEY/..
  The parser remembers the tied names (`p5_tied_name`): a scalar read becomes `p5tfetch($x)`, `$x = v`
  `p5tstore`, `$a[i]`/`$h{k}` an `at` message (`p5_tel`) and the store a `put` (`p5_fix_assign`), `@a = LIST`
  `p5tassign` (`p5_tie_aggr`), foreach over `@a` iterates `p5tlist(@a)` (all FETCHes happen before the loop
  body, perl interleaves them). A `tie my VAR` name ends with its block and a later `my VAR` declares an untied
  variable (`p5_tied_depth`, `p5_tie_blockend`, `p5_my_fresh`). Limits: names are tied lexically-after-the-tie in source order only (a sub
  defined before the `tie` still reads the plain variable), `%h` / `@a` read as a whole list
  (`my @l = %h`, `print %h`) are not forwarded, no tied handles (TIEHANDLE), no `local` on tied elements.
  `tie %$r, ..` / `tie @{$r}, ..` bind `$r` itself to the tie object (`p5_tie_kind`, set by the `tvar` rule; the name is not
  tracked), so `$r->{k}`, `$r->{k} = v` (`p5put`), `keys %$r` and `@$r` (`p5aref`) reach it. A bareword class (`tie %h, Foo`)
  is the class name. `Tie::Hash`, `Tie::Array`, `Tie::Scalar` and their Std classes are p2's own modules (`p5_builtin_mods`).
  Test: `test/p5/tie.t`, `test/p5/tie-modules.t` (+ .expected, cross-checked with perl).
- **Element/iterator assignment values (op/defins.t + op/glob.t used to hang on this chain):**
  `p5aput`/`p5tput` (`lib/p5/p5table.c`) store like the core `put` but return the STORED value —
  perl's `$h{k} = v` / `$a[i] = v` as an expression is `v`; a container-returning value made
  `while ($h{$i} = <FH>)` loop forever (the readline condition is always true on a defined
  container). Reference chains (`$r->{k} = v`) send `p5put` as a message (`p5_elem_store` /
  `p5_elem_op`); the plain-variable form (`$w{k} = v`) is OP_CALLSET, so `p5_table_init`
  overrides the set callset of the tuple/table vtables (`potion_type_callset_is`; libp5 loads in
  every mode — no .pn test uses the callset's return, p6 sends "put" as a plain message).
  **GOTCHA:** in `p5_elem_op` the last step must keep its own message for `p5delete` /
  `p5exists` — only the "put" op becomes `p5put`. Hard-coding "p5put" for every write op turned
  `delete $r->{k}` / `exists $r->{k}` into a store of undef (the key survived, auto-vivified;
  `exists` lied — caught by test/p5/tie.t). While-assignment condition:
  `p5_while_single_target` / `p5_while_assign_cond` — a single scalar target (not a whole
  `@a`/`%h`) keeps the rhs in scalar context and the value of the assignment is the loop
  condition (the list form gives the element count, always ≥ 1, and loops forever on an iterator
  rhs); a literal `()` rhs gets an explicit `VALUE(NIL)` condition (a raw `()` is a truthy list
  element in the while mechanism; perl: the target is undef, false). `p5_each` exhausts to
  `NIL`, not `()` — an empty tuple is a surviving truthy element, so `while (($x) = each %h)`
  never terminated; list assignments see `NIL` = empty list, unchanged. Scalar `glob('pat')` is
  an iterator (`p5_glob`, `lib/p5/p5file.c`: state per pattern string in the rooted
  `p5_glob_tab`, undef at exhaustion then restart — perl keeps the state per source location,
  a documented divergence); list contexts call `p5globall` (`p5_listctx` renames the message). `"$#{EXPR}"` and `qq{$#a}` interpolate the last index in every string form: the plain-text rules (`c2`, `qq-*-c`) stop at `$#` followed by a name, `$` or `{`.
- **cperl classes** (perlclass; `p5_cclass_begin`/`p5_cclass_end`/`p5_cmethod_item`/`p5_cfield_rewrite` in syn/syntax-p5.y): without
  `use feature 'class'` in the source (`p5_class538`, sticky for eval STRING) `class NAME [is P].. [does R].. { has [TYPE] $x [= D];
  method m [(SIG)] {..}; multi method ..; sub f {..} }` and `role NAME {..}` are cperl's. An object is a blessed array (parent fields,
  role fields, own fields); a method is the sub NAME::m with `my $self = shift` (or $self in front of the signature); the class's OWN
  field names in its method bodies become the hidden accessor `$self->__cf_x` (cperl: composed role fields are no lexicals there).
  `new` (positional, defaults from the default TEXT of the class block, `p5ctypecheck` for typed fields), the accessors (`$o->x = v` is
  `$o->x(v)`: `p5_meth_lvalue`), `fields`, `our @ISA = (.., 'Mu'); use mro 'c3'`, role method aliases and the
  `__invalid_m` stubs (Class::m(..) as a sub dies) are Perl text parsed in place (P2_CCLASS_DEBUG=1 prints it); `p5csub` marks the
  plain subs (a method call of one dies). Tests: test/cperl/*.t, cross-checked against cperl (run_p5_test.sh: CPERL, default the
  build in ~/Perl/cperl, else cperl5.32.0). Method combinations: `method m :before/:after/:around` are the subs `m:before` ..
  (`p5comb` marks the name; `p5_comb_run` in lib/p5/p5oo.c computes the effective method over the C3 order: arounds, befores,
  the first primary, afters reversed; a frame on `p5_combstk` lets next::method/next::can of an around continue, the parser
  sets `p5_cursub` to `m:around` (`p5_cursub_comb`)). The primary and arounds get the caller's context, befores/afters
  void (`p5_want_put`). `Class->can(m)` is a code ref running the effective method (`p5_comb_code`). A signature sub whose body
  mentions `@_` (goto &f) gets `@_ = (params)` (`p5_sig_proto`). Other method attributes (:lvalue, handler attributes) go through p5attrcode after the class; a
  :before/:after/:around a MODIFY_CODE_ATTRIBUTES handler does not take is the cperl error (not before the handler ran).
  Multi dispatch (`p5_multi_def`/`p5_multi_reg` in syn/syntax-p5.y, `p5_multi`/`p5_multi_stub` in lib/p5/p5oo.c): the candidate is
  the sub `name(Int, Str)`, p5multi registers it with the parameter type names (`p5_sigtype_note` records them, p5_sig_class keeps
  only a class) and makes `name` a native dispatcher: left to right the smallest type distance (Int 0, UInt 1 for an Int, Num 2,
  Str for strings and "" overloaded objects, class distance in the argument's MRO, Mu/untyped last), ties: the closer class,
  fewer optionals. Method candidates merge along the C3 order of the dispatcher's class, role candidates by p5multicompose.
  The dispatcher names are noted like XSUBs (spread calls go through p5subref) and pad call sites (`p5_note_args`); a
  duplicate candidate is defined as `m(T)#dup` so the first survives; `undef &m` reaches the dispatcher (p5_undef_stub). Open: multi.t's Deparse/threads.
  Native lexicals `my int|uint|num|str $x` (`p5_native_decl`/`p5_native_walk` in syn/syntax-p5.y, `p5nint`.. in
  lib/p5/p5number.c): names scoped by block (`p5_local_blockend` drops them); every assignment to one is converted, `+ - *` of
  int lexicals and integer constants wrap (`p5iwrap`), `%` is C's (`p5imod`). p2's native int is 62 bits (-2**61..2**61-1,
  always a tagged int, never a bigint), so cperl's 64-bit wrap tests (native.t 20-22) differ by design. Native arrays
  `my int|uint|num @a` are plain tuples whose stores the parser converts (`@a = LIST` and push/unshift/splice items through
  `p5nalist`, `$a[i] = v` through `p5nafill`, which zero fills the gap); shaped `my [Type] @a[N]` (`p5nshape`) and `my @a[] = LIST`.
  An untyped declaration of the name shadows the native one. Slice stores (`@a[..] = LIST` through `p5nalist`), `$#a = N` zero fill (`p5nafill`), `my @a[] = LIST`.
  Shaped arrays check constant bounds (`Array index out of bounds @a[k]`) and size-changing modifications at compile time
  (`p5_shape_check`, cperl's messages), and route other splices to `p5splice_shape`. Open: `$a[i]++`, str undef warnings,
  typed signature boxing, B introspection (`native_type`, op names).
  Native classes (`p5_cclass_native` in syn/syntax-p5.y: `class :native` = repr(CStruct), `is repr(CStruct|CUnion|CPointer)`,
  cperl's compile time errors): `p5ffilayout` registers the C layout (x86-64 sizes, alignment = size), read by `ffi::sizeof`
  and `ffi::offsetof` (lib/p5/p5oo.c). `extern sub NAME (Type $a, ..) :RET [:symbol("s")];` (`p5_extern_def`) is a sub calling
  `p5extern`: core/ffi.c's potion_ffi_call; a struct object is passed as a malloc'ed C copy of its fields, copied back after
  the call; a repr(CPointer) object is a blessed [address]; a class return type makes a new object, NULL is undef. Mu::new type
  errors warn, `use types 'strict'` makes them die (`p5typesstrict`). `sub NAME(SIG) :native [:RET] [:symbol("s")];` and `:native("lib")` (dlopen `libNAME.so` / `.so.6`) work;
  scalar extern args type errors match cperl (`Type of arg $x to f must be int (not str)`, `str (not undef/Class)`).
  Constant calls also check arity and literal string types in the parser (`p5_extern_callcheck`: `Not enough arguments
  for extern call f. Missing $x`, `Too many arguments for extern call f exceeding max N args`, `(not Str)`).
  Open: arrays of structs, nested structs, callbacks, true lexical `my extern sub` (defined in the package), the die line
  of a native in a statement without `die`. Open:
  classes, typed lexicals, native/shaped arrays (cperl t/op/{method-combinations,multi,native*,classnative,aelem_u}.t).
- **perl 5.38+ `class` feature (`use v5.42; use feature 'class'`) is p2's object syntax**:
  `class NAME [VERSION] [:isa(PARENT)] {..}` / `class NAME;`, `field $x|@a|%h [:param[(name)]]
  [:reader[(name)]] [= | //= | ||= EXPR]`, `method name [(sig)] {..}`, `ADJUST {..}`, `$self`,
  `NAME->new(k => v)`, chained `a->b->c` sends, `ref($obj)`, `$obj isa NAME`. Rules `classdecl`..
  `fielddecl` and the `p5_class_*` C helpers in `syn/syntax-p5.y`, runtime in `lib/p5/p5class.c`.
  A class is a Potion class (`NAME = class (params) {field inits, ADJUST}`, methods `NAME m =
  proto`); greg actions run after the whole parse in order, so the class is assembled by
  `p5_class_end` from the item tuples and the C registry `p5_classes` (param names, filled by the
  actions in order). A scalar field is the ivar path `/x` (`p5_subst_fields` rewrites `$x` in
  method/ADJUST/initializer ASTs, `$x++` becomes `$x = $x + 1` because AST_INC only knows
  locals); `@a`/`%h` fields are aliased to locals on method entry, so assigning a whole new
  list inside a method does not write back. `:param`s are ctor params `$__p_NAME` defaulting to
  `PN_P5NOARG`; `NAME->new(..)` with literal keys is rewritten at parse time to a positional
  call, else `p5new` (runtime). A subclass flattens the parent's params and ctor body
  (`p5_cls_store`) and gets its own ivar names `Class::x`; method defaults (`$m = 0`) are
  `PN_P5NOARG` + body prologue, because message-send call sites cannot fill them (JIT). Ivar
  names must be interned strings (`PN_STRN`).
  Missing: `SUPER::`, `__CLASS__`, anonymous/lexical (`my method`) methods, `:reader` with
  array results beyond the plain tuple, `DOES`, `class` before its use in another file, a
  dynamic invocant (`$class->new`), field references inside closures within a method, a `my $x`
  that shadows a field of the same name. `test/p5/class*.p2` are cross-checked by
  `test/runtests.sh -p2` against perl >= 5.42 (`PERL=~/perl5/perlbrew/perls/perl-5.44.0/bin/perl`).

- **cperl macros (`t/comp/macro.t`, `pod/perlcperl.pod` "Macros"): declarations and plain call
  expansion done** (`p5_macro_*`, `p5_quasi*` in `syn/syntax-p5.y`). `macro NAME|'op' [:attr] [(sig)] {..}`
  is compiled and run by its greg action at parse time (actions run in source order, so before the
  actions of later calls; no prescan needed), the closure lives in the rooted `p5_macro_tab`, the
  declaration leaves no code. `NAME;` / `NAME(args)` call sites are replaced IN PLACE (`p5_become`)
  by the returned ast; args are passed as their ast. `quasi {..}` is the tuple (block-ast,
  unquote values), a backtick `` `stmts` `` is a hole (`p5unquote` MSG); every expansion splices the
  values into a fresh copy of the block (`p5_ast_copy`), so a quasi can be expanded any number of
  times. `NAME args` without parens works. Infix macros for `+ - * / . == < > <= >=` work (`p5_opmacro`: the macro `ATTR:OP` gets the asts of the left and right
  operand in source order). User operators work too: `macro '!!' :prefix`, `:postfix`, and `:infix` with a symbol or a word (`macro comet :infix`);
  the parser learns them from a text scan of the source (`p5_prescan_macros`, `p5_mop`, `minfix`/`mprefix`/`mpostfix`)
  because a macro is only defined by an action after the parse. Open: `:circumfix/:postcircumfix` (the delimiter
  pair syntax is not specified anywhere I could find), `COMPILING::`, hygiene
  (a quasi sees the caller's lexicals, not the macro's), macro lexicals from outside the
  macro, `{;}()` nil blocks, `throws_like`. Tests: `test/p5/macro-decl.p2`, `macro-expand.p2`.
- **Unicode identifiers follow TR39, not perl's spec.** Perl allows a broader set of
  identifier characters (e.g. `ê½` as a single identifier via `use utf8`). p2 uses
  XID_Start/XID_Continue (UAX #31) with TR39 mixed-script/confusable warnings only.
  Roast5 `uni/` files that rely on perl's broader identifier set are out of scope
  (documented exception, not a bug).
- **`%^H` / `$^H` are block scoped at compile time** (`p5hhpush`/`p5hhpop`, `lib/p5/p5number.c`): the parser's action phase
  runs in source order, so `p5_local_blockstart`/`p5_local_blockend` (blocks) and `p5_viv_begin`/`p5_viv_prologue` (files, which
  start with clear hints, as `require` does) save and restore the lobby global `%^H` (a table clone) and the hints int.
  `$^H{k}`, `exists`/`delete $^H{k}` and `%^H` go through the global via `p5_tied_name` (the `at`/`put` path), because an
  element assignment to an unknown name would create a local of the BEGIN's eval proto. `eval STRING` compiles with the hints of
  its site (`p5hhsnap` at parse time, `p5evalstrh`). Open: `tie %^H`, `%^H = ()` (assigns a local), `"$^H{k}"` in strings,
  `our`/file lexicals assigned inside BEGIN are not visible outside it (comp/hints.t 15-18, 21-23), `${^WARNING_BITS}`.
- **`%ENV` / `%Config` are built on first use** (`p5envinit`, `lib/p5/p5eval.c`; the parser calls it from `p5_vn` / the `%ENV` hashvar and
  starts a program that mentions them with it, so compiled programs have them too). Building them at every startup made the number
  of allocations depend on the size of the environment and moved the collections of unrelated programs: on the Windows CI that hit the
  open GC crash deterministically. `%ENV` is copied back into the process environment before `system`/backticks/`popen`
  (`p5_env_sync`). Gotcha seen twice: `const char *p = PN_STR_PTR(s)` followed by anything that allocates (`potion_define_global`, a
  `PN_STR`, a lazy init) is a use after free; re-read the pointer or finish the allocations first (p5_chomp, p5_vn).
- **opbasic/*.t status**: arith.t passes (in `OK_ROAST`). cmp.t passes (in `OK_ROAST`); concat.t fails on `use bytes`
  semantics; magic_phase.t on DESTROY (no refcounts; `${^GLOBAL_PHASE}` START/CHECK/INIT/RUN/END work, `p5_end_append`). `qq` takes `! / ( [ { ' | " ~ ^ < >`
  or any one non-ASCII (extended UTF-8, up to 7 bytes like perl) character as delimiter (`p5_qgd_open/at` predicates);

  Every `==` is `p5numeq(a, b)` (no identity shortcut: the string "NaN" equals itself in identity but not numerically); an assignment operand
  (`($x = f()) == 1`) still uses the identity test only, because an assignment as a call argument is lost.

- **Core module stand-ins** (`p5_builtin_mods` in `syn/syntax-p5.y`, used when `@INC` has no file of the name):
  pure-perl `List::Util` (first any all none sum max min reduce uniq pairs shuffle head tail zip ..), `Scalar::Util`
  (blessed reftype refaddr looks_like_number; weaken is a no-op), `POSIX` (floor ceil fmod pow strtol limits, setlocale
  is the C locale; its own `import` maps `locale_h` to the tag), `Data::Dumper` (Indent 0/1/2, Sortkeys, Terse, Useqq,
  bless; no cycles, no Deepcopy/Purity), besides File::Spec and Fcntl. `use Module` pre-scans the module source
  (`p5_prescan_use_xs`: block subs `first { } LIST` and prototypes), and the words of the import list are noted
  (`p5_note_imports`) so that a call with list arguments (`sum(1..4)`, `max(@a)`) spreads them through p5callv with the
  sub from the registry (p5subref: an imported sub is a lobby method, its bare message would call it without arguments).
  `use Module;` notes the words of its `@EXPORT = qw(..)` (only that literal form).
- **p5 natives live in `lib/p5/` (libp5.so), not in core/**: `p5file.c`
  (open/close/eof/binmode/readline/print/say FH on top of PNFile; read buffers in a
  side table by fd), `p5table.c` (@_, a..b, map/grep/sort), `p5string.c`
  (ref, print STDERR, substr/index/rindex/join/sprintf), `p5eval.c`
  (eval/die/warn/do/caller), `p5number.c` (perl `/ % **` and %.15g number
  strings, `use integer` = `$^H |= 1` (HINT_INTEGER; `$^H` reads/writes map to `p5hints()`, block scoped via the
  p5 local machinery), `| & ^` as p5bor/p5band/p5bxor, + - * for double operands, overriding the core methods; the P2 VM/JIT always dispatch those
  ops to methods, Potion core keeps its inline integer paths). Number truthiness:
  the NUMBERS `0.0` / `0E0` / `-0.0` are false, like perl (the STRINGS "0.0" / "00"
  are true): `potion_double` (core/number.c) normalizes a zero double to the tagged
  `PN_ZERO`, so every truthiness path (the P2 `PN_TEST1` branch, the JIT tests in
  vm-x86.c, the C backend, p6) sees it like an integer 0 — before, `while (0.0) { }`
  looped forever (loopctl.t [perl #73618]; the potion.h comment there used to claim
  0.0 was true, conflating the string with the number). `front/p2.c`
  loads it at startup (`p5_load`, `Potion_Init_libp5`). New p5-only natives
  go there, never into core/. File handles: bareword `FH` is the lobby global
  `*FH`; lowercase barewords only count after an `open(name, ...)` seen by
  the parser (`p5_fh_note`), else `print lc "X"` would be a handle. File system builtins (`p5file.c`, end of the file): `mkdir rmdir chdir rename link symlink readlink truncate chmod chown utime stat lstat
  opendir readdir rewinddir closedir` (a directory handle is a PNFile with fd -1, the names in `path`, the position in `mode`; `readdir`
  in list context is `p5readdirall`, via `p5_listctx`); a failure sets `$!` to the text. `stat` returns the 13 element list, the empty list on
  failure (no scalar-context boolean). `(LIST)[i,j]` list slices work (`p5_is_call_item` spreads `(stat ..)[2]`). Not done: `fchmod`/`fchown`
  "unimplemented" errors, `*FH{IO}`, `stat _`, `open(my $fh,..)` inside the arguments of a call (the `my` is not visible after it).
  Missing:
  `eof` without args, `DATA` is a temp file bound by the first statement, `seek`,
  dup modes (`>&STDOUT`), `printf FH`, `local *FH`, `$!` beyond open errors.
  Gotcha: greg predicates (`&{ }`) see a valid `yytext` but not `yyleng`.

- **Characters and bytes (p5)**: a PNString in p5 mode is a sequence of characters stored as UTF-8, a byte is the character U+00..U+FF, so each text has
  one form and `eq`/hash keys work by identity. Only the edges convert (`p5_chars` bytes -> string, `p5_octets`/`p5_cstr`/`p5_bytes` string -> bytes,
  lib/p5/p5file.c): file input and output unless the handle has a `:utf8`/`:encoding(UTF-8)` layer (`struct p5buf.utf8`; `use open`), file names, commands,
  %ENV, @ARGV, and source files outside of `use utf8` (`p5_src_chars`: a text scan, `"é"` has length 2). GOTCHA: a native that builds a string from raw bytes must
  use `p5_chars`, never `potion_str2`; one that hands a string to the system `p5_cstr`. potion and p6 are not converted. `use bytes` is hint 8 (length, ord, substr,
  unpack). Open: there is no UTF-8 flag (`/d` rules, re/charset.t; `use bytes` on a string with only U+80..U+FF), `-C`, other encodings.
- **`pack` / `unpack`** (`lib/p5/p5pack.c`, after perl's pp_pack.c: groups, `/`, `[N]`, `[template]`, `@ . x! X!`, checksums, `p P u w`, `U0`/`C0`
  and perl's error messages; parser nodes `p5_pack_node`/`p5_unpack_node`). `unpack` is renamed by context: `p5unpackl` in a list (`p5_listctx`, also the
  last statement of `@x = eval { .. }`), `p5unpacks` for `scalar(..)`, `p5unpackc` as the last statement of a sub (the caller's context).
  `pack "p"` keeps the last 1024 strings alive.
  `vec(STR, OFF, BITS)` (`p5_vec`, lib/p5/p5string.c) and `vec($x, ..) = V` (`vecasg`: `p5vecset` through `\$x`).

- **GC hazard: a narrow C local (u8, char, bool, a byte-spilled int) live across an allocation.**
  The C stack is scanned conservatively and a word that is an object start is *rewritten* with the
  object's new address. A byte-sized spill leaves the other 7 bytes of its stack slot as they were
  (often an old pointer), so `0` stored over a stale pointer can be an exact object start: the
  collection rewrites the slot and the value turns into a low address byte. Seen twice under
  `P2_GCSTRESS`: the compiler's `u8 breg` became 240 (`my @z = (@ary = split(//))` called register
  240; core/compile.c now uses the full word `creg`), and `p5_lsave`'s `PN_BOOL(ex)` became 870.
  Keep such values in full words (`PN`, `size_t`, a `volatile PN` for a flag) or compute them after
  the last allocation. Probably a cause of the flaky single-test CI failures. There is no general fix
  without exact stack maps or pinning; the start map (`P2_GCMAP`) only removes interior pointers.
- **GC hazard: C text buffers on the stack.** `strcpy(mod, "App::Rad")` into an uninitialised array leaves the old bytes behind the NUL: with
  8 characters the next stack word is a stale pointer whose low byte became 0, possibly an exact object start, which the collection rewrites
  (the name gets garbage at its end). `config.mak` therefore builds with `-ftrivial-auto-var-init=zero` where the compiler has it
  (`ZEROINIT`, 0.3% more instructions); older compilers (gcc < 12, clang < 16) still have the hazard: initialise such buffers with `= ""`.
- **GC hazard: raw `PN_STR_PTR(x)` across an allocation.** The collector moves strings; a
  `char *` taken from a GC string before an allocating call (PN_STRN, PN_PUSH, potion_str)
  dangles afterwards. `potion_str`/`potion_str2`/`potion_strcat` copy a source inside the
  GC heap first, but a pointer kept in a local variable over several allocations must be
  re-read from the PN each time (p5_split did not: FreeBSD's allocator exposed it).
  Two more traps found writing `p5subref`: native C functions take
  `(Potion *P, PN cl, PN self, PN arg1, ...)` — a missing `self` silently shifts every
  argument by one (no compile error); and a bare `PN_STRING` in a call-args list compiles
  to undef (wrap constants in a `VALUE` node).

- **Regex, perl over PCRE2** (`core/regex.c`, p5 mode only): `rx_fix_folds` rewrites a case insensitive pattern so that `ss`, `ff`, `fi`, `st`, .. match the one
  character that folds to them and back (PCRE2 folds single characters); `/a` and `/aa` are PCRE2's `(?a)` and `(?ar)`; a match that exceeds `RX_MATCH_LIMIT`
  is repeated with the DFA matcher (`rx_match_dfa`: the answer and `$&` are right, `$1`.. are undef, it takes the longest match); `$REGMARK`/`$REGERROR` are
  the globals `$main::REGMARK`/`$main::REGERROR` (`p5_vn`). `\N{NAME}` is looked up in the system perl's unicore/Name.pl (`p5_charname`; no perl at configure time: no
  names). A compile error PCRE2 reports in its own words dies only when `p5_rx_error` (lib/p5/p5string.c) has perl's message for it. Open: `/d` rules (need the
  utf8 flag: re/charset.t), ZWJ/ZWNJ in `\w`, multi-character folds in `[..]`, `\N {..}` under /x.
- **Regex (PCRE2, `core/regex.c`, p5 natives in `lib/p5/p5string.c`):** `m//`, `m{}` `m!!` `m##`
  etc., `qr`, `s///`, `tr///` / `y///` (flags c d s r) with any delimiter (`rx*` rules, generated
  per delimiter). Match flags `o u a d` are accepted as byte-oriented no-ops: `p5_regexp` must
  drop them (they are not passed to `p5_regexp1`'s trailing i/m/s/x scan, which stops at any
  other byte — a `/pat/iu` used to lose the `i`), and the `rxflags`/slash classes accept them;
  the multi-line `/pat/x` alternative keeps `x` out of its *first* flag class (there `x` is the
  literal marker and a greedy `[..x..]*` eats it). The brace body matcher `rxn_p0` has a class
  alternative `'[' ( '\\' . | '^' | !']' . )* ']'` so a `[..]` char class (incl. `[^{}]`, unbalanced
  `[{]`) is literal body text — without it `qr { (?> [^{}]+ | ...) }x` (re/pat.t) broke the match.
  `qr` and the `=~`/`!~` context take a space before the delimiter (`qr { pat }x`, `=~ m { pat }`,
  `=~ s /a/ b/`) via `rxkwsp = ( ' ' | '\t' )*` — NOT greg's `-`, which is `(space|comment)*` and
  swallows a `#` delimiter as a comment (broke `=~ m#z#`). The BARE expression forms of `m`/`s`
  (`rxm_ns`/`rxs_ns`/`regexp_ns`, no space) must NOT take a space: `-s \*F` / `-m \*F` are filetests
  (`minus` in `power` eats the `-`, and `s \*F` would otherwise match `s`+space+a backslash body,
  eating a huge span — regressed op/stat.t); `tr`/`y` keep no space (perl: syntax error). `$&`, `` $` ``, `$'`, `$1`.., `@-`, `@+`, `%+` (`$+{n}`, `$-[n]`, `$+[n]`, also in
  strings) are published by each match (`potion_regex_publish`; `$N` reads the tuple global `@^M`).
  `m//g`: scalar context walks the matches (`p5matchg`, pos kept per variable name in a table, reset
  when the string content changes or the match fails: re-assigning the *same* text keeps the pos, a
  bare `$x =~ m//g;` statement is a plain match), list context (`p5_listctx`: list assignment,
  `() = `, call args) is `p5matchall`, a list match without /g is `p5matchl` (groups or `(1)`).
  `pos($s)`; `m//gc` keeps pos on failure; a statement `$x =~ m//g;` walks only when the source mentions `pos(`, else it is a plain match
  (`p5_pos_used`: the pos table cannot tell that `$x = 'same text'` was assigned again). `s///` stores the new string and its value is the count (`p5subcount`); a replacement
  with `$`, `@`, `\\` or `/e` is a closure run per match (`p5substf`, the text is parsed with
  `p2_parse`); `(my $t = $s) =~ s///` works. Still missing: `split` with captures, `$/`, `${^OPEN}`,
  `@{^CAPTURE}`, `(??{ })` whose code reads the match (`$^N`, `$1`, `$+`, `pos`: recursion through a qr's own
  variable) (`(?{ })` is a PCRE2 callout running a closure, `p5_regexp_code`; any other `(??{ CODE })` runs when
  the match op does, before the match, and its pattern is a non-capturing group: `p5rxdyn`), `$1` inside a code
  block; `s///` on `foreach` aliased elements (`s/x/y/ for @a` does not write back).
  Gotcha: growing the set of pre-created lobby globals (e.g. `$1`..`$32`) made `$2`, `$7`.. read
  undef in BOTH JIT and `-B`: pre-create the few match globals in `potion_regex_init`.

- **`@_` limits (design: see `p5_sub_proto` in `syn/syntax-p5.y`).** Plain
  subs whose body mentions `@_` get 12 hidden optional params `$__aN`
  (default sentinel `PN_P5NOARG`) and a prologue `@_ = p5args($__a0..$__a11)`
  (`p5_args` in `lib/p5/p5table.c`). More than 12 arguments only
  work through `p5callv` (spread calls, calls with > 12 items): the 12th hidden param then holds the
  tuple `(PN_P5REST, a12, ...)` that `p5args` unpacks; plain JIT call sites still drop them.
  `&f;` passes the current `@_`. `@_` is a local of each sub (`p5_decl_mark` on the prologue; `@_` is never vivified at
  the file level). `@_` aliasing is done only for the subs a text pre-scan finds (`p5_alias_scan`: a body that assigns
  `$_[N]`, or passes `$_[N]` to such a sub): their `$_[N] = v` statements publish `@_` (`p5argpub`), and their call sites
  copy the elements back into plain scalar arguments and `$_[N]` arguments (`p5_alias_stmt`, `p5argsave`/`p5argwb` in
  lib/p5/p5table.c); also `@_[..] = ..`, a foreach over `@_` (its writeback assigns `$_[i]`), and array arguments (written
  back in place, `f($x, @a)` through p5callv: `p5_alias_wrap` in `p5_spread_call`). Open: hash arguments and anything
  after an argument of unknown width (a call), calls through code refs or methods, a sub the pre-scan does not see
  (eval STRING, another file);
  `sub f(@r)` still binds only one scalar. A plain array operand of `+ - * / % . == < > <=>` and
  the rhs of a scalar assignment is its length (`p5_cond`/`P5N`); `cmp`/`lt..` keep the tuple, a
  `return @a` has no call context (`wantarray` is missing), so `my $n = f()` gets the list. The x86-64 JIT pads every call site with the sentinel up to
  12 args when the program has such a sub (`P->p5args`, `potion_x86_call`);
  other JIT targets still run those programs in the bytecode VM, because the
  call site fills defaults from `protos[0`] only. Natives with more C
  parameters than the call site passes read UNINITIALIZED STACK for the rest
  (a 3-arg `join` call left 6 garbage C params in `p6c_f_join`, S32-str
  sprintf-*.t segfaulted): the x86-64 JIT now pads every call site with NIL
  up to the widest native (10 C slots, `X86_PAD_MAX`, `potion_x86_call`) and
  `potion_jit_proto` keeps the SysV frame protoargs at >= 6 (Win64 >= 12,
  arg 10 lives at 80(%rsp)) so those stack slots exist. The bytecode-VM path
  had the same hole: `potion_call` (native dispatch) now pads fixed-arity
  calls to the same 10 C slots with NIL, so `potion_closure_string`'s
  `maxlen` (and every wider native) no longer reads uninitialized stack on a
  `-B` run. This is a plausible candidate for the OPEN flaky-Windows-CI
  single-test failures (uninit-stack read signature: fails once, rerun
  passes). `caller` (only when the source mentions it, `p5_caller_used`): every statement starts with
  `p5setlocf(FILE, LINE, PKG, $__cf)` and every real sub (not the parser's internal closures:
  `p5_cf_proto` in the subrout/anonsub actions) with `my $__cf = p5callerenter("Pkg::name")`, a frame
  (pkg, file, line, sub, parent frame) in lib/p5/p5eval.c (an eval string has the frame "(eval)", `$__cfev`; caller(N)
  gives perl's 11 elements, hints/bitmask/evaltext are dummies); the frame is never popped, the next statement
  of the caller sets it back, so `caller(N)` for N > 0 can be off within one statement and through
  subs of files that do not mention caller. A bare `shift`/`pop` outside
  a sub is rewritten to `@ARGV` at parse time (`p5_top_args`).
  A leading `my $x = shift;` run and a following `my ($a, $b) = @_;` (plain scalars, in order, not
  the last statement, `@_` not used again) are recognised with the tree matcher of
  `core/compile.c` (`potion_ast_match` / `potion_ast_find`, patterns are PNSource trees with
  `potion_ast_wild` / `potion_ast_rest` wildcards, see `core/ast.h`) and become plain optional
  parameters without hidden `$__aN`: no @_ tuple, much fewer registers. Use the same helper for
  further tree optimizations; never mark nodes in the unused `a[1]`/`a[2]` slots, the gc only
  follows `potion_ast_sizes[part]` kids.
  The matcher is also a set of PNSource methods for user macros (`core/compile.c`: `match`,
  `find`, `pattern(code)` with `$__0`..`$__9` wildcards, `wild/some/rest/lead/alt`), see
  `test/p5/macro-match.p2`. The tree predicates build their rooted patterns before the parse
  (`p5_init_patterns`): a pattern built on first use allocates and a gc moves strings, which broke
  callers holding a raw `PN_STR_PTR`.
- **`test/p5/test.pl` is a small p2-subset TAP library** (plan, ok, is,
  isnt, pass, fail, skip, skip_all, skip_all_without_config,
  skip_all_if_miniperl, diag, note, done_testing/done, like, cmp_ok,
  warning(s)_like, use_ok/require_ok, run_multiple_progs: the programs after __END__
  in a fresh interpreter; `\*DATA` is the glob itself in p2, recognised by its `*main::DATA` string), not
  perl's real `t/test.pl`, which p2 cannot parse yet (about 50 of 88
  top-level chunks fail: sub prototypes `sub f ($$)`, `map`/`grep` blocks,
  `local`, `wantarray`, `//`, `@{[...]}`, `qx`). `require "file"` is
  expanded at *parse time* (`p5_require`), a BEGIN block containing one
  stays in the program. Bareword `require`/`use` of a module is a no-op
  (`p5_modname_stmt`), EXCEPT `threads` / `threads::shared`, which die
  like a Perl without ithreads ("This Perl not built to support threads")
  so the `eval {require threads; 1} or skip ..` guards of the threads
  files go false — the `use X` no-op rule (`u:use`) is AFTER the
  `USE m:modname` one: the first matching alternative wins, do not
  reorder. **SKIP blocks really skip:** `SKIP: { ... skip .. }`
  works — `p5_loopctl_seen` sees the `skip(..)` call and `p5_bare_block`
  turns the labeled bare block into a one-shot loop, `p5_label_stmt`
  labels it, and `p5_skip_walk` appends `last SKIP` after every skip
  statement (incl. the `X or skip(..)` form) — the `skip` sub itself only
  prints the `# skip` lines. A BEGIN block that calls a sub the program knows but
  has not defined at parse time (after a BEGIN with a `require`, which stays in the program) stays in the program
  too (`p5_bg_unknown_call`), so test.pl's helpers work in a second BEGIN (formerly: silent no-ops — op/getpid.t's
  `skip_all_without_config` in a second BEGIN runs the tests instead of
  skipping; the rc=0 metric is unaffected). `skip_all_without_config`
  skips UNCONDITIONALLY (not a `%Config` read) and `skip_all_if_miniperl`
  is a no-op: p2 is a minimal build, so every config option the suite
  queries (useithreads, d_getppid, d_pipe, d_fork, d_waitpid, d_setpgrp,
  d_fcntl, usedtrace, mad) is absent and p2 is never miniperl — an
  unconditional skip is what real perl would do. The faithful `$Config`
  read is NOT used because a sub in this inlined test.pl that reads
  `$Config`/`%Config` (or references a multi-key string list) while the
  program also runs a regex hits a pre-existing p2 GC hazard — a stale
  reference created at parse time that fataled in `potion_mark_major`
  (repro: re/reg_posixcc.t, rc=139). Tradeoff: a future test querying a
  key p2 DOES define (e.g. `osname`, `d_link`) would over-skip; none do.
  Known limits: no
  `is_deeply`, no `--FILE--` programs in run_multiple_progs; named subs may be called before their definition (`p5_predeclare`:
  when an earlier top-level statement mentions a later top-level sub, the
  assigned names are predeclared and the subs hoisted; not done inside
  `require`d files, hoisting there breaks compiled .tc programs, not
  root-caused; a `sub` inside a bare block that an earlier statement calls is lifted in front of its block
  (`p5_lift_block_subs`) unless it uses a variable the block mentions or is a `my`/`state`/`our` sub), and
  `last`/`next` outside a lexical loop is a compile error. `runperl`/`fresh_perl`
  mirror real perl 5.44's `_create_runperl`: `switches => [..]` elements are appended
  to the `$^X` command as is (an element may carry its own quoting, e.g. `-nE`,
  q("} END {..")"; do not re-wrap them), `prog` becomes ` -e 'CODE'` (single-quote
  escaped), `progfile` ` "file"`, `stdin` a `printf '%s' '...' | ` prefix, `args`
  appended, `stderr` ` 2>&1`; without `prog`/`progfile` the child reads the program
  from STDIN, so an unhandled `progfile` key made it hang. Run roast5 with
  `test/roast5.sh -e bin/p2 <dir-or-files>`; `make test.p2` runs `OK_ROAST` (list in test/roast5.sh, the default of the script).
  Gotcha for `test/p5/*.p2` expectations: PN tables hash keys by object identity
  (`kh_pn_hash_func = PN_UNIQ`), so the bucket order of `keys %h` depends on the
  heap layout — it flips when the process environment changes (e.g. `make test.p2`
  vs a direct run pass different env vars to the test binary), so a `#=>`
  expectation with several keys must be order-independent: sort the keys inside
  the test, NEVER re-pin the raw observed order (keys-sub-arg.p2 was re-pinned to
  one observed order and failed exactly under `make test.p2`).

- **Formats (p5)** (`p5_expand_formats`/`p5_fmt_expand`/`p5_fmt_line` in `syn/syntax-p5.y`, runtime `lib/p5/p5format.c`): a pre-parse
  rewrite (line numbers kept) turns `format NAME = .. .` into `p5format('NAME', sub { .. })` that formats each picture line with
  `p5formline(PIC, [ARGS])`; the rests of `^` fields are assigned back to their variables, `~~` lines loop. The declaration is also
  hoisted to the program start (perl compiles formats), the in-place one re-registers with the right lexicals. `$v = $v;` before the
  closure binds every plain scalar of the body (a variable first assigned after the format would be a fresh local the closure does
  not see). `write`, `write FH`, `write($fh)`, `formline`, `$^A`, `*X{FORMAT}` / `*X = *Y{FORMAT}` (a format value object, `p5_format_slot`).
  `$~`/`$^` are per handle: `select` keeps them of the handle it leaves (`p5_sel_switch` in lib/p5/p5file.c, keyed by the bareword
  name `select(FH)` recorded with `p5fhname`, else the handle object); the default format of `write` is the selected handle's name.
  `^` fields of the same variable on one line chop on (the rewrite passes the map as p5formline's 3rd argument). Open: `$=`/`$-`
  pages, formats in an eval STRING see no variables of the program (the eval string limit), "Repeated format line will never
  terminate", `$:` and `$^L`, `${{..}}{k}` in an argument line (op/write.t 471/518).
- **`f LIST and X`**: `and`/`or`/`xor` end the arguments of a call without parentheses (`p5_nw_push`/`p5_nw_word_ok`: the start of
  the argument list is on a stack, a word operator is taken only inside brackets of the list; the stack top is part of the packrat
  memo key, `p5_bm_qd`). Only the user sub call form (`c:call - listexprs`); builtins without parens still take them inside.
  Exposed by the old precedence: `do FILE` (now `p5_dofile` in lib/p5/p5eval.c: @INC dirs, code hooks returning a handle, `do $fh`;
  open: generator subs, whose `$_` is a local of the sub in p2, and Filter::Util::Call source filters, op/incfilter.t).
- **Strings and blocks (p5):** `"\Q..\E"`, `\U`, `\L` wrap the pieces of a double quoted string in quotemeta/uc/lc (markers in
  `P->dqpieces`, `p5_dq_finish`); `\u`/`\l` (one character, also before `\L..\E`) work; `@{[ EXPR ]}` interpolates (text up to the first `]}`). `map`/`grep` blocks get `$_` as a closure parameter. `{ BODY } continue { CB }`
  on a bare block is a once-loop (`p5_bare_cont`); the continue block is inlined into the loop test, so a `return` in it leaves the sub. `sub NAME(&@)` is noted by the line pre-scan (`p5_blocksubs`) and `NAME BLOCK LIST` becomes
  `NAME(sub BLOCK, LIST)`: only subs defined with the prototype at the start of a line, no imported List::Util `first { }`,
  the `$` slots of other prototypes give scalar context (see Prototypes below).
- **Heredocs (p5)** (`p5_expand_heredocs` in syn/syntax-p5.y, a pre-parse rewrite like the p6 ones): statement-level
  `<<EOT` / `<<'EOT'` / `<<"EOT"` / `<<\EOT` are rewritten to string literals before the greg parse. The scanner
  (`p5_find_heredoc`) must not mistake a `#` inside a `/.../` regex for a comment (a `/` is a regex when preceded by
  an operator/paren/line start, or by the bare `m`/`s`/`y`/`qr`/`tr` metachar; else division) nor a `#` after
  an identifier (`a#b` is not a comment: `#` starts one only at the segment start or after space/tab).
  `<<`EOT`` backtick heredocs emit a `..` (readpipe) string with backticks escaped (`p5_write_heredoc`).
- **Typeglobs** (`lib/p5/p5glob.c`, `p5glob*`): `*name = sub {..} / \&f` defines the sub, `*a = *b` aliases every slot, `*a = \@x / \%h`
  sets the array/hash slot, `*a = \$x` copies the value, `*{"Pkg::$n"} = ..` computes the name, `*name{CODE|ARRAY|HASH|SCALAR|IO|NAME|PACKAGE}`
  reads a slot; a glob object (`p5glob`) stringifies as `*main::name`. The slots are the sub registry and the lobby globals
  `@name`/`%name`/`$name`/`*name`. A `*NAME` expression is a glob object
  (`p5_glob_ast` → `p5glob`), which stringifies as `*main::name` and serves as a
  print target via the vtable's `p5print`/`p5say` (the IO slot) and as a sort
  comparator via `p5callv` (the CODE slot). Limits: variables assigned at the
  top level of a file are locals of the main proto (not lobby globals), so a glob
  or a symbolic reference cannot see or alias them; arrays are rebound on
  assignment and `push` (tuples are not resized in place), so `\@a` and a glob
  slot are snapshots; `local *a = ..` does not restore.
- **Parser gaps found with CPAN** (the reducer idea: delete lines of a module while `perl -c` accepts the file and `p2 -c` does not; what
  is left is the construct): `asgx` is an expression that may assign (hash keys, the middle of `?:`, `@{ EXPR }`), `asglow` / `condlow`
  take `X or $v = Y` inside parentheses, `p5_meth_sub` is the subscript after a method call (`$o->m->{k}`, also as an lvalue,
  `methel`), `rhsop` ends a parenthesized right side that is only an operand (`($a) = (1+2)/3`). Open: `*X = *+` (punctuation
  globs; `use English` is a text rewrite, `p5_expand_english`), `pos $h->{x} = N`, `@$r = ($a, $b) = LIST`, `&$f foreach my @v = LIST`.
- **Package arrays and hashes** (`@Pkg::a`, `%Pkg::h`, also `our` in a package) are lobby globals as `$Pkg::x` (core/compile.c, the
  `sess_elem` path); the file's prologue creates the ones it declares or stores to (`p5gcont`). `${"Pkg::h"}{k}` goes through
  `p5symcont`. Arrays and hashes of main are still locals of the file, so a symbolic name does not reach them.
- **foreach aliasing**: `for $x (@a)` / `$_ op= .. for @a` writes the loop variable back to `@a` (`p5_for_writeback`: at the start of the next
  iteration and after the loop, so `next`/`last` work). Also `for ($x, $h{k}, (my $y = E))` (`p5_for_writeitems`) and
  `@$r`, when the body changes the variable (`p5_sets_var`). No slices, `values`, several arrays, no `map`/`grep` `$_`, and the array is not aliased while the body runs (`$a[0]` still has the old value there). A global loop
  variable (no `my`) is saved before and restored after the loop.
- **GC stress, what CI crashes usually are**: run every test/p5 and test/p6 file with `-B` at many N (1..60, some primes up to 90) and
  compare the exit codes; most bugs show at one N only. Kinds found so far: a raw `PN_STR_PTR` read after an allocation, a static `PN`
  without `potion_gc_root`, a `malloc`ed array of `PN` (not scanned), two stores into a new object with an allocation between
  them and `PN_TOUCH` only at the end, and a `char buf[N]` with only `buf[0] = 0` set (the stack scan rewrites the stale
  pointer under it: clear whole words).
- **GC stress**: build with `-DP2_GCSTRESS` (all objects, `touch` the sources: the header is not a make dependency) and run with
  `P2_GCSTRESS=N` (a collection at every Nth allocation after `potion_init`; during init the boot page is not collected, its
  objects are protected by `GC_PROTECT`). The RUNPATHs are relative ($ORIGIN, `RPATH_BIN`/`RPATH_LIB`/`RPATH_SUB`
  in the Makefile), so a copy of the tree runs its own libs (an older build has absolute ones: relink it); get backtraces of ASLR dependent crashes from `coredumpctl gdb`. Bug classes found so far (all fixed):
  an old owner written with a young value and no `PN_TOUCH` *before the next allocation* (Proto fields, vtables, closure upvals,
  `PNFile.path`, method tables); a slot reserved but not yet filled while an allocation collects (`kh_put` in `potion_def_method`,
  new `P->vts` slots); a static AST pattern or registry not rooted right after it is built; a raw `PN_STR_PTR` kept across an
  allocation (`p5_meth_step`); and `potion_gc_realloc`: its new object has the size fields of the old one until the caller grows
  it, a collection there (the write barrier list filling up) copied it truncated and `kh_resize` wrote past the copy into the next
  object (NetBSD, mro/complex_c3.t, only for some environment sizes); and the x86 JIT's SETLOCAL/SETUPVAL stores into a
  closure box (`potion_f_touch`). The x86 JIT OP_PROTO also needs the barrier after EVERY upvalue box store (the next `potion_ref` allocation may promote the closure),
  not only at the end: that was the N=1 crash of local-list, num-perl-semantics, package-vars, require, state (and the flaky
  Windows-only CI failures of the same tests); raw `PN_STR_PTR(x)` arguments evaluated before a call that allocates (`p6c_join`,
  `p5_synfail`) crashed p6 arith/list/where and eval-string-syntax; and a GC mark that skipped `PNClosure.name`
  (a PNString reference, minor AND major): after a collection the old-region copy's `name` pointed into the freed
  nursery, and the first deref — the `potion_sig_check` "Required N, given M" error path's `AS_STR(cl)` →
  `potion_closure_string` reading `->name` — segfaulted; repro `./bin/p2 -6 -B test/roast6/S32-str/sprintf-c.t`
  (deterministic 20/20, now clean; gdb: `p/x` per frame, the backtrace's decimal param displays are stale spill
  artifacts). `potion_str_format` measures, allocates, then re-renders its `%s` args, so a `PN_STR_PTR`/char* into a
  GC string passed to it dangles if that string moves in the internal alloc — copy it to a stack/malloc buffer first
  (strdup, as `p5_locmsg`/`p5_synfail` already do). Fixed in the `p5_tostr` blessed CODE/ARRAY/HASH paths, `p5_readpipe`,
  and every p5 die-message site (`p5oo.c`/`p5class.c`); `p5_meth` now copies `name` to a stack buffer before `p5_find`
  (a stringification under `P2_GCSTRESS` N=10 crashed in `vsnprintf`→`strlen` before).
  A stress build (`#define P2_GCSTRESS 1` prepended to core/potion.h in a copy; config.inc `DEBUGFLAGS = -g -O1` for
  gdb) crashed at most N in libp5's init until the vtable `call`/`callset` setters got their write barrier
  (`potion_type_call_is(P, ..)`); since then test/p5/*.t match the normal output at N=1, 7, 13, 19 (`-B`). Finding a
  layout dependent difference: instrument with `fprintf` only where it does not move the bug (C code changes keep the
  allocation pattern, a new registration at init does not), gdb breakpoints and `watch -l` keep it in place.
  Run the p5 tests from the tree root too
  (filehandle.t uses a path relative to it). Run the p6 tests from the tree root (`libsyntax-p6` is found relative to it). `N>=1000` passes everything.
- **ASAN**: `make ASAN=1 CC=clang` (config.mak) in a copy of the tree, run with `ASAN_OPTIONS=detect_leaks=0:detect_stack_use_after_return=0`
  (the fake stacks hide the locals from the conservative GC) and `-B`: the x86 JIT crashes under ASAN. p5/p6 tests and the roast
  OK lists are clean; it found the `lib/aio.c` ivar tuple overflow (5 slots, 8 names) that corrupted the interned strings.
- **Windows crashes can be reproduced locally**: `make CC=x86_64-w64-mingw32-gcc` in a scratch copy of the tree (a `git init`ed copy;
  build libuv serially, its parallel autotools build races) and run with `wine bin/p2.exe -B file.t` (set `WINEPATH` to bin, lib and lib/p2).
  The Windows allocator layout shows GC dangles that Linux hides: `wine` printed the faulting address, `objdump -d --start-address` on
  libp5.dll pointed to `p5_tie` (a `const char *` into the kind string kept over `tie_call`, which allocates: op/or.t, deterministic on CI
  after unrelated allocation changes). Take the first character (or copy the string) before any call that can allocate.
- **The arm64 JIT (macOS CI) can be tested locally with qemu**: a copy of the tree, `CC` a wrapper of `clang --target=aarch64-linux-gnu
  --sysroot=/usr/aarch64-linux-gnu/sys-root -static-libgcc`, `GREG=`/`GREGCROSS=` a copy of the host greg (GOTCHA: with a path into the
  host tree make rebuilds and overwrites it), the sizes that tools/config.sh cannot run for set in core/config.h (8 8 8 4 2 1 8, page
  4096, stack -1), `STRIP=true`; run `qemu-aarch64 -L <sysroot> bin/p2`. It found uninitialized locals and calls with more than 14
  arguments (now run in the VM) that only macOS showed.
- **OPEN: flaky GC crash on Windows (mingw x64, bytecode VM).** `P2_GCSTRESS=N bin/p2 -B test/p5/tie.t` (N=3,4,6,8,9,12) or a
  three line `package Counter; sub TIESCALAR { my ($c,$v)=@_; my $x=$v; return bless \$x, $c }` segfaults in the compiler
  (`potion_source_asmb`, AST_PROTO whose sig LIST node has a zeroed child tuple); plain Linux stress passes for N=1..40, and the
  commit 38af919 (before tie) crashes the same way (N=13), so it is old: it shows up as random single-test failures of the
  Windows CI job (given-when, rule-in-class-Str, num-perl-semantics, require, roast5 op/exp.t), a rerun usually passes.
  Not this bug: the empty p6 regex captures of the Windows CI (regex-more/regex-raku/grammar-misc, `$0` empty) were an
  unterminated `PVIPString` buffer (`strtol` read "$0" plus heap garbage as 02, 07, 010); malloc garbage bugs of the
  translator reproduce on Linux with `MALLOC_PERTURB_=202` (fills new memory with the digit 5).
  Already fixed on the way: callee-saved registers spilled before the stack scan (`__builtin_unwind_init`), the object
  start maps (`P2_GCMAP`) are on in every build (stale integers collide with the small Windows heap addresses), closure upvalue barrier
  in the JIT. Debug with the CI temp-branch technique: a workflow that builds with `#define P2_GCSTRESS 1` prepended to
  core/potion.h and loops over N, plus `gdb -batch -ex run -ex bt`.
- **OPEN: flaky segfault of test/p5/match-g-linear.t on the NetBSD CI job**, in the `-B` run of the compiler tests
  (run 50660537303, commit 630b3a63; the commit before passed with the same code, the rerun passed). Not reproduced.
  Again in run 53080757590 (2121f899) with test/p5/roast-forms.t, same step; the next commit passed.
- **OPEN: flaky segfault in `make test.compile-c` on the Ubuntu gcc CI job.** Run 47762555739 (ec13fc80): the crash
  came right after `ok - sanitized source basename initializer`, i.e. in the p5/p6 "shared module runtime
  initialization" step of test/compile-c.sh (a `--compile=c` module dlopen'ed by a plain embedding host); the
  rerun of the same job passed, and 8 local `make CC=gcc test.compile-c` runs pass. Not reproduced: next time
  print the step and run it under `gdb -batch -ex run -ex bt` in the CI job.
- **OPEN: flaky Windows-only failure of test/p5/cmdline-shebang.t.** Since 8e67c54 (after green 6e23152 and 2ef858e,
  same day, same MSYS2 image/packages; the code diff is p6-only and this path is unreachable — the tuple-cmp default
  it changed fataled before, so no p5 run can reach it), the Windows CI child of the `-n -a -l` shebang test prints
  only the BEGIN block (`start`): the `while (<>)` loop yields no lines, no error, VM and compiler test runs alike.
  The test now carries a conditional diagnostic (stdout unchanged, so `#=>` and the perl cross-check are untouched;
  STDERR only, fired when the first readpipe differs): it prints the child's exit code (`$?` after readpipe: 0 =
  clean exit, !=0 = crash) plus a second child that reads the input file with an explicit `open` instead of `<>`.
  Read the `DIAG-shebang:` line in the failing Windows log: `childexit!=0` -> the child crashed (see the flaky-GC
  entry above); `childexit=0` + `DIAG-open:`/`DIAG-read: 0 lines` -> the file is invisible/empty to the child
  (CWD or write loss); `childexit=0` + two `DIAG-line:` -> file is fine, the `<>`/`@ARGV`/`-n` wrap path is broken.
  Separately, `<>` on an unopenable @ARGV file now warns `Can't open %s: %s` to the child's STDERR (perl does
  the same and p2 used to skip silently), so such a failure shows in the CI log on its own, with the errno.
  Green runs so far: c15352c (green, runner runnervmdaln5, no DIAG line) — both failing runs (8e67c54,
  dae5492) were on runner runnervmhao91, all green runs on runnervmdaln5 (2:2, unexplained).
- **Punctuation variables are lobby globals** (`$\ $, $/ $; $@ $! ...`: `$` + one punctuation char except `_`): an assignment
  compiles to `OP_GLOBAL` (`core/compile.c`), a read is the global lookup. `print`/`say` honour `$\` (`p5_lprint`, `p5_print`; `say`
  ignores it) and `$,` (only when the source text mentions `$,`: `p5_ofs_used`, `p5_cat` then joins with `p5joins`). `<FH>` honours
  `$/` (undef slurps, "" is paragraph mode, any string up to 63 bytes; list-context `<FH>` still splits at "\n"), interpolated
  arrays join with `$"` (when the source mentions it, `p5_listsep`). Defaults `$/`, `$"` and `$;` are defined in `p5_file_init`/`p5_string_init`;
  `$h{$a, $b}` joins the key with `$;`. `"$;"`/`"$,"` are not interpolated in strings.
- **In-place edit, `-n`/`-p`/`-i[ext]`, `select`, `system`/`readpipe`**: `$^I` (a lobby global; compile.c treats `$^X`-style caret variables
  except `$^H` as globals on assignment) makes `<>` (`p5_argv_read`, `lib/p5/p5file.c`) move each file to its backup
  (`bak.*` prefix, `*` = basename, no `*` = suffix, `*` alone = no backup), recreate it as `ARGVOUT` and `select` it.
  `select(FH)` sets the handle bare `print`/`say` write to (`p5_sel_out`); `select(undef,undef,undef,SECS)` sleeps.
  `system(CMD)` / `readpipe(CMD)` (one string, via `sh -c`) set `$?`; backticks and `qx` are not parsed yet. `unlink LIST` (up
  to 6 names), `$$`. `front/p2.c` takes perl style switch bundles: `-n`, `-p` (wrap the -e code or the script file in
  `while (<>) {..}` [`continue { print; }`]), `-i[ext]`, `-e code`/`-E code` (the code is not an @ARGV
  element; `-E` takes the code as the rest of the bundle or the next argv, perl
  semantics: `p2 -E -e CODE` makes `-e` the code). `P->flags` holds the exec mode (low 4 bits,
  `PN_EXEC_MODE`) and the syntax mode as a value in the next 2 bits (`PN_SYNTAX`, set with
  `PN_SET_SYNTAX`): `MODE_P2` = p5 (libp2's default, `potion_create`; also `-E` and `use p2`),
  `MODE_P6`, `MODE_STD`. Test the syntax with `PN_SYNTAX(P) == MODE_..`, never with a bit
  test or a range (core/potion.h).
  Also `-l[oct]` (chomp + `$\`), `-a`, `-F pat` (`@F`), `-0[oct|xHEX]` (`$/`), `-x[dir]`, backticks and `qx{}` (`readpipe`, list
  context in `@a = ..` through `readpipelist`), `my @a = <FH>` / `<>` / `` `cmd` `` (`p5_readline_all`). The switches of a script's `#!..perl -nal` line are applied
  (`p2_switches` in `front/p2.c`), a program is read from stdin (`p2 < file`, `p2 -`), `BEGIN` blocks of a -n/-p script are hoisted in front of
  the loop (the `__DATA__` text stays behind it), `*ARGV = *DATA` in a BEGIN block works (`$P5::DATA_ALIAS`), `$.` counts per handle (`<>` over all files).
  Missing: `qx'..'` (no
  interpolation), `-C`, `-s`, `END` inside -n/-p code, `eof` resets, a NUL in a string (`length` stops at it).
  `<FH>`/`<>`/`` `cmd` `` in any list context (join, map/grep/sort, foreach, call arguments, `($a, $b) = ..`) read all the
  records: `p5_listctx` renames the message to `p5readall`/`p5argvall`/`readpipelist`; `scalar(<FH>)` hides it in a block.
  `@b = @a` copies, `\@a` is one call argument
  (`p5refid`); `while (<>) {..} continue {..}` works (the loop variable is declared before the test).
- **`wantarray`** (only compiled when the source text mentions it, `p5_want_used`): a sub whose body reads it starts with
  `my $__wa = p5wantget()` (`p5_sub_proto`); the context comes from a global that the call site sets: `$x = f()` (scalar) and a
  bare statement `f();` (void) are wrapped in `p5wantend(p5want(CTX), CALL)` (`p5_want_wrap`, `p5_want_void`) — the scalar
  assignment wrap is unconditional (not gated on `p5_want_used`), so a sub that reads wantarray sees scalar there in every
  program; a list result of such a call is NOT counted (it stays the tuple, so `my $n = f()` for `sub f { return (1,2,3) }`
  is 3 now: see "List results of subs"). Every other
  call is a list call, also in places where perl has scalar context (`f() . "x"`, `if (f())`, `scalar(f())`, ternary conditions,
  args of a scalar call). A sub that does not use wantarray leaves the context set while it runs, so `return g()` inherits it
  (as perl does); an unrelated nested call in the arguments (`$x = f(g())`) sees it too. `@a = f()` wraps a scalar result as a list
  (`p5aslist`). A statement-level call that is the last statement of a sub (`sub w { g(); }`) is void, perl inherits the context.
  `($u) = LIST` / `my ($u) = f()` with a SINGLE target and a single call item on the right: the target gets the first element
  of a list result, the value itself otherwise (`p5firstel`, a lobby function in lib/p5/p5table.c — not a tuple vtable method,
  the value may be any type; the element-wise path of `p5_aasign`); test/p5/list-assign-single.t.
- **Fresh variable per assignment that creates it**: the first assignment of a local compiles to `OP_NEWLOCAL` (it replaces the
  local instead of writing through the box a closure took), so `for my $n (..) { push @s, sub { $n } }` closes over one `$n` per
  iteration. An assignment whose right side makes a closure keeps `OP_SETLOCAL` (a closure may capture the variable it is assigned
  to). The x86 and arm64 JITs implement it as a plain store; the ppc jit (no upvals at all) maps it to its setlocal.
- **`(EXPR)` is still parsed as a one-element list literal**; `p5_unparen` (`syn/syntax-p5.y`)
  unwraps it (also nested) as the rhs of a scalar assignment, a ternary or `if` condition, `return`
  and the operands of `== != <=> lt..`; the left operand of `|| && // or and` is in scalar context (`p5_lop_left`,
  `p5_defor`: a list literal is its last item, `@a` its count). Still a tuple: function args; a list literal as the
  right operand of `||` is a list only when the result is assigned to an array (`@c = 0 || (7, 8)`). A real fix needs scalar-vs-list
  context threading.
- **The object start map is on in every build** (`P2_GCMAP`, `M->birth_map`/`old_map`, one byte per 8 bytes,
  `pngc_sane_object` in core/gc.c): the conservative stack scan ignores words that are not the start
  of an object. Without it (release builds before) a stale word into a JIT code buffer passed the alignment and
  size check and was copied as a vtable (`cmp $0x25000c, (%rax)` in the code): op/append.t SIGBUS on FreeBSD,
  tie-scope.t on OpenBSD, depending on the heap layout. Cost: one byte store per allocation (noise in a benchmark).
- **Packages as classes** (lib/p5/p5oo.c): `package Foo;` / `package Foo { }` set the parse time
  package (`p5_pkg`, "" is main); `sub name` in it is defined as `Foo::name` and also registered
  by `p5defsub`; `bless REF, CLASS` gives the container (the tuple/table/closure itself) a new
  `uniq` and records the class under it (`p5_class_of`); a bare `bless REF` gets the parse time
  package as its class (`p5_pad_args`; `p5_runtime_pkg` is only the fallback of an undef class);
  `package NAME { BLOCK }` does not restore the previous package (residual);
  `package NAME VERSION;` sets `$NAME::VERSION` at parse time (`p5_pkg_version`, a run-time
  `$NAME::VERSION = V` statement appended to the pkgdecl — so a read *before* the declaration in
  source sees undef, unlike perl's compile-time set); the `pkgver = version | '' { $$ = PN_NIL }`
  rule is REQUIRED, not `v:version?` — the optional leaves a STALE slot when no version matches,
  and building the assignment from it corrupts the AST (repro: `use utf8` + a unicode-named sub +
  a later `package X;` drops the sub's args). The `version` module is p2's own (`p5_builtin_mods`: hashes with
  overloads; validation `p5verscan`, lib/p5/p5version.c, perl's prescan_version); `package NAME VERSION` checks a strict
  version (`p5_pkg_vercheck`) and makes `$VERSION` a version object when the module is loaded (else the text). A program
  whose `use overload` names cmp/eq/ne compiles `eq ne cmp` through `p5strop` (`p5_strcmp_ovl`).
  `$o->m(args)` is `$o.p5meth("m", (args))`:
  a blessed value or a registered package name resolves `m` depth first along `@ISA`
  (`our @ISA = ..`, `push @ISA`, `use parent/base` call `p5setisa`/`p5isapush`), anything else is
  the plain message send (`p5_call_method` fills the signature defaults, as OP_CALL does).
  `SUPER::m`, `can`, `isa`, `UNIVERSAL::isa`, `mro::get_linear_isa`, `__PACKAGE__`, `ref`.
  `our $x/@a/%h` in a package is the global `Foo::x` (`p5_vn`: later `$x` of that package, in
  strings too; only the first variable of an `our` statement, `our ($a, $b)` is not qualified).
  A bare `our @a;`/`our %h;` (no initializer) is a pure declaration: the container is created by
  the prologue (before any runtime tie) and never read or stored, so it has no observable effect on
  a tied variable; a bare `our $x;` is a plain no-op (a previous `@a = p5our(@a)` read/store clobbered
  a bare `our $x` with undef and was visible on a tied variable).
  A sub of a package may be called before its definition (`p5_prescan_subs` notes the names, the
  subs are hoisted by `p5_predeclare`); a call of a not yet known bareword stays a string.
  Identifiers: XID_Start/XID_Continue from `core/unicode.c` (`potion_uni_ident_len`, tables from
  libu8ident/rcc, `unicode_xid.h` generated from DerivedCoreProperties.txt) in all three grammars
  (`yy_uni` predicate); `potion_uni_ident_check` (TR39 mixed scripts/confusables) only warns:
  `p5_uni_warn`, `pn_uni_warn` (potion), `p6_uni_warn`. No NFC normalization of identifiers yet.
  Method `AUTOLOAD` (sets `$Pkg::AUTOLOAD`), `@Pkg::ISA` as a global array (also `@{"Pkg::ISA"}`, `push`),
  symbolic `@{"name"}`/`%{"name"}`/`&{"name"}(..)`/`&$name(..)` (through `p5callv`) and
  operator overloading of `+ - * / % ** ==` (an object on either side: NUM op OBJ calls the code swapped, `p5_ovl_swap` in p5number.c;
  `==` only for plain variable operands; `< <= > >=` through `numcmp_hook` (core/vm.c), `<=>` (`p5ncmp`), `neg`, `abs`, `.`
  (`p5concat`, also interpolation) are dispatched; `cmp`/`bool`/`x`/`+=`/`++` are not) are done.
  Function AUTOLOAD: a `NAME(..)` or `\&NAME` of a name no sub has, in a package with a `sub AUTOLOAD`, is defined at parse
  time as a native stub (`p5_autoload_call` in syn/syntax-p5.y, `p5autodef`/`p5_autoload_stub` in lib/p5/p5oo.c: lobby global
  and sub registry, `defined &NAME` stays false), which calls the sub if one got defined meanwhile, else AUTOLOAD with
  `$Pkg::AUTOLOAD` set; main's `$AUTOLOAD` is the global `$main::AUTOLOAD`. Open: a call without parentheses, a call of an
  unknown name without any AUTOLOAD returns undef instead of dying "Undefined subroutine": making every unknown `NAME(..)` a dying
  stub took roast5 from 447 to 388 files exiting 0, because builtins that some call forms miss (`push(x,3)`, `exists($^H{k})`,
  `tied($_[0])`, `local(*F)`, `chop(@a[0,1])`) and helpers the small test/p5/test.pl lacks (`run_multiple_progs`, `use_ok`,
  `warnings_like`) are such calls; fix those first.
  Missing: DESTROY (the gc has no refcounts), `local *glob`.
- **AST node mutation needs a write barrier**: grammar actions that assign
  `PN_SRC(node)->a[k] = ...` must follow with `PN_TOUCH(node)`; the node may have been
  promoted by a GC during the parse, and a young child behind an old parent goes stale
  (segfault in `potion_mark_major`, e.g. re/pat_special_cc.t).
- **References**: `\$x` is a real aliasing object (`lib/p5/p5ref.c`, `$$r`, `${$r}`, `$$r = v`,
  `+=`, `++`, `ref` SCALAR/REF); arrays/hashes/closures are their own references. `\[..]`/`\{..}`
  give ARRAY/HASH instead of REF; `$h{cb}->(..)`, `$a[0]->(..)`, `&{EXPR}(..)` call via `p5callv` (lib/p5/p5table.c; it hands the args to the VM directly because `potion_vm_proto`'s vararg heuristic replaces strings by the numeric @_ sentinel);
  `$$r++` as an expression yields the new value. `(0, @a, 3)`, `(%h)`, `(@$r)` flatten only for
  `@x = LIST` (`p5_flatten_multi`), print lists and `join`, not for call args or `return`. A list or hash held in a scalar stringifies as ARRAY(0x..)/HASH(0x..) (`p5_tostr`), so array values must be flattened at parse time (`p5_arrayish`).
- **BigInt (libtommath, `core/bigint.c`, type `PN_TBIGINT`, `struct PNBigInt`)**: every integer beyond
  the tagged 63-bit range (|n| >= 2**62) is a PNBigInt: sign, limb count and the `mp_digit` limbs inline
  in the GC object (no finalizer; operations view the limbs as a temporary `mp_int`, compute in a malloc'ed
  one and normalize the result: a tagged integer if it fits). Ordinary values never allocate one. libtommath
  (`3rd/libtommath/bn_*.c`, `LTM_ALL`) is part of libpotion/libp2; win64 uses 16-bit digits (`-DMP_16BIT`:
  mingw sets `__x86_64__` but `long` is 32 bit). The VM/JIT integer overflow (`PN_VM_MATH3`, `potion_x86_add`
  now a real `add`, since `lea` does not set OF) calls the number methods under `P2`; p5 (`lib/p5/p5number.c`)
  gives a bigint for results in perl's IV/UV range -2**63..2**64-1 (`~0`, `1<<63`, `hex("ffffffffffffffff")`,
  literals) and a double beyond (`p5_bigres`, perl compatible). `| & ^ ~ << >>` stay 64 bit (signed under `use
  integer`). Bytecode constants: tag 4 = decimal string. p6: integer literals beyond int64 are kept
  exact via a `PVIP_NODE_BIGINT` node (decimal text, `syn/pvip_node.c` strtoll-ERANGE path with
  `mp_read_radix`/`mp_toradix`); the translator (`syn/pvip_to_pn.c`) no longer truncates `->iv` to
  `(int)`. `lib/p6/p6core.c` re-registers `+ - * **` on the number vtables (`p6c_add/sub/mul/pow`,
  exact bigint for integer operands, never a UV clamp or a silent double; libp6 loads only in p6 mode
  so the p5 methods are untouched). `**` is right-associative and takes a signed exponent
  (`signed_exponent` in `syn/syntax-p6.y`; `2 ** -1` used to parse as WhateverCode). Missing:
  potion-level (non-P2) overflow still gives doubles, p6 `/` on bigints gives a double instead of a
  Rat, `int()`/`sqrt` of a bigint go through the double. `do { use integer; EXPR }`
  (and any block with `local`) returned the restored value instead of EXPR for non-`EXPR` last statements
  (`p5_is_value_ast`): fixed.
- **Stringification: `p5_tostr` (lib/p5/p5ref.c) is the one entry point** for turning a value into a
  string in p5 natives (undef is "", booleans 1/"", code refs CODE(0x..), objects their `string`
  method). New types and stringification hooks (overloaded "", tied scalars) go in its switch; never
  `potion_send(v, PN_string)` directly in lib/p5, and never add a `string` method to a core type.
- **References are only partly supported**: `{k=>v}` (anon hash, a table),
  `[..]` (a tuple), `$r->[i]`, `$h->{k}`, chains (`$n->{x}{y}`,
  `$n->{l}->[1]`), `$r->[i] = v` / `$h->{k} = v` (`elemchain`,
  `p5_elem_op`: reads send `at`, the last step of an assignment sends
  `put`), `exists`/`delete` on hash elements (also via `->`),
  `push`/`unshift @a, LIST`, `keys`/`values`, and `@$r`/`%$h`/`@{$r}`
  (the reference IS the tuple/table, so deref is the identity) work.
  Missing: `\@a`/`\%h`/`\$x` real reference values (`\@a` just yields the
  array), `++`/`.=` on elements (slices, slice assignment, `->@*`, `->%*`, `->$#*`,
  `->@[..]`, `->@{..}` work: `slicepair`, `p5sliceset`, `p5sliceof`), `$h->{k}->method`,
  `keys(%h)->length` (a method call on a paren-call result is a parse
  error). `my @a = <FH>` (list-context readline) fails to parse.

- **Coderef calls**: `$cb->(args)`, `$f->(1)->(2)`, `$h{cb}->()`, `f(..)->m`, `f(..)->[i]`/`->{k}` and
  `$cb->call(args)` (p2 only, `p5_meth` fallback) work.
- **`exists`/`delete $a[$i]`** work (`p5exists`/`p5delete`, `lib/p5/p5table.c`); an undef element
  counts as deleted when shrinking the tail, `exists` is only an index range check.
- **Statement modifiers** `for`/`foreach`, `while`, `until` work on
  expression and assignment statements (`p5_forlist`, `p5_while_mod`) and on
  bare calls (the `c:call l:listexprs` alternative guards the first argument
  against the modifier keywords, so `die if 0` is a modified die, not a bare
  call of a sub named `if`); a bare `/pat/` matches `$_`; `do {...} while` and
  a bare `print`/`say` (default `$_`) work.
  Gotcha: stmt alternatives are ordered; a modifier alternative must come
  BEFORE the plain `assigndecl sep?` one or that wins and the modifier is
  parsed as a separate statement.
- **Bare `;` is an empty statement** (`semi - sep?` in `stmt`, after the
  label-on-empty-statement rule): perl allows `;` as the first statement of
  a block/sub/loop body (`re/pat.t` has a block starting with two bare `;`).
  The `-` after the `;` is required — statements don't skip leading space, so
  without it `{ ; 1` failed while `{;1` parsed. (`-` also skipping a trailing
  `#` comment is correct here: after a `;` perl treats `#` as a comment.)
- **Attributes (p5):** `sub f :lvalue :Foo(x)`, `sub :method {..}`, `my $x :shared`, `my ($a, @b) :Bar`, `state $x :A`, `my Class $x :A`
  (`p5_attr_scan`/`p5_attr_list`/`p5_attr_decl` in syn/syntax-p5.y, runtime `p5_attrs_apply` in lib/p5/p5oo.c). The scanner follows
  toke.c and raises perl's compile errors itself ("Unterminated attribute parameter", "Invalid separator character", "Use of := for an
  empty attribute list is not allowed"). A declaration queues `p5attrcode`/`p5attrvar` (`p5_attr_pending`), the statement that contains
  it appends the call after itself (`p5_attr_flush`; named subs are hoisted, their attributes run in place); `sub :A {..}` is
  `p5attranon(CLOSURE, ..)`. Built-ins (CODE lvalue method const prototype(..), vars shared; `-x` removes) are recorded in `p5_attrtab`
  (keyed by the object; `bless` moves the entry, the uniq changes); the rest go to PKG->MODIFY_<TYPE>_ATTRIBUTES (also via UNIVERSAL's
  @ISA), what it returns or all of them without a handler die "Invalid TYPE attribute(s): a : b". `attributes::get`, `use attributes
  PKG, REF, LIST` (`p5attrimport`, the lvalue warnings). eval STRING compiles in the package of its site (`p5evalpkg`, `$P5::EVALPKG`).
  Open: a variable's handler gets undef instead of the reference (op/attrs.t Tloop tie), the attributes of a declared but undefined sub
  (`\&undefined` is undef in p2), the reserved-word warning, Attribute::Handlers (needs `%{"Pkg::"}` stash globs: op/attrhand.t),
  perl 5.44 drops `locked`/`unique` (op/attrs.t expects the old "deprecated").
- **Comma lists and ranges as statements** (switch.t): a multi-element
  comma list may end a BARE block without a semicolon (`{ 1; 2, 3 }`): the
  stmt alternative `k:sets (comma b:sets)+ &(- '}')` mirrors the
  `p5_lb_depth > 0` map/grep/sort one, because the bare-block stmt rule
  runs `p5_lb_zero()` (depth 0, hash-vs-block guess). A comma list may also
  end at a BAREWORD (`8, 9 when 2;` — postfix `when` in given blocks):
  `k:sets (comma b:sets)+` with no trailing sep (the bareword starts the
  next command statement, as `$l when 0;` already did); listed AFTER the
  `+ sep` variant so the shift wins where a `;` follows. `3 .. 5;` works as
  a void statement (`x:rangeonly sep?`): the action must be `$$ = x`, NOT
  `PN_AST(EXPR, x)` — rangeonly is already an EXPR and the double wrap
  segfaults in potion_source_asmb (op/smartmatch.t `eval "21..30"`).
  `given (E) BLOCK` is a once-loop over `$_ = E` (p5_forlist), `when (E) BLOCK` / `default BLOCK` are
  `if (COND) { BLOCK; next }` (`p5_when`): a comparison/match/defined/!/&&/|| E is the condition itself,
  anything else is `p5smartmatch($_, E)` (lib/p5/p5table.c, also `~~`). Open: postfix `X when C;` still
  parses as `X` plus a call `when(C)`, `continue` (fall through) in a when block, qr// values match as
  strings (p2 has no regex values), `given (@a)` iterates the array.
- **`goto LABEL`** (`__goto_NAME` / `__glabel_NAME` markers, `potion_goto_label`/`potion_goto_jump` in
  core/compile.c; the markers only exist when the source mentions `goto`, `p5_goto_used`): a jump inside
  one proto (sub, eval block and closures are separate protos); a label the proto does not have dies
  "Can't find label NAME" (perl searches the dynamic scope outwards). No computed `goto EXPR`.
- **`continue` blocks** (`while`/`until`/`foreach`: run at the loop test, so `next` runs them and `last` skips them;
  foreach: `p5_for_cont`) and **bare blocks with `last`/`next`** (a one-shot `while`, `p5_bare_block`) work.
- **`redo`** (plain and labeled) works for foreach/while/until/C-style for and labeled bare blocks
  (test/p5/redo.t): it jumps to the loop body start (`struct PNLoop.redo_at`, backpatched `rjmps`,
  same OP_JMP as last/next) — a foreach's body puts a `__redo` marker (no-op message, `p5_forlist`)
  after the loop-variable bind and index increment, so perl's "redo keeps the loop variable"
  semantics hold; a bare `redo` outside a loop dies at top level, is a no-op nested (like last/next).
- **Loop labels** (`OUTER: for ...`, `last OUTER`, `next OUTER`, `redo OUTER`) work for foreach/while/until/C-style for
  and for **labeled bare blocks** (a bare block that contains loop control is a one-shot `while`, so
  `FOO: { ... last FOO }` and nested `CATCH: { CATCHLOOP: { last CATCH } }` work, loopctl.t):
  the loop body starts with a `__label_NAME` marker message (`p5_label_stmt`) that core/compile.c turns
  into the loop's label; `break`/`continue` with a label argument jump out of the matching enclosing
  loop (`struct PNLoop.parent`).
  A C-style `for` runs its step at the loop test (first-iteration flag), so `next` does not skip it.
  A `last`/`next` whose target is not statically resolvable: perl resolves labels at run time against
  the dynamic loop stack (`sub f { last }` called from inside the loop leaves it, and `perl -c`
  accepts both), which a static compiler cannot follow the call graph for, so in p5 (`PN_SYNTAX(P) == MODE_P2`;
  core/compile.c, `#ifdef P2`-guarded: the .opic precompile builds compile.c without `-DP2`) it is:
  at the top level (`c_compile_depth == 1` in `potion_source_compile`, no caller and hence no dynamic
  loop possible) a bare one compiles to a run-time `die Can't "last" outside a loop block` (perl's
  message, rc=255); anywhere nested (sub/closure/eval) or named (`last TEST`) it compiles to a
  no-op — the flow continues where the loop would have been left (loopctl.t TEST40/41, [perl #113684]).
- **`use constant`** is a pre-parse text rewrite (`p5_expand_constants` in `syn/syntax-p5.y`, run after the heredoc expansion because
  the names must be known as subs with an empty prototype while the file is parsed): `use constant NAME => EXPR;`, the `{ A => 1, .. }`
  hash form (multi line, comments) and list values become `my $__cN = (EXPR); sub NAME() { $__cN }` (`my @__cN` / `@__cN` for a list)
  on the same lines, so the value is computed once in source order and line numbers are kept. `p5_noargsub` (names from the rewrite
  and from `sub NAME()` lines of the pre-scan) makes the parser give such a name no arguments (`A + B` is a sum, `CONST->[1]` a chain);
  `p5_listconsts` makes `(LISTCONST)` flatten. Limits: a `use constant` inside a string or a heredoc line is rewritten too,
  `+NAME => v` quotes nothing here (perl keeps the bareword).
- **lvalue subs** are a text rewrite too (`p5_expand_lvsubs`): for `sub NAME :lvalue { EXPR }` on one line with a
  variable or element EXPR, an lvalue use of NAME (`NAME = v`, `NAME() += 2`, `NAME()--`, `++NAME`) becomes EXPR; a
  plain call stays a call. Open: lvalue subs with arguments or several statements (op/sub_lval.t), `substr`/`local`
  lvalue returns.
- **List results of subs** (`p5listret`, `p5_is_listret`/`p5_flatlist` in `lib/p5/p5table.c`; `p5_return_items`,
  `p5_listret_last` in `syn/syntax-p5.y`): `return LIST` / `return @a` / a list valued last statement returns a copy of
  the list whose uniq is `P5_LISTUNIQ`, so it is told apart from an array reference (`[..]`, `\@a`, `return $r`).
  join, print, `@_` (`p5args`), `p5ext` (list literals with a sub call item: `p5_flatten_multi`), hashes from lists and
  foreach and sub call arguments (`p5_spread_call`) splice it; `@a = f()` (`p5aslist`) takes it over and unmarks it.
  In scalar context (`$n = f()`, `scalar(f())`, conditions, `defined(f())`, `f() // x`: `p5wantend`; strings and
  numbers: `p5_tostr`, `p5_numify`) a `(a, b)` list (`P5_LISTUNIQ_C`) is its last element, another list its count;
  `return;` and an empty sub body return the empty list (undef in scalar context). `map { [..] } LIST` is `p5mapr` (the block value is no list to flatten). `return %h` returns its pairs. `[f()]` splices it, `f() || x` / `f() && x`
  and `$a[0] = f()` are scalar context; `return $s =~ /(..)/` with a literal capturing pattern is a list result (`p5_is_capture_match`).
  Open: the arguments of natives, `f() + 1`.
- **p5 builtins** `lc uc reverse substr index rindex join sprintf` exist
  (`core/string.c`, byte oriented; `sprintf` is `p5_sprintf` in `lib/p5/p5string.c`: `%c %s %d %i %u %o %x %X %b %B %e %f %g`,
  flags, `*` width/precision, `%N$`, `%vd`, any number of arguments (the parser packs more than six into one tuple), no
  length limit; the vector flag with a custom join `%*vd` and `%n` are missing). `$s x= N` and `3 x 2` work, `<<~TAG`
  heredocs strip the common indentation (`p5_find_heredoc` / `p5_write_heredoc`). Natives with
  optional parameters read GARBAGE for omitted ones, so calls to
  substr/index/rindex/join/sprintf are padded with undef to full arity at
  parse time (`p5_pad_args`); add new optional-arg natives to that table.
  Still missing: `uc`/`lc` on non-ASCII, `wantarray`.
- **`$s++` magic increment** (`p5inc` in `lib/p5/p5number.c`, registered in
  `p5_number_init` on the number vtables AND the string/nil/bool vtables): a
  value matching `^[A-Za-z]*[0-9]*$` (non-empty, letters then digits) is
  incremented as a string — perl's `sv_inc`, carry from the last char, digit
  `9`→`0`+carry, letter `z`→`a`/`Z`→`A` (26, not 25) +carry, carry-out grows
  the string; anything else is numeric `+1` (through `p5_numify`, so `"123abc"`→124,
  `"9z"`→10, `""`→1). `--` is always numeric. Postfix yields the OLD value, prefix
  the new. `$s++` as a statement and as an expression work; `++$s` and `++($x = E)`
  desugar to `e = e.p5inc()` (`p5_pinc`/`p5_pinc_send` in `syn/syntax-p5.y`), the
  postfix `$s++` keeps the `AST_INC` node and `case AST_INC:` in `core/compile.c`
  calls `p5inc` on the old value for the +1 delta only (not in p6). `+`/`-`
  are never magic (`"az" + 1` = 1). Test: `test/p5/magic-inc.t`. Element forms `$h{k}++` / `++$a[i]` / `$r->{k}++`
  use the magic too (`p5_elem_incdec`: the postfix old value lives in a temporary `$__eincN`,
  undef gives 0). Still numeric (open): `$#a++`, the REPL sess-var path (`p5_sess_var`), and
  the `${EXPR}++`/`dscalar` forms. The numeric fallback inherits p2's separate
  pre-existing `"0x…"…` hex-numify gap (`"0x1F"++` = 32 here, 1 in perl).
- **String bitwise `&`/`|`/`^`** (`p5_strbit` in `lib/p5/p5number.c`, the
  `p5_bor`/`p5_band`/`p5_bxor` lobby natives take a string branch when BOTH
  operands are `PN_IS_STR`): byte-wise, `&` over the MINIMUM operand length,
  `|`/`^` over the MAXIMUM, the shorter operand NUL-padded (a perl quirk:
  `"abc"&"x"` is 1 byte, `"ab"|"xyz"` is 3). An operand that is a number (or a
  boolean) makes it numeric; otherwise undef is "" and a reference its stringification (`p5_bit_str`). A numeric operand or a value
  already used as a number stays on the numeric path (`"7" & 11` = 3).
  `~`/`<<`/`>>` are untouched (numeric). Test: `test/p5/bitwise.t`. Still open:
  `~` on a string (byte-wise NOT) and any result carrying a lone high byte
  `0x80`-`0xbf` (invalid UTF-8, see the chr/length bullet below).
- **`chr()`/`length`/`ord`/`size` are UTF-8 consistent** (`potion_int_chr` in
  core/number.c, `potion_str_length`/`potion_str_size` in core/string.c).
  `chr(N)` for N >= 0x80 is the character U+N, UTF-8 encoded (N 0x80-0xff is
  the 2-byte form, matching the parser's `\xNN` escape, which always UTF-8
  encoded the codepoint). Before, N 0x80-0xff was a lone continuation byte
  (invalid UTF-8), so `length(chr(0x80))` was 0 (perl: 1) and `ord(chr(0x9e))`
  was 0 (perl: 158). `length` now walks the bytes: a valid UTF-8 sequence is
  one character, an invalid one (lone high byte, truncated, overlong) is a
  byte string and returns its byte count (deterministic, no more strlen()
  past-the-buffer UB). `size` is the new byte-count method (length = chars,
  size = bytes; `chr(0x9e)` is 1 char / 2 bytes). Plain potion (test.pn)
  keeps its byte `chr` (the UTF-8 branch is `#ifdef P2`). Tests:
  `test/p5/chr-length.t` (perl cross-check), `test/p5/str-size.t` (p2-only).
  Still open: `~` on a string and high-byte bitwise results that are lone
  continuation bytes (invalid UTF-8) — p2 has no utf8 flag to keep a byte
  string distinct from a UTF-8 string, so such results can't be fully
  represented (length falls back to the byte count, which is at least right).
  `utf8::encode/decode` (in place, `p5_utf8_inplace`) model an octet string as the characters U+00..U+FF, one per
  octet; `utf8::is_utf8` is true only for a character beyond U+FF, `upgrade` returns the UTF-8 octet count
  (`lib/p5/p5string.c`). Open: perl's flag-dependent cases (re/subst.t "string isn't initially utf8").
- **`map`/`grep`/`sort BLOCK LIST`** and `sort LIST` work (`p5map`/`p5grep`/
  `p5sort` tuple methods in `lib/p5/p5table.c`; the block reads the lobby
  globals `$_`, `$a`, `$b`, pre-created at init; sort restores `$a`/`$b`; an assignment or `++` of `$a`/`$b` without `my`
  is the global in p5 mode, also in subs and closures: core/compile.c AST_ASSIGN/AST_INC). `map`/`grep EXPR, LIST` and
  `sort NAME|$ref LIST` work (the expression / call becomes the block). Missing: list-context
  `scalar(@a)`, nested `$_` aliasing (assignments to `$_` do not write
  back).
- **`scalar(@a)`, `ref`, `ucfirst`, `lcfirst`** exist. `[..]` is
  `LIST->clone` so a one-element `[x]` is not unwrapped by `p5_unparen`.
  `$a[0]->[1]` / `$h{k}->{j}` work. Missing: `exists`/`delete` on array
  elements.
- **C-style `for (init; cond; step)`** is desugared to `{ init; while (cond)
  { body; step } }` (`p5_cfor`): `next` skips the step (jumps to the test).
  Gotcha for grammar authors: an optional `x:rule?` that does not match
  leaves the previous match's value in greg's slot (fixed three times now:
  anonsub, cfor; use an explicit `'' { $$ = PN_NIL }` alternative).
- **Prototypes: only the `$` slots act** (`p5_proto_ctx`, `syn/syntax-p5.y`): the pre-scan notes `sub NAME (PROTO)`
  at a line start (`p5_note_proto`, no identifiers: `($x)` is a signature), a call of the name scalarizes the
  arguments of its `$` slots with `p5_scalar_of` before the rest go to list context. Open: `\@`/`\[$@]`/`+`/`*`
  slots, a sub defined later in another file, `&` other than the block call. test/p5/test.pl has perl's
  prototypes (`is ($$@)`, ..) except `isa_ok`/`object_ok`, which forward `@_` (a `$$` slot would count it).
  op/stat.t 102 and op/tiehandle.t 23 failed once `ok(@list)` counted: `stat *F{IO}` and tied handles.
- **`eval STRING` sees the lexicals of its site** (`p5_evalstr_ast` in `syn/syntax-p5.y` passes the visible `my`
  names, registry `p5_lex_names`, and a reference to each; `p5_evlex_bind` in `lib/p5/p5eval.c` binds every name the
  string mentions to the lobby global `$REPL::x` while it runs and lists them in `$P2::evlex`, which `p5_vn` maps
  like the `p2 -d` variables; scalars are stored back after the eval, also after a die). The file level variables of
  a main program with an eval STRING (no `my`, outside subs: `p5_mainvars`, recorded by `p5_vn`) exist from its start
  and are registered with references (`p5evglobals`): the string binds them after the site lexicals; a nested eval
  stores the running ones' copies back first (`p5_evlex_flush`). `$main::x` / `$::x` in the string is the program's
  `$x`; a package variable `$Pkg::x` is a lobby global everywhere (an assignment or `++` of a scalar named with `::`
  that is no local compiles to `OP_GLOBAL`, core/compile.c AST_ASSIGN/AST_INC). Open: `our` variables at the top level and the
  variables of required files are not registered; a closure the string returns writes `$REPL::x` after the eval
  ended, not the program's `$x` (`eval q{sub { $::w = 5 }}`, also `$main::x` in Benchmark code strings); a `my $x` in the string shadows the site's
  `$x` for the whole string, not only its block. BEGIN blocks see the file's lexicals the same way
  (`p5_begin_lexicals`: `$REPL::__bg_x` globals, copied back by `p5begcopy` unless the run time declaration gave a
  value). A main package
  variable a BEGIN block assigns (`BEGIN { $::n = 4 }`, not the block's own `my`s, not ALLCAPS ones) gets the value at the
  start of its program (`p5_bg_globs`, emitted by the viv prologue of the same parse depth), so a use above the block sees it.
- **`eval`/`die`:** `eval { BLOCK }` (setjmp frame in `potion_p5_eval`,
  `core/objmodel.c`) returns the block value; `die`/`warn` are lobby
  methods, `$@` is a lobby global; an uncaught `die` exits with `$!` (errno), else `$? >> 8`, else 255, like perl (`p5_ival`). `die`/`warn` without a trailing newline say ` at FILE line N.` (the line of the statement: a statement that mentions them
  starts with `p5setloc`, `p5_with_loc`), then `, <NAME> line M` while the last handle read has `$.` > 0 (`p5_lastfh_suffix`,
  the name from the open target: `FH`, `$fh`, `$a[...]`, `$h{...}`, `p5fhlabel`; `close` resets it). Divergence: a lexical handle
  is never closed by its scope end (no refcounts), so its suffix stays where perl has none (`chunk N` while `$/` is not "\n"). An `eval "string"` with a
  COMPILE error (parse ok, the compiler rejected the AST) sets `$@` too: `potion_syntax_error`
  calls the `P->syntax_error_hook` field before the fatal exit, `p5_syntax_error_hook` (p5eval.c,
  registered in `p5_eval_init`) longjmps to the eval frame with the message in `$@`; outside an
  eval the hook is not reached and the exit is unchanged. `$SIG{__WARN__}` / `$SIG{__DIE__}` code refs are called by
  `p5_warn` / `p5_die` (`p5_sig_call`, `lib/p5/p5eval.c`; off while the handler runs, a die in it unwinds to the eval and
  resets that); `%SIG` is a lobby global like `%ENV` (`p5_tied_name`, `p5envinit` defines it), `local $SIG{k}` and
  `local ($x, $SIG{k}) = ..` restore it. `die REF` / `die OBJECT` set `$@` to the value (`p5_dieref`, no position text; `"$@->{k}"` interpolates, `dqerr`),
  `die LIST` / `warn LIST` join their items (`p5_pad_args`). Missing: real signals (`kill`, `$SIG{ALRM}` outside the alarm check points), `$SIG{__DIE__}` for a
  die inside an `eval STRING` compile error.
  `localtime` / `gmtime` (`lib/p5/p5number.c`): the string by default, the 9 element list in list contexts (`p5_listctx` renames
  the message to `p5localtimel`, `scalar(..)` to `p5localtimes`); an out of range time is undef. No `strftime`/`POSIX`.
- **`state $x [= EXPR]` / `state @a` / `state %h`** (not `state ($a, $b)`): the name maps to the global `$__st_N_x` until the end
  of the block (`p5_state_decl`, `p5_vn` consults `p5_state_keys`), declared at the top of the program by the
  viv prologue, initialised once by a flag `$__si_N`.
- **`local $x` / `our`:** `local $x [= e]` on a plain scalar is saved in a
  temporary at block start and restored after the block's last statement
  and before a `return` (`p5_local_blockend`, nested ones: `p5_lret_cb`); `die` and loop
  `last`/`next` skip the restore. `local @a`/`%h` (with or without `= LIST`) work, saved as a clone; `local $h{k}`/`$a[i]` save `(existed, value)` (`p5lsave`/`p5lrestore`) at the block start; `local $r->{a}{b} [= v]` (`p5_local_chain`) pushes the element on a run time stack (`p5lpush`, back to the mark at the block end, `p5lpop`, or when an eval catches a die); `local $_` works. `our $x`/`@a`/`%h` are plain
  lobby globals (no package namespaces).
- **`each` / `keys` / `values`** (`lib/p5/p5table.c`; `p5_each_scalar` / `p5_special_cond` / `p5_bare_unary` in
  `syn/syntax-p5.y`): `each %h` yields the pair in list context, the key (array: the index) in scalar context —
  the parser appends the `p5eachk` native to the chain in scalar contexts (scalar-assignment RHS, `p5_cond`
  conditions, and the RHS of an assignment inside a condition). `while (each %h)` / `while (each %h) BLOCK` /
  `if` / `until` terminate: the condition of `while (COND) BLOCK` / `if (COND) BLOCK` / `UNTIL` is in scalar
  context, `p5_special_cond` scalarizes a one-item condition list through `p5_cond` (`@a` → its length,
  `()` → undef, `keys %h` → the count, `each %h` → the key); `foreach` / `for` are not touched (their list is
  the iterated list). `keys %h` / `values %h` also reset the each iterator of the hash (perl semantics; libp5
  overrides the core table `keys` / `values` with `p5_keys` / `p5_values`, a tied hash keeps its own vtable's
  TIEHASH FIRSTKEY/NEXTKEY). A bare `each` / `keys` / `values` with no operand dies with
  "Not enough arguments for X"; the other named unary operators still operate on `$_`, `shift` / `pop` on `@_`.
  `while ($k = each %h)` / `for (; $k = each @a ;)` (scalar target, assignment condition): `p5_cond`
  scalarizes the rhs AND wraps the condition in `defined(...)` (perl peephole, verified via B::Deparse:
  `while (defined($k = each @array))`), so index 0 still iterates; a list target `($k, $v) = each` keeps
  the count condition (no wrap). An exhausted array iterator restarts at 0 on the next call (perl does
  the same, 5.44); the C-style `for(;;)` test goes through `p5_cond` like `while`'s (`cforstmt`).
  op/each.t: 39/57 (A/B verified unchanged by the defined-wrap); the rest are `keys %h = LIST` (resize),
  the deprecated bareword `keys(hash)` / `each(h)` forms, `scalar %h` "N/M" bucket stats, and UTF-8 /
  EBCDIC hash-key semantics. op/each_array.t exits 0 (the for-each hang is gone; remaining `not ok`
  lines are iterator-state-on-modification/local gaps).
- **Exit-0 status (2026-11-02):** 383 of 482 files exit 0 (383 of 462
  in-scope; `uni/` 11 + `porting/` 9 = 20 are out of scope). Strict exit-0
  sweep: `timeout 40`, `xargs -P 4` (see the command block below); a handful
  flap under parallel load — verify a dropped file standalone before calling
  a regression (re/regexp_qr_embed_thr.t is a known flaky GC segfault, ~1 of
  5 runs; op/defins.t is fixed — rc=0 in 25/25 standalone/moderate-load runs
  — but segfaulted in 3/3 full `-P 4` sweeps and 0/6 under 3x load. Chase it
  with the CI gdb technique (parallel load + `gdb -batch -ex run -ex bt`,
  looping on a runner where it reproduces), same class as io/fs.t. NOTE:
  standalone `P2_GCSTRESS` (N=1..13, many runs) and 40 gdb-loop iterations
  under 3-filler load did NOT reproduce it this machine (0 crashes), so it is
  machine/load-state-dependent (like the gc_test_alloc1 flake) — do not
  expect P2_GCSTRESS alone to trigger it).
  **This session (op/defins.t + op/glob.t hang chain, see the element/iterator
  assignment-value bullet):** defins.t and glob.t both 124→0 standalone; the
  tie.t regression from the `p5put` work (`delete $r->{k}` as a store of
  undef) is fixed and test/p5/tie.t passes again.
  **This session (op/reset.t hang, 124→0):** `require threads` / `use
  threads` / `use threads::shared` now die "This Perl not built to support
  threads" (a Perl without ithreads) via `p5_modname_stmt` in syn/syntax-p5.y,
  so reset.t's `eval {require threads; 1} or skip "No threads", 4` guard goes
  false and the file skips the 4 threads tests (the SKIP-block exit already
  worked — see the test.pl bullet); the other bareword modules stay no-ops.
  `skip_all_without_config` gained the unconditional-skip helper in
  test/p5/test.pl (op/getppid.t 255→0; the threads files keep skipping).
  **This session (op/oct.t, rc=1→0):** the `hex`/`bin` literal rules
  (syn/syntax-p5.y) required the first character after `0x`/`0b` to be a
  digit, so a leading digit-separator underscore (`0x_1234`, `0b_101`)
  failed to parse (an "Couldn't parse all statements" error, the position
  reported at the start of the enclosing list). Both now allow `('_')*`
  before the first digit — `p5_num_clean` already strips the '_' and
  `p5_int_lit` runs strtoull in base 2/16, so the value is unchanged.
  **This session (re/pat.t bucket + op/stat.t):** the four `re/pat*.t` regex
  gaps that blocked re/pat.t (the bucket's hardest file, now rc=0) and
  re/reg_email.t (now rc=0): (1) `/o /u /a /d` match flags accepted as
  byte-oriented no-ops (dropped in `p5_regexp` before `p5_regexp1`'s trailing
  i/m/s/x scan, which stopped at any other byte — `/pat/iu` used to lose the
  `i`); (2) brace-delimited regex bodies accept `[..]` char classes
  (`rxn_p0` gained the `'[' ( '\\' . | '^' | !']' . )* ']'` alternative, so
  `[^{}]`/`[{]` are literal body text — unblocked re/pat.t's Brackets block);
  (3) `qr` and the `=~`/`!~` context take a space before the delimiter
  (`rxkwsp = ( ' ' | '\t' )*` — NOT greg's `-`, which is `(space|comment)*`
  and swallows a `#` delimiter as a comment, breaking `=~ m#z#`); (4) a bare
  `;` is an empty statement (`semi - sep?` in `stmt`). **Regression found +
  fixed:** the space form on the *bare* `m`/`s` broke `-s \*F` / `-m \*F`
  filetests (`minus` in `power` eats the `-`, then `s \*F` matched
  `s`+space+a backslash body, eating a huge span — regressed op/stat.t).
  Fix: bare `m`/`s` use no-space rules (`rxm_ns`/`rxs_ns`/`regexp_ns`); `qr`
  and `=~ m/s` keep the space form. No bare `m /pat/` / `s /pat/` space form
  is used anywhere in-scope. The remaining `re/pat_{advanced,re_eval,rt_report,psycho}.t`
  are blocked by regex-*eval* features (`\C`, `(?{ })`, `(??{ })`,
  `use re "eval"`) — structurally hard on the byte-oriented PCRE backend
  (exception candidates).
  Added prior round: every `block` accepts a trailing comma list
  (`p5_lb`/`p5_lb_depth`, the bare-statement form keeps it off so
  `sub { { a => 1 } }` stays an anonymous hash); `local $h{k} OP= v`
  (`p5_local_opassign`); `++my $x` / `--my $x` / `++state $x` / `++our $x` /
  `++($x = EXPR)` / `++@a` (prefix increment returns an `EXPR(ASSIGN)`, so
  it is valid as a list element or call argument — this was the root
  cause of the old "flaky GC crash" of comp/fold.t, io/fs.t, op/each.t);
  `s///r`; `a // b` evaluates `a` once (`$__dorN` temp); `qr=PAT=`/`m=PAT=`
  (rxm_d15); an element read as a match pattern (`=~ $a[0]`, `=~ $h{re}`,
  `=~ $_[0]`); `qw<...>` balances nested `<`/`>` (`qwa_inner`); `untie $x`
  removes x from the tied-name list at parse time (a `local $_` after a
  `tie $_` in an earlier block used to crash `p5_local_blockend`, which
  also fixed the rc=139 of op/local.t, op/localref.t, op/leaky-magic.t —
  all three now fail later on genuinely missing features); `tr///` octal
  and hex escapes; `!~ tr///` / `!~ s///`; prototypes may contain
  `\[$@%&*]`; `(LIST)[N]->{k}`; `() = ("abc") =~ /(.)/` and a parenthesized
  match subject; sub/do bodies accept a trailing comma; numeric variable
  names (`@4`, `$4[0]`, `%4`, `d46e202`) and `$#{N}` symbol-table elements;
  chained list assignment with a declared middle lvalue (`local (@a) =
  local (@b) = LIST`, `my`/`our` variants, `010a3ec`); `\&{"name"}` code
  references (`p5subref`, native in lib/p5/p5oo.c — op/attrs.t's
  bug#66970 block now parses; the file still fails later on `<<'EOT'`
  heredocs).
  The remaining 99 non-exit-0 files (20 in `uni/`/`porting/`, out of
  scope; 79 in-scope): parse errors on exotic
  constructs (sub prototypes `($$)` in eval strings, `state sub` lexsubs,
  `package NAME { ... }` with `use overload` inside, `$ {$CX}` spaced
  sigils, `-a.. -z` file tests with an explicit argument, `$-{a}` negative
  sigils, 4+-way chained `my (%a) = my (%b) = ...`, `backtick<<END`
  heredocs) and runtime gaps. New gaps found this round (all deep, not
  attempted): **autovivification on a store is done** (`p5_elem_store`: `$r->{a}{b} = v`,
  `$h{a}[2]++`, `$c{$k}{n} += 1`, `push @{$h{k}}, ..`, list targets; every missing container on the way is made by
  `E //= {}` / `E //= []`; the kind of each step comes from `elemkey`, which marks `[i]` keys with `p5ixmark`
  (stripped by `p5_elem_op0`) and registers the `at` node in `p5_arrsteps`, a rooted tuple searched by identity.
  Reads still do not vivify (perl vivifies the intermediate containers of a nested read too); `++my $x->{foo}`
  of op/my.t is not covered); **`our $x;` in a sub
  is the global** now (`p5_our_decl` declares the scalar in the viv prologue when it was not seen before; the other
  direction, a top-level `our $x` read by a later `our $x` in a sub, always worked through the upvalue; two subs that
  use `our $x` without any top-level declaration share one variable only through that prologue entry); **list assignment as an expression
  item** (`map $_//'u', (%h,$x) = LIST`, `($a,@b[0..2],$c) = LIST`,
  `("const", my $x) ||= 1`); `<pkg::HANDLE>` readline (a package handle
  name after `<`). Two real runtime HANGS (rc=124 serially, not load
  flakes): **re/qr.t** — a C-style `for (init; $' && /re/ && ($x++); )`
  where `$'` (post-match) and `/re/` on `$_` never make the condition
  false, because p2 lacks perl's per-regex match-position state;
  **op/sigdispatch.t** — `alarm 2` then `1 while 1` in an eval, which
  needs a `$SIG{ALRM}` handler to interrupt the loop: `alarm` (lib/p5/p5eval.c) only notes the signal, and
  `p5_sig_dispatch` runs `$SIG{ALRM}` where a native checks it (an interrupted read of a handle, `time`, `sleep`,
  `system`), not in a VM loop. Both are deep feature gaps, not single fixes.
  Fixed this round: op/defins.t and op/glob.t (the
  element/iterator assignment-value bullet above) and `op/reset.t` (was
  a real runtime hang, 120s serially: `require threads` returned success
  instead of dying, so the threads SKIP block never skipped and ran
  `fresh_perl_is` ×4 with hanging child programs; now `require`/`use` of
  `threads` / `threads::shared` dies with perl's "This Perl not built to
  support threads" — p2 is a Perl without thread support, like a Perl
  built without ithreads — and the SKIP block skips its 4 tests; the
  other threads files exit `1..0 # SKIP` via the new
  `skip_all_without_config` in test/p5/test.pl, see the test.pl bullet;
  `op/each_array.t` was fixed earlier — the `for (; $k = each @a ;)`
  test goes through `p5_cond`, see the each bullet above);
  **typeglob IO slot via a glob-ref**
  (`$io = *{$io}{IO};` — blocks op/filetest.t); and the `re/pat_*` family
  is blocked by regex-eval (`\C`, `(?{ })`, `(??{ })`, `use re "eval"`).
  The old 5 segfaults are fixed except a rare residual
  GC crash in io/fs.t (~1 of 8 runs, `P2_GCSTRESS` build to chase).
  Use the
  TAP-scanner + stderr-bucketing approach above (bucket by the `before text
  "..."` prefix) to find the next highest-frequency one rather than guessing.
  `no warnings 'cat'` / `use warnings 'cat'` / `no strict "refs"` all work
  in isolation — when a file reports one of those as the error site, the
  real error is an earlier segment (context-issue bisector needed).
- `python3 test/sweep5.py` (TAP-aware, strict `ok` count) is lower than the
  exit-0 count because a file that prints `not ok` still exits 0 → passes.
  The remaining 99 non-exit-0 files (79 in-scope) are a mix of parse errors on exotic
  constructs (sub prototypes `($$)` in eval strings, `state sub` lexsubs,
  `use overload` with sub args, 50-level nested braces, 1300-line sub
  blocks, nested heredocs in evals, fullwidth-unicode method calls,
  `("const", $x) ||= 1;` comma-lvalue assignment, slice-in-list-assignment
  `($a,@b[0..2],$c) = LIST`) and runtime
  gaps (`bless` without class arg defaults to `main` instead of the
  enclosing method's package; `tie`+FETCH; `VERSION` method;
  `eval STRING` syntax detection; `$SIG{__DIE__}` EOF handling;
  `last`/`next` with block labels instead of loop labels).
  **Bisected this round (all deep, each a distinct feature — no single fix):**
  the six `rc=2 "Assignment to illegal variable"` files have different
  triggers: op/range.t `($a,@bcd[0..2],$e) = LIST` (slice in a list-assign
  LHS — the compiler's `AST_EXPR`-as-list-LHS path can't split the RHS for
  the slice); op/list.t `("const", my $x) ||= 1` (const element in a list
  LHS with `||=`); op/localref.t `local %{"aa"}` (a `local` on a
  hash with a *computed* name — the local save/restore only records static
  names; `local %{$x}` compiles but silently no-ops, `local %aa` works);
  mro/method_caching.t `sub { ${MCTest::Base::}{foo} = sub {..} }` (nested
  sub, package-stash-element assign); op/filetest.t (un-bisected, the
  brace bisector trips on braces in strings). `my ($t) //= 3` / `state ($t)
  //= 3` (list LHS with `//=`/`||=`) compile but silently no-op (print
  nothing where perl prints `3 4`) — same gap class as op/list.t's `||=`.
  op/hashassign.t `$_++ foreach %h = LIST` (modifier form; the block form
  `for %h = LIST {}` is itself a perl syntax error, so only the modifier
  needs a rule + assign-then-iterate-alias semantics). op/lc.t has raw
  non-UTF-8 bytes (0xDF) in double-quoted strings (locale test). op/my.t
  `++my $x->{foo}` (autovivification of an undef `my` container).
  `my $x OP= v` (statement form, scalar, `// || && + - * / % ** . | ^ &`) works (`myopassign`, also `my ($a) //= 3` and as a list item `(my $x //= 3)`). A bare assignment inside a parenthesized
  term (`($x = 5);`, `(f(), $z //= 1)`) used to be a table entry for the compiler (the variable was never assigned): `plist` wraps it
  in an EXPR (`p5_list_assigns`; call arguments keep `list`, there a bare ASSIGN is a named argument; list targets
  `(($a,$b) = ..)` are left alone). A lobby hash element (`$ENV{k}`, `$SIG{k}`) in a list assignment target goes through `put`
  (`p5_aa_asg`).
  All common grammar constructs are now exhausted — the remaining files
  each require a full feature implementation or deep parser-state debugging.
  The 5 segfaults (op/each.t, op/local.t, op/localref.t, op/leaky-magic.t,
  comp/fold.t — all flaky, pass serially) and 3 timeouts (io/openpid.t,
  op/alarm.t — pass at 20s, op/pwent.t) are the most
  pressing non-deterministic ones. Use the
  TAP-scanner + stderr-bucketing approach above (bucket by the `before text
  "..."` prefix) to find the next highest-frequency one rather than guessing.
  `no warnings 'cat'` / `use warnings 'cat'` / `no strict "refs"` all work
  in isolation — when a file reports one of those as the error site, the
  real error is an earlier segment (context-issue bisector needed).

- Support PNSyntax objects, the state of a compiled and shared syntax.y greg file.
  A syntax should be extendable by user-defined macros (not evaluating its args),
  which override functions in the syntax order.
  See cperl:pod/perlcperl/pod:Macros and cperl:t/comp/macro.t for p5.
  The syntax should also be mapped to P6Grammar (ie p6 grammar) objects,
  which need to create .y files, and auto-compiled to a shared lib.
  See https://docs.raku.org/language/grammars

- **compile/c backend** (`core/compile-c.c`, `core/compile-c.h`, `lib/potion/compile/c.pn`): `--compile=c` emits one C
  function per Proto (labels + gotos, array ABI `PN_C_F`, stored in `PNProto.cfunc`, closures use `potion_c_proto`) and rebuilds
  the proto metadata at startup; no VM/JIT runs the code. `main` unless `-DPOTION_MODULE`; `-DPOTION_MODULE_NAME=X` renames
  `Potion_Init_X`; exported `potion_compiled_run`. Test: `make test.compile-c`. Open: `exe` backend (no automatic cc call),
  `OP_TAILCALL`, constants other than ints/strings/doubles/bigints/tuples fail the emit, C protos cannot be dumped as bytecode,
  `callcc` continuations and the `-d` debugger do not see compiled frames, p5 `p5callv` packs >12 args only for `$__a0` subs.

- **perl XS modules** (`lib/p5/ExtUtils-ParseXS`, `lib/p5/p5xs.c`): `perl lib/p5/ExtUtils-ParseXS/bin/p2xs [-o blib] DIST-DIR|X.xs`
  converts with our ExtUtils::ParseXS (runs under the system perl, xsubpp-shaped C), compiles it with `-DP2` against the perl API
  emulation `p2xs/p2xs.h` (+ `p2xs.c`, compiled into every module, hidden visibility) and libp2 into
  `blib/arch/auto/Mod/Name/Name.so`; `XSLoader::load` / `DynaLoader::bootstrap` (natives in libp5) dlopen it and call
  `p2xs_init(P, boot_Mod__Name)`. `make test.xs` (`test/xs.sh`, skips on Windows / without perl) builds test/xs/{XSTest,
  MIME-Base64, Digest-MD5}. `tools/gen-perlapi.pl CORE-DIR` regenerates `p2xs_vars.[ch]` (every PL_ variable p2xs.h lacks, a
  zero global) and `ExtUtils/ParseXS/PerlAPI.pm` (perl 5.42's API names: the converter reports what a module uses that
  p2xs lacks). Design: an XSUB is a native with 12 optional parameters defaulting to PN_P5NOARG (`items` = the count up to
  the sentinel); SVs are malloc'ed and refcounted, p2 aggregates/code/handles are reached through a GC rooted registry slot,
  a blessed or magic referent is a `P2XS::Box` object (2 integer ivars: tag, SV pointer; never freed, no DESTROY); a croak
  longjmps to the trampoline, which cleans up and dies in p2. Module loading in the parser: `use`/`require Module` inline
  Module.pm from @INC once per program (`p5_use_module`; p2 cannot parse it: a warning and the no-op, `p5_soft_parse`),
  then `p5import(..)` (Exporter semantics, subs only, lib/p5/p5oo.c); a module whose source calls
  XSLoader::load is booted at parse time (`p5_xs_preload`) so its XSUB names are known: calls in the package are qualified,
  `\&Pkg::xsub` and >12 argument calls go through `p5subref` (an XSUB is a lobby global, its bare message would call it).
  XSUB prototypes (`PROTOTYPE:`/`newXSproto`) are recorded in `%P5::PROTO` by `p2xs_newXS` (so `prototype(\&f)` works) and
  the parser knows them while the program is parsed: `p5_prescan_subs` boots every `use Uppercase::Module` that calls
  XSLoader (`p5_prescan_use_xs`), notes the `$` prototypes of its XSUBs and of the `sub NAME ($)` of its .pm, also under
  the unqualified exported name (`NFC $x eq $y` is `NFC($x) eq $y`; Unicode::Normalize t/proto.t, test/xs/xstest.t).
  Unicode::Normalize (out of tree, a copy of ~/Perl/Unicode-Normalize built with p2xs, `p2 -Iblib/lib -Iblib/arch t/X.t`;
  -Mblib does not set @INC in p2) passes all its tests.
  Open: more than 12 arguments only through p5callv (method calls, code refs, qualified calls of XSUBs known at parse time),
  a JIT call site compiled before any XS module was known pads with nil (8 slots, a trailing undef counts as missing);
  arguments are copies (modifying `ST(i)` writes back only for array/hash elements, globals and scalar references; growing
  a caller's array makes a new tuple the caller does not see); a byte string result with bytes >= 0x80 is latin-1
  characters (UTF-8), so it is not `eq` to p2's raw-byte `pack("H*")` (Digest-MD5 t/md5-aaa.t); `PerlIO_read` reads the fd,
  not p5file.c's buffer; p2xs builds no Windows DLL; the converter lacks OUTLIST, INTERFACE, OVERLOAD, CASE, C++ XSUBs; no
  OP/pad/regexp internals, no tie magic get/set. p5 gaps seen on the way: `f(\%h, "k")` passes 3 arguments, a list in
  method arguments is not flattened (`->add(split //, $s)`), a top-level `open(FILE, ..)` handle is a local, so `*FILE{IO}`
  is empty (Digest-MD5 t/files.t).
- **Versions**: `use Module VERSION` and `Class->VERSION(N)` compare like perl (`p5_version_check`, lib/p5/p5oo.c); a module p2 bundles (`p5_builtin_mods`)
  has no version, so any VERSION is accepted for it. `$^V` is the string "v5.42.3" (perl: a version object). Open: `use VERSION` does not turn on `strict`
  (p2 has no strict refs), an undeclared `@got` in a sub of a package is a local of the sub, not `@Pkg::got` (comp/use.t).
- **Module loading is perl's** (test/p5/module-load.t): @INC ends with perl's own library dirs (`P2_PERL5_INC` in
  core/config.h, written by config.mak from the system perl's `%Config`: sitelib vendorarch vendorlib archlib privlib, no
  sitearch; empty for Windows/cross builds; core/load.c). A missing module dies at `use`/`no` (parse time, BEGIN failed)
  or at the `require` (`p5requiresoft`: "Can't locate X.pm in @INC (you may need to install the X module) ..", `$!` ENOENT,
  exit 2) unless p2 implements it natively (`p5_native_module`) or bundles it (`p5_builtin_mods`: Carp, Cwd, Encode (UTF-8/16/32, latin1, ascii), File::Copy, Storable (its files are its own format), Time::HiRes,
  Test::More/Simple/Builder, ...; a bundled module wins over the perl-lib file, `p5_in_perl5_lib`). A BEGIN block of a
  module that dies fails the require (`p5_module_fail`; perl's "BEGIN failed--compilation aborted at M line N.\nCompilation
  failed in require at .."); a BEGIN of run-time code (eval STRING, require at run time) rethrows with that suffix
  (`p5beginfail`). A run-time require is parsed under its file name (`$P5::DOFILE`, consumed by `p2_parse`), never as
  the main program (`p5_main_done`; a `.tc` program parses no main source, and the main-parse flag resets
  `potion_regex_prepost`). Open: most perl-lib modules still do not parse (File::Temp, Socket, Encode,
  Test2, Math::BigInt) or need XS (B, Encode); Carp frames have no arguments (`@DB::args`); `local *glob` does not
  restore, so `{ local *foo; tie %foo, .. }` stays tied (op/tiehandle.t 31-32).
- **GC: a C static holding a GC value must be rooted before its first store** (`potion_gc_root`), by every writer:
  `p5_curframe` was rooted only by `p5setlocf`, a module BEGIN block ran `p5callerenter` first and the next frame got a
  freed parent (crash in `potion_mark_minor`, Socket.pm under `P2_GCSTRESS=1`; `p5_frame_root`).
- **Source files and list values** (`p5_source_recode` in lib/p5/p5eval.c, `p5_valparse` in syn/syntax-p5.y): `do FILE`/`require`
  recode a UTF-16 file (BOM, or perl's no-BOM NUL pattern heuristic) to UTF-8 and drop a UTF-8 BOM (comp/utf.t); the last
  statement of an eval STRING / do FILE gets `p5_listret_last` (`eval "(7, 8)"` is 8 in scalar context). `c ? x : ()`: the empty
  branch is a `p5listret` (comma) marked list, so list contexts splice it to nothing (`p5_is_nolist`, the `else` MSG counts as
  callish for `p5ext` in `p5_is_callish`) and scalar context gives undef. `print $fh WORD(..)`: a word after the handle variable
  starts the list when whitespace precedes it (`fhprint`; `$$ar` stays a deref). Open: `if ($x ? 1 : ())` tests the empty list as true,
  `eval { (4, 5) }` in scalar context is the array.
- **`require Module` in a sub or block is a run time require** (`p5_use_module`: `p5_local_depth > 0`, not in BEGIN or for `use parent`;
  p2's own modules stay inlined): the module's sub names are unknown to the parser, `Foo::bar(..)` goes through `p5pkgsub`. The file the
  parser found is passed along for a program that changes @INC. Only the program itself binds `DATA` (`p5_mainparse`). BEGIN blocks that call a
  function that does not exist at parse time stay in the program (`p5_bg_unk_cb`).
- **Calls of unknown functions in a package** (`p5_pkg_recv` in `syn/syntax-p5.y`, `p5pkgsub` in `lib/p5/p5oo.c`): a call whose name
  the parser does not know (imported, or defined through a glob at run time) looks up `Pkg::name`, `Pkg::AUTOLOAD`, main's subs and
  the lobby natives when it runs, else dies "Undefined subroutine &Pkg::name called". In main such a call still returns undef.
  `p5_note_imports` / `p5_prescan_use_xs` see a `use` only at the start of a line (`package X; use List::Util 'first'; first {..} ..` on
  one line takes the block for a hash). Open: `local *X = ..` and `tie *$fh, ..` in a package are no-ops, sockets, `crypt`, `gethostbyname`.
- **Compile phase order** (`p5_phase_mark`, `p5_phase_order` in syn/syntax-p5.y): the code of `use Module`, of a top level `require Module`
  and of a BEGIN block that stays in the program is bracketed by `__phase(1)` .. `__phase(0)`, one inside a sub or block is moved out
  (`p5_use_flush`), and `p5_predeclare` puts it, the subs and the `use constant` values in front of the file's first ordinary statement,
  unless it uses a variable such a statement assigns. Variables a module exports (`$x` in @EXPORT..) are found in its source text
  (`p5_expv_note`) and are `$Module::x` in the importing package (`p5_impv_note`, `p5_vn`). A class-like bareword (`Foo`, not `FOO`) nobody
  defined is its string (`p5bareword`). Open: a compiled (.tc) program does not contain what a BEGIN block did at parse time (subs
  defined in it), a variable without `my` at the top level is no lobby global (`$main::V` in a module, Text::Template), `sub` lines are
  only pre-scanned at a line start.
- **Forward declarations** (`sub NAME;`, noted by `p5_prescan_subs` through `p5_note_subc`, also qualified in a package): the bareword
  `NAME;` / `NAME unless ..` / `$x = NAME` is a call before the definition (re/regexp_unicode_prop.t: `sub run_tests; .. run_tests
  unless caller ();`). Without the declaration it stays a string, as in perl. roast-rates.pl under load: a 60 s timeout lies, use
  `-j 3 -t 120` on a busy machine.
- **`\p{NAME}`** (`lib/p5/p5uniprop.c`, called through `potion_regex_prop` by core/regex.c before a compile): perl's names of the
  categories, the posix classes, the blocks (`uniblocks.h`, generated from Unicode's Blocks.txt) and user defined properties
  (`sub InX`/`IsX`, a set of ranges) become what PCRE2 knows or a character class; an unknown name dies like perl. Open: Age,
  Canonical_Combining_Class and the other enumerated properties; a `\p{IsX}` whose sub is not defined yet dies when the
  pattern is compiled (perl: when it is matched).
- **Package aliases** (`p5_canon`, `p5_stash_alias`, `p5_stash_detach` in lib/p5/p5oo.c): `*Left:: = *Right::` maps the name; every
  package name the runtime gets (bless, method lookup, @ISA, `sub` definitions, isa) goes through `p5_canon` / `p5_canon_sub`. A
  replaced or deleted package keeps its symbols under another alias or a hidden `__ANON__N` name. `%Pkg::` (`p5_stash_tab`) is a
  table filled at each read: `delete` in it works, a store defines nothing. `*A::ISA = *B::ISA` shares the list (`p5_isa_alias`).
  Open: package variables (`$Left::x` stays Left's), `local *Pkg:: = ..` is not restored, `local %Pkg::` hides nothing, `@P::x` and
  `%P::h` assigned at the file level are not in `%P::`, `goto &next::method` (needs the frame of the caller).
- **IO::Handle methods** (`p5_fh_method`, lib/p5/p5file.c): `$fh->print`, `STDOUT->autoflush(1)`, `->getlines`, .. are C, called by
  `p5_meth` for a handle, a glob or the name of one. Missing: `->read`, `->open`, `IO::File->new`.
- **Objects as strings** (`p5_obj_length`, `p5_obj_uc`.. in lib/p5/p5oo.c, registered on the tuple and table vtables): `length`, `uc`, `lc`,
  `ucfirst`, `lcfirst` of a blessed value use its overloaded `""` (else the list/hash `length`); libp6's Match forwarding
  replaces uc/lc again in p6 mode. Paren-less `seek FH, POS, WHENCE`, `sysseek`, `tell FH` parse. Open: `length(@a)` is the count (perl: the
  length of that count), `tell;` without a handle, uni/overload.t needs latin-1 vs utf8 string semantics (lc of "\311" etc.).
- **`=~` binds tighter than `* / %` and `+ - .`** (`powerb`/`bindop`: `0 + $f =~ s/!//` is `0 + ($f =~ s/!//)`,
  Unicode/UCD.pm). Only `s///`, `tr///` and `m//` right sides; the other right sides (an element, a call, a string) are
  still bound at `eqterm`, after the arithmetic. A package sub of a bare block (`{ tie %h, 'P'; package P; sub TIEHASH
  {..} }`) is lifted in front of the block like a called one (`p5_is_pkg_subname`), unless it closes over a block lexical.

## sql syntax (MODE_SQL)

- `p2 --sql`, `potion --sql` or a `.sql` script: `syn/syntax-sql.y` (the same file is `lib/syntax-sql.y` in potion; the
  `use sql` parts are `#ifdef P2`), built as `libsyntax-sql` always, `Syntax->sql` / `potion_syntax(P, "sql")`. The
  grammar only splits the script like the sqlite3 shell (quotes, comments, `CREATE TRIGGER .. END` with nested
  `CASE .. END`, the commands `.open FILE` and `.backend btree|sqlite`); each statement becomes `sqlexec(TEXT, LINE)`,
  a lobby native of the library, which runs it on one process-wide database (`:memory:` until `.open`) and prints the
  rows in the shell's list mode, errors as the shell does, `sqlfinish()` exits 1 after an error.
- Two backends behind the `db_*` calls of the grammar: sqlite3 (`-DHAVE_SQLITE` when `tools/config.sh` finds it) and
  p2's own engine `syn/sqlbt.c` (`lib/sqlbt.c` in potion, the same API as the part of sqlite3 used, `sqlbt.h`): the
  default without sqlite3, else on request (`.backend btree`, `--sql-backend=btree`, the lobby global `sqlbackend`). Its
  files: `NAME.db` is an append-only log (catalog records, a row record per insert/update, a delete record), `NAME.idx`
  the B+trees (4 KiB pages; a table tree by rowid -> log offset, an index tree by (value, rowid); page 0: the .db size
  it reflects and the roots); a stale or missing `.idx` is rebuilt from the log. The SQL subset is in the file comment;
  output, number formatting (15 digits if they round-trip, else 17), KBN sums, affinity and the error messages follow
  sqlite 3.54, so `test/sql/query.sql` and `index.sql` have one expectation for both. Not done: joins, subqueries,
  multi-column indexes, triggers, views, transactions, `sqlite_master`; sqlite's own 17-digit rounding can
  differ in the last digit. GOTCHA: the lobby method of `.backend` is `sqlsetbackend`, not `sqlbackend`: a native of
  the same name as the global shadows it (`potion_send(P->lobby, "sqlbackend")` called the native: segfault).
- `use sql { STMTS }` in p5 (`sqlblock`, the first alternative of `expr`: otherwise `use` is a bareword call and a `*`
  in the text breaks the parse) is `MSG __sql`, a closure; as a statement `MSG __sqlrun`, run in place. core/compile.c
  (`potion_sql_block`) asks the library (`sql_embed`) for a block of `sqlquery(TEXT, LINE, NAMES, (VALUES))` calls;
  a parameter `$x`/`$Pkg::x` is the p5 variable, `:x`/`@x` the variable `x` (or `$x`), compiled as a `__sqlvar(NAME)`
  node: local or upvalue, else `sqlglobal(NAME)` (nil when unbound). A query returns an `SQLIterator` (`next`: the
  row as a list or undef, `all`, `col`, `finish`; the sqlite3_stmt is freed by a GC finalizer), other statements the
  number of changed rows; errors die (`SQL error: ..`). `make test.sql` (`test/sql.sh`) runs `test/sql/*.sql` and
  `*.p5` (not `.pl`: test.p2 runs those) with each backend (a first line `-- backend: NAME` restricts a file) and
  the shell itself when installed.
  Open: other shell commands (`.headers`, `.mode`, `.read`, `.import`), SQL in potion code, `$c->()->col` and
  `$it->m->[0]` chains do not parse in p5 (a temporary is needed).
- GOTCHA (greg): a literal `'""'` is emitted as the C string `""""` (empty), which matches without consuming: an
  infinite loop; write `'"' '"'`.

- **p6 junctions** (`p6_junction`, `p6_jt2`, `p6_jb` in `lib/p6/libp6.c` section 23, `p6_junc_used` in `syn/pvip_to_pn.c`): a Junction is the
  tuple of its eigenstates, the kind is its uniq (`P6_JANY..P6_JONE`, 0xFFFFFFF6..F9); `any/all/none/one(..)`, `|` `&` `^`,
  `@list.any/.all/.none/.one`, gist `any(1, 2)`, `.WHAT` Junction, `~~` with a junction, `ok`/`is`/`so`/`?` collapse it. A pre-pass
  over the parse tree (`p6_tree_junction`) switches the feature on only for a program that mentions any/all/none/one/Junction or a
  junctive operator: then every binary operator (and `a OP b` comparison, a CHAIN node) becomes `p6_jt2(a, b, closure)` that
  threads over junction operands, and every condition (`p6_cond`) is wrapped in `p6_jb` (collapse to a Bool); other programs pay
  nothing. Open: autothreading of sub calls (`-> Any $x` given a junction: S03-junctions/associative.t), prefix ops, `Junction`
  type checks (`~~ Junction`), `@a.any` on a junction, junctions as hash keys/in list assignments, `Mu` parameters. Also done in
  this area: `do BLOCK` / `do if|unless|for|given|while` and `(if C {..})` as values (`PVIP_NODE_DO_EXPR`, an immediately called
  closure: a `return`/`next` inside belongs to it), and the infix `^`. GOTCHA: an if/elsif/else statement used to drop its
  else/elsif branches (`PN_PUSH(PN_TUPIF(result), ..)` pushed onto a throw-away tuple); it is `EXPR(tuple of the MSGs)` now, as
  p5's ifstmt, so the value of the branch taken is the value of the statement. GOTCHA: the enum of `syn/pvip.h` is not a make
  dependency of the objects that switch on it: after inserting a node type `touch syn/pvip_node.c syn/pvip_node_name.c`.

  `use p6; .. no p6;` in a p6 file: `no p6` does not switch back to p5 (it is no statement at all).

## Process notes for whoever continues this

- Foreach new class or method, ensure test coverage for potion, p5 or p6 tests.
- Commit granularly, one root-cause per commit, with the bisection repro
  and the *why* (not just the diff) in the commit message — `git log` is
  where that history lives, not this file. Keep this file to open TODOs
  only; delete an entry here the moment it's fixed (move any useful
  "gotcha" detail into the commit message instead, or into a code
  comment if it'll trip up the next edit).
- Always re-verify the full set of previously-fixed minimal repros (keep
  them around in `/tmp/`, they're one-liners) plus `make test.p6 test.p2
  test.p5` before committing.
- Bundle any AGENTS.md edits into the SAME commit as the code/test fix
  they relate to — don't follow up with a separate docs-only commit.
- gortex:
@CLAUDE.md
