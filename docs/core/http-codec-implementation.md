# HTTP/1.1 codec implementation scope

The HTTP codec API is split between `cx/http/codec.hpp` and `cx/http/body.hpp`. The head parser is incremental by returning an empty optional when the supplied prefix ends before the header terminator. It applies explicit caps to head, line, field count, and field storage. Parsed headers preserve order and repeats through the shared `Headers` API.

Framing is intentionally conservative. A message carrying both `Transfer-Encoding` and `Content-Length` is rejected. Conflicting lengths and transfer codings other than the supported chunked form are rejected. The parser does not reinterpret malformed framing as a different body mode. HTTP semantics that depend on method/status (for example, responses to HEAD) are not inferred by the framing parser; callers may handle those at a higher layer.

`BodyDecoder` provides incremental decoding for no body, fixed-length, chunked, and close-delimited bodies. It bounds decoded bytes and chunk/trailer parsing. `feed` reports exactly how much of the supplied prefix belongs to the current message so callers can retain any following protocol bytes. A completed decoder is terminal. Decoded bytes can be taken once, either as bytes or, after UTF-8 validation, as text.

This source authoring unit does not provide sockets, connection management, content decompression, URL resolution, or general HTTP semantics. It preserves package/source metadata concerns outside the HTTP layer. Serialization helpers cover request and response heads only; body framing and payload serialization remain the caller's responsibility.

The public declarations are intended for ordinary inclusion and for the parent HTTP module's `CX_HTTP_BUILDING_MODULE` arrangement. Implementations belong in the module's private implementation source and should keep OS-specific details out of public headers. All source in this document's associated authoring unit is untested.
