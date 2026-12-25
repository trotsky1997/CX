# CX user installer implementation

The implementation accepts a **pinned local asset directory**, a **pinned host
archive**, or an HTTPS release record. The default resolver uses the existing
Pages project at `https://trotsky1997.github.io/CX/releases/CHANNEL/HOST.cx`.
Exact versions replace `CHANNEL` in this path. These endpoints and the final
current host assets must be deployed and tested before advertising a working
one-command online install. There is no implicit preview fallback when stable
is unavailable.

The earlier Linux and Windows lifecycle evidence uses explicitly identified
historical SDKs and the `/1` installer result protocol. It does not certify the
newest CX commands or final distribution. The current publisher and installer
require the CX fork of cppfront **inside CXC**, with the frontend, six support
headers, component inventory and license pinned by the complete SDK. There is
no optional component or separate frontend installation. Earlier SDKs missing
these files are now rejected before any SDK program runs.

Create an asset on the maintainer machine:

```text
python tools/install_asset.py --sdk FULL_CORE_SDK --sdk-sha256 TOOLCHAIN_JSON_SHA \
  --version EXACT_RELEASE --channel preview --out NEW_ASSET_DIRECTORY
```

Windows publication additionally supplies `--selector cx-select.exe`, compiled
from `tools/install_selector.cpp` as a static Unicode executable. Build it through
CX and CXC using the internal [C++29 recipe](selector.cx.toml):

```powershell
python -I tools/build_install_selector.py --cx PATH/TO/cx.exe `
  --cxc PATH/TO/CXC/bin/cxc.exe --out NEW_BUILD_WORKSPACE
```

The builder retains the exact source, recipe, producer identities, actual compile
and link arguments, object and product hashes in `build-receipt.json`. It requires
one cold CXC compilation with all six C++29 profile flags. This internal low-level
Windows helper is not yet a Strict migration; its Win32 boundaries remain part of
the own-code adoption work. Compilation is a publisher operation; users do not
need a compiler. The publisher adds this
selector to a copy of the SDK and regenerates its file manifest and identity.
The original SDK remains unchanged. The emitted record digest identifies the
exact asset metadata, including the platform installer payload.

Publish the asset with `tools/install_release.py --asset ASSET --record-sha256
RECORD_SHA --archive-url FINAL_HTTPS_URL --out NEW_RELEASE_DIRECTORY`. It emits
an archive, `release.json` and a strict `release.cx` record from the same data.
Archive bytes, archive size, expanded regular-file bytes, member count, and asset
record identity are pinned separately. Release records permit at most 4 KiB,
2 GiB of archive bytes, 8 GiB expanded data, 100,000 members and 1 GiB per file.
The publisher uses gzip tar on Linux and ZIP on Windows. Both contain only
regular files: no directory records, links, devices or archive traversal names.
Linux internal SDK links are reconstructed from the checked `links.tsv` after
regular extraction. This deliberately restricted archive protocol lets the
shell use GNU tar without implementing a general archive interpreter.

Install a prepared asset:

```sh
sh install/install.sh --offline --from /absolute/asset --record-sha256 RECORD_SHA \
  --channel preview --prefix "$HOME/.local/share/cx" --json
```

```powershell
& .\install\install.ps1 -Offline -From C:\absolute\asset -RecordSha256 RECORD_SHA `
  -Channel preview -Prefix "$env:LOCALAPPDATA\CX" -Json
```

The corresponding pinned offline archive interfaces are:

```sh
sh install/install.sh --offline --index /absolute/release.cx \
  --index-sha256 RELEASE_RECORD_SHA --archive /absolute/host.tar.gz \
  --channel preview --no-modify-path --json
```

```powershell
& .\install\install.ps1 -Offline -Index C:\absolute\release.cx `
  -IndexSha256 RELEASE_RECORD_SHA -Archive C:\absolute\host.zip `
  -Channel preview -NoModifyPath -Json
```

`--index` / `-Index` also accepts an HTTPS record. A local record always needs
its explicit digest. An HTTPS record can additionally be pinned; otherwise its
initial provenance is the chosen TLS source. The archive digest from that record
proves byte integrity relative to the record, and is not a publisher signature.
HTTPS downloads use bounded `.part` files, reject protocol downgrade redirects,
and finish before SDK activation. `--offline` never resolves a remote index or
downloads an omitted archive. Channel defaults to stable initially and preserves
the installed release channel on subsequent upgrades.

