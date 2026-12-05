# ncc — Architecture and Design

**Status:** implemented through milestone M5; M6 (self-hosting) has not been attempted (§19). This is a living document; it is updated when implementation reveals a better approach.

| | |
|---|---|
| **Language implemented** | ISO C99 |
| **Implementation language** | C99, restricted to the subset ncc itself supports (keeps self-hosting possible) |
| **Target** | x86-64, AT&T assembly syntax, Mach-O object format |
| **ABI** | System V AMD64, with the Apple/macOS differences listed in §12.1 |
| **Assembling and linking** | delegated to the system toolchain (`cc`, overridable with `NCC_CC`) |
| **Test host** | Apple Silicon macOS; x86-64 test binaries run under Rosetta 2 |

---

## 1. Purpose and scope

### 1.1 Goals

1. Compile ISO C99 source to native x86-64 code with correct semantics for the whole C99 language. §17 lists the conformance matrix and the documented deviations.
2. Interoperate with the system C library and with objects produced by other compilers by following the System V AMD64 ABI.
3. Be a modular codebase in C in which every stage has an explicit interface and can be tested on its own.
4. Ship a three-level automated test suite (unit, component, system) that runs with `make test` and needs nothing beyond a C compiler and `make`.
5. Provide a usable command line and documentation in `README.md`.

### 1.2 Non-goals for v1

- An optimizing compiler. `-O1` is a small fixed set of conservative passes; there is no SSA form and no inlining.
- GNU and Microsoft extensions: `__attribute__`, statement expressions, `typeof`, `asm`, case ranges, zero-length arrays, designated-initializer ranges.
- `_Complex` and `_Imaginary`. The compiler defines `__STDC_NO_COMPLEX__`, which C99 permits.
- 80-bit `long double`. The type is accepted and mapped to `double` (§12.1).
- Shared libraries, DWARF debug information, non-x86-64 targets, a C standard library implementation (the system libc is used), and compiling the macOS SDK headers.

### 1.3 Key decisions

| Area | Decision | Rationale |
|---|---|---|
| Implementation language | C99, strict (`-std=c99 -Wpedantic`) | Matches the implemented language; no GNU extensions; self-hosting stays possible |
| Target | x86-64, AT&T syntax, Mach-O | Chosen by the project owner; Rosetta 2 runs the test binaries on this host |
| ABI | System V AMD64 plus Apple deviations | Required for interop with libc and with clang-built objects |
| Assembler and linker | External `cc` | Avoids writing an assembler and linker; keeps the compiler focused |
| Code model | Always position-independent (`%rip`-relative) | Mandatory for x86-64 Mach-O executables |
| Red zone | Never used | macOS x86-64 has no red zone |
| IR | Typed three-address code in basic blocks, not SSA | Testable in isolation, neutral with respect to the backend, easy to print and diff |
| Locals | Addressable locals live in stack slots; expression temporaries are virtual registers | Simple and robust; `mem2reg` can come later |
| Register allocation | Linear scan over live intervals | Predictable and unit-testable; sufficient for a non-optimizing compiler |
| Parser and sema | Two passes sharing one scope chain | The parser resolves names and typedefs; sema computes types, checks constraints and lowers high-level constructs |
| Standard headers | Bundled in `include/` | Hermetic tests; no dependency on SDK header extensions |
| Memory | One arena per translation unit | Fast, and ownership is trivial: nothing is freed until the unit is done |
| Tests | In-tree C framework, three levels | The project is written in C; no external dependencies |
| Build | GNU Make, compatible with 3.81 | Available on the host; no cmake or ninja needed |

### 1.4 Design principles

- Correctness before speed. A wrong program is worse than a slow one.
- No hidden global state. Every stage takes an explicit context.
- Deterministic output. The same input and options produce byte-identical assembly, dumps and diagnostics, which is what makes golden tests possible.
- Every stage is runnable on its own (`-E`, `-fsyntax-only`, `-dump-ast`, `-dump-ir`, `-S`), which is also what makes component tests possible.
- Diagnose precisely, then recover and continue, up to an error limit.
- Keep the compiler's own source inside the subset it compiles.

---

## 2. Repository layout

```
ncc/
├── Makefile
├── README.md
├── design.md                 this document
├── LICENSE
├── .gitignore                (+ build/)
├── include/                  bundled headers (§14)
├── src/
│   ├── main.c                entry point: hands off to the driver
│   ├── platform/             thin wrappers over POSIX and OS-specific calls (§18.4)
│   ├── util/                 arena, vector, string buffer, hash map, interning
│   ├── diag/                 source manager, locations, diagnostics, diag.def
│   ├── lex/                  pp-token lexer, literal conversion
│   ├── cpp/                  preprocessor: macros, directives, #if, includes
│   ├── ast/                  type representation, layout, AST node definitions, AST printer
│   ├── parse/                scopes, declarations, declarators, statements, expressions, initializers
│   ├── sema/                 type checking, conversions, constant expressions, initializers, VLA
│   ├── ir/                   IR definition, builder, printer, passes
│   ├── codegen/              ABI classification, frame layout, register allocator, x86-64 selection and emission
│   └── driver/               option parsing, pipeline, subprocess handling
└── tests/
    ├── testlib/              test framework, runner, process and file helpers
    ├── unit/                 per-module tests
    ├── component/            per-stage tests, fixtures, golden files
    └── system/               end-to-end programs, error cases, projects, CLI cases, runner
```

Conventions:

- One module is one `.c` file plus one `.h` file; the header is the module's interface.
- Public functions carry a module prefix (`lex_`, `cpp_`, `parse_`, `sema_`, `ir_`, `cg_`, `drv_`, `diag_`, `src_`).
- Everything except `src/main.c` is compiled into `libncc.a`, so tests link the same objects the compiler uses.
- Build artefacts go to `build/`; tests write scratch files only under `build/test-tmp/`.

---

## 3. Compilation pipeline

```
 .c source
     │  src_file_load
     ▼
 SourceManager ──► Lexer ──► Preprocessor ──► Parser ──► Sema ──► IR builder ──► IR passes ──► x86-64 backend
 (buffers,       (pp-       (token stream)   (AST +     (typed    (IrModule)      (IrModule)     (assembly text)
  locations)     tokens)                      scopes)    AST)                                       │
                                                                                                       ▼
                                                                              cc -arch x86_64  (assemble, link)
```

### 3.1 Stage contracts

Each stage exposes one entry point, consumes the previous stage's output and reports through the shared diagnostics sink.

| Stage | Entry point | Input | Output | CLI stop / dump |
|---|---|---|---|---|
| Preprocess | `cpp_run(Cpp *, uint32_t file_id, size_t *count)` | source file | array of pp-tokens | `-E`, `-dump-tokens` |
| Parse | `parse_translation_unit(Parser *)` | token array | `TranslationUnit` (AST plus scope chain) | — |
| Sema | `sema_check(Sema *, TranslationUnit *)` | AST | typed AST | `-fsyntax-only`, `-dump-ast` |
| IR build | `ir_build_module(IrBuilder *, TranslationUnit *)` | typed AST | `IrModule` | `-dump-ir` |
| Optimize | `ir_optimize(IrModule *, int level)` | `IrModule` | `IrModule` | `-dump-ir` |
| Code generation | `cg_emit_module(CgContext *, IrModule *, FILE *)` | `IrModule` | assembly text | `-S` |
| Assemble / link | `drv_run_tool(...)` | `.s`, `.o`, flags | `.o`, executable | `-c`, default |

### 3.2 Invariants

- **Tokens** are immutable once produced. Macro expansion creates new tokens; it never edits existing ones.
- **AST nodes** are created only by the parser. Sema fills in the `type`, `is_lvalue` and `const_val` fields and may insert implicit-conversion nodes; it never reorders or deletes nodes.
- **IR** is owned by the IR module and may be rewritten by passes. Passes preserve two properties: every virtual register has one machine type, and every memory access states its size explicitly.
- **Diagnostics** are append-only. Stages never print directly.
- Each input file is a separate translation unit with its own arena and its own global namespace; the driver links the resulting objects.

### 3.3 Memory and ownership

- `CompilerContext` owns the arena, the source manager, the diagnostics sink and the symbol intern table for one translation unit.
- The arena is a bump allocator with a chunk list. AST nodes, types, tokens and IR live in it and are freed together by `arena_destroy`.
- Transient containers (vectors, string buffers) use `malloc`/`realloc` and are freed by their owners.
- The compiler never frees individual AST or IR nodes. This removes a whole class of use-after-free bugs and keeps the code small.

---

## 4. Shared infrastructure

### 4.1 Arena allocator

```c
typedef struct Arena Arena;
Arena *arena_create(size_t first_chunk);          // default 64 KiB
void  *arena_alloc(Arena *, size_t size, size_t align);
char  *arena_strdup(Arena *, const char *s);
char  *arena_strndup(Arena *, const char *s, size_t n);
void   arena_destroy(Arena *);
```

Chunks grow geometrically up to a cap so that large translation units stay cheap. Allocation is 16-byte aligned by default; over-aligned requests are honoured.

### 4.2 Containers and interning

- `Vec`: typed growable array via a macro-generated API (`VEC(T)`), or a single `void *`-based implementation with element size. Elements are stored contiguously.
- `StrBuf`: append-only byte buffer with `sb_printf`.
- `HashMap`: open addressing, FNV-1a hashing, keys are interned strings or integers.
- `InternTable`: maps strings to unique `const char *` pointers with a stored length. Interned pointers compare by address, so identifier comparison is a pointer comparison.

### 4.3 Source manager and locations

```c
typedef struct { uint32_t file; uint32_t off; } SrcLoc;   // file index + byte offset
typedef struct SrcFile {
    uint32_t   id;
    const char *path;          // path as opened
    const char *display;       // name used in diagnostics and __FILE__
    char       *data;          // NUL-terminated contents
    size_t      size;
    uint32_t   *line_starts;   // offsets of line starts, for line lookup
} SrcFile;
```

- `src_locate(SrcLoc)` returns line and column by binary search over `line_starts`; columns count bytes.
- `#line` directives are recorded as a per-file list of remaps `(offset, line, file)` and applied when a location is printed or when `__LINE__`/`__FILE__` expand.
- Tokens produced by macro expansion carry two locations: `loc` (where the text was written) and `exp_loc` (the outermost macro invocation). Diagnostics point at `exp_loc` and add a note with the expansion chain when they differ.

### 4.4 Diagnostics

All diagnostics are declared once in `src/diag/diag.def` using an X-macro list:

```
DIAG(ERR_UNEXPECTED_TOKEN,  ERROR,   NONE,   "expected %s, found %s")
DIAG(WARN_UNUSED_VARIABLE,  WARNING, WALL,   "unused variable '%s'")
```

The list generates the identifier enum and the table of kind, warning group and format string.

Output format, one entry per diagnostic:

```
<file>:<line>:<col>: error: <message>
<source line>
<caret line>
<file>:<line>:<col>: note: <message>
```

- Kinds: `error`, `warning`, `note`.
- The caret line marks the column with `^` and the range with `~`.
- Colour is off unless `-fcolor-diagnostics` is given, so output is stable for tests.
- After the error limit (default 20, `-ferror-limit=N`) the compiler prints `too many errors emitted, stopping now` and exits 1.
- `-Wall` enables the `WALL` group; `-Werror` turns warnings into errors; `-w` suppresses warnings.
- Appendix E lists the diagnostics that matter most for the language semantics.

---

## 5. Lexer

### 5.1 Translation phases

The lexer implements phases 1 to 3 of the standard, and the token converter implements 5 to 7.

| Phase | Work | Where |
|---|---|---|
| 1 | Trigraph replacement (`??=` → `#`, …); on by default, `-fno-trigraphs` disables | lexer |
| 2 | Line splicing: backslash-newline removed, physical line numbers retained | lexer |
| 3 | Decomposition into pp-tokens; comments become whitespace | lexer |
| 4 | Preprocessing directives and macro expansion | preprocessor |
| 5 | Escape sequences converted in character constants and string literals | token converter |
| 6 | Adjacent string literals concatenated | token converter |
| 7 | pp-tokens converted to tokens: keywords, numeric values, punctuators | token converter |
| 8 | Assembling and linking | driver, external `cc` |

