# 路径目标的同步写入

本批源码的 `<cx/fs/write.hpp>` 和 `cx.fs` 模块提供直接写入入口。它们在
调用中拥有打开的文件，完成短写循环、刷新并显式关闭后返回。基础 Core
的流 helper 继续只借用端点，不承担文件生命周期。

```cpp
auto path = cx::Path::from_utf8("status.txt");
if (!path) return 1;
auto saved = cx::fs::write_text(*path, "ready\n");
if (!saved) return 2;
```

| 调用 | 结果 |
| --- | --- |
| `write_bytes(const Path&, Bytes, WriteMode = truncate)` | `Result<FileWriteReport, FileWriteError>` |
| `write_bytes(const Path&, const Buffer&, WriteMode = truncate)` | 同上 |
| `write_text(const Path&, TextView, WriteMode = truncate)` | 同上 |
| `write_text(const Path&, const Text&, WriteMode = truncate)` | 同上 |
| `write_text(const Path&, std::string_view, WriteMode = truncate)` | 先检查 UTF-8，再打开目标 |
| `write_text(const Path&, const char (&)[N], WriteMode = truncate)` | 按数组界限保留内部 NUL，先检查 UTF-8 |

显式写入模式是 `truncate / append / create_new`。文本入口不会追加换行或
终止符，也不进行 locale 转换；裸字符指针需要先给出长度构造
`string_view`。二进制入口保留任意字节。空输入仍按所选模式打开文件，
所以空的 truncate 操作也会清空已有内容。

成功返回的 `accepted` 表示 stdio 接受了这些字节，而且刷新和关闭均已
成功；它不表示 OS 或设备持久化。直接写入不会创建替换事务，失败不回滚
已经创建、截断或写入的文件。需要提交可见性的调用使用
[`write_atomic`](atomic-write-implementation.md)。

`FileWriteError` 区分 UTF-8、打开、写入、刷新和关闭失败。`accepted`
保留已确认前缀，`progressKnown` 反映底层流计数是否可靠；
`targetMayHaveChanged` 在成功打开后保守地为 true。`writeCause` 保留
流错误，`fileCause` 保留文件阶段错误，`textCause` 保留 UTF-8 偏移。
主失败后的显式关闭错误存入独立 `closeCause`，不会覆盖主因。所有错误
都不保存路径、文本或文件内容。这些计数不构成自动重试或续写的授权。

本轮只实现源码与调用入口，按用户要求未编译、运行或校验。
