# Standalone CXLSP native link closure

The standalone package consumes the shared cx-editor-runtime archive. Its explicit native link-order must cover its declared dependency set. The runtime declares cx-test for its embedded test runner; include that dependency once in its explicit link order without changing the library graph or relaxing the link validator. The regression checks the standalone and runtime manifest contracts. Real native link and both existing stdio public fixture suites are still required before standalone acceptance.

Actual retry after the initial disk problem reached the archive stage, then returned `native module linkOrder must cover declared dependencies`. This is a manifest mismatch, not a dependency resolver or compiler claim. No waiver.

Third actual attempt passed archive and link-order validation, reached the native linker and exposed two missing source providers: `parse_conan_revision_coordinates` and `apply_conda_repodata_incremental`. Register their existing implementation TUs once in cx-editor-runtime, as in the actual cx executable. Metadata regression includes both source providers; actual native link and public stdio fixture acceptance remain pending.

### Actual standalone acceptance

The recovered frozen source `170e742` was built by the actual v13 CX executable with `build -p cxlsp -j4 --json --offline`. The frontend completed 925 units, the native compilation supplied both formerly missing catalog implementations, and the final link completed successfully (2 compiled, 923 cached in the native pass). The standalone executable reports `CXLSP 1`. Running the two registered public fixtures against that executable with the packaged loader returned exit 0 for both semantic parity and workspace symbol binding. These results refer to this frozen source; subsequent isolated editor changes require their own linked acceptance.

The task-local omp-lsp-codex server configuration was pointed at this newly linked standalone executable. Actual `codex-lsp symbols --file src/project.cpp --query check_language --json --timeout 15` returned one result from `cxlsp`, line 33, column 6. This is a real document-symbol query on CX itself, not a full compiler-facts or cross-file semantic-resolution claim.
