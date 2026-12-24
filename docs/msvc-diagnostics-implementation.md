# MSVC diagnostics parser

`cx::msvc::diagnostics(text, directory)` parses human-readable compiler and linker output into `cx-msvc-diagnostics/1` JSON. Each recognized record includes a stable zero-based `index`, `severity`, `message`, original `raw` line, and `source: "compatibility-text"`. Recognized MSVC codes are retained in `code`; located records include `path` and `line`, plus `column` when present. Relative paths are resolved against the supplied directory and normalized lexically. No files are read or modified.

The parser accepts `file(line[,column]) : severity [CODE] : message` lines and unlocated forms such as `LINK : fatal error LNK...: message`. A note is associated with the most recent preceding non-note diagnostic using `relatedTo` when one exists. Unrecognized nonempty lines are preserved in `unparsed`. Empty lines are skipped.

Input is limited to 16 MiB and 100,000 lines; exceeding either bound raises a `cx::fail` error. The output represents only facts visible in the supplied text. In particular, compatibility-text records are not typed compiler semantic diagnostics.