# 有界文件复制入口

`<cx/fs/copy.hpp>` 与 `cx.fs` 模块提供：

```cpp
Result<FileCopyReport, FileCopyError>
copy_file(const Path& source, const Path& destination, io::ReadOptions = {});

Result<FileCopyReport, FileCopyError>
copy_file(const FileRef& source, const Path& destination, io::ReadOptions = {});
```

这是适合有明确大小上限的文件复制入口，默认上限沿用 16 MiB。它通过一个
拥有的源句柄取得身份并捕获字节，显式关闭后调用同目录原子替换。目标不会
在捕获期间被截断；源过大或读取、关闭失败时不进入替换阶段。

已有目标通过独立读句柄取得身份，与源比较后再关闭。同一文件及硬链接别名
在目标修改前拒绝。不支持身份查询、已有目标不能打开读取或路径查询失败时
返回对应错误，不用路径拼写猜测身份。这要求目标路径位于可信、受调用方
协调的目录；身份观察与提交之间的外部路径修改仍可能发生。

`FileCopyReport::captured` 是捕获字节数，`replacement` 保留原子替换报告。
`FileCopyError` 区分打开、身份、路径查询、同文件、读取、关闭、提交阶段，
并保留各阶段的原始 typed cause 和源／目标次级关闭错误。替换错误中的
accepted 与 commit 状态以 `replacementCause` 为准，不将 consumed 当作
已经提交的目标字节数。

本入口复制字节，不复制权限、时间或其他文件元数据。捕获期间源仍可被其他
写入者改变，它不提供源的时间点一致性或崩溃持久化。大流的分块传输和显式
失败恢复使用 `io::TransferSession`；这个入口保留完整的有界捕获内存。

本轮只实现源码和接入，未编译、运行、测试或校验。
