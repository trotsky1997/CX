# H2　普通 Native 增量缓存的依赖核验

[阶段边界](../milestones/stage-40header-header-scalability.md)要求区分真实重算、命中和核验开销。这里优化的是 CX 取回旧动作后，读取 CXC 依赖记录和核对同次构建内已见路径的成本。没有新增可复用的动作，也没有跳过本次编译应读取的任何文件。

## 成本和边界

S40blood 的 `hot13.json` 记录 958 个源动作、20 个模块预扫描、17 份库和 1 个链接动作的 996 次缓存命中。依赖报告实际读取 978 次，共 249,676,730 字节。报告中有 4,171,980 次探测尝试、1,460,226 条探测行。规范化后 153,950 条文件身份只有 2,359 种路径拼写，1,307,384 条未命中查询只有 3,460 种。这给出了两处可直接减少的重复工作。

1. `native_dependency_detail::Reader` 仍只投影原来允许的紧凑 JSON。原来用两棵有序树分别记录输入集合、已见探测。现在一个有界表保存原数组的从 1 开始的下标，高位标记是否已经探测过。只有先出现在输入中的名字才允许 `opened=true`。输入和探测各限 4,096 行，表最多 16,384 个 16 位槽，合计 32 KiB。连续检查 64 个槽仍找不到位置就退出投影，走原完整解析。转义、资源嵌入、重复输入、超额、错误版本和截断同样保留原完整校验路径。成功投影仍须验证产物、文件和依赖关系。
2. `Observations` 持有当前调用内的有序映射。到达 256 行后才分配 16,384 个指向稳定节点的槽，64 位上为 128 KiB。索引碰撞或空槽一律回查映射。两处索引仅用长度、间隔抽样的前部和连续尾部字节选择起点，每次都完整比较名字。已见的存在项还要比较设备、inode、长度和内容摘要。空摘要只表示已验证的缺失。表项不会指向依赖报告的临时缓冲。插入、查找和屏障仍在同一观察锁下进行。

索引在本次构建结束时销毁。根目录、符号链接、暂存 BMI 到已发布路径的映射、Linux 固定文件描述符上的前后身份和内容核验、发布前的全部检查仍由原路径完成。每道屏障按原顺序遍历有序映射，重新读取实际输入和重新查询每个缺失候选。重用旧收据时，模块导入、宏及其他参数、运行时和工具链的独立绑定仍然生效。任何观察都不提供按函数、模板或声明跳过检查的权限。

## 实际工作计数

`NativeIncrementalCache::append_work(incremental)` 在工作线程结束后保留原 `cacheWork` v1，另写 `cacheValidation`。也可单独调用 `validation_work()`。新数据的 `schema` 为 `cx.native-cache-validation.v1`，`reusable=false`，不进入缓存键或持久收据。

- `receiptState` 区分缺失、不可读、不可信父目录、无效文档及已接收的动作表。最后一种仍需按动作验证。
- `routes` 分开统计 `moduleScan`、`unit`、`archive`、`link` 和 `other`。每类 `hits` 分为紧凑投影、完整文档、内嵌依赖证明和无源动作的物理输出。每次失败仅计首个原因，`misses` 省略零值，区分动作或导入变化、证据绑定、输入形状、路径、读取、身份或内容、候选出现或冲突、输出角色与身份、依赖文档、禁止缓存、对象绑定等。
- 各路 `hits` 之和应等于 `matchHits`，加上各路 `misses` 之和应等于 `matchRequests`。这两项与原 `cacheWork` 一致。预扫描可能在动作匹配前就拒绝。另计 `scanRequests`、`scanOffers`，交出的旧扫描仍需通过扫描规则解析。
- `retained` 只计上层验收后保留的记录。各路 `recordRequests`、`recordsStored` 分开记录新产物的登记尝试及成功插入。`materials.invalid` 计物理输出检查中首个失败的角色，`retained` 和 `stored` 按对象、BMI、模块报告、诊断、依赖、影响报告、归档、可执行文件和其他产物细分保留与新登记。登记还需通过原子提交才能持久化。
- `freshReports` 计直接交给 `observe` 且通过输入核验的新报告。S40 ordinary 图中它对应本次编译产生的报告。没有缓存资格的动作仍可能实际编译。实际编译、复用、建库、链接看 `incremental.compiledUnits`、`reusedUnits`、`archiveActions` 和 `linkActions`。不从未命中次数推算重编译次数。
- `observations` 记录首次通过的输入及缺失候选、后续重复验证和索引直接找到相同拼写的次数。直接找到后仍可能因为内容或身份冲突而拒绝。`barriers` 区分开始、完成及独立执行的文件和缺失检查。

