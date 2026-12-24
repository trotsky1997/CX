# Native numeric endpoints and synchronous resolution

The optional `cx::net` endpoint API represents IPv4 and IPv6 addresses with a port and, for IPv6, an optional numeric scope ID. `Endpoint::parse` accepts `IPv4:port` and `[IPv6%numericScope]:port`. It parses numeric addresses only and does not perform host lookup. `format_into` reports both the number of characters written and the full required length; if the output span is short, it writes only the prefix that fits and reports the larger required length.

IPv6 formatting uses lowercase hexadecimal and compresses the longest zero run of at least two words. Parsing supports a dotted IPv4 tail. Scope IDs are decimal `uint32_t` values. Errors carry a stable error category and byte offset, without copying the input text into the error.

`resolve` calls the platform's synchronous system resolver (`getaddrinfo` or `GetAddrInfoW`), preserves the order returned by the operating system, and limits the returned endpoint vector to `ResolveOptions::max_results`. `truncated` indicates that at least one additional supported address was available. A family filter can be set with `ResolveOptions::family`.

The resolver has no asynchronous behavior, timeout guarantee, cancellation, or fixed output ordering across operating systems. It uses only the hostname supplied by its caller; it does not discover names from the environment or contact any service during development. Platform resolver headers and calls are confined to `resolve_native.ipp`, included by the ordinary two-translation-unit wrapper `resolve_native.cpp`.

This implementation covers numeric endpoint parsing/formatting and the synchronous system resolver. It does not provide socket operations, DNS policy controls, resolver caching, or asynchronous lookup.
