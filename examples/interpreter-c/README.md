# Native C interpretation

This single-source project selects interpretation through `[execution]`. Run
`cx run --json` from this directory to lower `main.c` with the native CXC C
frontend and execute its LowIR program. The successful result value is 42.

The ordinary native fields select `-std=gnu11 -x c` and pass `REPETITIONS` and
`VALUE_PER_STEP` as frontend macros. They are consumed before interpreting the
program. An explicit standalone `cx run --mode interpret main.c` has no project
configuration and therefore selects C23 without these macros; use the normal
project command here.

Interpretation accepts one translation unit and the currently supported bounded
interpreter runtime. It does not link native libraries or dependencies. Use
`cx run --mode compile` for the existing compiled build path. Typed function
arguments are illustrated by `../interpreter/arguments.c`. The separate
`../interpreter/argv.c` example uses explicit `--argv` for a bounded, owned
`main(int, char**)` argument array.

These files are source examples. No compilation or execution was performed while
adding them.
