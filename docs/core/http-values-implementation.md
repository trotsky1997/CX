# HTTP value types

This optional source layer defines owned URL and HTTP header values in `cx::http`. It performs no network I/O.

`Url::parse(TextView)` accepts absolute `http` and `https` URLs. Scheme and host are normalized to ASCII lowercase. The parser rejects control bytes, NUL, backslashes, user information, malformed authorities, invalid ports, and unbracketed IPv6 literals. It preserves percent-encoded path, query, and fragment text without decoding it. An absent path becomes `/`; `request_target()` contains the path and query only, so fragments are not sent as request targets. The effective port is 80 for HTTP and 443 for HTTPS unless an explicit valid port is provided. Host normalization is ASCII-only; this API does not perform IDNA conversion or make locale-dependent normalization claims.

`Headers` stores field names and values as owned strings and preserves insertion order and repeated fields, including `Set-Cookie`. Name comparisons are ASCII case-insensitive. `append` adds a field, `set` replaces matching fields with one field at the first prior position, and `erase` removes all matching fields. `first` returns the first value and `all` returns values in wire order. Default limits are 128 fields and 65536 combined name/value bytes. Invalid field names, forbidden wire controls, and limit violations are reported with `HeaderError`.

The public headers omit ordinary dependency includes when built as part of the HTTP module; the module build must provide the Core result and text types. URL and header parsing are source-level APIs and remain untested in this implementation delivery.