The scripts verify the strict record, every inventory digest, the SDK manifest,
all file contents and types, and the complete member namespace before executing
the SDK. Linux also verifies executable bits and internal symbolic links;
Windows rejects reparse points and case collisions. The SDK's existing
`toolchain verify` and `toolchain install` perform the core installation. A real
ordinary project is created and run offline before the active record changes.
The installer then validates the CXC-owned frontend and creates, compiles and
runs `new smoke-cpp2 --cpp2 --cpp 29` offline, with external compiler/frontend
overrides removed from the probe environment. Both smokes must succeed.
Neither script installs system packages or needs administrator access.

`bin/cx` and `bin/cxc` select the immutable directory named by `state/active`.
`cx upgrade --offline --from ASSET --record-sha256 SHA --json` runs the installed
controller. `cx upgrade --rollback --json` verifies and reactivates the previous
SDK. Explicit project `+SDK_SHA` selection remains the responsibility of CX.
An updated Windows selector can replace only the exact old bytes recorded as
installer-owned. Replacement uses a same-volume atomic file operation; occupied
files report `busy` and changed bytes report `managed`, retaining the selected
SDK. After closing the relevant CX/CXC process, the external PowerShell installer
can perform the replacement. Normal SDK updates reuse unchanged selectors.

`cx uninstall --json` withdraws the owned selectors and activation and preserves
SDK payloads. Add `--purge` to remove verified owned SDK payloads. Both modes
preserve projects, target packages, caches and unrelated files. Linux retains a
profile file edited after the saved receipt. Windows preserves raw User PATH
variables and its registry value kind, and removes only its recorded entry.
There is no Machine PATH change and no permanent ExecutionPolicy change.
Occupied Windows files produce `pending-cleanup`, a nonzero exit status, and
retained ownership receipts. Run the external script after closing the relevant
processes to finish cleanup; the installer never kills user build processes.

Linux currently requires the GNU base utilities listed in `install.sh`, procfs
and an executable filesystem. SDK namespace availability is tested by the SDK;
`CX_LINUX_MODE=host-glibc` is an explicit alternative with a different boundary.
It is never selected automatically. Archive installation additionally requires
GNU tar and gzip; HTTPS installation requires curl. Windows uses PowerShell 5.1 and system .NET
for filesystem operations and SHA-256, and a precompiled native selector.
`--no-modify-path` / `-NoModifyPath` keeps the installation portable.
For a normal interactive Bash terminal the marker belongs in `.bashrc`; Zsh
uses `.zshrc` under `ZDOTDIR` or HOME, and POSIX sh/dash use `.profile`. The Bash
fixture launches the real shell with a fresh HOME, so merely sourcing an
otherwise unread login file cannot pass the startup check.

With `--json` / `-Json`, progress goes to stderr and stdout contains one result.
The first Linux SDK probe forwards its launcher's diagnostics on stderr. On failure stdout still contains one JSON error with code `probe`, and no version is activated.
Current success/lifecycle results use `cx-install/2`, always including
`cpp2SmokeTested`; complete installs require it and `smokeTested` to be true.
`result.schema.json` retains historical `/1` reports and specifies success,
pending cleanup and the existing
`cx-error/1` error envelope. Archive and SDK manifest digests are distinct.
Archive installs report the release record digest, archive digest and archive
byte count, and save the release record with the SDK receipt.

`tests/install_windows.ps1` is an opt-in real two-SDK lifecycle test. Supply an
existing prefix with an older SDK installed, a second complete asset and an
ordinary `first-windows` project. It records every child exit/output and tests
System32-only PATH, idempotence, negative selection, locking, native selectors,
rollback, a real user program, purge, preserved project hashes and exact User
PATH restoration. It writes only its named installation and result paths.

`tests/install_archives.py` tests offline release and extraction failures for
each platform: invalid index/archive digests, declared sizes and expansion
budgets, wrong version/channel/platform, duplicate/unknown fields, plaintext
URLs, traversal, spaces, links, directories and duplicate members. It checks
both the expected preflight diagnostic and unchanged activation/user data.
`tests/install_windows_cleanup.ps1` covers occupied payloads, rejected modified
or unknown remaining files, safe retry and repeated cleanup.
`tests/install_windows_selector.ps1` covers two real SDK generations with
different native selector bytes, occupied/modified rejection, an external
upgrade, execution, rollback and final purge.
`tests/install_builtin.py --expect-missing` proves legacy SDK rejection and
unchanged selected/user data. Without that flag it requires a current complete
asset, validates both pre-activation smokes, then creates and runs another real
Cpp2 C++29 user project with no external frontend installation.