### 5.2 Token representation

```c
typedef enum {
    TK_EOF, TK_IDENT, TK_NUMBER, TK_CHAR, TK_STRING, TK_PUNCT, TK_HEADER_NAME, TK_OTHER
} TokenKind;

enum { TF_BOL = 1, TF_SPACE = 2, TF_MACRO = 4, TF_NOEXPAND = 8 };

typedef struct Token {
    TokenKind   kind;
    uint16_t    id;        // keyword or punctuator code once converted
    uint16_t    flags;
    SrcLoc      loc;       // spelling location
    SrcLoc      exp_loc;   // expansion location (equal to loc unless TF_MACRO)
    const char *text;      // interned spelling
    uint32_t    len;
    HideSet    *hs;        // macro hide set (§6.2)
    union {                // filled by the token converter
        struct { uint64_t bits; Type *type; }         num;    // integer or float
        struct { int64_t value; Type *type; }         chr;    // character constant
        struct { const char *data; uint32_t len; Type *type; } str;
    } v;
} Token;
```

### 5.3 Lexing rules

- **pp-number**: starts with a digit or `.` followed by a digit, then any sequence of digits, identifier characters, `.`, and `e+`/`E+`/`p+`/`P+` exponent signs. Lexing the longest pp-number is what makes `1.0e+5` and `0x1p-3` single tokens and `x+1` three tokens.
- **Header names**: `<...>` and `"..."` are recognised only inside an `#include` line. The preprocessor re-lexes the rest of the directive line with the lexer in header-name mode.
- **Punctuators**: all C99 punctuators, including digraphs `<:` `:>` `<%` `%>` `%:` `%:%:`.
- **Comments**: `/* … */` may span lines; `//` ends at the newline. Both set `TF_SPACE` on the next token.
- **Identifiers**: ASCII letters, digits, `_`, plus universal character names `\uXXXX` and `\UXXXXXXXX` (stored as UTF-8 in the spelling).
- **Literals**: integer constants in decimal, octal and hexadecimal with `u`, `l`, `ll` suffixes in any case and order; floating constants in decimal and hexadecimal with `f`/`l` suffixes; character constants with `L` prefix; string literals with `L` prefix; escapes `\' \" \? \\ \a \b \f \n \r \t \v \ooo \xhh… \uXXXX \UXXXXXXXX`.
- **String concatenation**: adjacent string literals are joined in the token converter. Mixing `L` and unprefixed literals is diagnosed.

### 5.4 Literal values

- Integer constant types follow C99 6.4.4.1. A constant that fits no type in its list is an error. On this target `long` and `long long` are both 64 bits, so the lists collapse accordingly.
- A character constant has type `int`; `L'x'` has type `wchar_t` (`int`). A multi-character constant packs its bytes most-significant first and warns under `-Wall`.
- `sizeof("abc")` is 4; `L"abc"` is an array of 4 `wchar_t`.

### 5.5 Interface

```c
typedef struct { SrcFile *file; size_t pos; bool header_mode; Diag *diag; } Lexer;
void  lex_init(Lexer *, SrcFile *, Diag *);
bool  lex_next(Lexer *, Token *out);       // one pp-token; false at end of file
Token *lex_convert(Arena *, Token *pp, size_t n, Diag *);   // phases 5-7
```

---

## 6. Preprocessor

### 6.1 Model

The preprocessor works on tokens, not text. It consumes the lexer's pp-token stream and produces a flat token array. Internally it keeps an **input stack** of token sources: the file being read, macro expansions in progress, and macro arguments being collected.

### 6.2 Macro expansion

The algorithm is Prosser's, with hide sets.

- A macro is **object-like** or **function-like**. A function-like macro is invoked only when its name is followed by `(` after skipping whitespace and newlines.
- Arguments are collected by matching parentheses; commas at depth zero separate arguments. A variadic parameter (`...`, referenced as `__VA_ARGS__`) collects all remaining tokens including commas. A function-like macro with no parameters invoked with one empty argument is legal, as is any empty argument.
- Each argument is fully macro-expanded in isolation before substitution, except where it appears as an operand of `#` or `##`.
- `#param` produces a string literal from the argument's **unexpanded** spelling: single spaces between tokens, no leading or trailing space, and `"` and `\` escaped inside string and character literals.
- `a ## b` pastes the spellings of the two tokens and re-lexes the result. An invalid paste is an error. An empty operand behaves as a placemarker.
- Every token that leaves a macro gets the macro name added to its hide set. For a function-like macro the result hide set is `(hs_name ∩ hs_rparen) ∪ {name}`, where `hs_rparen` is the hide set of the closing parenthesis. The output is then rescanned together with the rest of the input.
- A token whose name is in its hide set, or flagged `TF_NOEXPAND`, is never expanded again. This terminates self-referential macros and gets the hard cases right, such as `#define f(x) x` with `f(f)(1)` yielding `1`.
- The rescan is bounded by a token-count guard (default 4 million tokens per expansion) that turns a runaway expansion into an error rather than a hang.

### 6.3 Directives

| Directive | Behaviour |
|---|---|
| `#include` | `"file"`: directory of the including file, then `-iquote` dirs, then `-I` dirs, then the bundled include dir. `<file>`: `-I` dirs, then the bundled include dir. A macro-expanded operand is supported. Depth limit 200. `#pragma once` and include-guard detection avoid reprocessing. |
| `#define`, `#undef` | Redefinition is allowed only if identical (same kind, same parameters, same replacement spelling); otherwise a warning. `#undef` of an undefined name is ignored. |
| `#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`, `#endif` | Constant expression evaluation (§6.4). Skipped groups are still scanned for nesting. `#elif` after `#else` is an error. |
| `#line` | Remaps the reported line and file. |
| `#error` | Emits an error with the rest of the line as the message. |
| `#warning` | Extension; emits a warning. |
| `#pragma` | `#pragma once` is honoured; all other pragmas are ignored. |
| `_Pragma("…")` | Destringized and processed as a `#pragma`. |
| `#` alone | Null directive, ignored. |

Unknown directives are an error. A directive inside a macro expansion is not processed (it stays as tokens).

### 6.4 `#if` expressions

1. `defined X` and `defined(X)` are evaluated first, before any expansion.
2. The rest of the line is macro-expanded.
3. Remaining identifiers, including keywords, become `0`. `true` and `false` are ordinary identifiers.
4. Character constants take their values.
5. Arithmetic is done in 64-bit signed or unsigned integers, standing in for `intmax_t` and `uintmax_t`, with the usual arithmetic conversions. All C operators are supported, including `?:`, `&&`, `||`, comparisons, shifts and bitwise operators.
6. Division or remainder by zero is an error.

### 6.5 Predefined macros

Always defined:

`__FILE__`, `__LINE__`, `__DATE__`, `__TIME__`, `__STDC__` (1), `__STDC_VERSION__` (199901L), `__STDC_HOSTED__` (1), `__STDC_NO_COMPLEX__` (1).

Target description, used by the bundled headers and available to user code:

`__APPLE__`, `__MACH__`, `__x86_64__`, `__amd64__`, `__LP64__`, `_LP64`, `__CHAR_BIT__`, `__SIZEOF_*__` for the basic types and pointers, `__INT_MAX__`, `__LONG_MAX__`, `__LONG_LONG_MAX__`, `__SCHAR_MAX__`, `__SHRT_MAX__`, `__WCHAR_TYPE__`, `__SIZE_TYPE__`, `__PTRDIFF_TYPE__`, `__INTPTR_TYPE__`, `__CHAR_UNSIGNED__` is not defined (`char` is signed).

`-dM -E` prints the final macro table.

### 6.6 Output and dependencies

- `-E` writes tokens with their original spacing hints (`TF_BOL`, `TF_SPACE`) and GCC-style line markers `# <line> "<file>" [1|2]` when the file changes or an include returns. `-P` drops the markers; `-C` keeps comments.
- The preprocessor records every file opened, which is what `-M`, `-MM`, `-MD`, `-MF` and `-MT` use.

### 6.7 Interface

```c
Cpp *cpp_create(CompilerContext *, const CppOptions *);
bool  cpp_add_define(Cpp *, const char *text);      // -D name[=value]
bool  cpp_add_undef(Cpp *, const char *name);       // -U
bool  cpp_add_predefined(Cpp *);
bool  cpp_add_include_dir(Cpp *, const char *dir, IncludeKind kind);
Token *cpp_run(Cpp *, uint32_t file_id, size_t *count);
void  cpp_write(FILE *, const Token *, size_t, const CppWriteOptions *);
const Vec *cpp_included_files(const Cpp *);
```

---

## 7. Types and layout

### 7.1 Representation

```c
typedef enum {
    TY_VOID, TY_BOOL, TY_CHAR, TY_SCHAR, TY_UCHAR, TY_SHORT, TY_USHORT,
    TY_INT, TY_UINT, TY_LONG, TY_ULONG, TY_LLONG, TY_ULLONG,
    TY_FLOAT, TY_DOUBLE, TY_LDOUBLE,
    TY_ENUM, TY_PTR, TY_ARRAY, TY_VLA, TY_FUNC, TY_STRUCT, TY_UNION
} TypeKind;

enum { Q_CONST = 1, Q_VOLATILE = 2, Q_RESTRICT = 4 };

typedef struct Type {
    TypeKind      kind;
    unsigned      quals;
    struct Type  *base;        // pointee / element / return type
    uint64_t      len;         // TY_ARRAY length; 0 means incomplete
    struct Expr  *vla_len;     // TY_VLA: element count expression
    struct Expr  *vla_size;    // TY_VLA: total byte size expression (filled by sema)
    struct Param *params;      // TY_FUNC parameter list; NULL when unprototyped
    unsigned      fn_flags;    // FN_PROTOTYPE | FN_VARIADIC | FN_ID_LIST
    struct Record *rec;        // TY_STRUCT / TY_UNION
    struct Enum   *en;         // TY_ENUM
} Type;

typedef struct Field {
    const char   *name;        // NULL for an unnamed bit-field
    Type         *type;        // declared type
    uint64_t      offset;      // byte offset of the storage unit
    unsigned      bit_off;     // bit offset within the storage unit
    unsigned      bit_width;   // 0 for a non-bit-field
    struct Field *next;
} Field;

typedef struct Record {
    const char *tag;
    Field      *fields;
    uint64_t    size;
    unsigned    align;
    bool        is_union;
    bool        complete;
} Record;
```

- Basic types and pointers to them are interned, so pointer equality implies type identity in the common cases. Qualified variants are created on demand.
- `TY_LDOUBLE` is a distinct type in the front end and is mapped to `double` by the back end (§12.1).
- `typedef` names are resolved to their underlying type at parse time; the declaration still records the name for diagnostics.

### 7.2 Compatibility and composite types

- `type_compatible(a, b)` implements C99 6.2.7: identical qualifiers, same kind, compatible element or parameter types, same parameter counts, and for arrays either equal lengths or one of them incomplete.
- `type_composite(a, b)` builds the composite type used when a function or object is declared more than once: the prototype wins over the unprototyped form, an array with a known size wins over an incomplete one.
- Enumerated types are compatible with `int`.

### 7.3 Layout

Sizes and alignments are in Appendix A.

Struct layout, with `bit_pos` in bits from the start of the record:

