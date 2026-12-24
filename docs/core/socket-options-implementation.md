# Socket Options Implementation Notes

## Overview

Out-of-line socket option member definitions for `cx::net` are provided in:

- `support/cx/net/tcp_options.ipp`
  - `TcpStream::set_read_timeout(std::chrono::milliseconds)`
  - `TcpStream::set_write_timeout(std::chrono::milliseconds)`
  - `TcpStream::set_nodelay(bool)`
- `support/cx/net/udp_options.ipp`
  - `DatagramSocket::set_read_timeout(std::chrono::milliseconds)`
  - `DatagramSocket::set_write_timeout(std::chrono::milliseconds)`

Each `.ipp` is intended to be `#include`d in its native `.cpp` immediately after `tcp_native.ipp` or `udp_native.ipp` so `Impl` definitions and `cx::net::detail` helpers (`NativeSocket`, `invalid_socket`, `error`, `last_error`) are visible.

## Platform Mapping

- **Windows (`_WIN32`)**:
  - `SO_RCVTIMEO` / `SO_SNDTIMEO` take a `DWORD` millisecond count (`0` disables the timeout / infinite).
  - `TCP_NODELAY` uses `IPPROTO_TCP` with an `int` (`1` or `0`).
- **POSIX**:
  - `SO_RCVTIMEO` / `SO_SNDTIMEO` take `struct timeval` (`{0, 0}` disables the timeout / infinite).
  - Milliseconds are split via `ms / 1000` and `(ms % 1000) * 1000` without multiplying the full duration into microseconds, avoiding signed integer overflow before `std::cmp_greater` bounds checks against `tv_sec` and `tv_usec`.
  - `TCP_NODELAY` uses `IPPROTO_TCP` (with `<netinet/tcp.h>`) and an `int` (`1` or `0`).

## Error Semantics

All methods return `Result<void, NetError>`:

- Closed or moved-from handle (`!impl_ || impl_->socket == detail::invalid_socket`): `NetError{"closed", <operation>, 0}`.
- Negative timeout or timeout exceeding the platform field range (`DWORD` on Windows, `timeval` fields on POSIX): `NetError{"invalid_timeout", <operation>, 0}`.
- Failed `::setsockopt`: `NetError{"socket_option_failed", <operation>, detail::last_error()}`.

## Scope & Limitations

- Configures kernel blocking socket timeouts (`SO_RCVTIMEO` / `SO_SNDTIMEO`); this does not provide an exact asynchronous `Deadline` guarantee.
- `TCP_NODELAY` is exposed only on `TcpStream`, not `DatagramSocket`.
- Existing read/write implementations and global signal state are unchanged.
- Source is uncompiled and untested in this authoring pass.
