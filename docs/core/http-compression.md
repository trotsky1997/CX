# HTTP Body Compression (`cx::http`)

Optional bounded `gzip`/`deflate` inflation and `gzip` encoding for `cx::http`, implemented via `zlib` without exposing `<zlib.h>` in public headers or adding a mandatory dependency to the base HTTP target.

## Files & Build Integration

- Public header: `support/cx/http/compression.hpp`
- Optional zlib backend: `support/cx/http/compression_zlib.cpp`

`compression.hpp` includes no `<zlib.h>` header. The parent build system links `ZLIB::ZLIB` and compiles `compression_zlib.cpp` only when the optional HTTP compression target/feature is enabled.

## Public API (`namespace cx::http`)

- `ContentCoding`: `identity`, `gzip`, `deflate`
- `CompressionOptions`:
  - `max_input` (default `16 MiB`): maximum accepted input byte length.
  - `max_output` (default `16 MiB`): maximum allowed output byte length.
  - `chunk_bytes` (default `16 KiB`): scratch buffer chunk size (0 falls back to `16 KiB`, capped at `1 MiB` and `max_output`).
  - `level` (default `-1`): zlib compression level for `gzip_encode` (`-1` for default compression, or `0..9`).
  - `allow_multi_member` (default `false`): enables sequential concatenated gzip member decoding.
- `CompressionErrorCode` and `CompressionError { code, operation, native_error }`:
  - `unsupported_coding`: invalid `ContentCoding` enumerator.
  - `input_limit`: `input.size() > options.max_input`.
  - `output_limit`: output would exceed `options.max_output`.
  - `invalid_data`: malformed header/stream, `Z_NEED_DICT`, or format trailer mismatch reported by `zlib`.
  - `trailing_data`: unconsumed bytes remain after `Z_STREAM_END` under strict end policy.
  - `truncated`: input ended before reaching `Z_STREAM_END`.
  - `allocation`: `zlib` returned `Z_MEM_ERROR`.
  - `stream_error`: invalid options/level or unexpected `zlib` stream state.
- Functions:
  - `Result<std::vector<std::byte>, CompressionError> inflate(Bytes input, ContentCoding coding, CompressionOptions options = {})`
  - `Result<std::vector<std::byte>, CompressionError> gzip_encode(Bytes input, CompressionOptions options = {})`

## Strict End, Trailing, and Multi-Member Policy

- `ContentCoding::identity`: verifies `input.size() <= max_input` and `input.size() <= max_output`, then returns an owned copy of `input`.
- `ContentCoding::deflate`: strictly decodes RFC 1950 zlib-wrapped deflate (`windowBits = 15`), matching RFC 9110 Section 8.4.2. Raw unframed RFC 1951 streams and preset-dictionary streams (`Z_NEED_DICT`) are rejected as `invalid_data`. The stream must reach `Z_STREAM_END` with zero remaining input bytes; premature EOF returns `truncated` and trailing bytes after `Z_STREAM_END` return `trailing_data`. `allow_multi_member` does not apply to `deflate`.
- `ContentCoding::gzip`: strictly decodes RFC 1952 gzip (`windowBits = 15 + 16`). Auto-detection (`15 + 32`) is intentionally not used so gzip and zlib-deflate codings stay distinct.
  - When `allow_multi_member == false` (the default), a single gzip member must reach `Z_STREAM_END` at exact EOF; any trailing bytes return `trailing_data`.
  - When `allow_multi_member == true`, `inflateReset` is invoked after `Z_STREAM_END` to decode subsequent concatenated gzip members into the same bounded output vector; every member must complete with `Z_STREAM_END` and no trailing garbage may remain at EOF.
- `gzip_encode`: encodes a single RFC 1952 gzip member (`windowBits = 15 + 16`) with `Z_FINISH` until `Z_STREAM_END`.

## Bounds, Overflow Safety, and Resource Management

- **Expansion cap checked before append**: Every chunk read from `zlib` is checked via `produced > options.max_output - output.size()` before inserting into the output `std::vector<std::byte>`. When `output.size() == options.max_output` before `Z_STREAM_END`, a 1-byte probe lets `zlib` finish trailer parsing if 0 more output bytes exist, or triggers `output_limit` before appending if even 1 more byte is emitted.
- **Overflow-safe lengths**: Input and output chunk counts are clamped to `std::numeric_limits<uInt>::max()` so `Bytes` inputs or caps larger than 4 GiB never truncate `zlib`'s `uInt` `avail_in`/`avail_out` fields.
- **RAII stream cleanup**: `InflateStream` and `DeflateStream` wrap `z_stream` and guarantee `inflateEnd`/`deflateEnd` on every return or exception path.
- **Runtime framing only**: `zlib` performs standard gzip/zlib runtime framing and trailer checks internally; no custom compression, cryptographic, or hash verification utilities are implemented or invoked.