```
for each member:
    if bit-field of declared type T (size s bytes) and width w:
        if w == 0:  bit_pos = round_up(bit_pos, 8*s); align = max(align, s); continue
        if (bit_pos % (8*s)) + w > 8*s:  bit_pos = round_up(bit_pos, 8*s)
        field.offset = (bit_pos / (8*s)) * s          // storage unit
        field.bit_off = bit_pos - field.offset*8
        field.bit_width = w
        bit_pos += w
        align = max(align, s)
    else:
        bit_pos = round_up(bit_pos, 8*alignof(T))
        field.offset = bit_pos / 8
        bit_pos += 8*sizeof(T)
        align = max(align, alignof(T))
size = round_up((bit_pos + 7) / 8, align)
```

- Bit-fields are allocated from the least significant bit (little-endian) and never straddle an alignment boundary of their declared type. The declared type also raises the record's alignment.
- A plain `int` bit-field is signed.
- Unions take the size of their largest member, rounded up to the largest alignment; every member starts at offset 0.
- A flexible array member is allowed only as the last member, contributes no size, and may not be initialized.
- An empty struct or union is rejected (it is not valid C99).
- Anonymous struct and union members are C11 and are rejected.

---

## 8. Abstract syntax tree

### 8.1 Node kinds

| Category | Nodes |
|---|---|
| Expressions | `Ident`, `IntLit`, `FloatLit`, `CharLit`, `StringLit`, `Paren`, `Call`, `Binary`, `Unary`, `Postfix`, `Assign`, `Cond`, `Cast`, `ImplicitCast`, `Member`, `Subscript`, `Sizeof`, `CompoundLit`, `AddrOf`, `Deref`, `Comma`, `Poison` |
| Statements | `Compound`, `ExprStmt`, `If`, `While`, `DoWhile`, `For`, `Switch`, `Case`, `Default`, `Label`, `Goto`, `Break`, `Continue`, `Return`, `NullStmt`, `DeclStmt`, `Poison` |
| Declarations | `VarDecl`, `FuncDecl`, `TypedefDecl`, `FieldDecl`, `EnumConstDecl`, `RecordDecl`, `EnumDecl`, `ParamDecl` |
| Initializers | `InitExpr`, `InitList` (designators plus initializers), `InitString` |

Every expression node carries:

```c
typedef struct Expr {
    ExprKind  kind;
    SrcLoc    loc;
    Type     *type;        // set by sema
    bool      is_lvalue;   // set by sema
    ConstVal *const_val;   // set by sema when the expression is a constant expression
    ...operands...
} Expr;
```

### 8.2 Declaration nodes

```c
typedef struct VarDecl {
    DeclKind  kind;
    SrcLoc    loc;
    const char *name;
    Type     *type;
    StorageClass sc;            // SC_NONE, SC_EXTERN, SC_STATIC, SC_AUTO, SC_REGISTER, SC_TYPEDEF
    Linkage   linkage;          // LK_NONE, LK_INTERNAL, LK_EXTERNAL
    bool      is_inline;
    bool      is_tentative;
    bool      is_definition;
    Init     *init;
    struct VarDecl *next;       // declaration list within a scope
} VarDecl;
```

`FuncDecl` adds `ParamDecl *params`, `Stmt *body`, and a flag for the presence of a body. The parser records every declaration in its scope, so later passes can iterate declarations in order and look names up without re-walking the syntax.

### 8.3 AST dump

`-dump-ast` prints a stable indented form used by golden tests:

```
TranslationUnit
  FuncDecl main  type=func()->int  sc=none
    CompoundStmt
      ReturnStmt
        IntLit 0  type=int
```

Rules: two spaces per level; one node per line; attributes (`type=`, `lvalue=`, `sc=`, `const=`) follow the node name in a fixed order; source locations are not printed. The printer lives in `src/ast/ast_print.c` and is the only place that defines this format.

---

## 9. Parser

### 9.1 Structure

A hand-written recursive-descent parser over the token array.

- Binary operators use precedence climbing; the conditional and assignment operators are right-associative and are handled explicitly.
- The parser owns the scope chain (§9.2) and resolves every identifier to its declaration as it parses. This is required in C anyway, because the parser must know whether an identifier is a typedef name.
- The parser builds types for declarators and attaches them to declarations. It does not type-check expressions; that is sema's job.

### 9.2 Scopes and symbols

```c
typedef struct Scope {
    struct Scope *parent;
    HashMap      *names;   // identifier -> Decl *
    HashMap      *tags;    // tag name  -> RecordDecl * / EnumDecl *
} Scope;
```

| Scope | Contents |
|---|---|
| File scope | declarations and tags visible throughout the unit |
| Block scope | declarations and tags from the point of declaration to the end of the block |
| Function prototype scope | parameter names, visible until the end of the declarator |
| Function scope | labels, visible throughout the function body (labels live in their own namespace) |

Symbol namespaces: ordinary identifiers (objects, functions, typedefs, enum constants), tags (struct, union, enum), labels, and members (per record).

### 9.3 Declarations

- Declaration specifiers are parsed with a small state machine that tracks which type specifiers have been seen. The rule that resolves the typedef ambiguity: an identifier is treated as a typedef name only if no type specifier has been seen yet in the current specifier list.
- Storage classes: `typedef`, `extern`, `static`, `auto`, `register`. At most one per declaration; `register` on a file-scope object is an error.
- Type specifiers: `void`, `char`, `short`, `int`, `long`, `long long`, `signed`, `unsigned`, `_Bool`, `float`, `double`, `long double`, `struct`/`union` specifiers, `enum` specifiers, typedef names. Invalid combinations such as `short long` or `signed float` are errors.
- Qualifiers: `const`, `volatile`, `restrict`. Function specifier: `inline`.
- Declarators: pointers with qualifier lists, parenthesised declarators, array suffixes, function suffixes. The type is built from the inside out. Abstract declarators and type names use the same code with the identifier optional.
- Array suffixes: `[ ]`, `[ n ]`, `[ static n ]`, `[ const n ]`, `[ qualifiers static n ]`, `[ * ]`. Function and array suffixes on the wrong base type are errors (no array of functions, no function returning an array or a function).
- Parameter lists: a prototype, the single `void`, an empty list `()` (unprototyped), or an identifier list (allowed in declarations, rejected in definitions because C99 removed old-style definitions).
- Struct, union and enum specifiers with their own tag scope rules: a definition in an inner scope creates a new type; `struct S` without a body in an inner scope refers to the visible outer declaration; `struct S { … }` in an inner scope shadows it.
- Bit-fields: `: width` after the declarator; a width must be a constant expression in `0 … width of type`; a named bit-field has a type in `{_Bool, char, short, int, long, long long}` and their signed/unsigned variants; a zero width must be unnamed.
- Function definitions: the declarator must be a function declarator with a parameter type list; parameters are placed in the function's scope; `__func__` is declared implicitly.
- Each file-scope or block-scope declaration is added to the current scope and to the unit's declaration list.

### 9.4 Statements

`if` / `else`, `while`, `do` / `while`, `for` (with an optional declaration in the init clause), `switch` / `case` / `default`, `goto` and labels, `break`, `continue`, `return`, expression statements, null statements, and compound statements whose items may mix declarations and statements in any order.

Block item disambiguation:

1. An identifier followed by `:` is a label (labels have their own namespace, so this holds even for typedef names).
2. Otherwise, a token that can start a declaration specifier begins a declaration.
3. Otherwise it is a statement.

Constraint checks performed by the parser: `case` and `default` only inside `switch`; `break` only inside a loop or `switch`; `continue` only inside a loop; no duplicate labels or duplicate `default`.

### 9.5 Expressions

Precedence, lowest to highest: comma; assignment (`= += -= *= /= %= <<= >>= &= ^= |=`); conditional; `||`; `&&`; `|`; `^`; `&`; equality; relational; shift; additive; multiplicative; cast; unary (`++ -- & * + - ~ ! sizeof`); postfix (`[] () . -> ++ --`); primary.

- After `(`, the parser speculatively parses a type name. If that succeeds and the next token is `)`, the construct is a cast, or a compound literal when `{` follows. Otherwise the parser rewinds and parses a parenthesised expression. Rewinding is cheap because the input is a token array.
- `sizeof` takes either a type name or an expression; `sizeof` of a function type or a bit-field is an error, as is `sizeof(void)`.
- Compound literals: `( type-name ) { initializer-list }`.
- Subscript, member access and calls are ordinary postfix forms; `a[b]` is represented as `*(a + b)` only in sema, not in the AST.

### 9.6 Initializers

The parser builds an initializer tree that preserves the written structure: `InitList` with optional designators (`.name`, `[const-expr]`), `InitExpr`, and `InitString` for string initializers. Sema performs brace elision, flattening and overlap detection (§10.6).

### 9.7 Error recovery

On a syntax error the parser records the diagnostic, creates a `Poison` node, and skips tokens until a synchronisation point: `;` or `}` at the current brace depth, or a keyword that starts a declaration or statement. Recovery is bounded by the global error limit. Poisoned subtrees are ignored by sema so that one mistake does not produce a cascade.

### 9.8 Interface

```c
Parser *parser_create(CompilerContext *, Token *toks, size_t n);
TranslationUnit *parse_translation_unit(Parser *);
```

---

## 10. Semantic analysis

### 10.1 Responsibilities

- Compute the type and value category of every expression.
- Insert implicit conversions explicitly, so later stages never have to infer them.
- Check every constraint the standard states, and diagnose violations.
- Fold constant expressions.
- Flatten initializers.
- Resolve storage duration, linkage and C99 `inline` semantics.
- Lower variably modified types to runtime operations.

### 10.2 Conversions

| Conversion | Rule |
|---|---|
| Integer promotion | Types with rank below `int` become `int`, or `unsigned int` if `int` cannot represent all values (never happens on this target). |
| Usual arithmetic conversions | Rank order `long long` > `long` > `int`. If the unsigned operand's rank is at least the signed operand's rank, the result is the unsigned type. Otherwise, if the signed type can represent every value of the unsigned type, the result is the signed type; otherwise it is the unsigned version of the signed type. |
| Array to pointer | An array expression, except as the operand of `sizeof`, `&` or a string-literal initializer, becomes a pointer to its first element. |
| Function to pointer | A function designator becomes a pointer to function. |
| Lvalue conversion | Drops qualifiers and, for bit-fields, yields the declared type's value. |
| To `_Bool` | Any scalar compared against zero: the result is 0 or 1. |
| Assignment | The constraints of 6.5.16.1. Incompatible pointer types and pointer/integer mixes without a cast are errors; a null pointer constant is accepted for any pointer type. |
| Default argument promotions | `float` becomes `double`; integer promotions apply; applied to variadic arguments and to calls through an unprototyped type. |

Each conversion becomes an `ImplicitCast` node with a kind (`IC_INT_PROM`, `IC_USUAL_ARITH`, `IC_ARRAY_DECAY`, `IC_FUNC_DECAY`, `IC_LVALUE`, `IC_TO_BOOL`, `IC_PTR_CONV`, `IC_ASSIGN`, `IC_DEFAULT_ARG`).

### 10.3 Value categories

An expression is an lvalue if it designates an object: identifiers of object type, string literals, subscript results, member accesses of lvalues, dereferences, and compound literals. An lvalue is modifiable when it is not an array, is complete, is not qualified, and, for records, has no qualified member at any depth. Bit-fields are modifiable lvalues unless qualified.

### 10.4 Constraint checks

The checks below are the ones that define "supports C99" in practice. Each maps to a diagnostic in Appendix E.

