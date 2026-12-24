# Durable sync implementation

The optional filesystem API in `cx/fs/durable.hpp` exposes `sync_file(const Path&)` and `sync_directory(const Path&)`, each returning `Result<void, DurableError>`. `DurableError` carries the operation, an OS-native numeric error code, and an explicit unsupported flag.

`sync_file` opens the current path target with native APIs and requests an OS flush (`FlushFileBuffers` on Windows, `fsync` on POSIX). `sync_directory` requests a POSIX directory `fsync`; Windows reports the operation as unsupported. Native handles/descriptors are held by local RAII owners and closed on every return path. Empty paths are rejected with a typed error before native open.

These calls do not read or hash file contents, do not sync a previously pinned snapshot, and do not establish atomic commit, rename, or directory-entry durability on platforms where directory flushing is unsupported. A successful file call reports success from the native flush API on the handle opened during that call.

Integrate `support/cx/fs/durable_native.cpp` into the optional filesystem target and expose `support/cx/fs/durable.hpp` through the normal public include/module surface. Source is uncompiled and untested.