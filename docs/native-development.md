# Native workspace development

`tools/develop.py` is the daily entry point for working on the CX workspace with the native CX CLI. It invokes the CLI directly from the workspace root; it does not configure or build through CMake and does not import `self_host.py`.

## Requirements

Provide paths to both a native CX executable and a CX SDK directory. The script requires both explicitly, checks that they exist, and passes the SDK path to every CX command. It does not download or select an SDK version. This keeps local development and CI tied to the same intentionally provisioned inputs.

From the repository root, for example:

```powershell
python tools/develop.py --action build --cx C:\tools\cx.exe --sdk C:\tools\cx-sdk
```

The available actions are:

| Action | Native CLI commands |
| --- | --- |
| `build` | `build` |
| `run` | `run` |
| `test` | `check`, then `test` |
| `docs` | `doc` |
| `fmt` | `fmt` |

Each command receives `--sdk <path> --cpp 29 --strict`. The subprocess is launched with an argument array and runs with the selected workspace as its current directory. `--workspace` can select another workspace root, which must contain `cx.toml`.

## Workspace policy and scope

The root `cx.toml` is the source of the workspace project set and policy. It names `cx`, `cxrt`, `cxabi`, `worker`, and `launcher` as members and sets C++29 as the default and only allowed language level. The native entry point applies the corresponding `--cpp 29 --strict` options to each command. The manifest excludes `examples`, `cx-index`, `tests`, and `build` from workspace membership; this entry point does not add extra project discovery or broaden that scope.

The script is for ordinary native development actions. It does not run baseline, hash, deep-inventory, cross-review, or performance workflows.

## Manual CI dispatch

`.github/workflows/native-workspace.yml` provides a manual `workflow_dispatch` entry with the same five actions. Dispatch inputs must provide the native CX executable path and SDK directory path available on the Windows runner. The workflow checks out the source and passes those paths to `tools/develop.py`; it does not install an assumed SDK or reference a speculative latest-download URL. The workflow is source only and has not been dispatched or run.

## Bootstrap exceptions

The native daily path requires a pre-provisioned executable and SDK. Any external bootstrap or provisioning needed to obtain them remains an explicit environment responsibility; this workflow does not silently invoke CMake or another hidden tool to manufacture them. No successful build, check, test, formatting, or documentation run is claimed here.
