# Synchronous UTF-8 text writing

`<cx/core/write.hpp>` provides `cx::io::write_text(writer&, TextView)` and an
owning-text-friendly `write_text(writer&, const Text&)` overload. This header is
available through `cxcore@0.8.0`'s umbrella and `cx.core` module. Earlier Core
packages remain unchanged. The combination `cxcore-fs@0.3.0` and
`cxcore-model@0.4.0` shares this Core version without adding Model/JSON or FS
dependencies to base Core. This does not imply that existing SDK downloads
have been upgraded.

The helper borrows the UTF-8 storage as standard byte spans and delegates to
`write_all`. It preserves the exact bytes, including embedded NUL, and adds no
allocation, transcoding, newline, flush, or close. The endpoint implements
`write_some(Bytes) -> Result<size_t, E>` and must not retain its argument.
Standard endpoint exceptions remain endpoint exceptions.

The result is the existing `Result<size_t, TransferError<E>>`: success reports
the complete byte count; failure preserves the previously confirmed prefix,
optional typed endpoint cause, and `progressKnown`. Short writes continue;
would-block and other endpoint errors return immediately without busy retry.
An impossible count is rejected without counting unknown effects as progress.
Empty text does not call the endpoint.

Both lvalue and temporary `Text` owners are accepted because this synchronous
call completes before the temporary owner is destroyed. A borrowed `TextView`
still requires backing storage that stays alive and unmodified until return.
The helper returns no borrowed span and cannot make an endpoint that stores
spans safe. Partial progress is not an automatic resume or transaction token.

`tests/core_write.cpp` covers exact Unicode/NUL bytes, a temporary owner, empty
text, short writes, would-block, zero progress, invalid counts, and absence of
implicit flush/close with an ordinary bounded fake endpoint.
The [core-write example](../../examples/core-write) exercises the module API
with model-produced owning Text, real native file endpoints, and readback.
