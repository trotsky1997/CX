# Native runtime assembly

`tools/assemble_runtime.py` installs explicitly reported runtime archives and CX headers into a caller-selected SDK tree. It does not build the compiler, discover artifacts, create a package manifest, or certify a complete SDK.

```sh
python tools/assemble_runtime.py \
  --build-report build/native-artifacts.json \
  --sdk /path/to/sdk \
  --runtime-source sdk/runtime \
  --triple x86_64-pc-linux-gnu
```

The report is a JSON object with an `artifacts` array. Each entry has exactly a `component` and a `path`, for example:

```json
{
  "artifacts": [
    {"component": "cxlibc", "path": "out/libcxlibc.a"},
    {"component": "cxlibcpp", "path": "out/libcxlibcpp.a"}
  ]
}
```

Allowed component names are `cxlibc`, `cxlibcpp`, `cxcabi`, `cxcrt`, and `cxcunwind`; each may appear at most once. Relative artifact paths are resolved from the report's directory. The reported file's basename is retained under `lib/gcc/<triple>/17.0.0/`. Distinct components must not map to the same destination basename. Windows-target basenames are conservatively compared case-insensitively, even when planning on Linux. Destination collisions are rejected before any artifact or header is copied. Headers and module interface files (`.hpp` and `.cppm`) under `sdk/runtime/include/cx` are recursively copied with their relative layout to `include/c++/17.0.0/cx`.

Each file is copied through a temporary file in its destination directory and atomically replaced. Symlinks and reparse points in inspected source and destination paths are rejected. The command overwrites matching destination files, creates needed directories, and does not delete unrelated files. It performs no hash or checksum work and makes no claim that the resulting tree is a complete or sealed SDK.

See the scoped local acceptance draft [04B](drafts/04B.md) for the tested destination-planning boundary.