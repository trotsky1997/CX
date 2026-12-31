# S40 G1 · CLI 参数分隔与名称清单

原始 main.cpp 在 explain 的字符串删除处遇到未实现的 Native 成员。
现在生产入口与测试共用 cli_argument_lists.hpp，直接使用 CXC 选定的
字符串、向量和 algorithm。inspect explain 的首个转义符只在紧邻命令时消费。
之后遇到分隔符即停止处理警告，分隔符后的字节原样交给独立向量。
即使尾部为空也返回 true，保留上层拒绝不接受子参数命令的检查。
源与目标是调用点两个独立的拥有者，先为子参数保留容量再移动字符串。

导出名按逗号切分。任何空项都拒绝，保留原始清单。完整成功后才排序去重并交换。
模块名保持排序去重后由上层拒绝空名，features 仍只排序。
完整帮助使用计数视图调用原有 canonical_command，避免隐式转换。

测试覆盖真实路由、警告、双分隔符、空尾部、子程序 JSON 参数、空参数、
内嵌 NUL 和高字节、多个清单、空字段拒绝和模块去重。完整 Strict 入口单独记录。

解释器的 9 项覆盖值直接从已给出的字段读取，按完整选项名映射到配置键，
无需分配长选项临时字符串或将其隐式转换为视图。测试核对全部映射和近似拼写，
保留数值为零或内容为空时显式覆盖的语义。

宿主测试 tests/cli_interpreter_overrides.cpp 直接注册 Command 字段，通过实际
parse 和 collect_interpreter_overrides 验证显式 0、空 argv0、未给出的预算和非覆盖选项。

SDK 组件、依赖和导出参数等 JSON 数组逐个借用元素做严格类型及计数字符串比较。
该路径不再隐式构造临时 vector<json>，保留原顺序、重复和长度约束。
实际 16 个组件、非数组、错误种类、交换、重复、缺项及 NUL/高字节使用独立夹具验证。
版本字段也按字符串种类和完整视图判等，避免将 string_view 作为字符数组转换成 JSON。

cx-cli/2 的目录选项用计数文本写入名称和说明。路径、别名、约束和可选值显式构建
JSON 数组，不要求通用跨类型容器转换。宿主 cli_manifest 断言选项名、参数列表、
目录说明和全部 14 项路径数量及单段与多段示例。
导出清单另用 1093 种短输入与独立逐字节拆分和交换排序对照，核实拒绝不变与重复调用结果一致。

实测生产 arguments.cpp 在所选 SDK 中找不到 charconv。整数使用逐字节十进制和
目标类型上界，在乘加前拒绝越界，允许一个正号以及有符号最小值。宿主浮点继续用
from_chars，Native 用已有不受 locale 影响的 strtod，限制十进制字符和完整消费，
保存恢复 errno，接受可表示的非零次正规数。失败不改目标，不接受前后空格、
特殊浮点值、十六进制浮点、内嵌零、重复符号或上下溢。
生产 arguments 与 path_conversion 两个提供方由真实 CLI 解析、目录清单、字段约束和选项分组程序消费，内部链接后执行。

完整清单在已编译的原生程序生成第二个字段时发生段错误。现按字段构造对象，
把子数组和对象逐个移交给父对象，不再通过多层初始化列表复制树。
目录选择和命令描述从同一份 14 项处理器表派生，使用原有路由取得规范路径。

新增 781 种子参数序列分别经 run 和 explain 传递。全局选项检查全部 14 条路径。
五种字段规则的回归还在生成 JSON 后修改原字段，确认快照保持原值。
真实嵌套 JSON 再验证数组和对象按值相等与排序、容量不影响结果、对象键插入顺序不影响结果、子项变化独立。

## 已安装 SDK 联合验证

从 CX 源码根目录运行以下命令。SDK 指向 Linux x86-64 安装根，复核脚本需要 readelf。
Strict 命令单独保留真实返回值，当前返回 1。

```sh
work=$(mktemp -d)
sh tests/s40_native_cli_lists.sh "$SDK" --installed "$work/ordinary"
python3 -B tests/s40_native_cli_facts.py "$SDK" "$work/ordinary"
sh tests/s40_native_cli_lists.sh "$SDK" --installed "$work/strict" --strict-main
```

12 月 31 日第三版 C0 安装包在 C++29、Linux x64、CPU 配置下生成 2,378,280 字节的
main.o。依赖事实包含 192 个输入，诊断为零。四个生产文件准确提供入口的 13 个引用，
其中 arguments 9 个、path_conversion 1 个、project_machine 2 个、formal_command 1 个。
检查脚本核对原始符号、每个输入的设备与 inode、对象格式、大小、SDK 根和链接证明。
九个独立程序都通过，其中八个返回 42，解释器覆盖测试返回 0。

目标目录将 12 项固定标识及 5 项别名保存在同一张常量表中。成功查找直接返回匹配项，
未知目标才收集和排序选项。逐项检查目录顺序、别名、错误消息及带零字节的错误名称。
组件描述符的每一位置都检查了缺项、非字符串和高字节，另覆盖全部相邻项交换。
浮点目的地现在遵守 positive 和 between，区间说明使用 FLOAT。失败保留原值。
Mac 上 14 个 CLI 测试和两个目录测试在地址与未定义行为检查开启时通过。

Strict 实际入口仍从 utility_core.hpp 第 61 行拒绝。独立命令与真实编译器的执行见
[Strict 命令实测](18A-s40-current-native-strict-command.md)。完整 CX 尚未链接。

第五版 C0 使用 `native-linux-platform-paths-v2`，普通 Native 再次通过上述九项。
main.o 仍为 2,378,280 字节，192 个输入。Strict 现已证明第 61 行的受限声明，
完整入口的首个拒绝移到第 68 行的 pair 类模板，未产生 Strict 对象。
