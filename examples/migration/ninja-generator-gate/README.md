# Ninja manifest producer gate

Copy this directory to a private working area. The `plain` graph has no manifest
producer; `generated` also declares a `RERUN_CMAKE` producer for `build.ninja`.
CX reads these declarations as data and never invokes CMake or Ninja.

From that private copy:

```sh
cx migrate ninja plain --out plain-candidate --json
cd plain
cx migrate verify ../plain-candidate --allow-build --json
cd ..
cx migrate ninja generated --out generated-candidate --json
cd generated
cx migrate verify ../generated-candidate --allow-build --json
```

The plain candidate can be compiled and verified using CX's selected compiler.
The generated candidate remains review-only: `migration-generator` reports the
producer's source location, observed input hashes/boundaries and unverified
freshness before any candidate compiler runs. `migrate apply` is also blocked.
No option turns that missing producer contract into an approval.

Editing `generated/producer-input.txt`, then running
`cx migrate diff ../generated-candidate --json` from `generated`, reports both the
changed input and `freshness: "changed"`. Unchanged hashes remain `unverified`;
they do not prove that a generator actually produced this snapshot.