- **Identifiers**: undeclared identifiers are errors. Implicit function declarations are errors (C99 removed them). Implicit `int` is an error.
- **Operators**: operand types must be arithmetic, or pointer where the operator allows it; `&&`, `||`, `!`, `?:` require scalars; shifts require integers; `%` requires integers; `&`, `|`, `^`, `~` require integers; `*` requires a pointer; `&` requires an lvalue (or a function designator); assignment requires a modifiable lvalue on the left; `++`/`--` require arithmetic or pointer operands.
- **Pointers**: subtraction requires compatible pointer types; comparison requires compatible types or one side to be `void *`; addition requires an integer; the pointed-to type must be complete for `+`, `-`, `[]` and `->`.
- **Calls**: argument count must match a prototype; each argument must be assignment-compatible with its parameter; a call through a non-function type is an error.
- **Members**: `.` requires a record; `->` requires a pointer to a record; the member must exist.
- **Declarations**: no redeclaration with a different type in the same scope; a file-scope object may have at most one initializer; a block-scope object with `extern` must have a visible file-scope declaration; `static` and `extern` on a parameter are errors; an array of unknown size at file scope must be completed by a later definition or initializer.
- **Statements**: `case` labels must be integer constant expressions, unique after conversion to the promoted type of the controlling expression; `return` with a value in a `void` function and `return` without a value in a non-`void` function are errors; `goto` must name a label in the same function.
- **Initializers**: the initializer type must be compatible; too many initializers is an error; a non-constant initializer for a static object is an error; overlapping initializations of the same subobject are diagnosed.
- **Constant expressions**: an integer constant expression must have integer type and be evaluable at translation time; signed overflow in a constant expression is an error; an array size must be a positive integer constant expression or a VLA size.

### 10.5 Constant expressions

```c
typedef struct ConstVal {
    enum { CV_INT, CV_FLOAT, CV_ADDR } kind;
    union {
        struct { uint64_t bits; bool is_unsigned; } i;
        double f;
        struct { const char *sym; int64_t off; } addr;   // symbol + byte offset, or NULL sym for an absolute address
    };
} ConstVal;
```

- Integer constant expressions are evaluated with overflow detection. The evaluator tracks signedness so that unsigned wraparound is well defined and signed overflow is diagnosed.
- Arithmetic constant expressions may mix integers and floating constants.
- Address constants are `&object`, `&object + offset`, `array` (decayed), string literals, function designators, and `&((T *)0)->member`, which yields the member's offset as an integer. This is what makes `offsetof` work without a builtin.
- The evaluator is used for enumerator values, array sizes, bit-field widths, `case` labels, static initializers, and `sizeof` of non-VLA types.
- Interface: `bool const_eval(Expr *, ConstVal *, Diag *)` plus typed helpers `const_eval_int`, `const_eval_addr`.

### 10.6 Initializers

Flattening turns an initializer tree into an ordered list of `(byte offset, type, value)` writes plus zero fill:

- Designators set the current object; subsequent initializers continue from the next subobject in declaration order.
- Brace elision: when a sub-aggregate's initializer does not start with `{`, the flattener consumes as many initializers as the sub-aggregate needs from the enclosing list.
- String initializers of character and wide-character arrays copy the literal and zero the remainder.
- A later initializer for an already initialized subobject overrides the earlier one and is diagnosed under `-Wextra`.
- Static objects: gaps and padding are zero; the result is emitted as data (§12.7).
- Automatic aggregates: zero fill with `IR_MEMSET`, then the listed elements are stored. A full brace list may skip the zero fill when every byte is covered.
- VLAs may not be initialized.

### 10.7 Storage, linkage and `inline`

- File-scope objects: `static` gives internal linkage; `extern` or no storage class gives external linkage.
- A file-scope declaration without an initializer and without `extern` is a tentative definition. If no external definition appears in the unit, it is emitted as a zero-initialized definition in `__DATA,__bss` (no common-symbol semantics).
- Block-scope objects: `static` gives static storage and no linkage; `extern` refers to a file-scope declaration; otherwise automatic storage.
- Redeclarations merge through `type_composite`.
- C99 `inline`:
  - If every file-scope declaration of a function in the unit has `inline` without `extern`, the definition is an **inline definition**: no code is emitted, and any use refers to an external definition that the program must provide in another unit.
  - If any file-scope declaration has `extern`, or is a declaration without `inline`, the definition is an **external definition** and is emitted.
  - `static inline` functions have internal linkage and are emitted when used.
  - Because ncc does not inline, an inline definition that is called from the same unit links against the external definition, exactly as the standard describes.

### 10.8 Variably modified types

- `TY_VLA` carries the element-count expression. Sema evaluates it once, at the point of declaration, and stores a byte-size expression.
- `sizeof` of a VLA type is a runtime expression of type `size_t`, and the operand is evaluated for its side effects.
- Pointer arithmetic on a pointer to a VLA element type scales by the runtime element size.
- VLA parameters adjust to pointers to VLA types; `sizeof(a)` for `int a[n][m]` is 8 while `sizeof(*a)` is runtime.
- Constraints: a VLA object may not have static storage duration, may not be a member of a struct or union, may not have an initializer, and an ordinary identifier with a variably modified type must have block scope or function-prototype scope.
- `goto` into the scope of a VLA from outside is an error. Sema records the block depth of each VLA and each label and rejects the jump when it would enter a VLA scope.
- Lowering is described in §11.4.

### 10.9 Other semantics

- `__func__` is a `static const char[]` holding the function name, declared implicitly in every function body.
- Wide string literals have type `wchar_t[]`; wide character constants have type `wchar_t`.
- Compound literals at file scope have static storage duration and require constant initializers; at block scope they have automatic storage duration and the lifetime of the enclosing block.
- `volatile` accesses are marked so that no pass removes or merges them.
- `restrict` is parsed and recorded; no optimisation depends on it.
- `static` and qualified array parameters (`int a[static 10]`, `int a[const 10]`) are parsed; the qualifiers are applied to the adjusted pointer type, and the size hint is ignored.
- Reaching the closing brace of `main` returns 0. For other functions, falling off the end of a non-`void` function warns under `-Wall`.

### 10.10 Interface

```c
Sema *sema_create(CompilerContext *, TranslationUnit *);
bool  sema_check(Sema *);
```

---

## 11. Intermediate representation

### 11.1 Shape

- A module holds functions and globals.
- A function holds parameters, stack slots, virtual registers and basic blocks.
- A basic block is a sequence of instructions ending in exactly one terminator.
- Instructions are three-address: at most one destination virtual register and up to three operands.
- Memory accesses carry an explicit address mode and an explicit size.

```c
typedef enum { MT_VOID, MT_I8, MT_I16, MT_I32, MT_I64, MT_F32, MT_F64 } MachineType;

typedef struct {
    enum { ADDR_VREG, ADDR_SLOT, ADDR_GLOBAL } kind;
    int         base;     // ADDR_VREG: vreg holding the base pointer; ADDR_SLOT: slot index
    int         index;    // index vreg or -1
    unsigned    scale;    // 1, 2, 4, 8
    int64_t     disp;     // constant displacement
    const char *sym;      // ADDR_GLOBAL: symbol name
} IrAddr;

typedef struct {
    enum { OP_VREG, OP_IMM, OP_ADDR } kind;
    MachineType ty;
    int         vreg;     // OP_VREG
    uint64_t    imm;      // OP_IMM: integer bits, or the IEEE-754 bit pattern for floats
    IrAddr      addr;     // OP_ADDR: address of memory, used for aggregates
} IrOperand;
```

### 11.2 Instructions

| Group | Opcodes |
|---|---|
| Data movement | `MOV`, `LOAD`, `STORE`, `ADDR` |
| Integer arithmetic | `ADD`, `SUB`, `MUL`, `SDIV`, `UDIV`, `SREM`, `UREM`, `NEG` |
| Bitwise and shifts | `AND`, `OR`, `XOR`, `NOT`, `SHL`, `LSHR`, `ASHR` |
| Comparison | `CMP` with predicate `EQ NE SLT SLE SGT SGE ULT ULE UGT UGE` (float comparisons use the same predicates with a float operand type); result is `MT_I32`, 0 or 1 |
| Conversion | `CONV` with kind `TRUNC SEXT ZEXT TO_BOOL F2SI F2UI SI2F UI2F FEXT FTRUNC BITCAST PTR2INT INT2PTR` |
| Control flow | `JMP`, `BR`, `SWITCH`, `RET`, `CALL` |
| Stack and memory | `ALLOCA`, `STACK_SAVE`, `STACK_RESTORE`, `MEMCPY`, `MEMSET` |

Flags: `IR_VOLATILE` on `LOAD` and `STORE`; `IR_UNSIGNED` where signedness is not implied by the opcode; a source location on every instruction.

`CALL` carries the callee operand (global symbol or virtual register), a list of arguments (operand plus machine type, or an address plus size and alignment for aggregates), the return type or, for aggregates, the destination slot, and a variadic flag. ABI decisions are made by the back end so the IR stays target-neutral.

### 11.3 Lowering rules

| Construct | Lowering |
|---|---|
| Scalars | Evaluate into a virtual register of the matching machine type. |
| Aggregates | Never live in a register. An aggregate expression yields an address. Rvalue aggregates (call results, compound literals, conditional expressions) are materialised in a temporary slot. |
| Struct assignment, pass and return by value | `MEMCPY` into the destination or a temporary. |
| Member access | Folded into the address mode: `s.m` becomes `SLOT(s)+offset`, `p->m` becomes `VREG(p)+offset`. |
| Array subscript | `base + index*scale` folded into the address mode when the scale is a constant; otherwise explicit `MUL` and `ADD`. |
| `&&`, `||` | Branches; the result is written in each arm. |
| `?:` | Branches; the result is written in each arm, in a register or a temporary slot. |
| Assignment and compound assignment | Evaluate the lvalue address once, then load, operate, convert and store. Bit-fields use the sequences in §12.5. |
| `++`, `--` | Load, add or subtract one (scaled for pointers), store; the result is the old or new value as required. |
| Comma | Evaluate both; the result is the second. |
| Conditions | Any scalar is compared against zero. |
| `if`, `while`, `do`, `for` | Blocks and branches. `for` evaluates the init clause once. |
| `switch` | `SWITCH` with the promoted controlling value and a list of case blocks. The back end chooses between a jump table and a compare tree. |
| `break`, `continue`, `goto`, labels | Block stacks per loop and per switch; labels map to blocks. |
| `return` | `RET` with the value, or `RET` plus a `MEMCPY` into the return slot for aggregates. |
| Function calls | `CALL`; arguments are evaluated left to right into registers or temporary slots. |
| Automatic initializers | `MEMSET` for zero fill, then stores in declaration order. |
| Static initializers | Not IR: emitted as data (§12.7). |

### 11.4 VLA lowering

- At the declaration: evaluate the byte-size expression, then `ALLOCA` it.
- A block that contains a VLA declaration begins with `STACK_SAVE` into a hidden slot and ends with `STACK_RESTORE` on every exit path (fall-through, `break`, `continue`, `goto` out of the block). `return` needs no restore because the epilogue rebuilds the frame.
- A loop body containing a VLA therefore allocates and frees on every iteration.
- `sizeof(vla)` lowers to the stored size expression.
- Functions that use `ALLOCA` are marked so the back end keeps a frame pointer and addresses everything through `%rbp` (§12.3).

### 11.5 Passes

| Pass | Effect |
|---|---|
| Constant folding | Folds operations with constant operands, comparisons, conversions, and branches on constant conditions; applies identities such as `x + 0`, `x * 1`, `x & 0`, `x | ~0`. |
| Copy propagation | Replaces uses of a virtual register with its single copy source when no redefinition intervenes. |
| Dead code elimination | Removes instructions with no side effects whose results are unused, unreachable blocks, and branches to the next block. Volatile accesses and calls are never removed. |
| Peephole | Removes `MOV x, x`, redundant loads after stores to the same address within a block, and jumps to jumps. |

- `-O0` runs no passes. Sema has already folded every expression the language requires to be constant.
- `-O1` runs folding, copy propagation, dead code elimination and peephole, repeated until nothing changes or three rounds have run.
- `-O2` is accepted and behaves as `-O1`.
- The passes never remove a `volatile` access, a call or a store: the IR marks volatile loads and stores with `IR_VOLATILE`, which the front end sets from the qualifiers of the accessed type (including a member of a volatile object).
- A block always keeps its terminator. A jump to the block that follows it in layout order is therefore elided during emission (§12.7) rather than in the IR.
- Copy propagation is block-local: a copy is remembered until either the destination or its source is redefined in the same block. Because virtual registers are never clobbered by a call, memory writes do not invalidate a copy.
- Unused operand slots in an instruction are zeroed, which looks like virtual register 0; the passes therefore consult a per-opcode table of the operands each instruction reads.
- Later work may add SSA construction and `mem2reg` for locals whose address is never taken (§21).