## 复验

从 CX 根目录运行。设 `OUT` 为私有工作目录，`OLD` 为可信的本次修改之前的 `native_incremental_cache.hpp` 绝对路径，`STAGE13` 含原 `hot13.json` 和 `ws/.cx/native-dag`，`CENSUS` 含 H1 的 722 个 `n2-*` 和 958 个 `x1-*` 子目录。对照头 SHA-256 为 `b2b6b14a2ab6a607329afbbf1f68b209cb8c530e7e317c8dacf25c8abe86f6b2`。控制测试需要宿主 OpenSSL 开发库。macOS 可用 `-I"$(brew --prefix openssl)/include" -L"$(brew --prefix openssl)/lib"` 指定路径。

```sh
mkdir -p "$OUT"
c++ -std=c++23 -O2 -Isrc -Isupport -Ithird_party/include \
  tests/s40header_cache_controls.cpp src/path_conversion.cpp src/content_hash.cpp \
  src/digest.cpp src/codec.cpp -pthread -lcrypto -o "$OUT/cache-controls"
"$OUT/cache-controls" "$OUT/fresh-directory"

c++ -std=c++23 -O2 -Isrc -Isupport -Ithird_party/include \
  tests/s40header_cache_replay.cpp src/path_conversion.cpp -o "$OUT/cache-replay"
python3 -B tests/s40header_cache_replay.py --program "$OUT/cache-replay" \
  --stage13 "$STAGE13" --census "$CENSUS"

c++ -std=c++23 -O2 -Isrc -Isupport -Ithird_party/include \
  -DS40HEADER_CACHE_BEFORE="\"$OLD\"" tests/s40header_cache_pair.cpp -o "$OUT/cache-pair"
for round in 1 2 3 4 5
do
  python3 -B tests/s40header_cache_replay.py --program "$OUT/cache-pair" --stage13 "$STAGE13"
done
```

每份输入都先对照收据或采集记录中的 SHA-256。回放程序逐行比较完整解析与投影的路径顺序、身份、摘要、缺失和产物绑定，并核对两种查找方式最终得到的完整有序屏障序列。不同图使用独立进程和表。热图按预扫描量重复输入，运行顺序由归档顺序决定，未重建调度交错。脚本只消费已有归档，不能代替整图验收或 Linux 物理复用。

控制测试覆盖容量边界、同槽异名、有意构造的连续碰撞、相互矛盾或重复的探测、重复输入、收据损坏、根外路径、符号链接、遮蔽、拒绝归因和登记失败。Linux 分支另用真实的文件身份核验线程插入遮蔽文件、同尺寸同时间内容编辑、替换 inode、改成链接及恢复后的发布屏障。macOS 不具备原 Linux 物理读取路径，保持拒绝。

## 本机开发观察

Apple M5 Pro、macOS 27.0.1、Apple Clang 21、C++23、`-O2`，单个 C++ 进程。五轮同进程对照按报告交替先后，计时区间仅包含投影读取，结果逐字段相同。墙钟与进程 CPU 按每轮全部 978 次投影尝试累加，单位为毫秒。

| 轮次 | 原墙钟 | 新墙钟 | 原 CPU | 新 CPU |
|---|---:|---:|---:|---:|
| 1 | 337.682 | 126.931 | 335.324 | 125.935 |
| 2 | 342.608 | 129.541 | 339.574 | 128.150 |
| 3 | 355.932 | 135.067 | 349.788 | 132.519 |
| 4 | 337.110 | 128.139 | 333.843 | 126.815 |
| 5 | 323.402 | 122.883 | 322.285 | 122.203 |
| 中位数 | 337.682 | 128.139 | 335.324 | 126.815 |

这项读取微基准墙钟约为原来的 38%。另外的完整差分单次回放结果如下，查找时间只覆盖内存表操作和身份比较。

| 输入 | 报告字节 | 紧凑 / 完整 | 有序查找 ms | 新查找 ms | 直接找到拼写 |
|---|---:|---:|---:|---:|---:|
| S40blood 热图 | 249,676,730 | 964 / 14 | 178.98 | 94.28 | 1,301,605 |
| H1 N2 | 75,604,325 | 691 / 31 | 39.41 | 22.12 | 365,530 |
| H1 X1 | 205,139,268 | 948 / 10 | 158.41 | 90.68 | 1,172,612 |

上述测量不计读取归档、物理摘要、实时文件核验、调度与构建。旧热图仍有 3,971 次物理输出读取、约 1.55 GB 内容核验。没有从局部数据推断整图编译或分析提速，H3 仍需独立测量。
