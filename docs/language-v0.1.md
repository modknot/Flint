# Flint Language v0.1 (Draft)

Status: language-first milestone. This document defines the surface that the
front end is allowed to accept. The compiler, not this document, is the source
of truth.

## Goals

Flint is a systems language. The long-term target is C/Rust-class code
generation with an operating-system-capable core.

- Ahead-of-time compilation, no mandatory runtime, no tracing GC.
- High-level syntax with zero-cost abstractions: structs, enums, pattern
  matching, generics, traits, closures.
- Explicit low-level control: raw pointers, `unsafe`, C ABI, inline assembly.
- One language, two safety modes: `core`/`unsafe` and checked `safe`.

## Non-goals for v0.1

- Garbage collection, exceptions, reflection, class inheritance.
- Full Rust-style borrow checking.
- LLVM backend, self-hosting, operating-system code.
- Macros, operator overloading, variadic generics.

## Memory model

- Values are owned by their binding by default.
- Assignment and argument passing move a non-copy value.
- Integer, boolean, pointer, and reference values are copyable.
- `&T` and `&mut T` are reference values and are copyable.
- `unsafe` blocks permit raw pointers and low-level operations.
- v0.1 implements move checking and basic lexical borrow checking. Lifetime
  parameters, non-lexical lifetimes, and full alias analysis are later passes.

## References and borrowing

`&value` creates a shared borrow and `&mut value` creates a mutable borrow.
Both require a variable as the borrow root; borrowing a temporary is rejected.
A mutable borrow also requires a mutable place, including a mutable value or
a `&mut` reference.

- A shared borrow allows reads and further shared borrows of the source.
- A shared borrow blocks moving, assigning, or mutably borrowing the source.
- A mutable borrow blocks all direct reads, moves, assignments, and further
  borrows of the source.
- A temporary borrow used as a call argument or in a condition ends after the
  statement.
- A `let` binding of reference type owns its borrow until the end of its
  block. Leaving an inner block releases borrows created there.
- References cannot be returned from a function, stored in struct fields, or
  used as enum payloads in v0.1. These restrictions keep references local and
  avoid unchecked escape.

This is a conservative lexical model, not Rust's non-lexical lifetime
analysis. It can reject programs that would be accepted after last-use
analysis, but it does not accept a use, move, assignment, or mutable borrow
that conflicts with a live borrow.

## Lexical structure

- Comments: `// line` and `/* block */`.
- Identifiers: ASCII letters, digits, `_`; must not start with a digit.
- Integer literals: decimal, optional `0x` hexadecimal.
- Booleans: `true`, `false`.
- Keywords: `fn`, `let`, `mut`, `struct`, `enum`, `match`, `if`, `else`,
  `while`, `return`, `true`, `false`, `unsafe`, `extern`, `as`, `impl`,
  `trait`, `for`, `mod`, `use`, `pub`.

## Types

Primitive:

```text
i8 i16 i32 i64
u8 u16 u32 u64
bool
```

Composite and low-level:

```text
Name                 named struct or enum
Name<Type, ...>      generic instantiation
&T                   shared reference
&mut T               mutable reference
*T                   raw pointer
[T; N]               fixed array
(Type, Type, ...)    tuple (planned)
```

## Declarations

```flint
struct Point {
    x: i64,
    y: i64,
}

enum Shape {
    Empty,
    Circle(i64),
}

fn add(a: i64, b: i64) -> i64 {
    return a + b;
}
```

## Statements

```flint
let x: i64 = 20;
let mut y: i64 = 1;
y = y + 1;
return x + y;
if x == 20 { return 1; } else { return 0; }
while x > 0 { return x; }
```

`let` requires a type annotation in v0.1. A block introduces a scope.

## Expressions

- Literals, variables, function calls.
- Unary `-`, `!`, `*`, `&`.
- Binary `+ - * / %`, comparisons, `&&`, `||`.
- Field access `value.field`.
- Indexing `array[index]`.
- Struct construction `Point { x: 1, y: 2 }`.
- Enum construction `Shape::Circle(5)` and `Shape::Empty`.

## Match

`match` over an enum supports variant patterns and a wildcard:

```flint
match shape {
    Shape::Empty => 0,
    Shape::Circle(r) => r * r,
    _ => -1,
}
```

Every enum variant must be covered unless a `_` arm is present. Literal
patterns and nested patterns are not implemented yet.

## Generics

Generic declarations are checked once against their type parameters:

```flint
struct Box<T> {
    value: T,
}

enum Option<T> {
    None,
    Some(T),
}

fn identity<T>(x: T) -> T {
    return x;
}
```

Instantiations use explicit type arguments. Types use angle brackets. Value
expressions use turbofish so the parser never confuses `<` with comparison:

```flint
let b: Box<i64> = Box::<i64> { value: 7 };
let x: Option<i64> = Option::<i64>::Some(7);
identity::<i64>(7);
```

Generic function bodies are checked generically. An operation that requires
a concrete integer or bool (`+`, `<`, `!`) is rejected when the operand is
still a type parameter. Values of type `T` are treated as non-copy.

