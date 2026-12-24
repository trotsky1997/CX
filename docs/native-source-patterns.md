# Native Source Patterns

> Note: This document describes the source-only implementation in `src/native_patterns.cpp`; the code has not been compiled or tested yet.

## Overview

`cx::expand_native_patterns(Json& native, const Path& project_root)` expands explicit regex source entries and applies `native.exclude` filters after configuration overlays and before native per-file source membership checks.

## Configuration Model

- `native.sources`: ordered array of literal path strings or explicit regex pattern tables parsed by `parse_config_pattern`.
- `native.sourcesRelease`: optional ordered array using the same item model, expanded independently to preserve release whole-set semantics.
- `native.exclude`: optional array of literal strings or explicit regex pattern tables subtracted from both `native.sources` and `native.sourcesRelease`. The `native.exclude` field is preserved in `native`.
- Literal strings retain their exact spelling (no glob expansion).

## Expansion & Traversal Behavior

- **Fast path (no traversal)**: if all entries in `native.sources` and `native.sourcesRelease` are strings and `native.exclude` is absent or empty, arrays are left untouched without filesystem traversal.
- **Bounded traversal**: otherwise, regular files under `project_root` are enumerated using `std::filesystem` with `std::error_code`, never following symlinks or reparse-like aliases exposed by `symlink_status` / `directory_options::none`, skipping `.git` and `.cx` directories, enforcing `depth <= 64` and `<= 100000` candidate files, and sorting project-relative generic `/` paths. File contents are never read or hashed.
- **Selection & errors**: literal entries preserve spelling and order, regex entries expand in sorted candidate order, first occurrence wins across duplicates, and `native.exclude` subtracts using `config_pattern_matches`. Filesystem errors, limit errors, unmatched individual regex patterns (`native.sources[i]` / `native.sourcesRelease[i]`), and empty resulting source sets fail via `cx::fail`.
