# Check and publish CX sources

A Git checkout and a source release can be checked without building CX or installing a compiler, SDK, `bin/` directory or generated headers. Python 3.11 or later is sufficient for the check.

```sh
python3 -I tools/source_check.py --json
python3 -I tests/source_check.py
```

The check follows literal inputs in `CMakeLists.txt`, explicit native sources in CX workspace manifests, local roadmap evidence, and documentation links to implementation and tests. It reads complete quoted or unquoted CMake arguments before classifying source paths: `tests/core_${CX_CORE_FOCUSED}.cpp` stays one unresolved dynamic reference and is never truncated to the literal `tests/core_`. JSON `unresolvedCMakeInputs` records those expressions, source patterns and unsupported argument spellings with their source line and reason. They require frontend evaluation and are not counted as verified files; ordinary missing literal arguments still fail. This lexical check does not execute or fully interpret CMake, expand variables/generator expressions, or evaluate source globs. An unpacked source release also contains `cx-source.json`: each recorded file must exist and match its size and SHA-256, so an old file copied into a new tree is rejected even if its size is unchanged. A checkout without this inventory receives structural checks; these alone cannot prove that every file comes from one revision.

Maintainers on Linux can publish sources independently of a tested host SDK, or include them in an ordinary toolchain release. The source-only command needs Git, GNU tar, zstd and sha256sum in addition to Python.

```sh
python3 -I tools/release.py --source-only --out /var/tmp/cx-source-release
# Add --source to an existing tools/release.py toolchain invocation instead
# to include cx-source.tar.zst in that release's SHA256SUMS.
```

Source publication uses Git's tracked file list, including staged additions. Stage intended new files first; an untracked, non-ignored file blocks publication rather than being silently omitted or accidentally distributed. Ignored build outputs and Git metadata stay outside the archive. Each export is checked again after copying and carries a sorted inventory without its own digest. The actual compressed archive is then unpacked into a fresh temporary directory and checked again, including unexpected files, before publication. This replay reads source files without executing them. File and directory modes, archive timestamps and archive ordering are normalized for repeatable output from the same inputs.

`baseRevision` records the checkout's HEAD. `snapshot = "git-head"` means the delivered file set, modes and raw bytes match that commit; the comparison includes Git blob contents, so normalized line endings or checkout filters cannot make differing bytes look identical. Modified tracked files can be published as `snapshot = "working-tree"`, with their actual content recorded in the inventory. This is a content record, not a claim that local changes were reviewed. Verify the archive against a separately trusted checksum before using the inventory as release evidence.

The [delivery regression test](../tests/source_check.py) covers incomplete exports, documentation references, same-size stale files, omitted files, checkout filters and repeated source-only archive generation. This check establishes source delivery consistency. Compilation, runtime behavior and the SDK's bootstrap evidence have separate validation paths.
