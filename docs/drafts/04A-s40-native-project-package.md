# S40 G1 · Native workspace discovery and package evaluation

The Linux x64 Native path runs the production Project constructor and
Project::package on disk. The driver requests each selected package
twice and requires exactly one evaluation and one cache hit. It reports
the selected alias, member directories relative to the workspace,
resolved settings, and work counters except elapsed time. Each input
produces one JSON line. A rejected input produces an error with no
result, and the process returns 1 after any remaining inputs.

## Reproduce

Use Python 3.11+, GNU C++23 on Linux, and an installed Native SDK with
directory iteration, weakly_canonical, range construction across element
types and C++17 assignment sequencing. Set SDK to the installation
directory. The ordinary Native build requests C++29 and links with
cxclinker.

~~~sh
out=$(mktemp -d)
python3 tests/s40_native_manifest_loader.py --project --sdk "$SDK" --output "$out/native"
"$out/native/project_package_cli" . packages/cx
python3 tests/cx_s40_project_package_compare.py --build "$out/native" --output "$out/current"
mkdir "$out/before"
git archive 8c55ce66e4f69318db5f772c6ebb94e694f3ab3b src support third_party/include |
  tar -xf - -C "$out/before"
python3 tests/cx_s40_project_package_compare.py --build "$out/native" \
  --source "$out/before" --output "$out/prior"
~~~

The hosted reference builds a driver against the selected sources.
Both implementations read the same working tree, use the same schema,
and compare exact output, stream status and all exit codes. Use
--reference for a previously built hosted binary. Both scripts accept
--runner when the cross-host launcher shares absolute paths and the
comparison working directory. A TOML list supplied with --files runs a
subset. The default additionally checks the root selection against the
authored source list and requires every workspace member to resolve.

## Production boundaries

The language proposal table has one owner shared with feature probes.
Path confinement now lives with path conversion. The Native target checks
physical alias identity using the SDK's device and inode results. The
workspace scanner keeps breadth-first order. Missing source directories
remain valid during discovery, while ordinary workspace members must
have real manifests. Configuration matching calls the existing bounded
linear engine and UTF-8 validator directly. The three test drivers from
the manifest build remain available alongside the two project drivers.

The first integrated candidate compiled 42 production and five test
translation units with zero diagnostics, plus the distinct embedded
schema action. The embedded action remains explicitly uncacheable.
The project driver linked 43 inputs into a 1,937,912-byte ELF image.
The focused comparison covers 17 requests including explicit and
discovered members, exclusion, missing source directories, link escapes,
alias collisions, located pattern errors, target aliases, experiments,
feature overrides, edition conflicts and cache reuse.

## Workspace policy

With the original manifests, the pre-change GNU reference, revised GNU
build and Native executable produced identical 3,908,654 bytes over 428
directories. All three accepted 392. The 36 errors included six members
that declared C++23 against a preview toolchain and a workspace that
only permits C++29. The affected package manifests are

- packages/cx-api-tls-server/cx.toml
- packages/cx-http-tls-server/cx.toml
- packages/cx-native-interpreter-example/cx.toml
- packages/cx-tensor-cuda-native-example/cx.toml
- packages/cx-tensor-cuda/cx.toml
- packages/cxanalyzer/cx.toml

Only their package.cpp setting changes. The CUDA standard remains 20.
The CMake language requirements and independent example sources retain
their prior values. The interpreter example separately returned status
1 with GCC C++23 and Native C++23 and C++29. Its two expected totals
of 11,500 differ from 9 × 1,200 + 300 and 10 × 1,050 + 300.
Package evaluation does not execute that example or build CUDA objects.

After the six policy corrections the same 428 directories produced
4,008,163 identical bytes across all three runs. Exactly six outcomes
changed from rejection to acceptance. The 398 successes include every
root member. The remaining 26 TOML, three config_pattern and one
workspace rejection match the old hosted implementation. Each package
request uses its own snapshot, preserving S22's 128-file budget per
command. A single --workspace --check over all 225 members must still
reject at the aggregate limit.

At the package migration snapshot, the root resolved 225 members and
633 declared sources for the selected cx member. The differential suite
reads the live source list so additions to the executable stay visible.
This stage exercises package selection and policy. The complete CX
executable and its self-build have separate acceptance checks.