### 11.6 Printer

`-dump-ir` prints a stable textual form; it is the contract for IR golden tests.

```
module {
  global @counter : i32 align 4 = 0
  func @add(i32 %p0, i32 %p1) -> i32 {
  bb0:
    %2 = add i32 %p0, %p1
    ret i32 %2
  }
}
```

Rules: blocks are numbered in creation order; virtual registers are numbered after parameters; slot references print as `slot<N>`; addresses print as `[base + index*scale + disp]`, `[slot<N> + disp]` or `[@sym + disp]`; every instruction prints its opcode, machine type and operands in a fixed order.

---

## 12. Code generation: x86-64

### 12.1 Target and ABI

- **Syntax**: AT&T. **Object format**: Mach-O. Symbols have a leading underscore: `_main`, `_printf`.
- **Code model**: position-independent. An object defined in this translation unit is reached with `leaq sym(%rip), %reg` and `movl sym(%rip), %reg`; an object defined elsewhere is reached through the GOT (`movq _sym@GOTPCREL(%rip), %reg`), which is the only form the Mach-O linker accepts for data in a dynamic library. Calls use `callq _sym`, or `callq *%r11` for an indirect callee.
- **External references in data**: a relocation in an initializer names the symbol directly; the linker binds it at load time.
- **Stack**: 16-byte aligned at every call. After the prologue's `pushq %rbp`, `%rsp` is 16-byte aligned and stays so.
- **No red zone**: never write below `%rsp` without adjusting it.
- **Integer arguments**: `%rdi`, `%rsi`, `%rdx`, `%rcx`, `%r8`, `%r9`. **Floating arguments**: `%xmm0` to `%xmm7`. Remaining arguments go on the stack, pushed right to left, each occupying a multiple of 8 bytes, with the whole area 16-byte aligned.
- **Returns**: integers in `%rax` and `%rdx`; floats in `%xmm0` and `%xmm1`; aggregates larger than 16 bytes, or classified MEMORY, are returned through a hidden pointer passed in `%rdi` and returned in `%rax`.
- **Callee-saved**: `%rbx`, `%rbp`, `%r12` to `%r15`. All other general registers and all XMM registers are caller-saved.
- **Variadic functions**: `%al` holds the number of vector registers used, both at the call and on entry. The callee saves `%rdi`, `%rsi`, `%rdx`, `%rcx`, `%r8`, `%r9` and, when `%al` is non-zero, `%xmm0` to `%xmm7` into a 176-byte register save area.
- **`va_list`**:

```c
typedef struct {
    unsigned int gp_offset;        // next general register slot, 0..48
    unsigned int fp_offset;        // next vector register slot, 48..176
    void        *overflow_arg_area;// next stack argument
    void        *reg_save_area;    // base of the 176-byte save area
} __va_list_tag;
typedef __va_list_tag va_list[1];  // 24 bytes, matches libc
```

The bundled `stdarg.h` maps `va_start`, `va_arg`, `va_end` and `va_copy` to the compiler builtins `__builtin_va_start`, `__builtin_va_arg`, `__builtin_va_end` and `__builtin_va_copy`. `__builtin_va_arg` is lowered as:

- INTEGER class, size ≤ 8: if `gp_offset <= 40`, read from `reg_save_area + gp_offset` and add 8; otherwise read from `overflow_arg_area` and add 8.
- SSE class, size 8: if `fp_offset <= 160`, read from `reg_save_area + fp_offset` and add 16; otherwise read from `overflow_arg_area` and add 8.
- MEMORY class: read from `overflow_arg_area`, aligned to the type's alignment, then advance by the size rounded up to 8.
- Two-eightbyte aggregates: if enough registers of each needed class remain, copy both eightbytes into a temporary; otherwise take the whole object from the overflow area.

- **`long double`**: accepted by the front end, mapped to `double` in the back end. `sizeof(long double)` is 8 instead of 16 and `LDBL_*` in the bundled `float.h` reflect `double`. This is the one documented ABI deviation. True x87 support is future work (§21).

### 12.2 Argument classification

The System V eightbyte algorithm, restricted to the classes this compiler can produce (INTEGER, SSE, MEMORY):

```
classify(type):
    if size(type) > 16: return MEMORY
    classes = [NO_CLASS, NO_CLASS]
    for each scalar field at byte offset o:
        c = is_floating(field) ? SSE : INTEGER
        classes[o / 8] = merge(classes[o / 8], c)
    if any class is MEMORY: return MEMORY
    return classes

merge(a, b):
    if a == b or b == NO_CLASS: return a
    if a == NO_CLASS: return b
    if a == INTEGER or b == INTEGER: return INTEGER   // INTEGER wins over SSE
    return SSE
```

Assignment of an argument list:

```
for each argument in order:
    cls = classify(arg)
    if cls is MEMORY or the needed registers are not all available:
        place the whole argument on the stack
    else:
        reserve the registers: INTEGER eightbytes take the next general
        registers in order, SSE eightbytes take the next vector registers
```

A later argument may still use registers after an earlier one was placed on the stack. The hidden return pointer, when present, is the first INTEGER argument. The return value's classes map to `%rax`, `%rdx`, `%xmm0`, `%xmm1`.

### 12.3 Frame layout

```
high addresses
  incoming stack arguments                 16+k(%rbp)
  return address                            8(%rbp)
  saved %rbp                                0(%rbp)   <- frame pointer
  saved callee-saved registers              -8 … -40(%rbp)
  stack slots for addressable locals
  spill slots for virtual registers
  temporaries for aggregate arguments and returns
low addresses                              <- %rsp, 16-byte aligned
```

- Every slot records a size and an alignment; the frame is laid out from the largest alignment down, and the total static size is rounded up to a multiple of 16.
- Locals and spills are addressed from `%rbp`, so `%rsp` may move during the body.
- Outgoing stack arguments: at a call with `n` bytes of stack arguments, `subq $round_up(n,16), %rsp`, write the arguments at `0(%rsp)` upward, `callq`, then `addq`. Because the static frame is a multiple of 16 and `ALLOCA` rounds to 16, `%rsp` is 16-byte aligned before the adjustment and stays aligned at the call.
- The prologue is `pushq %rbp; movq %rsp, %rbp; subq $frame, %rsp` plus saving used callee-saved registers. The epilogue restores them, then `leave; retq`.
- Functions using `ALLOCA` never address anything from `%rsp`.

### 12.4 Registers

| Role | Registers |
|---|---|
| Allocatable, caller-saved | `%rsi`, `%rdi`, `%r8`, `%r9` |
| Allocatable, callee-saved | `%rbx`, `%r12`, `%r13`, `%r14`, `%r15` |
| Fixed: return, division, shift count | `%rax`, `%rdx`, `%rcx` |
| Fixed: scratch | `%r10`, `%r11` |
| Reserved | `%rsp`, `%rbp` |
| Allocatable vector | `%xmm8` to `%xmm15` |
| Fixed vector: arguments, returns, scratch | `%xmm0` to `%xmm7` |

Keeping the fixed registers out of the allocator removes most pre-colouring conflicts. The remaining ones are the argument registers `%rdi`, `%rsi`, `%r8`, `%r9` and are handled by the parallel-move resolver (§12.6).

### 12.5 Instruction selection

Selection is a direct, per-opcode mapping with a two-address adjustment: when the destination differs from the first source, a `mov` is emitted first. Type suffixes follow the machine type: `b`, `w`, `l`, `q`.

| IR | x86-64 |
|---|---|
| `MOV` | `mov` register to register or `movabsq $imm64, %reg` when the constant does not fit a sign-extended 32-bit immediate. |
| `LOAD` | `mov` from the address mode with a zero- or sign-extending form for 8- and 16-bit values, chosen by the operand's signedness. |
| `STORE` | `mov` to the address mode, using the narrow form for 8- and 16-bit values. |
| `ADDR` | `leaq` of the address mode, or `leaq sym(%rip), %reg`. |
| `ADD`, `SUB`, `AND`, `OR`, `XOR` | `add`, `sub`, `and`, `or`, `xor` with a register or a 32-bit immediate. |
| `MUL` | `imul` two-operand form. |
| `SDIV`, `SREM` | `cltd` or `cqto`, then `idivl`/`idivq`; quotient in `%eax`/`%rax`, remainder in `%edx`/`%rdx`. |
| `UDIV`, `UREM` | `xorl %edx, %edx`, then `divl`/`divq`. |
| `SHL`, `LSHR`, `ASHR` | Count in `%cl`, then `shl`/`shr`/`sar`. |
| `NEG`, `NOT` | `neg`, `not`. |
| `CMP` integer | `cmp`, then `setcc`, then `movzbl` to widen. |
| `CMP` float | `ucomiss`/`ucomisd` with the operand order that makes the predicate a single condition; `==` uses `sete` and `setnp` combined with `andb`; `!=` uses `setne` and `setp` combined with `orb`. |
| `CONV` | See the conversion table below. |
| `BR` | `cmp $0`, then `jne`/`je`. |
| `JMP` | `jmp`. |
| `SWITCH` | Jump table or compare tree (§12.5.3). |
| `CALL` | Argument moves (§12.6), `callq _sym` or `callq *%reg`, then result moves. |
| `RET` | Move the result into the return registers, then the epilogue. |
| `ALLOCA` | Round the size up to 16, `subq %rax, %rsp`. |
| `STACK_SAVE`, `STACK_RESTORE` | `movq %rsp, slot(%rbp)` and `movq slot(%rbp), %rsp`. |
| `MEMCPY`, `MEMSET` | Fixed sizes up to 32 bytes use `movq`/`movdqa` pairs through scratch registers; larger sizes call `memcpy`/`memset`. |

**Conversions**

| From → to | Sequence |
|---|---|
| `i8`/`i16` → `i32` | `movsbl`/`movzbl`/`movswl`/`movzwl` |
| `i32` → `i64` | `movslq` |
| `u32` → `i64` | `movl %eax, %eax` |
| `i64` → `i32`/`i16`/`i8` | Use the 32-bit or narrower register; no instruction needed |
| any integer → `_Bool` | `cmp $0`, `setne`, `movzbl` |
| `f32` ↔ `f64` | `cvtss2sd` / `cvtsd2ss` |
| `i32`/`i64` → `f32`/`f64` | `cvtsi2ssl` / `cvtsi2sdl` / `cvtsi2sdq` |
| `u32` → `f32`/`f64` | Zero-extend to 64 bits, then convert as signed |
| `u64` → `f32`/`f64` | Shift right by one, convert, then add the result to itself, preserving the low bit |
| `f32`/`f64` → `i32`/`i64` | `cvttss2sil` / `cvttsd2sil` / `cvttsd2siq` |
| `f32`/`f64` → `u64` | Compare against 2^63, subtract when needed, convert, then flip the sign bit |
| `f64` → `u32` | Convert to `i64`, then truncate |
| float negation | `xorps`/`xorpd` with a sign-mask constant from the constant pool |
| `f64` ↔ `i64`, `f32` ↔ `i32` bit patterns | `movq`/`movd` between register files |

**Bit-fields**

- Load: read the declared storage type at the field's storage unit, then `shl` by `64 - width - bit_off` and `sar`/`shr` by `64 - width`, using 64-bit registers.
- Store: read the storage unit, clear the field's bits with a mask, OR in the new value shifted into place, and write back. A volatile bit-field is read once and written once.

**12.5.3 Switch**

- A jump table when the controlling type fits in 32 bits, there are at least four cases, and the range is at most ten times the case count. The table holds 32-bit offsets relative to its own base and lives in `__TEXT,__const`; the code range-checks, loads the offset, adds the base and jumps indirectly.
- Otherwise a balanced binary search over the sorted case values with `cmp` and conditional branches.

