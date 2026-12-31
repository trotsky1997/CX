# S40blood B2 · 完整重查时的声明变更说明

例如，函数参数的默认值从 7 改为 8。函数声明会有一条 `default-argument` 变化。调用 `score()` 还会有一条 `default-use`，说明这次调用读取了新值。调用 `score(11)` 没有读取默认实参，不会因这次编辑而报告调用变化。即使默认表达式仍写作 `sizeof(Shape)`，已检查的类型大小发生变化时，也能观察到读取结果的差异。

## 接口和范围

`cx::definition_impact::declarations(after, before)` 读取两份完整的 CXC `--impact-facts` 报告，比较 `declarationObservations`，提供可附加在整单元重查结果中的 `observedChanges` 对象。外层缓存负责核验同一编译动作、工具、源输入归属和环境。函数只说明主文件中两次实际观察到的差异，始终返回 `reusable=false`。它不改变定义检查、整单元重编、链接或测试调度。

| 变化 | 如何定位 |
| --- | --- |
| `layout` | 记录类型身份、新旧大小和对齐，按字段序号列出有变化的完整字段，包括名字、规范类型、访问、位偏移与位宽。 |
| `default-argument` 和 `default-use` | 前者比较函数默认实参的序号和表达式摘要，后者核对调用点本次确实省略的实参，保留调用者、目标和位置。 |
| `constraint`、`instance-added`、`instance-removed` | 两代中函数族或类模板族均唯一时，可解释为约束改变。实例按真实主声明和规范实参比较。族有多个候选且身份无法匹配时按删除和新增报告。 |
| `call-binding` 和 `result` | 同一调用点改选了目标，或同一函数的返回类型发生变化。 |
| 其他新增与删除 | 记录种类和稳定身份，不根据位置猜测重命名。 |

`no-compatible-history`、`unsupported-observation`、`unknown-observation`、`incompatible-context` 及 `invalid-observation` 会保留空变化列表。缺失事实可在 `unknown` 中查看。生产者的预算不足会标记 `observation-budget`。输出限制为 256 条、单条紧凑 JSON 字节数累计 256 KiB，超出后清空比较结果并标记 `comparison-budget`。两种预算不足均有 `truncated=true`。即使 `reason=no-observed-change`，观察范围外的语义和行为仍须由外层完整检查判定。

## 复验

先用同一版 CXC 的 `dev/tests/native_s40blood_declarations_cli.py` 生成输入。以下命令在 CX 仓库根目录执行，编译器需支持 C++23，并可访问 OpenSSL 头和库。

```sh
clang++ -std=c++23 -fsanitize=address,undefined -fno-omit-frame-pointer \
  -Isrc -Isupport -Ithird_party/include tests/s40blood_declaration_impact.cpp \
  src/content_hash.cpp src/codec.cpp -lcrypto -o /tmp/cx-declaration-impact
/tmp/cx-declaration-impact /path/to/cxc-declarations
```

同一测试也可用普通 Linux x86-64 Native 构建。选择 C++29、`--sdk-component=freestanding-runtime` 和 `-ffreestanding`，逐个编译上述三个文件，以 `--linker=cxclinker` 链接。该配置由生产 `content_hash.cpp` 选择 SDK SHA-256 实现。测试使用真实报告，覆盖默认实参变化、布局和约束差异、无关位置移动、缺失历史、未知与截断，并把 14 种不一致分别注入当前和历史报告。所有拒绝路径都要求不产生可复用结果。
