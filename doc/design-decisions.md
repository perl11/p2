---
root: ..
layout: default
title: "design decisions on p2"
---
{% raw %}
# design decisions on p2

p2 parses and executes perl5 as is, with its own parser
(`syn/syntax-p5.y`). libp2, the compiler and vm based on potion, is also
the target for perl6: the pvip parser and the libp6 runtime, see
`doc/p6.md`.

But I will not be able to run 100% of CPAN. I could, but then there
would be no progress.
The enhancements in perl performance and features are listed below under
*New features*, with what of them is done.

## Generally

I go along with \_why and every lisp coder. Good software should be
beautiful. But not too beautiful. Code is also art not only technology.
Short, precise, readable. No one wants to work with a big and ugly
mess, not even companies. Too much code smells. Rather restrict the
usage to those who know and can be taught, than sacrifice your system
for it. On the other hand too beautiful code rarely gets out of a niche.
Worse is better.

Support 90% but do not sacrifice for the rest.
gmake and gcc/clang are available everywhere, even on pure bsd’s.

Examples:
no support for MS cl/nmake. people should use mingw with gmake and gcc instead.
no support for BSDmakefile syntax. see the `bsd` branch.
no support for pure strict c++ compilers. see the `p2-c++` branch.
no vax, hpux, aix without gnu tools.

# Incompatibilities

Some functionality is changed, some annoying bugs fixed,
and some functionality is removed or not supported.

## XS

XS code needs a conversion, since the VM is different, and not all
XS API functions can be supported. XS modules are supported by converting them: `lib/p5/ExtUtils-ParseXS`
(our ExtUtils::ParseXS, its `bin/p2xs`) turns a `.xs` file into C for an
emulation of the perl API (its `p2xs/p2xs.h`), and `XSLoader::load` /
`DynaLoader::bootstrap` load the result. See *XS modules* in
`doc/p2-extensions.md`. New
bindings are easier with the FFI or with extension libraries with
native calls, see `lib/readline`.


## functional programming

p2 is pretty obscene in being a pure functional language, certainly more functional
than LISP.
Internally any non-lexical variable (GV in perl5) is a method of the lobby,
a closure, which means it is an object. Getting the value binds the name on the
lobby and calls it, setting the value sends the lobby the “def” message
(`OP_GLOBAL`, `potion_define_global`).

(msg %ENV) =\> return value of %ENV
(msg P2 “def” %ENV &env) =\> set new value of %ENV

keys are messages to the value (accessor support):

(msg %ENV “at” key) =\> return a %ENV element

Yes, you smell Smalltalk.
This is needed to be able to support a proper object system, types and esp.
proper multi-threading. There are special MOP methods for default
readers and writers, type_call_is: key, type_callset_is: key+value.

Not done: side-effect-only functions returning the changed argument
(chop, chomp, … and `s///` returning `$s =~ s///r` in scalar context).
They return what they return in perl5: `chomp` the number of removed
characters, `chop` the removed character, `s///g` the number of
substitutions. `s///r` is there.

The parser is simpler and different. **if** can be used as a value:

    {
        $a = if (1) { $c }; #same as: $a = $c;
    }

Not done: the value of an `if` whose condition is false (it should be
the value of the `else` branch, or **undef**; `$a = if (0) {"x"} else {"y"}`
does not give `"y"`), and the other statements (`unless`, loops) as values.
`do { if (..) {..} else {..} }` gives the value of the executed branch, as in perl5.

## order of destruction

p2 does not call DESTROY methods: the GC has no refcounts, and objects
are freed later, as in other GC’d languages, without a DESTROY call. Only
`untie` calls the DESTROY of the tie object. get over it.

reference counted objects are too dangerous, too hard and too slow.
cyclic data structures do not play well with refcounts.
use-after-free bugs are by factor 10 the most exploited security problems
nowadays, and perl5 is full of them.

## lexical hash iterators

iterating a hash twice in lexically scoped blocks does not work in the second,
outer iterator, as the iterator in p5p perl is stored in the data.

