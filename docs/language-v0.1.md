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
- `&T` and `&mut T` are planned; v0.1 reserves their syntax.
- `unsafe` blocks permit raw pointers and low-level operations.
- v0.1 implements move checking only. Borrow checking is a later pass.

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
&T                   shared reference (reserved)
&mut T               mutable reference (reserved)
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

## Traits

Traits declare method signatures. Every method takes `self` by value as its
first parameter and an `impl` supplies the body:

```flint
struct Point {
    x: i64,
}

trait Show {
    fn show(self) -> i64;
}

impl Show for Point {
    fn show(self) -> i64 {
        return self.x;
    }
}

let p: Point = Point { x: 7 };
p.show();
```

Trait methods are statically dispatched. A concrete receiver resolves to the
matching `impl` method. A generic receiver `T` resolves through its trait
bound:

```flint
fn show_it<T: Show>(x: T) -> i64 {
    return x.show();
}

show_it::<Point>(p);
```

At a generic call site the checker requires an `impl` for every concrete
type argument. A bound on a type parameter that is itself unresolved cannot
be proven yet and is rejected. Trait bounds are accepted on generic
functions only; bounds on generic structs and enums are rejected in v0.1.

Limits in this slice:

- `self` is by value only; `&self` and `&mut self` are not implemented.
- Methods are trait methods only; inherent `impl Type` blocks are not
  implemented.
- `impl` targets must be concrete types; generic impls are not implemented.
- Trait methods cannot have default bodies, and every declared method must
  be implemented.
- Generic methods, method overloading, and dynamic dispatch are not
  implemented.
- Calling a method with a non-copy receiver moves it, following move rules.

## Type rules

- Arithmetic and ordering require integer operands of the same type.
- `&&`, `||`, `!` require `bool`.
- `==` and `!=` require equal operand types.
- Function calls check arity and argument types.
- Method calls check trait method availability, arity, argument types, and
  receiver type.
- A by-value method call moves a non-copy receiver.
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
- Traits with method signatures, `impl` bodies, static method dispatch, and
  generic trait bounds.
- Calls, method calls, field access, indexing, struct and enum construction.
- Basic type checking, duplicate/undefined-name checks, enum match
  exhaustiveness, and use-after-move for non-copy values.
- Move checking marks owned struct/enum values as moved when they are
  assigned, passed by value, returned, or consumed by a method.
- Full borrow checking is deferred to the next pass.
- Inherent methods, `&self` receivers, generic impls, default trait methods,
  and dynamic dispatch are deferred.

Planned next: inherent methods and `&self`, references and borrow checking,
then a small C backend.
