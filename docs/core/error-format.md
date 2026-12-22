# Error 的固定缓冲区格式化

Canonical `support/cx/core/result.hpp` 提供：

```cpp
[[nodiscard]] constexpr Error::FormatResult
Error::format_into(std::span<char> buffer) const noexcept;
```

`FormatResult` 是按值返回的 `{std::size_t written, required}`。输出为稳定 ASCII `code()`；`operation()` 非空时追加 ` [operation]`，例如 `cx.core.overflow [try_mul]`。未知编号使用已有 `cx.core.unknown`，未知 operation 沿用空字符串规则。

`required` 是完整输出的字节数，`written` 是实际写入的前缀字节数。两者都不含 NUL；函数不隐式添加 NUL，不清空剩余空间。`written < required` 表示截断。零容量缓冲区只查询所需容量。调用者提供有效可写 span；函数仅访问其中可容纳的前缀，不分配、不抛出，也不保存或回显输入。

```cpp
std::array<char, 32> buffer{};
auto result = cx::Error::overflow(cx::CoreOperation::try_mul).format_into(buffer);
std::string_view formatted(buffer.data(), result.written);
```

此增量保持 Error 的2-byte字段、既有枚举ID、code/domain/operation协议及Result别名。此功能已同步到准备发布的 cxcore@0.2.0（八文件摘要 `9a5e1f68ff98a10afcef8a2b8697e06e0073a267d7f2d045957096338cccf4f7`）；0.1 的材料与 index 记录保持不变。0.2 的精确材料已封存，后续修改须升级版本，见 [包版本生命周期](package-lifecycle.md)。

单一测试 `tests/core_error_format.cpp` 覆盖constexpr/noexcept、零容量、精确容量、截断、边界sentinel、代码和operation，以及未知枚举fallback。验收仅做C++23 ordinary与Strict各一次编译运行；不涉及全项目或大矩阵重建。
