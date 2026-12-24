# Native analyzer tests

The workspace member is `cx-native-analyzer-test`. From the workspace root its normal entry is `cx test -p cx-native-analyzer-test`. The source now registers actual `CX_TEST` cases and calls `cx::test::run_main`, so `[native.test-runner] kind="cx-test"` receives its real JSON output and exit status.

The project declares `cx-analyzer` and `cx-test` as workspace dependencies. Its native test executable uses the analyzer's owning `Context` and the `cx-test` value comparison helper. Each case reports failures and the executable returns a nonzero status if any case fails.

The source documents and typed reports are handwritten fixtures. They exercise report ownership, type references in observations and call contexts, material-local type IDs, CPP and CPP2 document queries, stale snapshot and version requests, compiler diagnostic records, and invalid UTF-8 locations. The fixtures do not invoke a compiler or establish that a compiler would emit the same facts for the included text.

The test uses in-memory documents. Report paths are resolved against the snapshot directory by the analyzer. No fixture files need to be created on disk.

The manifest also opts into semantic material collection on normal `cx check`, with LowIR disabled by default. `cx analyzer --project -p cx-native-analyzer-test --json` reads the current check collection; it does not pretend that the handwritten unit fixtures were compiler emissions. Unsupported native C++ frontend features remain visible as coverage limits. The target and these commands have not been built or run during source authoring.
