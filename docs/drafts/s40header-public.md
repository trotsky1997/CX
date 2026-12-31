# H1 公共头单独编译与导出依赖

每个探针只有一个 `#include <入口>` 和一个具有外部定义的微型函数，不注入前导头或源码目录。Linux x86-64 使用 CXC ordinary Native C++29，以 `freestanding-runtime` 和显式系统 ABI 编译成独立 ELF 可重定位对象。SDK 探针不加项目路径。CX 只增加随产品支持的 `support`、`examples/core-next/compat` 与 `third_party/include`。

范围固定为 191 个入口。

- CXC 的 `share/cxc/sdk.json` 记录 291 个头。129 个标准库、系统和 `cxc/` 入口逐个编译，162 个 `cx/` 实现头按安装合同跟踪，含无扩展名和嵌套路径。
- CX 的 38 个 `support/cx/*.hpp` 顶层头，加上 `s34_native_core_headers_cli.py` 确定的另外 24 个 Core 合同头。共 62 个。817 个支持目录头的名称集、实现片段及两个 JSON 依赖进入绑定清单。未对所有内部叶子承诺单独编译。
- SDK 清单和 CX 支持头名称集采用固定摘要。新入口或安装增删须先审核范围。主文件、所有候选、读入身份、内容和顺序经 [实际包含事件核验](s40header-traces.md)。禁止从 SDK 跨回项目、引用项目私有源码和未列出的 SDK 路径。Core 伞头固定 23 个输入，保留 Strict 和具名模块标量接口的独立边界。JSON 第三方库只能由 `cx/json_profile.hpp` 引入。现有 `cx/json_decimal.hpp` 直接读取 SDK 的 `cx/float_parse.hpp` 以调用选定的 `strtof/strtod`。这条耦合被显式记录，其余项目头直取 SDK 的 `cx/` 实现会触发拒绝。

在 CX 根目录执行。采集器仅依赖 Python 标准库。每次使用新的输出目录。先用 `--plan` 可只生成探针和参数。采集继续到所有入口结束，存在编译失败时退出 1。离线校验会保留有编译失败的报告并退出 1，证据缺失或错配时拒绝发布报告。

```sh
python3 -B tools/s40header_public.py --cx "$CX" --sdk "$SDK" --output "$CAP" --jobs 1
python3 -B tools/s40header_public_check.py --cx "$CX" --sdk "$SDK" --capture "$CAP" \
  --driver-sha256 "$DRIVER_SHA" --capture-sha256 "$RECEIPT_SHA" --output "$REPORT"
CX_S40HEADER_PUBLIC="$CAP" python3 -B tests/s40header_public_test.py -v
```

提供原始驱动文件和 `capture.json` 的独立 SHA-256。离线允许使用同配置的另一份 SDK，逐项核对清单和实际头部内容，驱动摘要以传入值为准。只读归档可以搬迁。采集及复验都支持重复使用 `--only NAME`，结果明确标为部分范围。

`summary.json` 绑定动作、头、包含事件和导出依赖四张表。`actions.json` 逐入口记录产物、拒绝诊断、独立包含和所有实际输入。`includes.csv` 记录每条解析到的直接边、源位置、保护结果和请求事件序号。`headers.json` 列出依赖它的探针和独占展开字节。已审核的整轮 `exports.json` 可用 `--expect-exports SHA256` 进行精确回归比较，部分运行不能签发完整合同。此图只描述已观察的预处理依赖，不能证明其他宏分支、所有模板实例化和链接符号均可用。结果不授权跨代复用。

## 本次定位及复验

初次驱动 `9155edcbb0aca2e81945fbb039eff9a608b85641a83856f42648fc5dfc884259` 的 191 个入口中 188 个成功。三个拒绝已定位并修复。

1. `cx/api_files.hpp` 引入的 `http/range_file.hpp` 原本隐式转换两个错误变体不同的结果。保留错误转换，成功路径仅移动已检查过的响应值。宿主 `tests/core_http_range_file.cpp` 与 `support/cx/http/{headers_impl,range_impl}.cpp` 链接运行通过。
2. `cx/trace.hpp` 使用 C++23 的 `if consteval` 区分记录时机，保留 C++20 原实现。宿主两种标准下均验证编译期、运行期和满容量分支。
3. `cx/gpui_async.hpp` 需要 `std::uncaught_exceptions()`。CXC 的 Linux Native 链接运行时读取线程本地展开链，分别计算普通抛出和重抛。进入处理器后，已捕获的激活不再计数。保留 GPUI 析构时的失败行为。CXC 仓中执行下列专项。

```sh
python3 -B dev/tests/native_s40header_unwind_cli.py --compiler "$SDK/bin/cxc" --directory "$NEW"
```

实机查询、嵌套抛出、普通重抛、异常指针重抛、线程隔离对应的三个程序均返回 42。终止程序按 Native 合同退出 134。错误参数数量及未实现的 `bad_exception` 共三个反例均被拒绝。

新驱动 `bb5df68a6400f36836abc176b9dc33b71651b1025cdd26d53fc444b2ced7f911` 仅重跑原三个失败入口以及另 14 个依赖改动头的入口。17 个均成功，可比较的 14 个入口全部保持直接依赖、输入集合和对象摘要。另 174 个未重新运行，不合并为新驱动的全量验收。执行差分时分别提供两份已核验的摘要哈希。

```sh
python3 -B tools/s40header_public_delta.py \
  --before "$OLD_REPORT" "$OLD_CAPTURE" "$OLD_SUMMARY_SHA" \
  --after "$NEW_REPORT" "$NEW_CAPTURE" "$NEW_SUMMARY_SHA" --output "$DELTA"
```

初次成功项中，`limits.h` 被 126 个探针读入，独占展开字节为零。`nlohmann/json.hpp` 仅涉及 5 个探针，独占展开 1,914,620 字节。优化任务应分别跟踪扇出和展开成本。探针消费者数不能替代实际生产图的动作数。
