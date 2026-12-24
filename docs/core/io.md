# 文件、流与传输

[CX Core 提案](../core.md) · [值与内存](values.md) · [异步与网络](async.md) · [HTTP](apps.md) · [验收](evidence.md)

对应 18.5 和 18.6。自 `cxcore@0.4.0` 起的源码包已接入 `Read`、`read_exact/write_all`、`SpanReader/SpanWriter`、有界同步 `transfer`，并通过 umbrella 与 `cx.core` 导出 `cx::io`；`0.7.0` 另增加有大小上限的 [`read_bytes/read_text`](read-buffer-implementation.md)。同一 [core-copy 工程](../../examples/core-copy/README.md) 已在 Linux、Windows 固定 CX/CXC 上通过离线 add/lock/build/run，以小 scratch 完成 Buffer 字节复制；[整流读取工程](../../examples/core-read)也在两平台通过两单元 Strict C++29 冷构建运行。这不表示现有公开 SDK 已升级。

官方 `cxcore-fs@0.1.0` / `cx.fs` 另提供拥有型 `File`、`open_read/open_write`、显式 truncate/append/create_new、短读写、flush 和 close。它复用现有流协议，通过真正私有的局部 FFI 调用 C 运行时，不把平台头文件和文件端点放进基础 Core umbrella。Linux/Windows 的[文件与模型组合工程](../../examples/core-files)以同一 Core 0.7 完成六单元 Strict C++29 冷构建运行；Linux 目录读错、`/dev/full` 刷新/关闭失败也已实测，见[文件端点契约](file-stream-implementation.md)。

`cxcore-fs@0.2.0` 还提供 [`File::identity()`](file-identity-implementation.md)，比较已打开资源的完整文件身份：POSIX 保留 device/inode，Windows 保留 volume 和完整 128 位 file ID。相同内容的两个文件不因此相等，硬链接可以相等；查询不会推进读游标。头文件、独立平台后端及[七单元官方模块工程](../../examples/core-file-identity)已在两平台验证，旧 0.1 材料保持原字节。

下一批源码通过 `<cx/fs.hpp>` 和 `cx.fs` 模块增加以下能力，集中放在[本地开发工作区](../../examples/core-files-next/README.md)。本轮未执行编译、运行、测试或校验，未更新公开 SDK 或注册表版本。

| 源码能力 | 实际入口 | 说明 |
| --- | --- | --- |
| 64 位文件定位 | `File::position()`、`File::seek()` | [定位接口](file-position-implementation.md)，保留文件所有权与显式游标 |
| 拥有路径的文件读取 | `FileRef::bytes()`、`FileRef::text()` | [内容接口](file-reference-implementation.md)，每次重新打开，复用有上限的读取内核 |
| 可重复读取的内存快照 | `fs::snapshot()`、`Snapshot::reader()` | 同一捕获字节可供多个独立游标读取；不声明源的时间点一致性 |
| 路径目标直接写入 | `fs::write_bytes()`、`fs::write_text()` | [同步写入](file-write-implementation.md)，负责短写循环、刷新及显式关闭 |
| 原子文件替换 | `fs::write_atomic()` | [替换接口](atomic-write-implementation.md)，同目录独占暂存，写完并关闭后提交 |
| 元数据与目录操作 | `fs::stat/exists/mkdirs/rename/remove_file/remove_empty_dir/walk` | [目录接口](filesystem-operations-implementation.md)，有限枚举，默认不跟随目录链接 |

后续章节保留完整设计。下方短入口示意中的 `cx::file("a").text()` 与通用 `cx::write` 仍是设计用法；本批 UTF-8 路径工厂返回 `Result<FileRef, PathError>`，需要先处理路径错误，再调用内容方法。原始 OS 句柄、异步、磁盘快照和持久化提交继续单独推进。

## 读写的三个层次

```cpp
auto small = cx::file("config.toml").text({.max_bytes = 65536});
auto copy  = cx::write("backup.bin", cx::file("data.bin"));
auto saved = cx::write_atomic("state.json", encoded);

auto src = cx::fs::open_read(path);
if (!src) return std::unexpected(src.error());
auto report = cx::io::transfer(*src, destination, {.buffer_bytes = 65536});
```