### 12.6 Register allocation

1. **Liveness**: iterative dataflow over the control-flow graph until a fixed point. Successors come from the terminator: both targets of a branch, every case of a switch, every entry of a jump table for an indirect jump, and the next block for a block without a terminator. A read-modify-write instruction counts its destination as a use as well as a definition, and `POP` counts its operand as a definition.
2. **Intervals**: instruction positions are two per instruction, uses at `2i` and definitions at `2i+1`. Each virtual register gets one interval `[start, end]` covering every position where it is live, extended to the block boundaries for values that are live in or out; holes are left unmodelled, which is conservative.
3. **Fixed registers**: `%rax`, `%rdx`, `%rcx`, `%r10`, `%r11` and `%xmm0` to `%xmm7` are never allocated; `%rsi`, `%rdi`, `%r8`, `%r9`, `%rbx`, `%r12` to `%r15` and `%xmm8` to `%xmm15` are. An interval that spans a call may not use a caller-saved register, which forces it into a callee-saved register or a spill slot.
4. **Linear scan**: intervals are processed in order of start position. At each step expired intervals are retired, the first free register is chosen, and when none is free the active interval with the furthest end is spilled if that helps, otherwise the current interval is.
5. **Spill slots** are eight bytes each and hold a whole register, so a reload never loses the upper bits of a narrow value. A spilled value used as a base address without an index is folded into the frame displacement; otherwise it is loaded into a scratch register.
6. **Scratch registers** are chosen per instruction from the fixed registers, skipping the ones the instruction already uses and the ones it reads implicitly (`%cl` for shifts, `%rdx:%rax` for division).
7. **Parallel moves**: call arguments and aggregate moves are emitted as a set of simultaneous moves, each with its own width. The resolver emits them in an order that respects dependencies and breaks cycles with `%r10`. The callee of an indirect call is loaded into `%r11` before the argument moves, and `%r11` is reserved while a parallel move is rewritten.
8. **Callee-saved use** is reported so the prologue and epilogue save and restore exactly the registers used.

### 12.7 Emission

- **Functions**: `.section __TEXT,__text`, `.globl _name` for external linkage, `.p2align 4`, an optional `.cfi_startproc` / `.cfi_endproc` pair with the frame offsets needed by the unwinder. Block labels are `.L<func>.<n>` and stay out of the symbol table.
- **Data sections**:
  - `__TEXT,__cstring` for string literals.
  - `__TEXT,__const` for scalar constants and jump tables without relocations.
  - `__DATA,__const` for read-only data that contains relocations, such as pointer tables.
  - `__DATA,__data` for mutable initialized objects.
  - `__DATA,__bss` with `.zero` for zero-initialized objects and tentative definitions.
- **Alignment**: `.p2align` before each object.
- **Relocations**: `.quad _sym + offset` for address constants; nothing else needs explicit handling.
- **Constant pool**: floating literals and vector masks are emitted once per module with `.long`/`.quad` and referenced RIP-relative.
- **Static initializers**: written as a byte image: `.zero` for gaps, `.byte`/`.short`/`.long`/`.quad` for scalars, `.asciz` for strings, `.quad _sym+off` for address constants.
- **Determinism**: emission order is functions in source order, then globals in declaration order, then constants in first-use order.
- The object-format specifics are isolated in `codegen/objfmt.c` so that an ELF variant can be added without touching instruction selection (§21).

---

## 13. Driver

### 13.1 Command line

```
ncc [options] file...
```

| Option | Meaning | Status |
|---|---|---|
| `-o <file>` | Output file. Defaults: `a.out` when linking, `<base>.o` with `-c`, `<base>.s` with `-S`, standard output with `-E`. `-o -` writes to the standard output. | v1 |
| `-c` | Compile and assemble, but do not link. | v1 |
| `-S` | Stop after code generation and emit assembly. | v1 |
| `-E` | Preprocess only. | v1 |
| `-fsyntax-only` | Parse and check, produce no output. | v1 |
| `-I <dir>`, `-I<dir>` | Add an include search directory. | v1 |
| `-iquote <dir>` | Add a directory searched only for `"…"` includes. | v1 |
| `-D <name>[=<value>]`, `-D<name>[=<value>]` | Predefine a macro. The value defaults to `1`. | v1 |
| `-U <name>` | Undefine a macro. | v1 |
| `-include <file>` | Process a header before the main source file. | v1 |
| `-nostdinc` | Do not search the bundled include directory. | v1 |
| `-std=c99` | Accepted. `-std=gnu99` and `-ansi` are accepted as aliases; any other value is an error. | v1 |
| `-fno-trigraphs` | Disable trigraph replacement. | v1 |
| `-Wall`, `-Wextra`, `-Werror`, `-w` | Warning control. | v1 |
| `-ferror-limit=<n>` | Stop after `n` errors. Default 20. | v1 |
| `-fcolor-diagnostics` | Colourise diagnostics. Off by default. | v1 |
| `-O0`, `-O1`, `-O2` | Optimisation level. Default `-O0`. | v1 |
| `-g` | Emit line tables (`.file`/`.loc`) for debuggers. | later |
| `-M`, `-MM`, `-MD`, `-MF`, `-MT` | Dependency output. | later |
| `-P`, `-C` | `-E` formatting: no line markers; keep comments. | v1 |
| `-dM` | With `-E`, print the macro table instead of the source. | v1 |
| `-l<lib>`, `-L<dir>`, `-Wl,<arg>`, `-static`, `-nostdlib` | Passed to the linker in the order given. | v1 |
| `-arch x86_64` | Accepted and checked against the target. | v1 |
| `-dump-tokens`, `-dump-ast`, `-dump-ir` | Developer dumps. | v1 |
| `-v`, `-###` | Print the commands executed; print without running. | v1 |
| `--help`, `--version` | Usage and version. | v1 |

Any other option is an error that names the option and suggests `--help`.

### 13.2 Inputs and outputs

- `.c` is compiled; `.s` and `.S` are assembled; `.o`, `.a`, `.dylib`, `.so` and unknown extensions are passed to the linker.
- `-o` with `-c`, `-S` or `-E` and more than one input is an error.
- `-E` with several inputs concatenates the results.
- Inputs and linker flags keep their command-line order.

### 13.3 External tools

- Assembling: `cc -arch x86_64 -c <in.s> -o <out.o>`.
- Linking: `cc -arch x86_64 <objects> <linker flags> -o <out>`.
- On non-Darwin hosts `-m64` replaces `-arch x86_64`.
- The program is `NCC_CC` when set, otherwise `cc`.
- Temporary files use the prefix `ncc-` in `$TMPDIR` and are removed on normal exit and on `SIGINT`/`SIGTERM`.
- A tool that cannot be started, or that exits non-zero, produces a driver error and exit status 1.

### 13.4 Locating the bundled headers

1. `NCC_INCLUDE_DIR` when set to a non-empty value.
2. `../include`, `../../include` or `include` relative to the directory of the executable, whichever exists first. The path is normalised and made relative to the working directory when it lies below it, so that the line markers of `-E` output do not depend on where the compiler was built.
3. The compiled-in `NCC_PREFIX/include`.

The executable's directory comes from `_NSGetExecutablePath` on macOS and `/proc/self/exe` on Linux, with `argv[0]` as a fallback.

### 13.5 Exit status

| Status | Meaning |
|---|---|
| 0 | Success |
| 1 | Compilation, assembly or link failure |
| 2 | Invalid command line or unreadable input |

---

## 14. Bundled headers

The `include/` directory holds headers that ncc can parse and that match the system libc's ABI, so programs link against the real libc.

| Header | Contents |
|---|---|
| `stddef.h` | `size_t`, `ptrdiff_t`, `wchar_t`, `NULL`, `offsetof` (null-pointer idiom), `max_align_t` |
| `stdint.h`, `inttypes.h` | Exact-width, least-width, fastest and pointer-sized types; limits; `PRI*`/`SCN*` format macros |
| `stdbool.h` | `bool`, `true`, `false`, `__bool_true_false_are_defined` |
| `stdarg.h` | `va_list` and the four macros, implemented with compiler builtins |
| `limits.h`, `float.h`, `iso646.h` | Target constants and operator macros |
| `stdio.h` | `FILE` as an opaque type, the streams, `printf` family, `fopen`/`fclose`/`fread`/`fwrite`, `fgets`/`fputs`/`puts`/`putchar`/`getchar`, `fseek`/`ftell`, `snprintf`/`vsnprintf`, `perror`, `remove`/`rename` |
| `stdlib.h` | Allocation, `exit`/`abort`/`atexit`, `atoi`/`strtol`/`strtoul`/`strtoll`/`strtoull`, `rand`/`srand`, `qsort`/`bsearch`, `abs`/`labs`, `getenv`, `system` |
| `string.h` | `mem*` and `str*` functions |
| `math.h` | Double and float functions, `HUGE_VAL`, `INFINITY`, `NAN`, `isnan`/`isinf`/`isfinite`, `FP_*` |
| `ctype.h` | Character classification and conversion |
| `errno.h` | `errno` and the common error numbers |
| `assert.h` | `assert` and `NDEBUG` |

Rules:

- Platform differences are selected with the predefined macros. On macOS `stdout` is `__stdoutp`, `stderr` is `__stderrp`, `stdin` is `__stdinp`, `errno` is `(*__error())` and `assert` calls `__assert_rtn`. On Linux the corresponding glibc names are used.
- `INFINITY`, `NAN` and `HUGE_VAL` come from the compiler builtins `__builtin_inff`, `__builtin_nanf` and `__builtin_huge_val`.
- Headers contain declarations and macros only. No inline function definitions, so that the compiler's own limitations never affect user code through a header.
- Every header has an include guard and uses only C99 that ncc implements.
- A project can shadow any bundled header with `-I`, or ignore the whole directory with `-nostdinc`.
| `wchar.h`, `wctype.h` | Wide character types, `WEOF`, the `wc*`/`wmem*` functions, the wide `printf` family, `mbstate_t` and the classification functions |

- Not bundled: `complex.h`, `fenv.h`, `locale.h`, `tgmath.h`, `signal.h`, `setjmp.h`, `time.h`. Programs can still use them by supplying their own declarations.
- Wide string literals are emitted into `__TEXT,__const` rather than `__TEXT,__cstring`, because the linker rewrites the contents of the C string section and would drop the interior NUL bytes.

---

## 15. Testing

### 15.1 The three levels

| Level | Definition | Runs | Boundary |
|---|---|---|---|
| **Unit** | One module's functions through its C API, in-process, with hand-built or minimal inputs | `build/test-unit` | No other compiler stage, no subprocess, no filesystem beyond the test's own scratch directory |
| **Component** | One compiler component or stage through its public interface: the in-process stage API on realistic inputs, or the `ncc` binary restricted to a single stage | `build/test-component` | May use fixture files, golden files and the system assembler; never verifies a complete program's behaviour |
| **System** | The whole compiler as a black box on complete programs, from source to running executable | `build/test-system` | Verifies observable behaviour: exit status, standard output, diagnostics, produced files |

### 15.2 Test framework

`tests/testlib` provides:

```c
TEST(suite, name) { … }              // defines and registers a test
CHECK(cond);  CHECK_EQ(a, b);  CHECK_STR_EQ(a, b);  CHECK_MEM_EQ(a, b, n);
REQUIRE(cond);                        // records the failure and abandons this test
SKIP("reason");
```

- Registration through explicit per-file functions (`register_lexer_tests(TestRegistry *)`) so the mechanism is portable C.
- Runner options: `--list`, `--filter <substring>` (repeatable), `--verbose`.
- Output: one line per test (`[ RUN ]`, `[ OK ]`, `[FAIL]`, `[SKIP]`), failure details with file, line, expression and both values, then a summary. Exit status is 0 only when nothing failed.
- Helpers: scratch directories under `build/test-tmp/`, file read and write, path joining, golden-file comparison with a first-difference report, `NCC_TEST_UPDATE_GOLDEN=1` to rewrite goldens, and `run_process(argv, timeout_ms, &result)` built on `fork`/`exec` with pipes for standard output and standard error.
- `NCC_TEST_KEEP=1` keeps scratch directories for debugging.