Not done: storing the iterator in the scope (block). The `each` iterator is
stored in the hash, as in perl5, and `keys` / `values` reset it.
Using Data::Dumper inside a each %hash loop does not restore the position after
Data::Dumper dumped the hash.

# New features

### All data are objects, all declarations can be optionally typed.

extendability, maintainance

efficient oo and dynamic type system, with compiler support for static types.

All data are objects. Typed declarations (`my int $i`, `my str $s`) are
parsed, but the type is neither checked (`my int $i = "abc"` keeps `"abc"`)
nor used by the compiler. See `doc/types.md`.

### const declarations for lexical data, @ISA, classes and functions/methods

efficiency

Also needed for threads and oo to avoid generating writer methods.
Define immutable and final classes.

Not done: `my const $c = 1; $c = 2` assigns 2.

### optional function signatures and type declarations

efficiency and safety, compile-time checks

Signatures work with defaults and optional parameters:
`sub f($x, $y = 2) {..}`, `sub f($x, $y?) {..}`. Not done: slurpy
parameters (in `sub f($x, @r)` the `@r` stays empty), types in p5
signatures (`sub f(int $x)` is an `Invalid signature type` parse error)
and compile-time checks. In p6,
typed parameters select `multi` candidates, but a plain sub does not
check them (`sub f(Int $x)` accepts `"a"`).

### efficient meta-object system, with classes, methods, roles

like Moose (i.e. CLOS), with native type support,
i.e. compile-time checks.

The p5 packages, `bless`, `@ISA` with dfs and C3 (`use mro`), and the
perl 5.38 `class`, `field` (`:param`), `method`, `ADJUST` work, on top
of the potion object model (see *mop* in `doc/glossary.md`). p6 has
classes, attributes, `is` inheritance and roles (`does`, `p6_compose`).
Not done: roles in p5 and compile-time checks.

### sized arrays

efficiency

Not done: `my int @a[10]` is a plain array that grows.

### no magic

efficiency

There is no perl5 SV magic. `tie` is done by a variable that holds a Tie
object, which forwards the container messages to the tie class
(`lib/p5/p5tie.c`).

### match operator

expressibility

A proper matcher should be able to match structures and types, and to
bind result variables.

There is no `match` statement in the language. perl's smartmatch `~~` and
`given` / `when` work. Macros can match structures: the tree matcher of
the compiler (`potion_ast_match`, `potion_ast_find`) is a set of methods
on the ast of a macro argument (`match`, `find`, `pattern` with the
wildcards `$__0`..`$__9`, `wild`, `some`, `rest`, `lead`, `alt`), see
`test/p5/macro-match.p2`:

    macro rhs($e) { my $c = $e->match($e->pattern('$__0 = $__1')); $c->[1] }
    print rhs($a = 7), "\n"; # 7

### dynamic and cleaned up parser

maintainability.
new technology (risc and code maintainability), but needed for macros.

allow sensible language features, disallowed by p5p or the old yacc
parser. the parser grammar needs to be expressive, even for perl,
which is known to be hard to parse, and dynamic at parse-time
(prototypes).

new syntactic constructs needs to added to the grammar, not elsewhere
in the code. the parser needs to be accessible and extendable at
compile-time, maybe even run-time, but we cannot use a non-optimized
pure top-down parser as e.g. lua to enable this.

The parsers are precompiled packrat PEG grammars for greg (a leg
derivative): `syn/syntax.y` (potion), `syn/syntax-p5.y`, `syn/syntax-p6.y`
(pvip) and `syn/syntax-sql.y`. Each is a `Syntax` object
(`core/syntaxobj.c`: `Syntax p5`, `Syntax p6`, `Syntax sql`, `parse`,
`subparse`), the p6 and sql ones in dynamically loaded libraries.
Syntax is scoped by blocks:

    use p6 { say "perl6 syntax" }
    use sql { SELECT 1 }

`Syntax compile(name, source)` compiles a greg grammar at run-time into
a shared library (cached in `.p2-syntax/`); p6 `grammar` declarations are
compiled this way.