| 层次 | 调用 | 契约 |
| --- | --- | --- |
| 描述 | `file(Path 或 UTF-8 字面量) → FileRef` | 拥有路径与选项，构造不做 I/O。字面量在首次使用时转为原生路径。每次打开独立绑定身份 |
| 整体读取 | `ref.bytes(opts) → Result<Buffer>`、`ref.text(opts) → Result<Text>` | 适合小文件。提议默认上限 16 MiB。按实际读取计数，超限失败，不静默截断。文本检查 UTF-8 |
| 直接写入 | `write(path, source, opts) → Result<Transfer>` | 默认创建或覆盖。先验证来源与目标身份，再截断。追加用 `append`，拒绝已存在目标用 `create_new` |
| 替换 | `write_atomic(path, source, opts) → Result<Transfer>` | 同目录独占临时文件，写完再提交。要求原子替换能力，禁止静默退为覆盖 |
| 句柄 | `fs::open_read(path) → Result<File>`、`fs::open_write(path, mode) → Result<File>` | 只移动。写模式须显式选择。`close() → Result<void>` 报告关闭错误，析构仅兜底一次 |
| 数据传输 | `io::transfer(reader&, writer&, opts) → Result<Transfer>` | 借用到返回，不关闭双方。按当前游标传输。可要求恰好 N 字节，提前 EOF 报告部分失败 |

短入口只接受明确的组合。`write("x", "y")` 写入字符内容，复制文件须写 `write("x", file("y"))`。字面量按数组长度去掉末尾终止符，保留内部 NUL。裸指针必须附长度。目标为路径时由入口负责打开、刷新用户态缓冲和关闭，关闭失败也须返回进度。

| 来源 | 路径目标 | 已打开的可写流 | HTTP 响应体 |
| --- | --- | --- | --- |
| `Bytes`、`string_view` | 同步借用 | 同步借用 | 先显式复制或以作用域保障借用 |
| `Buffer`、`Text` | 同步借用或异步移交 | 同左 | 移交拥有者 |
| `FileRef` | 实际传输时打开 | 按需打开 | `Response::file(ref)` 延迟打开 |
| `File&` | 同步从当前游标读取 | `transfer` | 延迟发送须移交句柄和区间 |
| `FileRegion` | 有界范围 | 不改变共享游标 | 移交区间，从指定偏移发送 |
| `Body`、`AsyncReader` | `async::write` 或 `async::write_atomic` | `async::transfer` | 单次移交，遵守背压 |

## 最小流协议

以下为可按能力匹配的成员调用。自定义流只需实现所需能力。受限适配器可包装标准流、Asio 流或原生句柄。默认没有共享基类或全局注册表。

| 能力 | 操作 | 必须满足 |
| --- | --- | --- |
| `Reader` | `read_some(MutableBytes) → Result<Read>` | `Read{count, eof}`，非空请求要么前进、给出 EOF、要么失败。最后一块可携带 EOF |
| `Writer` | `write_some(Bytes) → Result<size_t>` | 可以短写。非空成功须前进。若错误发生在部分写入后，报告进度 |
| `Seekable` | `seek(offset, origin)`、`position()` | 返回 `Result<uint64_t>`，检查偏移可表示性，禁止负位置 |
| `RandomReader` | `read_at(offset, destination) → Result<Read>` | 不改变共享游标。不能满足时返回能力错误 |
| `Flushable` | `flush() → Result<void>` | 冲刷用户态缓存。文件 `sync()` 单独请求系统持久化 |
| `AsyncReader` | `next(max_bytes) → Task<optional<Buffer>>` | 空值代表 EOF。非空块拥有数据，满足上限。一次只允许一个待完成读取 |
| `AsyncWriter` | `send(Buffer) → Task<size_t>`、`finish() → Task<void>` | 成功表示整块已接受。达到容量时挂起。失败报告已接受前缀，`finish` 后拒绝发送 |

`io::read_exact` 和 `io::write_all` 循环处理短操作。零长度请求不访问底层，也不能用来推断 EOF。中断只在确认没有额外副作用时重试。`would_block` 必须等待就绪或向上传播，禁止忙等。`async::read`、`async::write`、`async::write_atomic` 分别返回 `Task<Buffer>`、`Task<Transfer>`、`Task<Transfer>`。`async::transfer(source, sink)` 默认取得两个端点，成功前完成 `finish`，失败时先收尾。自定义借用仅允许在能等待完成的任务作用域内。异步路径入口立即复制路径或接管 `Path`，异步文本与二进制入口要求传入拥有型值。

### 已实现的同步 exact helper

`<cx/core/stream.hpp>` 现已提供 `cx::io::Read{count, eof}`、`io::read_exact(reader&, MutableBytes)` 和 `io::write_all(writer&, Bytes)`。端点分别实现 `read_some(MutableBytes) -> Result<io::Read, E>`、`write_some(Bytes) -> Result<size_t, E>`。helper 返回 `Result<size_t, io::TransferError<E>>`，成功值为请求的完整字节数；不关闭端点、不保存借用，也不分配内部缓冲。

