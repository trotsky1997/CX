# Compiler device selection

This native package requests CXC `auto` compilation. From this directory:

```text
cx plan --json
cx plan --json --compile-device cpu
cx build --compile-device gpu
cx run --compile-device auto
```

The plan describes selection without executing a compiler or querying a GPU.
The explicit build and run commands use the real selected CXC driver. GPU
availability and native source/stage limitations remain actual driver results.
The current GPU stage is byte classification, not all of C++ compilation or the
execution of this program. The program itself returns zero after computing 42.

Existing safety, runtime, compiler pins and target requirements still apply.
`auto` chooses hosted CPU when those requirements need it; explicit `gpu`
reports the reason it cannot satisfy a required hosted path. Full behavior is
described in `../../docs/compile-device.md`.

These are source examples; no compilation or execution was performed while
adding them.
