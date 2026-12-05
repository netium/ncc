# ncc

netium's C compiler

`ncc` is a C99 compiler written in C. It targets x86-64 with AT&T assembly
syntax and Mach-O objects, and it drives the system assembler and linker
(`cc`) for the stages after code generation.

## Building

```
make                 # builds build/ncc
make test            # unit, component and system tests
make test-unit       # unit tests only
make test-component  # component tests only
make test-system     # system tests only
make test-sanitize   # unit and component tests against an ASan/UBSan build
make install         # installs into $(PREFIX), default /usr/local
make clean
```

The build needs a C99 host compiler and GNU Make 3.81 or later. Running the
system tests needs `cc` and, on Apple silicon, Rosetta 2, because the
generated programs are x86-64.

## Usage

```
ncc [options] file...
```

With no options, `ncc` compiles every input, assembles the result and links
an executable named `a.out`. Inputs that are not C sources (object files,
archives) are passed to the linker.

### Stages

| Option | Effect |
|---|---|
| *(none)* | compile, assemble and link; the output is `a.out` |
| `-E` | preprocess only; the result goes to the standard output |
| `-S` | compile to assembly; the output is `<base>.s` |
| `-c` | compile and assemble; the output is `<base>.o` |
| `-fsyntax-only` | parse and check only; no output |

`-o <file>` names the output; `-o -` writes to the standard output.

### Preprocessor

| Option | Effect |
|---|---|
| `-I <dir>`, `-I<dir>` | add an include search directory |
| `-iquote <dir>` | add a directory searched only for `"…"` includes |
| `-D <name>[=<value>]`, `-D<name>[=<value>]` | predefine a macro; the value defaults to `1` |
| `-U <name>` | undefine a macro |
| `-include <file>` | process a header before the main source file |
| `-nostdinc` | do not search the bundled include directory |
| `-P` | with `-E`: no line markers |
| `-C` | with `-E`: keep comments |
| `-dM` | with `-E`: print the macro table instead of the source |

### Language and diagnostics

| Option | Effect |
|---|---|
| `-std=c99` | select the language standard (`c99`, `gnu99` and `-ansi` are accepted) |
| `-fno-trigraphs` | disable trigraph replacement |
| `-Wall`, `-Wextra` | enable warnings |
| `-Werror` | turn warnings into errors |
| `-w` | suppress warnings |
| `-ferror-limit=<n>` | stop after `n` errors (default 20) |
| `-fcolor-diagnostics` | colourise diagnostics |

### Code generation and linking

| Option | Effect |
|---|---|
| `-O0`, `-O1`, `-O2` | optimisation level; the default is `-O0`, and `-O2` behaves as `-O1` |
| `-g` | accepted; debug information is not emitted yet |
| `-l<lib>`, `-L<dir>`, `-Wl,<arg>`, `-static`, `-nostdlib` | passed to the linker |
| `-arch x86_64` | target architecture; only `x86_64` is supported |
| `-dump-tokens`, `-dump-ast`, `-dump-ir` | developer dumps |
| `-v`, `-###` | print the commands executed; print them without running them |
| `--help`, `--version` | usage and version |

### Environment

| Variable | Meaning |
|---|---|
| `NCC_INCLUDE_DIR` | directory holding the bundled headers |
| `NCC_CC` | assembler and linker program (default `cc`) |

### Exit status

`0` on success, `1` when compilation or linking fails, `2` for a usage error.

### Examples

```
ncc hello.c -o hello                 # compile, assemble and link
ncc -c a.c b.c && ncc a.o b.o -o app # separate compilation
ncc -S -O1 kernel.c -o kernel.s      # optimised assembly
ncc -E -P -DDEBUG=1 config.c         # preprocessed source without markers
ncc -fsyntax-only -Wall -Werror t.c  # check only
ncc -Iinclude -DVERSION=2 main.c     # include path and macro definition
```

## Bundled headers

`include/` holds freestanding and hosted headers that match the system libc,
so compiled programs link against the real C library: `assert.h`, `ctype.h`,
`errno.h`, `float.h`, `inttypes.h`, `iso646.h`, `limits.h`, `math.h`,
`stdarg.h`, `stdbool.h`, `stddef.h`, `stdint.h`, `stdio.h`, `stdlib.h`,
`string.h`, `wchar.h` and `wctype.h`. A project can shadow any of them with
`-I`, or ignore the whole directory with `-nostdinc`.

## Supported language

`ncc` implements C99 with the following documented deviations:

- `long double` is accepted and mapped to `double`, so `sizeof(long double)`
  is 8 rather than 16.
- `_Complex` and `_Imaginary` are not supported; `__STDC_NO_COMPLEX__` is
  defined, as the standard permits.
- Old-style function definitions, implicit `int` and implicit function
  declarations are diagnosed as errors, as C99 requires.
- C11 and GNU extensions are diagnosed rather than silently accepted.

See `design.md` for the architecture, the full conformance table and the
testing strategy.
