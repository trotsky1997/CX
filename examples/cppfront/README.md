# Cpp2 score

Use an unpacked [cppfront extension](../../manual/cppfront.mdx) and a hosted C++23 toolchain.
Set `CX_CPPFRONT_ROOT` to the absolute extension directory. Run these commands here.

```sh
cx cppfront info --json
cx plan --json
cx check
cx run
cx test
cx build --json
```

The program prints `42`. The Cpp2 test imports the same module and includes the
same header. Change the score formula to see the failing test and inspect
`units[].frontend.inputs` in the next build report.
