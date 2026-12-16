---
layout: default
title: "p2"
---
{% raw %}
## ~ readme ~

```
         .ooo
          'OOOo
      ~ p ooOOOo tion ~
          .OOO
           oO      %% a little
             Oo    fast language.
            'O
             `
            (o)
        ___/ /
       /`    \
      /v^  `  ,
     (...v/v^/
      \../::/
       \/::/
```

p2 is a she. She runs perl5 and perl6 (`p2 -6`), based
on why the luck stiff's potion. See `README.potion.md` why potion is exciting.
Homepage: http://perl11.com/p2/

| Command                     | Time      |
| --------------------------- | --------- |
| `parrot example/fib.pir 28` | 0m1.746s  |
| `perl example/fib.pl 28`    | 0m0.439s  |
| `p2 -B example/fib.p2 28`   | 0m0.177s  |
| `potion example/fib.pn 28`  | 0m0.013s  |
| `p2 example/fib.p2 28`      | 0m0.013s  |
| `perl example/fib.p2 28`    | 0m0.196s  |
| `raku example/fib.p6 28`    | 0m0.569s  |
| `p2 example/fib.p6 28`      | 0m0.018s  |
| `parrot example/fib.pir 40` | 3m36.447s |
| `perl example/fib.pl 40`    | 2m19.752s |
| `p2 -B example/fib.p2 40`   | 1m1.940s  |
| `potion example/fib.pn 40`  | 0m3.063s  |
| `p2 example/fib.p2 40`      | 0m3.105s  |
| `raku example/fib.p6 40`    | 1m29.872s |
| `p2 example/fib.p6 40`      | 0m3.086s  |

For small examples like fib comparable performance to lua and C: 30-45x faster than perl5 and
~30x faster than raku (above). Not for every program: in the benchmarks below ackermann,
nqueens and spectral-norm run slower than with perl5. Static types or early binding are not used
for optimizations.

Its exciting points for perl folks are:

- Radically simplified and functional core.

- Parses most of perl5, including XS modules, which are converted for p2
  (`bin/p2xs`, see below); just some B tricks not.

- Signatures (with defaults), optional type declarations (not checked), C3 method
  resolution and call-replacing macros (cperl's `macro` / `quasi`) for perl5.

- SQL is a syntax of its own: `p2 --sql` (or a `.sql` script) runs it like
  the sqlite3 shell, and perl code embeds it with `use sql { .. }`. The
  compiler binds perl variables (lexicals, closure upvalues, globals) as
  SQL parameters, so there is no quoting and no injection; a query returns
  an iterator, anything else the number of changed rows.

  ```perl
  my $min = 2;
  my $q = use sql { SELECT id, name FROM t WHERE id >= $min ORDER BY id };
  my $it = $q->();
  while (my $r = $it->next) { print join("|", @$r), "\n" }
  ```

  It runs on sqlite3, or on p2's own B-tree engine (an append-only `.db`
  log plus a `.idx` file of B-tree pages) when sqlite3 is not there; for
  many small statements that one beats sqlite (20000 inserts: 0.96s vs
  1.67s, neither syncing to disk). See `doc/p2-extensions.md`.

- No worries about pseudo-scientific discussions, project management,
  performance bugs and feature deadlocks. Leaving the slack behind.

- An AST tree matcher (`potion_ast_match`, `potion_ast_find`, `potion_ast_walk` in `core/compile.c`):
  patterns are ordinary source trees with wildcards, used for the compile-time
  optimizations of the parsers (e.g. `my ($a, $b) = @_;` becomes plain parameters).

- A lightweight generational GC, based on Basile Starynkevitch's
  work on Qish, with ~4ms per GC on average with < 100MB heaps.
  <http://starynkevitch.net/Basile/qishintro.html>
  There are no refcounts and no hooks for objects leaving scope, so perl's
  `DESTROY` methods are not called (only `untie` calls the `DESTROY` of the
  tie object). The C memory of objects (p6 NativeCall, sqlite statements)
  is freed by GC finalizers.

- p6 is parsed natively, without nqp and the rakudo bootstrapping process:
  Tokuhiro Matsuno's p6 parser `pvip` is part of p2 (`syn/syntax-p6.y`,
  translated to the potion AST by `syn/pvip_to_pn.c`), `p2 -6` or a `.p6` /
  `.raku` file runs it. `libp2` as a backend for nqp is not done.

- Native and fast calling convention, no XS stack args on the heap.
  Existing XS modules are converted to it (`bin/p2xs`); new bindings
  use extern (dynamic ffi), and/or shared libraries with normal function
  calls into the vm.

- Just-in-time compilation for x86, x86-64 and arm (aarch64). The ppc JIT
  is incomplete (no method, class and ivar code).

- Intermediate bytecode format and VM. Load, dump and compile code, to .c or
  exe for all supported syntaxes: potion, p2, p5, p6.
  Decent speed and cross-architecture. Heavily based on Lua's VM.

- int, str, num are objects. Lexicals can be declared with a type
  (`my int $i`), arguments with a class (`sub f(Int $a)`), but the types
  are not checked. In fact everything is an object as in parrot,
  even the parsed AST, the vm state.

- Multiple inheritance: perl5 packages take several `@ISA` parents, looked
  up depth first, or in C3 order with `use mro 'c3'`. p6 classes inherit
  in C3 order (`class C is A is B`), compose roles (`does`, the role
  methods are copied into the class), and have `callsame` / `nextsame`
  and `multi` subs and methods.

- `~~` is perl's smartmatch (the 5.10 rules, `p5smartmatch` in
  `lib/p5/p5table.c`): two arrays match element by element, recursively,
  an array or hash on the right tests membership or keys, a code ref is
  called with the value, two hashes need the same keys (their values are
  not compared). In p6 `$x ~~ Type` checks the type. A destructuring-bind
  match operator, binding the parts of a structure, is not done.

- Bootstrapped "id" object model, based on Ian Piumarta's soda
  languages. This means everything in the language, including
  object allocation, parser, compiler and interpreter state are
  part of the object model. (See `COPYING` for citations.)
  In fact all objects and classes are closures, which simplifies
  scoping, and makes p2/potion a functional vm.

- parsers are objects (`Syntax`, `core/syntaxobj.c`): a greg grammar is
  compiled at run time to a shared library (cached in `.p2-syntax/`) and
  loaded. p6 grammars are implemented that way, p5 code reaches them with
  `Syntax->get(NAME)`. The p5 and p6 macros run at parse time and splice
  the ASTs of their `quasi` blocks.

- Small core: `core/` has about 14k lines of C code (without headers,
  comments and blank lines; 22k lines in all). Install sloccount and run:
  `make sloc`.

- Reified AST and bytecode structures. Wrote a C compiler and interactive
  debugger with this.
  This is very important to me. By giving access to the parser and compiler,
  it allows people to target other platforms, write compilers, debuggers,
  code analysis tools and even fully bootstrapped VMs. I'm not as concerned about
  the Potion VM being fully bootstrapped, especially as it is tied
  into the JIT so closely.

- Memory-efficient classes. Stored like C structs. JIT'ed method
  cache. (Although the method lookup table can be used like a hash for
  storing arbitrary data.)

- The JIT is also used to speed up some other bottlenecks. For
  example, instance variable and method lookup tables are compiled
  into machine code.

- Fast asynchronous IO via `libuv`

However, some warnings:

- Ints cannot hold pointers and need to be boxed. This should be
  transparent though. Use WeakRefs for pointers.

- Strings are immutable (like Lua) and byte arrays are used for I/O
  buffers. All strings and symbols are utf8 internally.
  Identifiers in the potion, p5 and p6 grammars are checked against Unicode XID_Start/XID_Continue,
  and warned about per the TR39 security profile (mixed scripts, confusables, as in cperl, rcc,
  java and rust) via libu8ident (`core/unicode.c`).

- Continuations (`callcc`, `core/callcc.c`) exist for x86, x86-64 (SysV
  and Win64) and aarch64 only. Exceptions do not depend on them: p5
  `die` / `eval` and p6 `try` / `CATCH` unwind with setjmp/longjmp.

- No OS threads. The interpreter state is one `Potion *P` that every API
  takes, laid out for one interpreter per thread with its own GC heap, but
  there is a single global `P`, and the allocator, the lobby and the string
  table are shared: the interpreter is not thread-safe. `use threads` dies
  like a perl built without ithreads. See *the threading model* in
  `doc/INTERNALS.md`.

- Limited signal handling: `alarm` with `$SIG{ALRM}` (the handler runs where
  a native checks for it: `sleep`, `time`, a blocking read, `system`; not in
  a busy VM loop), `$SIG{__WARN__}` and `$SIG{__DIE__}`, and libuv signal
  watchers in potion's `aio`. `kill` and handlers for other signals are not
  done.

- The compiler is mostly good enough, as in lua. It drops the dead branch
  of an `if` with a constant condition, and the parsers rewrite some AST
  patterns (the tree matcher above), but the traditional compiler
  optimizations are not done: constant folding and propagation (`2 + 3`
  compiles to two loads and an `add`), local basic block, peephole and loop
  optimizations, tracking side-effects. Tailcalls are not detected
  (`OP_TAILCALL` exists, but the compiler does not emit it and the VM
  aborts on it).

- No type checks, bounds-check elimination and type optimizations:
  declared types are parsed and ignored.

- Not done from the p2 extension plans (`doc/p2-extensions.md`): sized
  arrays (`my $a[3]`, `my int $i[3]`: non-autovivifying, initialized with
  undef, resp. 0, 0.0, "", with compile-time bounds errors; today
  `my $a[3]; print $a[3]` prints nothing and no error), the `no magic`
  pragma (`no magic; use Config; print $Config{'ccflags'}` just prints the
  flags), and the immutable, final classes of Damian Conway's `p5i`
  recommendations
  (<http://web.archive.org/web/20040207072905/http://www.yetanother.org/damian/Perl5+i/>):
  packages stay open as in perl5, `*Foo::bar = sub {..}` adds a method at
  run time.

- XS modules work via a converter, `lib/p5/ExtUtils-ParseXS`: `perl
  lib/p5/ExtUtils-ParseXS/bin/p2xs DIST-DIR` builds a perl XS dist
  (tested: MIME::Base64, Digest::MD5) for p2, and `use Module` loads it.
  Not all of the perl API is emulated (no DESTROY, no tie magic, no
  OP/pad/regexp internals, no Windows build), see `doc/p2-extensions.md`.

- C functions are called without libffi (`core/ffi.c`, x86-64 and AArch64): potion's
  `ffi(lib, name, signature)`, `ffi_callback` and `extern`, and p6's NativeCall (`is native`,
  CStruct with `HAS`, CPointer, CArray, Pointer, Buf/Blob, `is rw`, callbacks); the C memory
  of p6 objects is freed by GC finalizers. p6 `use Module` loads .rakumod/.pm6 files with
  `is export` imports and `sub EXPORT`. See `doc/p6.md`.

## ~ spec test status ~

The perl5 (`test/roast5`) and Raku (`test/roast6`) spec test corpora, as of 2026-12-14 (x86-64
Linux, JIT). A file "passes" when it exits 0 and every planned test prints `ok`; the planned tests
include those of files that stop early. `perl test/roast-rates.pl [-j N] [5] [6]` recalculates them.

| corpus | files | exit 0 | files passing | tests ok / planned |
|---|---|---|---|---|
| roast5 (perl 5) | 482 | 450 (93.4%) | 172 (35.7%) | 57419 / 81835 (70.2%) |
| roast6 (Raku) | 1463 | 780 (53.3%) | 92 (6.3%) | 49066 / 147772 (33.2%) |

`make test.p2` / `make test.roast6` run the files that pass on every CI platform (`OK_ROAST` in
`test/roast5.sh`, `OK_ROAST6` in `test/roast6.sh`).

## ~ compiler backends ~

`--compile=BACKEND` (`potion` and `p2`) transforms the program into another form:

- `bc` (default): serialized bytecode, `foo.pnb` / `foo.plc`, run by `potion` / `p2`.
- `c`: readable C source, `foo.pn.c`. Every function of the program is compiled to a
  C function, so no bytecode interpreter or JIT executes it. Compile it with `POTION_CC`
  to a standalone executable (it has a `main`), or with `-DPOTION_MODULE` to a loadable
  module, linked to libpotion, or libp5 / libp6 with libp2. See `doc/start.md`.
- `exe`: an executable, `foo.pn.out`. The serialized bytecode is embedded as a byte
  array in a temporary C file, which is compiled on the fly and removed again. The
  generated C is not meant to be read. It loads without parsing and runs with the JIT
  (or VM). Run it from the checkout root or an installed prefix, so that headers
  and libraries are found.

## ~ benchmarks ~

`test/bench-summary.sh` (`RUNS=3` for the best of three). Wall clock seconds; the `exe`
columns are `--compile=exe` builds. `x` is the time relative to `pn` for the pn column,
to `perl` for the pl columns and to `raku` for the p6 columns.

| program       | pn    | pn exe (x pn) | pl p2 (x perl) | pl perl | pl exe (x perl) | p6 p2 (x raku) | p6 raku | p6 exe (x raku) |
|---------------|-------|---------------|----------------|---------|-----------------|----------------|---------|-----------------|
| ackermann     | 0.012 | 0.013 (1.1x)  | 0.023 (3.8x)   | 0.006   | 0.010 (1.7x)    | 0.052 (0.1x)   | 0.374   | 0.050 (0.1x)    |
| fib           | 0.017 | 0.015 (0.9x)  | 0.044 (0.2x)   | 0.205   | 0.035 (0.2x)    | 0.034 (0.1x)   | 0.623   | 0.022 (0.0x)    |
| fib.p2        | 0.017 | 0.017 (1.0x)  | 0.027 (0.1x)   | 0.211   | 0.021 (0.1x)    | -              | -       | -               |
| nqueens       | 0.013 | 0.011 (0.8x)  | 0.092 (8.4x)   | 0.011   | 0.055 (5.0x)    | 0.039 (0.1x)   | 0.397   | 0.032 (0.1x)    |
| spectral-norm | 0.210 | 0.203 (1.0x)  | 0.302 (1.6x)   | 0.191   | 0.254 (1.3x)    | 0.492 (0.2x)   | 2.155   | 0.408 (0.2x)    |

The runs are very short, so the ratios are noisy.

## ~ debugger ~

There is now a full interactive debugger with readline, to evaluate and inspect all internals at runtime.
See [doc/debugger.md](doc/debugger.md).

## ~ building and installing ~

```sh
make
make install
```

Look inside the file called `INSTALL.md` for options.

To debug the interpreter (gdb sessions, the AST and bytecode dumps, how globals, mixins and
control keywords work, the threading model) see `doc/INTERNALS.md`.

## ~ feverish and fond thankyous ~

why the lucky stiff left the ruby community. potion was his last
public project. It's a work of great art and mastership. I could not
think of anything better. I think it is better than Go, if potion
would have had added auto-threads and channels.

Rob Pike for Go, and the parrot community for parrot.

Larry Wall for perl5. We miss his leadership and technical excellence.
Without him nothing got done, and if something was done it was wrong.
Besides defined-or, which left Tom Christiansen behind.

why the lucky stiff thanks:

why is gravely indebted to Basile Starynkevitch, who fielded
questions about his garbage collector. why favors French hackers
to an extreme (Xavier Leroy, Nicolas Cannasse, Guy Decoux,
Mathieu Bochard to name only a portion of those he admires) and
is very glad to represent their influence in Potion's garbage
collector.

Matz, for answering why's questions about conservative GC and
for encouraging him so much. Potion's stack scanning code and
some of the object model come from Ruby.

Steve Dekorte for the Io language, libgarbagecollector and
libcoroutine -- He referred frequently to all of them in
sorting out what he wanted.

Of course, Mauricio Fernandez for his inspiring programming
journal housed at http://eigenclass.org/R2/ and for works
derived throughout the course of it -- extprot most of all.
Many of my thoughts about language internals (object repr,
GC, etc.) are informed by him.

Ian Piumarta for peg/leg. We use a re-entrant customized version of
it, but the original library is sheer minimalist parsing amazement.

Final appreciations to Jonathan Wright and William Morgan
who pitched in, back in the wee hours of Potion's history.
Thanks.

## ~ license ~

See COPYING for legal information.
potion is MIT licensed, which lets you do anything you want with this.
p2 and perl6 code is ARTISTIC 2 licensed.
{% endraw %}