### 15.3 Unit tests

| File | Covers |
|---|---|
| `test_arena.c` | Alignment, chunk boundaries, large allocations, string duplication |
| `test_vec.c`, `test_strbuf.c`, `test_hashmap.c`, `test_intern.c` | Growth, deletion, collisions, ordering guarantees, interning identity |
| `test_source.c`, `test_diag.c` | Line and column lookup, `#line` remapping, diagnostic formatting, warning groups, error limit |
| `test_lexer.c` | Every token kind, pp-number edge cases, literals and escapes, comments, splicing, trigraphs, digraphs, header names, locations |
| `test_cpp_expr.c` | `#if` arithmetic, `defined`, signedness, division by zero, character constants |
| `test_cpp_macro.c` | Object-like and function-like expansion, `#`, `##`, variadic macros, empty arguments, hide-set recursion cases, rescanning, redefinition rules, expansion guard |
| `test_cpp_directive.c` | Includes and search order, conditionals, `#line`, `#error`, `#pragma once`, `_Pragma`, predefined macros |
| `test_parser.c` | Declarator shapes, typedef disambiguation, prototypes, tags and scopes, statements, initializer lists, error recovery |
| `test_types.c` | Type construction, compatibility, composite types, struct and union layout, bit-field placement, flexible array members, sizes and offsets |
| `test_sema.c` | Promotions and conversions, constraint diagnostics, constant expressions, initializers, `sizeof`, tentative definitions, VLA scope rules |
| `test_ir.c` | Lowering of each construct, IR invariants, printer format |
| `test_ir_opt.c` | Each pass in isolation and the `-O1` pipeline |
| `test_abi.c` | Eightbyte classification for scalars, structs, unions and mixed fields; frame layout, register and stack parameters, hidden return pointer, variadic save area |
| `test_regalloc.c` | Liveness over the control-flow graph, interval construction, linear scan, spilling, call clobbers, callee-saved use, rewriting |
| `test_codegen.c` | The assembly produced for every construct: prologue and epilogue, calls, floating point, conversions, aggregates, switch tables, data and bss, variadic save areas |

### 15.4 Component tests

| Component | In-process checks | CLI checks |
|---|---|---|
| Preprocessor | Token streams for fixture files with nested includes and macro-heavy headers, compared with goldens | `-E` output with line markers, `-P`, `-C`, `-D`, `-U`, `-I`, `-include`, `-nostdinc`, `-dM` |
| Parser | AST dumps for fixtures; error recovery on malformed input | `-dump-ast` |
| Sema | Types and constant values of selected expressions; diagnostics goldens with exact `file:line:col` | `-fsyntax-only`; valid programs produce no output with `-Wall -Werror` |
| IR | IR dumps before and after each pass | `-dump-ir` at `-O0` and `-O1` |
| Code generation | Assembly text goldens; every generated `.s` is assembled by `cc -c` to prove it is valid | `-S`, `-c`; object file exists and is Mach-O x86-64 |
| ABI interop | — | An ncc-compiled object linked with a clang-compiled driver and the reverse, covering: ten or more arguments, every scalar type, structs of one, two and more eightbytes, mixed integer and floating fields, nested structs, struct returns in registers and through a hidden pointer, bit-fields, function pointers, callbacks, and variadic functions in both directions |
| Driver | Option table behaviour | Stage selection, output file naming, multiple inputs, `-o` conflicts, exit codes for usage errors and missing files, `NCC_CC` override, linker flag passthrough, temp-file cleanup |

Fixture and golden layout:

```
tests/component/fixtures/<component>/<case>.c   (+ headers beside it)
tests/component/expected/<component>/<case>.<kind>   kinds: tokens, ast, ir, s, out, err
```

### 15.5 System tests

```
tests/system/
  cases/<name>.c          complete program
  expected/<name>.out     exact expected standard output
  system_main.c           the runner
  system_tests.c          the program cases and the command-line behaviour
```

Runner behaviour:

1. Build with `ncc <src> -o <scratch>/<name>`; require exit status 0.
2. Run with a timeout; compare the standard output with `expected/<name>.out` and require exit status 0.
3. Differential check: build the same source with `cc -arch x86_64 -std=c99` and require identical standard output and exit status from both builds.
4. Repeat steps 1 and 2 with `-O1` and require the same output as `-O0`.

The command-line tests cover: arguments reaching the program, exit status, several inputs compiled and linked together, `-I`/`-D`/`-U`/`-nostdinc`, the `-S`/`-c` stages and linking an object with the system linker, diagnostics and exit codes for invalid programs, `NCC_INCLUDE_DIR` and `NCC_CC`, and building from another working directory.

The program cases cover:

| Case | C99 area |
|---|---|
| `hello` | `printf` with several conversions |
| `arith` | Integer types, promotions, division and remainder, shifts, bitwise operators, conversions, `<limits.h>` |
| `structs` | Passing and returning structs in registers and in memory, unions, bit-fields, many arguments |
| `floats` | `float`, `double` and `long double` arithmetic, conversions in both directions, comparisons including NaN, `<float.h>` |
| `control` | Loops, `switch` with dense, sparse and fall-through cases, `goto`, short-circuit evaluation |
| `pointers` | Pointer arithmetic, arrays, multi-dimensional arrays, function pointers, a linked list |
| `variadic` | Variadic functions with mixed types, `va_copy`, `vprintf` |
| `library` | The bundled hosted headers, `qsort`, `malloc`/`free`, the string functions, `math.h` |
| `initializers` | Designated initializers, compound literals, static locals, tentative definitions |
| `vla` | VLA objects, VLA parameters, multi-dimensional VLAs, allocation in a loop |
| `args`, `exitcode` | Command-line arguments and the exit status |

### 15.6 Sanitizers and coverage

- `make test-sanitize` builds the compiler with `-fsanitize=address,undefined` and runs the unit and component suites.
- The system suite is not run under sanitizers because it executes generated code.
- A coverage build (`--coverage`) is optional and used to find untested paths in the front end.

### 15.7 Commands

```
make                 build build/ncc
make test            unit, then component, then system
make test-unit
make test-component
make test-system
make test-sanitize
make selfhost        stretch goal (§19)
make clean
```

Environment variables: `NCC_CC`, `NCC_INCLUDE_DIR`, `NCC_TEST_KEEP`, `NCC_TEST_UPDATE_GOLDEN`.

---

## 16. Build system

- One Makefile at the root, written for GNU Make 3.81 and later.
- Variables: `CC` (default `cc`), `CFLAGS` (default `-O1 -g`), `CPPFLAGS`, `LDFLAGS`.
- Flags applied to the compiler's own build: `-std=c99 -D_POSIX_C_SOURCE=200809L -D_DARWIN_C_SOURCE -Wall -Wextra -Wpedantic -Wshadow -Isrc`. The feature-test macros expose the POSIX calls used by the driver and the test helpers without leaving strict C99.
- Sources are discovered with `wildcard` per directory; every object goes to `build/obj/<dir>/<name>.o`; `libncc.a` is assembled from all objects except `main.o`.
- Header dependencies come from `-MMD -MP` and are included with `-include`.
- Test binaries are `build/test-unit`, `build/test-component` and `build/test-system`; they receive the path to `build/ncc` and to the source tree through `-D` defines or environment variables set by the recipe.
- `make install` copies `build/ncc` and `include/` under `PREFIX` (default `/usr/local`).

---

## 17. C99 conformance and limitations

| Feature | Status | Notes |
|---|---|---|
| `//` comments | Supported | |
| Trigraphs | Supported | On by default; `-fno-trigraphs` disables |
| Digraphs | Supported | |
| Universal character names in identifiers and literals | Supported | ASCII source only; no raw UTF-8 identifiers |
| `long long`, `unsigned long long` | Supported | 64-bit |
| `_Bool` | Supported | Size 1; conversion compares against zero |
| Hexadecimal floating constants | Supported | |
| `restrict` | Supported | Parsed and recorded; no optimisation depends on it |
| `inline` | Supported | C99 inline-definition and external-definition rules (§10.7) |
| Variable-length arrays and variably modified types | Supported | §10.8 |
| Flexible array members | Supported | |
| Designated initializers | Supported | `[n]` and `.member`; no GNU range designators |
| Compound literals | Supported | Static at file scope, automatic at block scope |
| Mixed declarations and statements | Supported | |
| `for` loop declarations | Supported | |
| Variadic macros, empty macro arguments | Supported | |
| `_Pragma` | Supported | |
| `__func__` | Supported | |
| `static` and qualified array parameters | Supported | Parsed; size hint ignored |
| Wide character constants and string literals | Supported | `wchar_t` is `int`; `<wchar.h>` and `<wctype.h>` are bundled |
| `enum` with trailing comma | Supported | |
| `__STDC_VERSION__` | 199901L | |
| `_Complex`, `_Imaginary` | Not supported | `__STDC_NO_COMPLEX__` is defined, as the standard permits |
| `long double` | Deviation | Accepted and mapped to `double`; `sizeof` is 8, not 16 |
| Old-style function definitions | Not supported | C99 removed them; diagnosed |
| Implicit `int`, implicit function declarations | Not supported | Diagnosed as errors, as C99 requires |
| Anonymous struct and union members | Not supported | C11 feature |
| GNU and Microsoft extensions | Not supported | Diagnosed or rejected, never silently accepted |
| Inline assembly | Not supported | |
| `_Static_assert`, `_Alignas`, `_Alignof`, `_Generic`, `_Noreturn`, `_Thread_local`, `char16_t`, `char32_t`, `static_assert`, `alignas`, `alignof` | Not supported | C11 features; diagnosed |
| C99 library | System libc | Headers bundled for the common subset (§14) |

---

## 18. Implementation conventions

### 18.1 Language and style

- C99, strict. No GNU extensions, no VLAs, no `_Complex`, no `long double`, no compiler builtins other than those ncc itself provides.
- 4-space indentation, no tabs, opening brace on the same line, one declaration per line.
- Types and functions in `snake_case`; enum constants in `UPPER_CASE`; module prefix on every public name.
- Headers use include guards of the form `NCC_<MODULE>_<FILE>_H`.
- Internal helpers are `static` unless a test needs them; the test then includes the module header.
- Comments explain why, not what. Every public function has a one-line contract comment.

### 18.2 Error handling

- No exceptions and no `longjmp` in the compiler.
- Functions that can fail return `bool` or a null pointer and report through `Diag`.
- A stage that has reported an error still produces a well-formed result with `Poison` nodes so that later stages can run and tests can inspect output.
- Internal invariants use `assert`, which is compiled out with `NDEBUG` in release builds.

### 18.3 Determinism

- Iteration over hash maps is never used to produce output; declarations keep source order in linked lists.
- No timestamps, paths or host names appear in assembly, dumps or diagnostics except the source paths the user supplied.
- Diagnostics are emitted in source order because each stage walks the input in order.

### 18.4 Platform layer

`src/platform/` wraps the few non-C99 facilities the compiler needs: spawning a subprocess, removing a file, reading an environment variable, and locating the executable. The wrappers declare the prototypes themselves rather than including system headers, so the self-hosting build does not depend on SDK headers.

---

## 19. Milestones

Each milestone ends with a green test suite that includes everything from earlier milestones.

