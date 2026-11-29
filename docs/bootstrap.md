# Bootstrap

Flint uses the C model:

```text
host C compiler
      |
      v
flintc0  (C seed, stage 0)
      |
      v
stage1   (Flint compiler built by flintc0)
      |
      v
stage2   (built by stage1)
      |
      v
stage3   (built by stage2)
      |
      v
stage2 == stage3
```

The host C compiler is the seed. It is not checked into this repository and it
is not part of the accepted compiler. It only starts the chain.

## Current state

`bootstrap/flintc0.c` is a deliberately small C seed. It understands:

```flint
fn main() -> i64 {
    return <integer>;
}
```

and emits a PE32+ x86-64 executable that imports `ExitProcess` from
`KERNEL32.dll`.

The C seed is currently Windows x86-64 only. It is a bootstrap proof, not a
cross-platform target backend yet. Linux ELF and macOS Mach-O output are later
stages.

This is enough to prove the C-style bootstrap path end to end:

```text
gcc/clang -> flintc0.exe
flintc0.exe -> smoke.exe
smoke.exe -> exit code 20
```

## Next stages

- Grow the C seed until it can compile the subset used by the first
  Flint-language compiler.
- Write the first Flint compiler under `src/` using only that subset.
- Compile it with `flintc0` to produce `stage1`.
- Let `stage1` compile itself to `stage2`, and `stage2` to `stage3`.
- Require `stage2 == stage3`.
- Stop using `flintc0` for normal builds. Keep it only as a bootstrap seed.

The C seed is not allowed to grow into a second permanent compiler. It should
stay small enough to audit and should be retired as soon as the Flint
compiler can reproduce itself.

## Language-first track

`src/` now contains the v0.1 language front end (lexer, parser, AST, type
checker, move checker, and lexical borrow checker). It is independent of the
bootstrap chain and currently stops before code generation. The next step is
lifetime/NLL borrow checking, then a small C backend and native target
backends for Windows, Linux, and macOS.

