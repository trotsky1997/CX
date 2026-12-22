# Owning byte buffers

`#include <cx/core/buffer.hpp>` provides the next source increment of roadmap
18.3/18.5. `Buffer` owns arbitrary bytes, including zeros; copies are explicit
through `copy` and `clone`. This header is not yet registered in a published
cxcore package or re-exported by `cx.core`.

```cpp
#include <cx/core/buffer.hpp>
#include <array>

int main() {
    const std::array bytes{std::byte{0x41}, std::byte{0}, std::byte{0xff}};
    auto payload = cx::Buffer::copy(bytes);
    auto backup = payload.clone();
    payload.bytes()[0] = std::byte{0x42};
    return backup.bytes()[0] == std::byte{0x41} ? 0 : 1;
}
```

`bytes()` borrows mutable or const elements from an lvalue owner. Rvalue owners
have no borrowing overload. Destruction, moves, reallocation, shrinking and
clearing can invalidate existing views; callers must finish using them first.
`reserve` preserves size, `resize` zero-initializes new bytes, and moved-from
buffers are explicitly empty. These operations are not synchronization.

Ordinary C++ can inspect that moved-from empty state. Strict treats the source
owner as consumed at the call site; assign a new `Buffer{}` before using it again.
The implementation itself explicitly reinitializes the moved storage.

This increment uses the standard allocator. Allocation and length failures
propagate standard exceptions. PMR/resource-specific overloads remain a later
increment: the first conforming PMR constructor was accepted in ordinary mode
but the current CXC Strict checker rejected its temporary allocator wrapper with
CX2004. The default owning buffer needs no unsafe grant or checker exemption.

已接入 `cxcore@0.3.0` 和 `cx.core` 模块导出；Linux 与 Windows 的 Strict C++29 离线用户工程已实际 add、lock、build 和 run。
