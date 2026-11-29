# Flint

Flint is a from-scratch systems language and compiler toolchain. Long-term
targets are C/Rust-class code generation and an operating-system-capable
`core` subset.

The repository currently has two tracks:

- `src/` is the language-first front end: lexer, parser, AST, type checker.
- `bootstrap/` is the C seed for the eventual self-hosting compiler chain.

## Current milestone

Language v0.1 front end:

- Modular C sources: `lexer.c`, `parser.c`, `checker.c`, `types.c`, `diag.c`,
  `util.c`, `main.c`, with `flintc.h`.
- Accepts `struct`, `enum`, `fn`, `let`, assignment, `return`, `if`, `while`,
  and `match` over enums.
- Supports generic functions, structs, and enums with explicit type arguments.
- Supports traits with `self`, `&self`, and `&mut self` method signatures
  and static dispatch: `trait Show { fn show(&self) -> i64; }`,
  `impl Show for Point { ... }`, and `value.show()`.
- Supports inherent methods in `impl Type { ... }` blocks, including concrete
  generic targets such as `impl Box<i64>`. Inherent methods take precedence
  over trait methods with the same name.
- Supports trait bounds on generic functions, including calls through `T`.
- Checks calls, method calls, field access through references, indexing,
  struct/enum construction, argument types, return types, receiver mutability,
  duplicate names, missing returns, enum match exhaustiveness, use-after-move
  for non-copy values, trait method signatures, and trait bounds.
- Basic lexical borrow checking for `&T` and `&mut T`: a shared borrow allows
  reads but blocks moves, assignment, and mutable borrows; a mutable borrow
  blocks all direct use of the source. Temporary borrows end after the
  statement, while `let` reference bindings last to the end of their block.
- Rejects reference returns, reference fields, and reference enum payloads in
  v0.1. Lifetimes, non-lexical lifetimes, and partial moves are not implemented.
- Reports line/column diagnostics.
- Test corpus: `tests/lang/check` and `tests/lang/fail` (88 cases).
- No code generation yet. The next language pass is lifetime/NLL borrow
  checking, then a C backend.

Bootstrap track:

- `bootstrap/flintc0.c` is the C seed compiler.
- It accepts `fn main() -> i64 { return <integer>; }`.
- It writes a PE32+ executable that calls `ExitProcess` with the returned
  value.
- `tests/smoke.fl` returns `20`.

## Platform support

- Front end: Windows, Linux, and macOS. The C sources use only C11 and the
  standard library, with no platform APIs.
- Windows build entry point: `build-lang.ps1`.
- Linux and macOS build entry point: `build-lang.sh` (POSIX shell).
- CI covers `ubuntu-latest`, `macos-latest`, and `windows-latest`.
- Bootstrap C seed: Windows x86-64 only for now; it emits PE32+ and runs the
  Windows smoke test.
- Native Flint output: not implemented yet. Target backends are a later stage.

## Build

Requirements:

- PowerShell 7, or a POSIX shell for `build-lang.sh`
- A host C compiler (`cc`, `gcc`, or `clang`) on `PATH`, or `CC` set to its
  absolute path

Language front end and test corpus, Windows:

```powershell
pwsh -NoProfile -File build-lang.ps1
```

Language front end and test corpus, Linux and macOS:

```sh
sh build-lang.sh
```

Expected tail:

```text
[lang] 88 passed, 0 failed
```

C seed bootstrap, Windows only:

```powershell
pwsh -NoProfile -File build.ps1
```

Expected output:

```text
[flintc0] seed compiler built
[smoke] exit code 20
```

## Layout

```text
src/flintc.h          shared declarations: tokens, types, AST, entry points
src/lexer.c           lexer and token table
src/types.c           type construction and comparison
src/parser.c          recursive-descent parser and AST construction
src/checker.c         name resolution, type, move, and borrow checking
src/diag.c            diagnostics
src/util.c            allocation and string helpers
src/main.c            CLI: flintc --check <file.fl>
tests/lang/           language check/fail corpus and runner
tests/lang/run.ps1    PowerShell test runner
tests/lang/run.sh     POSIX test runner
bootstrap/flintc0.c   C seed compiler (stage 0)
tests/smoke.fl        minimal Flint program for the C seed
build-lang.ps1        build the front end and run language tests (Windows)
build-lang.sh         build the front end and run language tests (Linux/macOS)
build.ps1             build the C seed and run the smoke test (Windows)
.github/workflows/    CI matrix for Windows, Linux, and macOS
docs/bootstrap.md     bootstrap design and next stages
docs/language-v0.1.md language v0.1 surface and rules
```

## Next

- Extend borrow checking with lifetimes, non-lexical lifetimes, and partial
  moves.
- Add a small C backend and a freestanding target plan.
- Make the bootstrap seed emit native Linux and macOS executables, not only
  PE32+.
- Grow the C seed only as far as needed to compile the Flint compiler.
- Run stage1 -> stage2 -> stage3 and require stage2 == stage3.

## License

MIT. See `LICENSE`.
