# AGENTS.md

C99 compiler in C. `design.md` is the architecture contract and a living
document: when the implementation deviates from it, update `design.md` in the
same change. Read it before changing a stage.

## Build and test

```
make                 # build/ncc
make test            # unit, then component, then system
make test-unit / test-component / test-system / test-sanitize
```

- `make test-unit` rebuilds `libncc` but **not** `build/ncc`. Run `make`
  first whenever a test or a manual run uses the compiler binary.
- Focused runs: `build/test-unit --filter <substr>` (repeatable, all filters
  must match `suite.name`), `--list`, `--verbose`. Same flags for
  `build/test-component` and `build/test-system`.
- Goldens: `NCC_TEST_UPDATE_GOLDEN=1 make test-component` (also
  `test-system`). Always read the resulting diff.
- `NCC_TEST_KEEP=1` keeps per-test scratch dirs; `NCC_TEST_TMP` relocates them.
- `make test-sanitize` builds into `build/asan` and runs unit + component
  only; the system suite executes generated code and is not run under
  sanitizers.
- Adding a unit test file means registering it in `tests/unit/unit_main.c`
  (component: `component_main.c`, system: `system_main.c`).

## Environment

- Host is macOS on Apple silicon; output is x86-64 Mach-O. Anything that runs
  generated code (system tests, manual checks) needs Rosetta 2, and the driver
  shells out to `cc -arch x86_64` for assembling and linking. `NCC_CC`
  overrides that program.
- Bundled headers live in `include/`. Resolution order: `NCC_INCLUDE_DIR`,
  then `../include`, `../../include`, `include` relative to the executable,
  then `NCC_PREFIX/include`. The chosen path is made relative to the working
  directory when possible, so `-E` line markers depend on cwd — the
  preprocessor component tests run ncc with cwd = source root for that reason.
- Unit tests must reset diagnostics per run (`front_end_run` in
  `tests/testlib/testutil.h` does): the error limit of 20 otherwise swallows
  later errors and produces misleading passes.

## Pipeline

`src/main.c` → `driver/driver.c`: cpp → lex → parse → sema → `ir/ir_build.c`
→ `ir/ir_opt.c` → `codegen/` (isel → regalloc → emit) → `cc`.

| Directory | Role |
|---|---|
| `src/util`, `src/diag` | arena, vec, strbuf, hashmap, intern, source manager, diagnostics (`diag.def`) |
| `src/lex`, `src/cpp` | tokenizer and literal conversion, macro expansion, directives, includes |
| `src/ast`, `src/parse`, `src/sema` | types and layout, AST, parser, semantic analysis |
| `src/ir` | lowering, printer (`-dump-ir` text is a golden contract), `-O1` passes |
| `src/codegen` | `abi.c`, `isel.c`, `regalloc.c`, `emit.c`, `cg.c`, machine IR in `mach.h` |
| `tests/testlib` | in-tree C test framework, subprocess/golden helpers, `testutil.h` front-end helpers |

## Invariants that are easy to break

- **Unused IR operand slots are zeroed**, which reads as "virtual register 0".
  Any pass that scans operands must consult which operands the opcode reads
  (`reads_a` / `reads_b` / `reads_addr` in `src/ir/ir_opt.c`), or dead code
  elimination silently keeps instructions alive.
- **Instruction ordering in `isel.c`**: helpers that emit instructions
  (`addr_of`, `value_of`, `value_sized`, `imm_fits`, `to_reg_operand`,
  `load_eightbyte`) must be called *before* `emit_at` for the instruction that
  consumes their result.
- **Operand widths must be 1, 2, 4 or 8.** Anything else is emitted as a
  64-bit move and corrupts neighbouring frame slots. Use `copy_bytes`,
  `store_reg_bytes`, `load_eightbyte` and `chunk_size` for aggregates.
- **Widths come from the virtual register's type**, not from the declared
  operand type; `value_sized` inserts the missing extension.
- **Spill slots hold a whole 8-byte register**, whatever the operation width.
- **Allocatable registers**: `rsi`, `rdi`, `r8`, `r9`, `rbx`, `r12`–`r15`,
  `xmm8`–`xmm15`. Scratch: `rax`, `rdx`, `rcx`, `r10`, `r11`, `xmm0`–`xmm2`.
  A value live across a call may not use a caller-saved register.
- **Mach-O specifics**: wide string literals must not go into
  `__TEXT,__cstring` (the linker rewrites it and drops interior NULs); data
  symbols defined in another translation unit need `@GOTPCREL`; the callee of
  an indirect call is loaded into `%r11` *before* the argument moves.

## Conventions

- Every change, including documentation, goes on a branch, never directly on
  `main`. Name branches `feat/<topic>` for code and `docs/<topic>` for
  documentation.
- Merge into `main` with `git merge --no-ff` and the subject
  `Merge <branch>: <summary>`. A branch that touches code merges only when
  `make test` and `make test-sanitize` pass; a branch that touches only
  Markdown files needs no test run. Nothing is pushed unless asked.
- Commit messages: a short imperative subject plus a body listing the
  behaviour changes. No AI co-author or "Generated with" trailers.
- `README.md` documents the command line; keep it in step with
  `src/driver/options.c`.
- `design.md` records progress in two places, the **Status** line at the top
  and the paragraph after the milestone table in §19; keep them consistent.
- Text files end with a newline.
