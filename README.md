# Flint

Flint is a from-scratch systems-level programming language and compiler
toolchain.

This repository restarts the bootstrap around the C model:

```text
system C compiler -> flintc0 (C seed)
flintc0 -> stage1 Flint compiler
stage1 -> stage2
stage2 -> stage3
stage2 == stage3
```

The seed is an existing compiler from the host environment, not a
project-specific assembly file. The first milestone is a small C seed that
parses a minimal Flint function and writes a native Windows PE executable.

## Current milestone

- `bootstrap/flintc0.c` is the C seed compiler.
- It accepts `fn main() -> i64 { return <integer>; }`.
- It writes a PE32+ executable that calls `ExitProcess` with the returned
  value.
- `tests/smoke.fl` returns `20`.
- `build.ps1` builds and runs the smoke test.

## Build

Requirements:

- PowerShell 7
- A host C compiler (`gcc`, `clang`, or `cl`) on `PATH`, or `CC` set to its
  absolute path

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
bootstrap/flintc0.c   C seed compiler (stage 0)
tests/smoke.fl        minimal Flint program
build.ps1             build C seed and run smoke test
docs/bootstrap.md     bootstrap design and next stages
```

## Next

- Expand the C seed parser and code generator to the subset needed by a
  Flint-language compiler.
- Write the first Flint compiler in `src/` and compile it with `flintc0`.
- Run stage1 -> stage2 -> stage3 and require stage2 == stage3.
- Retire the C seed once the Flint compiler is self-hosting.

## License

MIT. See `LICENSE`.
