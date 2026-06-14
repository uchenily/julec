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
```

## Supported subset

The first stage recognizes function declarations, typed parameters and return
types, integer/bool/string literals, `let`/`mut` declarations, `return`, calls,
and common unary/binary expressions.
