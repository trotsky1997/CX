# CX user installer implementation

The current implementation installs a **pinned local asset directory**. It has
no default online resolver yet; do not publish these scripts as functioning
one-command online installers until the release resolver and real assets exist.

The Linux and Windows lifecycle evidence initially uses explicitly identified
historical complete SDKs. It does not certify the newest CX commands or the
final required CXC distribution. The final basic host SDK must contain the CX
fork of cppfront **inside CXC**, with ordinary C++ and `cx new --cpp2` / offline
run tested without external frontend overrides. It is not an optional component
or a separate installation.

Create an asset on the maintainer machine:

```text
python tools/install_asset.py --sdk FULL_CORE_SDK --sdk-sha256 TOOLCHAIN_JSON_SHA \
  --version EXACT_RELEASE --channel preview --out NEW_ASSET_DIRECTORY
```

Windows publication additionally supplies `--selector cx-select.exe`, compiled
from `tools/install_selector.cpp` as a static Unicode executable. Compilation is
a publisher operation; users do not need a compiler. The publisher adds this
selector to a copy of the SDK and regenerates its file manifest and identity.
The original SDK remains unchanged. The emitted record digest identifies the
exact asset metadata, including the platform installer payload.

Install a prepared asset:

```sh
sh install/install.sh --offline --from /absolute/asset --record-sha256 RECORD_SHA \
  --channel preview --prefix "$HOME/.local/share/cx" --json
```

```powershell
& .\install\install.ps1 -Offline -From C:\absolute\asset -RecordSha256 RECORD_SHA `
  -Channel preview -Prefix "$env:LOCALAPPDATA\CX" -Json
```

The scripts verify the strict record, every inventory digest, the SDK manifest,
all file contents and types, and the complete member namespace before executing
the SDK. Linux also verifies executable bits and internal symbolic links;
Windows rejects reparse points and case collisions. The SDK's existing
`toolchain verify` and `toolchain install` perform the core installation. A real
ordinary project is created and run offline before the active record changes.
Neither script installs system packages or needs administrator access.

`bin/cx` and `bin/cxc` select the immutable directory named by `state/active`.
`cx upgrade --offline --from ASSET --record-sha256 SHA --json` runs the installed
controller. `cx upgrade --rollback --json` verifies and reactivates the previous
SDK. Explicit project `+SDK_SHA` selection remains the responsibility of CX.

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
It is never selected automatically. Windows uses PowerShell 5.1 and system .NET
for filesystem operations and SHA-256, and a precompiled native selector.
`--no-modify-path` / `-NoModifyPath` keeps the installation portable.

With `--json` / `-Json`, progress goes to stderr and stdout contains one result.
`result.schema.json` specifies success, pending cleanup and the existing
`cx-error/1` error envelope. Archive and SDK manifest digests are distinct;
the local protocol currently carries the SDK and metadata identities.

`tests/install_windows.ps1` is an opt-in real two-SDK lifecycle test. Supply an
existing prefix with an older SDK installed, a second complete asset and an
ordinary `first-windows` project. It records every child exit/output and tests
System32-only PATH, idempotence, negative selection, locking, native selectors,
rollback, a real user program, purge, preserved project hashes and exact User
PATH restoration. It writes only its named installation and result paths.