短操作会继续，最后一块同时带 EOF 且刚好满足请求时成功；不足时为 `end_of_stream`。非空请求的零进展且非 EOF 返回 `no_progress`。空请求直接返回 0，不调用端点、不探测 EOF。所有底层错误（包括 `would_block`）直接以 `operation_error` 返回，不自行重试；`cause` 按值保留原始 E。回调可抛异常时按原异常传播，`Result` 不隐含 `noexcept`。

`TransferError<E>` 的字段为 `{reason, transferred, optional<E> cause, progressKnown}`。`transferred` 仅指当前请求中已经确认读入目的 span／被当前写端点接受的前缀，不是持久化、对端确认或可直接恢复的偏移。当前端点协议要求：返回 error 的本次调用为零字节进度；能在失败时产生部分进度的端点须另写明确适配器，不能谎报或据此自动重试。已确认字节以外的端点副作用没有全局保证。

helper 在累加前验证本次 count 不大于剩余 span。伪造/未知计数返回 `invalid_count`、`progressKnown=false`，只保留此前确认的下界，绝不把可疑本次计数累加。这不能撤销底层已经造成的效果，也不能代替端点遵守有效 span 边界的契约。基础 `cx::Error` 两字节 ABI、枚举和现有 Result 别名保持不变。

当前仅为同步泛型 helper；文件/OS 句柄、异步、原子文件替换和下面的完整 Transfer/恢复协议仍是独立能力，不因这一增量而宣称完成。

### 已实现的有界同步复制

`<cx/core/transfer.hpp>` 提供 `cx::io::transfer(reader&, writer&, MutableBytes scratch, TransferOptions = {})`。调用者提供暂存空间；正长度或无界请求要求非空 scratch，helper 不隐藏分配、不关闭或 flush 两端，也不做 OS、异步、fast-path 或事务操作。每次先按剩余预算和 scratch 长度截短读请求，再把这次有效读入块完整写完，随后才读下一块。端点只借用当前调用的 span，不得在单次调用返回后保留该借用；scratch 也不得与端点持有的数据重叠。

当前 `TransferOptions` 只有互斥的 `optional<uint64_t> limit / exact`。默认复制到 EOF；limit 最多读取 N 字节，不越读来探测 EOF；exact 必须复制 N 字节，否则提前 EOF 返回错误。达到 limit/exact 的末块即使同时携带 EOF，也优先报告所选边界完成。limit/exact 为 0 时直接成功，不调用端点，允许空 scratch；同时指定二者则在任何调用前拒绝。

成功返回 `TransferReport{uint64_t consumed, accepted; TransferCompletion completion}`，完成原因为 `eof / limit / exact`。失败返回 `CopyError<RE, WE>{reason, consumed, accepted, optional<RE> readerCause, optional<WE> writerCause, progressKnown, size_t pending}`。consumed 是源确认交给本次复制的字节；accepted 是目标确认接受的前缀，不是持久化或对端应用确认。pending 是当前 scratch 中尚未确认被接受的字节数。比如读入4字节、写入1字节后目标 would_block：返回 consumed=4、accepted=1、pending=3，并保留原始 writerCause；不再读源、不重试错误。

helper 返回后不拥有或保留尾部；提供的 scratch 仍归调用者，但这几个计数不构成可自动恢复的令牌。非回放源的游标已经前进 consumed，直接重调可能丢掉 pending；恢复必须由了解端点身份和暂存区状态的调用者另行安排。当前仍遵循端点“错误返回的本次调用为零进度”契约；无法满足者须明确适配。

0且非EOF立即报 no_progress。计数在累加前按剩余请求验证，uint64容量也在请求和累加前检查；伪造计数不累计，progressKnown=false 时只报告已确认下界，pending 也只表示未确认的尾部，不能声称未知写入没有发生。exact 提前 EOF 时，已读入的最后一块仍会交给 writer，再返回已确认的两计数。底层 would_block 等错误直接向上传播，无忙等或隐式重试。

`TransferOptions` 提议包含 `limit`、`exact`、`buffer_bytes`、`fast_path` 和 `stop`。默认复制到 EOF，缓冲预算 64 KiB，允许能力匹配的快速路径。`limit` 是最多复制的长度，`exact` 是必须复制的长度，两者互斥。缓冲预算限制流转中的自有数据，另列底层和协议缓冲。超大计数使用检查算术。并发写同一游标须由调用者串行化。

## 如何解释结果

`Transfer` 含 `Progress` 和完成原因 `eof / limit / exact`。失败时 `Error::progress()` 返回同一结构。以下是字段含义。

