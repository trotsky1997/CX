# S40 G6 ordinary CX project tests

The S40 self-use check runs `cx-native-app-argument-contract-test`. It covers argument parsing, ownership of option values, repeated arguments and error cases. The extra product run selects three separate authored test packages that exercise the scheduler and user-facing product code.

| Package | Fresh compiler actions | Behavior |
| --- | ---: | --- |
| `cx-native-test-named-case-glob-test` | 1 | Empty names, literal punctuation, wildcard retry and invalid suffix matches |
| `cx-native-test-tap-utf8-test` | 2 | TAP diagnostic bounds, malformed bytes, escaping and truncation at UTF-8 boundaries |
| `cx-native-analyzer-phi-edge-test` | 2 | JSON facts, unavailable edges, filter limits, truncation and invalid input exceptions |

The checkout examined for this run declares 225 workspace members, including 133 packages with `native.kind = "test"`. Of these, 75 explicitly disable modules, 16 enable them and 42 omit that field. The four cases above are the named product subset across the self-use and extra checks. The other 129 packages are outside that selection. No pass, failure or compatibility result for those packages follows from this run. The full application build and module invalidation tests are separate. The selected tests need the libc ABI only. They use original package manifests, standard assertions and the ordinary Linux CPU path.

## Reproduction

Keep the completed cold application and compiler receipts and their original physical inputs available. Use a separate clean copy of the same CX checkout with no previous build output. Run from CX.

```sh
python3 tests/s40_native_cx_g6_products.py \
    --cx-receipt "$COLD" --cxc-receipt "$BOOT/receipt.json" \
    --workspace "$FRESH_CX" --receipts "$WORK/x1-products"
```

The optional `--runner` must expose the selected SDK, the X1 executable, the clean source copy, test ABI and a working process tracer at the supplied absolute paths. Each package runs offline with one job, `--rebuild` and the ordinary S40 mode. The check compares the full manifest inventory and all compiler inputs against the cold source or the N2 SDK. It verifies actual object and executable files, reported work, validated internal links, test output and execution traces. Each invocation must execute the newly linked image once, pass one case, fail or skip none, and use no external compiler or network connection.

`products.json` records the complete authored test inventory and which checks selected each case. For the three additional cases it records X1 and N2 identities, commands, exact sources, object and diagnostic sidecars, test programs, traces, result files and exit statuses. The joint checker can replay `verify_products(report, cxc_path, cx_path)` after verifying the bootstrap products. Keep all referenced files and directories in place.
