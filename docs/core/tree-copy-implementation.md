# Bounded tree copy

`cx::fs::copy_tree(source, destination, limits)` copies a directory tree containing ordinary directories and regular files. Its default limits are depth 64, 100,000 entries, 1 GiB per file, and 4 GiB aggregate file bytes. Depth zero denotes the source root. Entries are visited in native filename order. The destination root must not exist, and lexical ancestor/descendant overlap is rejected.

Symbolic links and unsupported filesystem entry types fail with `cx.fs.tree.unsupported_entry`; Windows reparse points are rejected using `GetFileAttributesW` before traversal. File payload copying delegates to `cx::fs::copy_file`, which captures each whole file before atomic replacement. The tree operation creates destination directories and does not overwrite existing files.

`TreeCopyError::progress` counts completed files and directories before the failure. A failure can leave a partial destination tree. Limits constrain observed file sizes and aggregate planned bytes; concurrent source mutation can change file contents or sizes during copying. The API does not provide rollback, deletion, metadata preservation, durability, identity-based race elimination, or a snapshot guarantee. This implementation has not been compiled or tested here.
