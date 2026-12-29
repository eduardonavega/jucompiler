# jucompiler

A compiler for Juc, a subset of Java, that generates LLVM IR. Written in C with Lex and Yacc by **Eduardo Navega** for the Compilers course at the University of Coimbra (2026/27).

| File | Stage |
|---|---|
| `jucompiler.l` | Lexical analysis |
| `jucompiler.y` | Grammar and construction of the abstract syntax tree |
| `ast.c` | Syntax tree and memory management |
| `semantics.c` | Symbol tables, type checking and overload resolution |
| `codegen.c` | LLVM IR generation |

It supports method overloading, static fields, nested scopes, `int`, `boolean`, `double` and `String[]`, short-circuit evaluation, and 32-bit integer arithmetic with Java overflow, division and shift semantics.

## Build and run

Requires a C compiler, Flex, Yacc or Bison, and LLVM.

```bash
make
./jucompiler < examples/Factorial.java > factorial.ll
lli factorial.ll 7
```

This prints `5040`.

| Option | Output |
|---|---|
| none | LLVM IR, only when the program has no errors |
| `-l` | Tokens and lexical errors |
| `-e1` | Lexical errors only |
| `-t` | Abstract syntax tree |
| `-e2` | Lexical and syntax errors only |
| `-s` | Symbol tables and annotated tree |
| `-e3` | All errors, without LLVM IR |

## Tests

```bash
make test
```

Each program in `tests` is compiled, executed with `lli` and compared with its expected output.
