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

The language front end now also has a portable C backend:

```text
flintc --emit-c compiler.fl compiler.c
host C compiler -> compiler executable
```

The backend currently covers primitives, functions, control flow, non-generic
structs, references, and pointers. It rejects arrays, strings, enums, `match`,
generics, traits, and methods. See `docs/codegen.md`.

## Self-hosting status

Flint is not self-hosted yet. The missing pieces are not cosmetic:

- the language cannot yet express arrays, strings, file I/O, and `extern`
  calls needed by a compiler front end;
- the C backend does not yet cover enums, `match`, or generics;
- there is no Flint-language compiler source tree to build.

The first honest stage-1 milestone is a Flint compiler that can parse and
check a small Flint source file through the C backend, not a full replacement
of the current C front end.

## Next stages

- Grow the C backend with arrays, strings, `extern`/FFI, enums, and `match`.
- Write the first Flint compiler under `src/` using the supported subset.
- Compile it with `flintc --emit-c` and a host C compiler to produce `stage1`.
- Let `stage1` compile itself to `stage2`, and `stage2` to `stage3`.
- Require `stage2 == stage3`.
- Stop using `flintc0` and the C front end for normal builds. Keep the C seed
  only as a bootstrap proof.

The C seed is not allowed to grow into a second permanent compiler. It should
stay small enough to audit and should be retired as soon as the Flint
compiler can reproduce itself.

## Language-first track

`src/` contains the v0.1 language front end (lexer, parser, AST, type checker,
move checker, and lexical borrow checker) plus the C backend core subset. The
next language pass is lifetime/NLL borrow checking; the next backend pass is
arrays, strings, FFI, and enums.


