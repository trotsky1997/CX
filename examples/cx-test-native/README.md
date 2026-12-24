# Native cx-test project

The real `cx-test-example` workspace member is declared in
`packages/cx-test-example/cx.toml`. Its native target links the `cx-test` workspace
component and builds `units.cpp`, which calls the public `run_main` entry. From
the CX workspace root the normal command is:

```sh
cx test -p cx-test-example --json
cx test -p cx-test-example --tag fast --repeat 2 --json
cx test -p cx-test-example --filter fails --json
cx test -p cx-test-example --case cx-test-example/unit/arithmetic/skips --json
```

The default manifest selects `passes`, a real fixture that is constructed fresh
for each repetition. `fails` deliberately records nonfatal and fatal assertions
and returns a failing exit. `skips` records its local fixture reason. The CLI
selection group replaces the manifest's default name selector, so explicit skip
and failure cases remain selectable.

The nested runner report contains completed repetitions and actual sourced
events. The outer CX report counts stable logical cases and preserves actual
child exit codes in `unitRunners`. `cx test --list` shows configured native target
information without building or running its registry; it does not claim to know
registered case IDs before the executable runs. Direct invocation of the built
program with `--list --format json` lists the actual registry without running
bodies.

These commands require the workspace's normal usable CXC/native SDK environment.
This source example does not replace the compiler, generate a prepared passing
result, or auto-select an external test framework. It was not compiled or run
while being added. See `docs/cx-test-project.md` for supported configuration and
current backend boundaries.
