# Interpreter examples

This project declares `[execution].mode = "interpret"`. `cx run --json` selects
`main.cpp`, executes the native LowIR program and returns the value 42. The full
mode and current language/runtime limits are described in
`../../docs/interpreter-execution.md`.

```text
cx run --json
cx run --mode interpret --json --entry calculate entry.cpp
cx run --mode interpret --json plain.c
cx run --mode interpret --json --entry add arguments.c -- i32:20 i32:22
cx run --mode interpret --json --entry amplify arguments.c -- f64:1.25
cx run --mode interpret --argv --argv0 demo --json argv.c -- "two words" "" -flag
cx run --mode interpret --json answer.cpp2
cx repl --mode interpret --script session.cxr
cx eval --mode interpret "6 * 7"
```

`entry.cpp` uses an `extern "C"` zero-argument entry so its LowIR symbol is
`calculate`. `plain.c` uses the real C frontend, defaulting to C23. `arguments.c`
provides exact C entry names and explicitly typed scalar parameters. `add`
returns 42 for the two `i32` values and `amplify` returns 2.5 for `f64:1.25`.
The kinds and count must match the function's actual LowIR parameters. `argv.c`
uses the separate explicit `--argv` mode for `main(int, char**)`: the example
prints the program name and three strings, then returns `argc`, which is 4.
Strings and the terminal null pointer are stored in bounded interpreter memory;
host pointers and an environment pointer array are unavailable. The separate
`../interpreter-c` project demonstrates existing native C11 settings and a macro
passed to the frontend. The REPL script uses the persistent scalar subset, with a
multiline function, assignment and history prefix search.

`answer.cpp2` goes through the existing built-in cppfront translation and its
hosted CXC Strict precondition. The generated C++ then enters the same native
LowIR interpreter. It requires that real translation support and a compatible
local hosted CXC prefix. It does not advertise a native Cpp2 parser or full C++
runtime coverage.

All files are source examples. No example, compiler, interpreter or test was run
while adding them.
