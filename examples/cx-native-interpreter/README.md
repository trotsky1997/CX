# Native C++ interpretation

This example splits a small order calculator and inventory workflow across two C++ translation units. The application uses ordinary functions, integer arithmetic, and scoped resource ownership. It needs no external I/O, modules, or standard library dependencies.

## Run

With the project manifest integrated into the workspace, run the native application using the normal CX caller.

```sh
cx run --mode interpret
```

The manifest selects interpretation by default and identifies `main.cpp` as the primary source. Both source files are passed to CXC. Run from the project context containing the manifest and its workspace-relative source paths.

## Source layout

- `main.cpp` contains the application entry point, a sample caller, and source-only regression checks.
- `implementation.cpp` implements pricing and fulfillment. A scoped reservation releases uncommitted stock when its scope ends.
- `packages/cx-native-interpreter-example/cx.toml` declares the native application, source set, and interpreter limits.

## Behavior

`order_total(quantity, express)` returns a price in cents or `-1` for quantities outside 1–1000. Orders of at least ten units receive a lower unit price.

`fulfill_pair(stock, first_quantity, second_quantity)` reserves stock for both orders and returns the remaining quantity. Invalid quantities or insufficient stock return `-1`. A reservation is committed only after both acquisitions succeed.

The entry point returns `0` when all checks and the example caller succeed. Exit codes `1`, `2`, and `3` identify pricing checks, fulfillment checks, and the example caller respectively. Checks run through the same interpreted application entry point and require no separate test runner.

## Extending the example

Keep additional C++ translation units in `native.sources` and keep the primary source in that list. Declare cross-unit functions with matching signatures in each caller, or introduce a shared header when the project grows. Keep frontend options consistent across the source set.