Not done: an API to query and insert rules into the running p5 parser,
and custom rules to parse ffi declarations (c headers).

### macros as parser extensions

expressibility (lisp-like)
keep the vm small, do not prototype everything in the C library.
use the existing parser engine.

The macros are the cperl ones (`t/comp/macro.t`, as in perl6): a
`macro` is run at parse time, its arguments are the asts of the call,
and the call site is replaced by the ast it returns. `quasi {..}` is
code as an ast, with `` `…` `` holes for the values to splice in. Macros
can be called without parens, and define operators (`:prefix`,
`:postfix`, `:infix` with a symbol or a word):

    macro ifdebug($b) { quasi { if ($DEBUG) { `$b` } } }
    $DEBUG = 1;
    ifdebug(print("dbg\n"));

    macro comet :infix ($a, $b) { quasi { (`$a` <=> `$b`) } }
    print 1 comet 2;   # -1

Not done: macro arguments as parser rules (non-terminals) and terminals,
i.e. macros that extend the parser grammar, as in

     macro ifdebug block 'ifdebug' {
      if ($DEBUG) `block`;
    }
    { call() } ifdebug;

and `:circumfix` / `:postcircumfix` macros, and hygiene.

### auto-threads

Not done. The interpreter `Potion *P` is a singleton, and the parsers and
the libraries keep global state, so neither the vm nor the gc are
thread-safe. perl's `threads` module dies with "This Perl not built to
support threads".

What exists: first-class continuations in potion (`here`, `yield`, on
x86, x86-64 and AArch64), and the event-driven `aio` module (libuv:
event loop, timers, streams, processes, a work queue). See
`doc/concurrency.md`.

### ffi

builtin
extendability, maintainance

The ffi is builtin, without libffi (`core/ffi.c`): a function of a shared
library is called with a signature string of the bare C types, return
type first (`v` void, `c C s S i I l L` the signed and unsigned integers,
`b` bool, `f` float, `d` double, `p` pointer, `z` char*):

    my $strlen = ffi(undef, "strlen", "Lz");
    print $strlen->("hello");   # 5

potion has `extern` declarations on it, p6 `NativeCall` (see `doc/p6.md`).
It works on x86-64 and AArch64 (and Win64). Not done: struct values,
variadic functions (except integer-only ones on x86-64), other CPUs, and
generating the functions and types from header files.

### method cache

Each vtable may have a JIT'ed method cache `vt->mcache` (x86, AArch64,
PPC32), used by `potion_lookup` before the khash lookup.

* The cache maps `PN_UNIQ(key)` to the **khash bucket index** of
  `vt->methods`, or `PN_MCACHE_MISS`. It embeds no GC pointers, so it
  survives the moving GC. An earlier design embedded the closure
  pointers as immediates, which went stale on every collection and
  would have needed per-arch patch lists, executable-page writes and
  icache flushes in the GC.
* `PNUniq` is random and may collide: on a hit `potion_lookup` verifies
  `kh_key(...) == key`, else it falls back to `kh_get`. A miss returns
  nil directly.
* The code is regenerated only when `kh_put` inserts a new key
  (`potion_vtable_mcache`). Redefining a method keeps its bucket.
* It is a linear compare chain, limited to one page. Larger method
  tables get no cache and use khash.
* The code is assembled into a malloc'ed buffer, never in GC memory:
  it runs for every new method, and the GC pressure moved objects held
  by raw pointer in C extensions (`lib/aio.c`), and a collection during
  `potion_init` (before `GC_PROTECT`) is unsafe. `potion_init` builds
  the caches once, after init.
* AArch64 compares 32-bit (`cmp w0`, the upper half of `x0` is
  undefined), x86-64 uses `%edi`.

Not done: allocating the caches of all vtables together into single
pages. Each cache is an own page, as each `ivfunc` (the ivars cache) is
an own allocation. On AArch64 the `ivars` cache still compares full
64-bit registers and stays disabled (`potion_vm_init`).
{% endraw %}
