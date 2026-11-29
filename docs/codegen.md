# C backend

`flintc --emit-c <input.fl> <output.c>` lowers the checked Flint AST to
portable C11. A host C compiler then produces a native executable.

This backend is the first step toward self-hosting. It is not a native
backend, and it does not make Flint self-hosted yet.

## Supported subset

- Primitive integer types, `bool`, and `void`
- Functions, parameters, calls, and recursion
- `let`, assignment, `return`, `if`/`else`, `while`, and nested blocks
- Arithmetic, comparison, and logical operators
- Non-generic structs, struct literals, and field access
- References and raw pointers, address-of, dereference, and field access
  through a reference

`fn main` must take no parameters and must return an integer or `void`.
The generated C uses `int main(void)`, so the process exit status is the
Flint return value truncated to the C `int` range.

## Not supported yet

- Arrays and array literals
- Strings, modules, `extern`, and FFI
- Enums and `match`
- Generics, traits, impl blocks, and methods
- Native object formats and direct machine-code emission

Unsupported constructs fail with a diagnostic in `flintc`; the backend does
not emit invalid C silently.

## Why C first

A C backend gives the bootstrap chain a portable stage-1 path:

```text
host C compiler -> flintc (C front end)
flintc --emit-c -> compiler.c
host C compiler -> stage1 (Flint compiler executable)
stage1 -> stage2
stage2 -> stage3
stage2 == stage3
```

The Flint compiler itself still has to be written in Flint. The current
subset is intentionally small and will grow until it can express the
compiler's lexer, parser, checker, and diagnostics.