## Traits and methods

Traits declare method signatures. Every method takes a receiver as its first
parameter: `self`, `&self`, or `&mut self`. An `impl` supplies the body and
must use the same receiver form as the trait:

```flint
struct Point {
    x: i64,
}

trait Show {
    fn show(&self) -> i64;
}

impl Show for Point {
    fn show(&self) -> i64 {
        return self.x;
    }
}

let p: Point = Point { x: 7 };
p.show();
```

Inherent methods are declared in an `impl Type { ... }` block. They do not
belong to a trait and take precedence over trait methods with the same name:

```flint
impl Point {
    fn get(&self) -> i64 {
        return self.x;
    }
}

let n: i64 = p.get();
```

Method calls are statically dispatched. A concrete receiver resolves to an
inherent method first, then to a trait `impl`. A generic receiver `T` resolves
through its trait bound:

```flint
fn show_it<T: Show>(x: &T) -> i64 {
    return x.show();
}

show_it::<Point>(&p);
```

Calling `&self` or `&mut self` on a value is accepted without an explicit
`&` or `&mut` expression; the checker applies the receiver requirement directly.
A `&mut self` method requires a mutable value receiver or a `&mut` reference;
a shared reference cannot call it. A by-value `self` method cannot be called
through a reference. Field access through a reference auto-dereferences one
level.

At a generic call site the checker requires an `impl` for every concrete
type argument. A bound on a type parameter that is itself unresolved cannot
be proven yet and is rejected. Trait bounds are accepted on generic
functions only; bounds on generic structs and enums are rejected in v0.1.

Limits in this slice:

- `self`, `&self`, and `&mut self` are supported; lifetime parameters and
  non-lexical borrow analysis are not checked.
- `impl` targets must be concrete instantiations; `impl<T> Box<T>` is not
  implemented.
- Duplicate inherent impls for the same target are rejected; one inherent
  impl per target is accepted in v0.1.
- Trait methods cannot have default bodies, and every declared method must
  be implemented.
- Generic methods, method overloading, associated functions without a
  receiver, and dynamic dispatch are not implemented.
- Calling a method with a non-copy by-value receiver moves it, following
  move rules.

## Type rules

- Arithmetic and ordering require integer operands of the same type.
- `&&`, `||`, `!` require `bool`.
- `==` and `!=` require equal operand types.
- Function calls check arity and argument types.
- Method calls check method availability, arity, argument types, and
  receiver type and mutability.
- Inherent methods take precedence over trait methods.
- A by-value method call moves a non-copy receiver.
- A `&mut self` call requires a mutable receiver; a by-value method cannot be
  called through a reference.
- `&mut` requires a mutable place.
- A move, assignment, or mutable borrow is rejected while the source is
  borrowed; a direct use is rejected while a mutable borrow is live.
- Reference returns, reference fields, and reference enum payloads are
  rejected in v0.1.
- Struct literals must initialize every field exactly once.
- Enum variants must receive the declared payload arity and types.
- Generic declarations must use every type argument at instantiation sites.
- Generic calls require explicit type arguments via `::<...>`.
- Trait bounds require a matching `impl` at concrete call sites.
- A non-void function must return a value on every reachable path.

## Diagnostics

Every error reports a line and column. The front end must reject malformed
programs rather than guess. Tests live under `tests/lang/`:

- `tests/lang/check` contains programs that must pass.
- `tests/lang/fail` contains programs that must fail; each `.expected`
  file names the required diagnostic substring.

## v0.1 implementation slice

Implemented by the current front end:

- Lexer, parser, AST, line/column diagnostics.
- `struct`, `enum`, `fn`, `let`, assignment, `return`, `if`, `while`,
  `match` over enums with variant and wildcard patterns.
- Generic functions, structs, and enums with explicit type arguments.
- Traits with `self`, `&self`, and `&mut self` method signatures, `impl`
  bodies, static method dispatch, and generic trait bounds.
- Inherent `impl Type` methods, including `impl Box<i64>` concrete generic
  targets; inherent methods win over trait methods.
- Calls, method calls, field access through references, indexing, struct and
  enum construction.
- Basic type checking, duplicate/undefined-name checks, enum match
  exhaustiveness, and use-after-move for non-copy values.
- Move checking marks owned struct/enum values as moved when they are
  assigned, passed by value, returned, or consumed by a by-value method.
- Lexical borrow checking tracks `&T` and `&mut T` loans per variable, honors
  block scope, and releases temporary borrows after a statement.
- Reference returns, reference fields, and reference enum payloads are
  rejected to keep references local.
- Lifetime parameters, non-lexical lifetimes, and partial moves are deferred.
- Generic impls, default trait methods, associated functions without a
  receiver, and dynamic dispatch are deferred.
- A portable C backend covers primitives, functions, control flow, non-generic
  structs, references, and pointers. Arrays, strings, enums, `match`, generics,
  traits, and methods are rejected by the backend for now.

Planned next: lifetime/NLL borrow checking, then backend support for arrays,
strings, FFI, enums, and `match`, followed by a Flint-language compiler.
