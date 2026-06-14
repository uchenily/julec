# julec-llvm

This repository contains a small pipeline-oriented Jule subset compiler:

```text
Jule source -> ANTLR tokens -> AST -> LLVM IR -> executable
```

The implementation is intentionally incremental. Each compiler stage consumes
the previous stage output internally, and the scripts expose useful intermediate
results while developing.

## Build

```bash
./scripts/build.sh
```

## Current stage

```bash
./scripts/jlc.sh --emit-tokens examples/minimal.jule
./scripts/jlc.sh --emit-ast examples/minimal.jule
./scripts/jlc.sh --emit-llvm examples/minimal.jule
./scripts/jlc.sh -o tests/out/minimal examples/minimal.jule
./scripts/compile.sh examples/minimal.jule tests/out/minimal
./scripts/test.sh
```

## Supported subset

The current subset supports:

- function declarations with typed parameters and optional return type
- `use "module/path"` module import declarations are parsed into the AST
- `struct` declarations and `impl` blocks are parsed into the AST
- `trait` declarations, inherited trait entries, receiver parameters, and type aliases are parsed into the AST
- `int`/`i32`/`i64`, `bool`, and `string`
- integer, boolean, and string literals
- `let`/`mut` declarations, assignment, `return`, blocks, `if/else`, and `while`
- integer/boolean `match` statements with default cases
- integer `enum` declarations and `Enum.member` constants
- arithmetic, comparison, boolean, and unary expressions
- direct function calls and built-in `println`
- package/module imports from `lib/` with `module::Name` qualified calls
- package-directory compilation, merging all non-test `.jule` files in a directory
- a small `std` library skeleton for `fmt`, `io`, `os`, `sys`, `strings`, and `builtin`
- short integer array literals, array indexing, and `len(array)`
- zero-capture anonymous function literals with immediate calls
