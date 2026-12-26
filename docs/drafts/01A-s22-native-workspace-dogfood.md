# S22 canonical CLI and bounded local workspace independent dogfood (draft)

The fixture is a real local Native C++26 workspace with three explicit
member aliases, independently meaningful default application (exit 17),
selected application (checks 42 and 17 and exits 42) and native test
member (checks the same initialized scalar behavior and exits 0).
The unrelated caller contains its own real conflicting manifest and a
source deliberately not eligible for compilation. Use the canonical
`--manifest-path` root or member selection from that caller, correct
`-p` member selection and Linux x64 target with the actual installed
Native SDK. No resolver/network dependency or future scheduler scope.

Canonical `cx project config --check --workspace --json` must observe
the actual workspace model and bounded parser counters: four physical
manifest files/read operations, actual file bytes summed from the
ordinary files, three package evaluations, three aliases/identity
checks, real TOML nodes/ancestor probes under the current budgets,
and no regex compile/match/work reservation on the explicit-member
path. Canonical separately selected member context sees the root
and its own manifest, reuses the actual nearest parsed model, evaluates
only the selected member and does not inflate read work. Validate
actual canonical project metadata and plan selections as well as the
default and explicit member runtime behavior. No synthetic inferred
work or hash validation. The measured workflow times are actual
end-to-end work, not an isolated performance baseline.

The real root lock is absent initially and --locked selection must
fail before compile. The actual canonical `cx lock --workspace --dev
--offline` then writes the local lock containing genuine workspace
and individual-member requests. No manual forged successful lock.
Use the actual locked root/member build/run/test user entry points,
with the unrelated caller left unaffected. Observe exact physical
selected Native source, fresh generated object with prior current
Strict proof, real internal link and matching actual app execution.
The root default app returns 17; explicit chosen member builds and
returns 42; explicit chosen member manifest also selects it without
an unrelated default compile.

Controlled errors exercise unknown member, unsupported actual target,
invalid lock JSON, stale changed member version under the selected lock,
duplicate package directory aliases, schema-invalid C++ edition with
actual manifest field/location, retired flat config route, and an
actual Native source safety rejection. No failed action can compile
unselected source, link or execute a stale app. The prior genuine
lock and application bytes are preserved where applicable; after
each relevant local model/lock/source restore a real Native user run
returns 42. The unsafe-source refusal publishes no accepted object or
safety sidecar. The unrelated caller never acquires a workspace lock
or build directory.

The actual canonical selected test member is built/run under
the genuine lock and reports its successful single native test.
Replace the exact test source with one returning 7: this is a real
new test execution and actual reported failure, not a safety rejection
or stale output. Restore the original source and observe successful
test execution again without rewriting the declaration lock.

Pure local units exercise physical manifest byte and work observation,
exact member/source/target trace selection and stale failure boundaries,
without treating synthetic process or metadata shapes as actual
compiler evidence. The initial user workflow obtained a genuine
accepted default-member Native report (one initialized function, no
errors or unsafe operations, object 2,152 bytes) yet the inherited
test observer incorrectly required positive integer work even with
no integer rule candidate. The test-only policy now requires exact
zero checks/proved/work/state when candidate functions are zero,
and positive work for actual candidate functions. Synthetic pure
unit shapes were migrated to that same rule. No producer or CX
safety admission has been weakened. Actual whole-stage final run pending; no S23
registry resolution or S24 scheduling claim.

Reproduce:
    python3 tests/s22_native_workspace_unit.py
    python3 tests/s22_native_workspace_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Primary model reference: https://toml.io/en/v1.0.0


### S22 final actual measured receipt

Final actual isolated workspace rc0 root3 alias identities/evaluations/four reads/files765B/50 nodes; explicit child one eval/two reads/files336B/21 nodes/reuse1; true four lock contexts. Real default app17, explicit app42, test pass0 then changed fail7 then restore0. Actual rejects: unknown member, unsupported windows-x64-gnu executor, malformed lock JSON, stale/missing request context linux-x64/chosen-app/-/default/native-strict, alias duplicate, invalid package.cpp edition, retired flat config, actual CXN1003 chosen-app/main.cpp4:12; no stale/invalid run. Actual12 compiles (11 accept/1 reject)/11 internal links/10 target runs; inner8.970247627s outer9.083659459s, no benchmark claim. Observer zero-candidate fix matches actual prior Native rule receipt.