| 字段 | 语义 |
| --- | --- |
| `consumed` | 源已经交给传输层的字节数，包括可能还没写出的预读 |
| `accepted` | 目标明确接受的前缀字节数。文件写入、网络本地接收、对端应用确认是不同层级 |
| `effect` | `none` 无外部改变、`known` 后果已知、`unknown` 后果无法精确判断。未知时计数只作为已确认下界 |
| `commit` | `not_applicable / staged / replaced / unknown`，仅用于替换事务 |
| `durability` | `not_requested / confirmed / unknown`，与替换是否完成分别记录 |
| `resume` | `from_offset / replay_source / impossible / unknown`。偏移恢复须带可核对的源与目标位置，不能只看计数 |

**反例**　读出 64 KiB、目标只接收 40 KiB 后盘满。源游标已经前进 64 KiB。若直接对同一对流再调用一次 `transfer`，中间 24 KiB 将丢失。

- 对可定位且内容稳定的源，核对目标前缀和双方起始偏移，再从 40 KiB 处恢复。无法确认身份、偏移或内容时禁止自动重试。
- 对不可回放的管道，只有仍保留那 24 KiB 的传输层能继续。放弃缓冲后报告 `impossible`。中途从快速路径切换到缓冲路径遵守同一条件。
- 对 `write_atomic`，目标只在提交时改变。提交前失败清理暂存并保留主错误和清理错误。提交后目录同步失败，报告 `replaced` 和 `durability = unknown`，不能谎报旧文件仍在。若请求的持久化级别不受支持，在写入前拒绝或由调用者显式降低要求。
- 对普通覆盖，打开后截断已是副作用。即使 `accepted == 0`，也可能丢失原内容。无条件把写入当作可重试操作属于契约错误。

## 身份、位置和快照

```cpp
auto f = cx::fs::open_read(path);
if (!f) return std::unexpected(f.error());
auto copy = cx::io::transfer(*f, target);
if (!copy) return std::unexpected(copy.error());

auto region = cx::fs::region(std::move(*f), 0, copy->progress.accepted);
if (!region) return std::unexpected(region.error());
return cx::Response::file(std::move(*region));
```

此例返回 `Result<Response>`，要求源是支持定位读取的普通文件，调用者保证内容稳定。复制已把源游标推到 EOF。移动句柄不会复位游标。`region(File&&, offset, length) → Result<FileRegion>` 拥有句柄并检查区间加法。发送时从明确的零偏移读取，短于约定长度须失败。

**同一个文件身份无法保证两次读取的字节相同。** 如果业务要求与备份逐字节一致，使用 `fs::snapshot(ref, opts) → Result<Snapshot>` 先生成私有、不可写的可重放副本，再分别调用 `snapshot.reader()`。设置字节和临时空间上限。它只保证两个消费者读取同一份捕获结果。源在捕获期间仍可变时，时间点一致性还需要外部锁或文件系统支持。不能提供对应能力时明确失败。

对于已打开但不支持定位的源，身份或副作用无法判定时禁用会破坏源的快捷路径。两个路径拼写不同也可能是同一文件。通过已打开的身份核对硬链接、符号链接和别名，拒绝本协议无法安全处理的同文件与重叠区间。`open_write(..., truncate)` 已经造成的改变无法由后续 `transfer` 补救。受限目录使用 `fs::Dir` 相对句柄和显式链接策略。需要禁止逸出而宿主无法保证时拒绝操作。

## 目录、控制台和转换

- `fs::stat(path) → Result<Metadata>`、`fs::exists(path) → Result<bool>`。仅确定不存在时返回 `false`。`fs::mkdirs`、`rename`、`remove_file`、`remove_empty_dir` 均返回 `Result<void>`，递归删除另设显式入口。
- `fs::walk(root, opts)` 和 `glob(pattern, opts)` 返回惰性游标，`next() → Result<optional<Entry>>`。默认不跟随目录链接，限制深度和条目数。需要排序时显式物化并受上限约束。`fs::watch` 为可选异步事件流，溢出后要求重新扫描。
- `io::stdin_stream()`、`stdout_stream()`、`stderr_stream()` 借用进程标准流。`println(format, args...) → Result<void>` 按格式写行，管道关闭可恢复。二进制输出用 `write_all`，不做换行转换。
- 可选 `codec::gzip(reader, opts)` 和 `codec::gunzip(reader, limits)` 组成流适配器，限制展开字节、比例和嵌套。`gzip(Bytes) → Result<Buffer>` 是有界内存入口。`digest::sha256(reader)` 与 `sha256(Bytes)` 使用同一摘要类型。算法实现交给独立提供方，基础库不携带这些依赖。
