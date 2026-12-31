# S40 G1 · Current Native strict command

The focused executable runs the production strict parser and command through
`src/formal_main.cpp`. The other seven translation units are
`formal_arguments`, `formal_command`, `formal_evidence`, `formal_report_json`,
`formal_historical_receipt`, `formal_view` and `formal_inventory`.
The separate Lean project descriptor in `formal_project.cpp` has its own
hosted test, `tests/formal_project.cpp`. The full CX executable remains
outside this check.

## Reproduce

Use a matched installed CXC SDK with the freestanding runtime and Linux
x86-64 support for executing a pinned compiler file descriptor. From the
CX checkout, set `SDK` to the installed prefix and `CXC_ROOT` to the
matching CXC checkout. Both output directories must be new.

```sh
out=$(mktemp -d)
sh tests/s40_native_strict_command.sh "$SDK" "$out/build"
sh tests/s40_native_strict_tasks.sh "$out/build" "$SDK" "$PWD" "$CXC_ROOT" "$out/tasks"
python3 tests/cx_s40_native_strict_command.py "$out/build" "$out/tasks"
```

The build keeps separate C++29 ordinary Native dependency and diagnostic
facts, all eight objects, the cxclinker proof, and the two existing Native
contracts. Task execution uses shell utilities and can run in a minimal
x86-64 guest. Keep the original receipts and raw producer output together
when copying the results back for Python verification.

## Use

```sh
tool="$out/build/strict-command"
"$tool" strict check --no-exceptions --help --json
"$tool" strict check "$CXC_ROOT/dev/tests/fixtures/native_strict_scope/safe-addition.cpp" \
  --cxc "$SDK/bin/cxc" --out "$out/example" --json
"$tool" strict inspect "$out/example/receipt.json" --json
```

The help request now succeeds without specifying the source group.
Malformed options and unknown operations still fail. A real
`--no-exceptions` request still requires a grouped check. The last command
is historical and returns 3 by design. It cannot grant a fresh admission.

## Evidence and limits

Two matched development SDK builds produced the same 577,944-byte static
Linux x86-64 executable (SHA-256
`43525234b2a803fdecf07fca19bfa8a7fb90a994996a37f576ab742ed6aa6b76`).
The later driver had SHA-256
`f52a2ec5b566ce6586af68826a76ad8608e60d8ea5c4cb0affc4e20f9d880312`.
The build used the SDK read-only. In the ARM host's translated environment,
pinned compiler execution failed. The tasks ran in an offline x86-64
full-system guest with a byte-identical driver and read-only SDK. The
production launch mechanism was unchanged.

- Each Native contract returned the expected 42. The evidence contract
  consumed real accepted and unsupported reports and the selected SDK output.
- Nine tasks each recorded two discovery actions and one compiler action.
  Single-source checks covered safe addition (0), an uninitialized read (1),
  unsupported external ABI (3) and a semantic template error (1).
- C++26 grouped checks covered safe (0) and unsafe (1) providers. The
  C++23 no-language-EH grouped example passed its closed-program scope (0)
  with seven discharge rows. All three successful checks remained scoped.
- Guarded and unguarded observations both returned pending (3). Their
  program facts distinguished observed from inapplicable obligations.
- Two invalid requests recorded no compiler or discovery action. Six
  historical requests covered inspect, same-source comparison, incompatible
  comparison, rule graph projection, an invalid inventory schema and an
  altered admission field. Historical operations reported zero compiler,
  discovery and target actions.
- All task envelopes retained `fullStrict=false` and `finalAdmission=false`.
  The verifier compares receipt bytes, producer reports, argv, exit codes
  and object headers. Fixture objects are never executed. The action counts
  here come from the reports. Separate syscall-trace and full inventory
  tests retain their own acceptance requirements.

## Platform v2 recheck

SDKs four and five produced byte-identical 582,040-byte executables
(`35b865444a3f9a0fee50ce2f3b61cc2f590d1fa15acda318041e5aedb6c52581`).
The fifth SDK repeated the eight-unit build, both contracts and all
seventeen task and view checks. Pairing an older consumer with v2,
pairing the new consumer with v1, and changing just the v2 platform scope
to v1 each returned 10. The packaged standalone command requires the new
selected runtime contract.