| # | Milestone | Contents | Exit criteria |
|---|---|---|---|
| M0 | Infrastructure | Makefile, util, diagnostics, source manager, test framework | `make test-unit` runs and passes |
| M1 | Lexer and preprocessor | Full C99 tokenization, macros, directives, `#if`, includes, predefined macros, `-E` | Lexer and preprocessor unit tests and `-E` component tests pass |
| M2 | Parser and sema | Types, layout, AST, parser, sema, constant expressions, initializers, `-fsyntax-only`, `-dump-ast` | Parser and sema unit tests, AST and diagnostics component tests pass |
| M3 | IR, back end, driver | IR builder and printer, x86-64 selection, register allocation, emission, assembling and linking; the core language end to end | Core system cases run correctly; ABI interop component tests pass |
| M4 | Full C99 | VLAs, designated initializers, compound literals, bit-fields, flexible array members, `inline` rules, wide strings, hex floats, trigraphs, complete bundled headers | Full system suite passes; conformance table is accurate |
| M5 | Hardening | `-O1` passes, error recovery and diagnostics polish, robustness cases, optional `-M` and `-g` | Suite passes at `-O0` and `-O1`; sanitizers clean; malformed input never crashes |
| M6 | Stretch: self-hosting | Compile ncc's own sources with ncc; compare stage 2 and stage 3 output; run the system suite with the self-built compiler | `make selfhost` passes |

M0 to M5 are implemented; M6 has not been attempted. `-M` and `-g` remain unimplemented: `-g` is accepted and ignored, and `-M` is diagnosed as unsupported.

---

## 20. Risks and mitigations

| Risk | Impact | Mitigation |
|---|---|---|
| ABI mistakes in struct passing, returns or varargs | Wrong results or crashes only when interoperating with libc or other objects | Dedicated ABI classification unit tests; two-way interop component tests against clang-built objects; every system case is also built with clang and the outputs compared |
| Register allocator bugs | Silent miscompilation | Liveness and allocation are unit tested on hand-built IR; random IR stress test with a reference interpreter is a later addition |
| Preprocessor corner cases | Wrong token stream, which corrupts everything downstream | Hide-set implementation with the published recursion test cases; `-E` output compared with clang's for the fixture corpus after whitespace normalisation |
| VLA complexity | Stack leaks, wrong `sizeof`, bad `goto` handling | Dedicated VLA system group; stack save and restore on every block exit; tests inside loops |
| Error recovery cascades | Noisy diagnostics, or crashes on malformed input | Poison nodes, synchronisation points, error limit, robustness cases, sanitizer runs |
| Golden tests become brittle | Frequent churn | Dumps are deterministic by design; update mode; prefer checking semantics over exact text for large outputs |
| Rosetta 2 unavailable on a future host | System tests cannot run | The runner detects this and fails with a clear message; x86-64 Linux is the natural second host once an ELF object writer exists |
| Scope growth from self-hosting | Delays the core compiler | Self-hosting stays a stretch goal; the compiler's source is kept inside the supported subset from the start so the option stays open |

---

## 21. Future work

- SSA construction and `mem2reg` for locals whose address is never taken, then global value numbering and simple loop optimisations.
- True 80-bit `long double` using x87 instructions, restoring ABI conformance.
- An ELF object writer and a Linux host mode (`-m64`, no underscore prefix, `@PLT` calls), reusing the existing back end and the object-format abstraction.
- DWARF debug information behind `-g`, and `.eh_frame` unwind tables.
- GNU extension compatibility (`__attribute__`, `__asm__` declarations, `__builtin_*`, `typeof`) sufficient to parse the macOS SDK and glibc headers, with a differential test.
- `_Complex` support.
- An AArch64 back end for native execution on Apple Silicon.
- A fuzzing harness that feeds mutated sources to the front end.

---

## Appendix A. Target data model

| Type | Size (bytes) | Alignment | Notes |
|---|---|---|---|
| `_Bool` | 1 | 1 | Values 0 or 1 |
| `char`, `signed char`, `unsigned char` | 1 | 1 | `char` is signed |
| `short`, `unsigned short` | 2 | 2 | |
| `int`, `unsigned int` | 4 | 4 | |
| `long`, `unsigned long` | 8 | 8 | |
| `long long`, `unsigned long long` | 8 | 8 | |
| pointers, function pointers | 8 | 8 | |
| `float` | 4 | 4 | IEEE-754 binary32 |
| `double` | 8 | 8 | IEEE-754 binary64 |
| `long double` | 8 | 8 | Mapped to `double` (deviation; ABI value is 16/16) |
| `enum` | 4 | 4 | Compatible with `int` |
| `wchar_t` | 4 | 4 | `int` |
| `size_t` | 8 | 8 | `unsigned long` |
| `ptrdiff_t`, `intptr_t` | 8 | 8 | `long` |
| `intmax_t`, `uintmax_t` | 8 | 8 | 64-bit; `#if` arithmetic uses these |

Byte order is little-endian. Signed integers are two's complement.

## Appendix B. x86-64 register plan

| Register | Class | Use |
|---|---|---|
| `%rax` | fixed | Return value; dividend and quotient; scratch |
| `%rdx` | fixed | Second return value; remainder; argument 3 |
| `%rcx` | fixed | Shift count; argument 4 |
| `%rsi`, `%rdi`, `%r8`, `%r9` | allocatable, caller-saved | Arguments 2, 1, 5, 6; also general temporaries |
| `%r10`, `%r11` | fixed, caller-saved | Scratch, parallel-move cycle breaking |
| `%rbx`, `%r12`–`%r15` | allocatable, callee-saved | Live across calls |
| `%rbp` | reserved | Frame pointer |
| `%rsp` | reserved | Stack pointer |
| `%xmm0`–`%xmm7` | fixed, caller-saved | Floating arguments and returns; scratch |
| `%xmm8`–`%xmm15` | allocatable, caller-saved | Floating temporaries |

## Appendix C. System V classification summary

| Argument or return | Rule |
|---|---|
| Scalar integer, pointer, `_Bool`, enum | INTEGER |
| `float`, `double` | SSE |
| Aggregate ≤ 16 bytes | One class per eightbyte; INTEGER wins over SSE when an eightbyte contains both |
| Aggregate > 16 bytes | MEMORY |
| Aggregate with any MEMORY eightbyte | MEMORY |
| Argument that does not fit in the remaining registers | Whole argument on the stack |
| Return, register classes | `%rax`, `%rdx`, `%xmm0`, `%xmm1` |
| Return, MEMORY | Caller passes a pointer in `%rdi`; callee returns it in `%rax` |
| Variadic call | `%al` = number of vector registers used |
| Register save area | 6 general registers at offsets 0–40, 8 vector registers at offsets 48–176 |

## Appendix D. IR opcode reference

| Opcode | Operands | Result | Notes |
|---|---|---|---|
| `MOV` | `dst, src` | `dst` | Register to register or immediate |
| `LOAD` | `dst, addr` | `dst` | `IR_VOLATILE` prevents elimination |
| `STORE` | `addr, src` | — | |
| `ADDR` | `dst, addr` | `dst` | Address of a slot, global or computed address |
| `ADD` `SUB` `MUL` | `dst, a, b` | `dst` | Integer; float variants are selected by machine type |
| `SDIV` `UDIV` `SREM` `UREM` | `dst, a, b` | `dst` | Integer |
| `AND` `OR` `XOR` `SHL` `LSHR` `ASHR` | `dst, a, b` | `dst` | Integer |
| `NEG` `NOT` | `dst, a` | `dst` | `NEG` also on floats |
| `CMP` | `dst, a, b, pred` | `dst` (`i32`) | 0 or 1 |
| `CONV` | `dst, a, kind` | `dst` | Conversion kinds in §11.2 |
| `JMP` | `label` | — | |
| `BR` | `cond, then, else` | — | |
| `SWITCH` | `value, default, cases[]` | — | |
| `RET` | `value?` | — | Aggregate returns copy into the return slot first |
| `CALL` | `dst?, callee, args[]` | `dst?` | Variadic flag; aggregate return slot |
| `ALLOCA` | `dst, size` | `dst` | Dynamic stack allocation, 16-byte rounded |
| `STACK_SAVE` | `dst` | `dst` | Saves `%rsp` |
| `STACK_RESTORE` | `src` | — | Restores `%rsp` |
| `MEMCPY` | `dst, src, size` | — | Constant size |
| `MEMSET` | `dst, value, size` | — | Constant size |

## Appendix E. Diagnostic catalogue (selected)

Identifiers and declarations:

| Name | Kind | Message |
|---|---|---|
| `ERR_UNDECLARED` | error | `use of undeclared identifier '%s'` |
| `ERR_IMPLICIT_FUNC` | error | `implicit declaration of function '%s' is not allowed in C99` |
| `ERR_IMPLICIT_INT` | error | `type specifier missing` |
| `ERR_REDECL` | error | `redeclaration of '%s' with a different type` |
| `ERR_DUP_DECL` | error | `redefinition of '%s'` |
| `ERR_BAD_SPECIFIER` | error | `invalid combination of type specifiers` |
| `ERR_STORAGE_CLASS` | error | `invalid storage class for this declaration` |
| `ERR_TENTATIVE_INIT` | error | `multiple definitions of '%s'` |
| `ERR_INCOMPLETE` | error | `variable has incomplete type '%s'` |

Types and expressions:

| Name | Kind | Message |
|---|---|---|
| `ERR_TYPE_MISMATCH` | error | `incompatible types '%s' and '%s'` |
| `ERR_PTR_MISMATCH` | error | `incompatible pointer types '%s' and '%s'` |
| `ERR_INT_TO_PTR` | error | `conversion between pointer and integer without a cast` |
| `ERR_NOT_LVALUE` | error | `expression is not assignable` |
| `ERR_NOT_MODIFIABLE` | error | `cannot assign to a const-qualified expression` |
| `ERR_BAD_OPERAND` | error | `invalid operand to '%s' (%s)` |
| `ERR_BAD_CALL` | error | `called object type '%s' is not a function` |
| `ERR_ARG_COUNT` | error | `function takes %d argument(s) but %d were provided` |
| `ERR_NO_MEMBER` | error | `no member named '%s' in '%s'` |
| `ERR_INCOMPLETE_OP` | error | `arithmetic on a pointer to an incomplete type` |
| `ERR_VLA_STATIC` | error | `variable-length array cannot have static storage duration` |
| `ERR_VLA_INIT` | error | `variable-length array cannot be initialized` |
| `ERR_VLA_GOTO` | error | `jump into the scope of a variable-length array` |
| `ERR_CONST_OVERFLOW` | error | `overflow in constant expression` |
| `ERR_NOT_CONST` | error | `expression is not an integer constant expression` |
| `WARN_SIGN_COMPARE` | warning (`-Wall`) | `comparison of integers of different signedness` |
| `WARN_UNUSED_VAR` | warning (`-Wall`) | `unused variable '%s'` |
| `WARN_UNUSED_FUNC` | warning (`-Wall`) | `unused function '%s'` |
| `WARN_RETURN_TYPE` | warning (`-Wall`) | `control reaches end of non-void function` |
| `WARN_MULTICHAR` | warning (`-Wall`) | `multi-character character constant` |

Preprocessor:

| Name | Kind | Message |
|---|---|---|
| `ERR_CPP_UNTERMINATED` | error | `unterminated conditional directive` |
| `ERR_CPP_DIRECTIVE` | error | `invalid preprocessing directive '#%s'` |
| `ERR_CPP_MACRO_ARGS` | error | `too few arguments provided to function-like macro invocation` |
| `ERR_CPP_PASTE` | error | `pasting formed an invalid preprocessing token` |
| `ERR_CPP_RECURSION` | error | `macro expansion exceeded %d tokens` |
| `ERR_CPP_INCLUDE` | error | `file '%s' not found` |
| `ERR_CPP_DIV_ZERO` | error | `division by zero in preprocessor expression` |
| `ERR_CPP_HASH` | error | `'#' is not followed by a macro parameter` |
| `WARN_CPP_REDEFINE` | warning | `macro '%s' redefined` |
| `WARN_CPP_NO_NEWLINE` | warning (`-Wall`) | `no newline at end of file` |

The full list lives in `src/diag/diag.def`.
