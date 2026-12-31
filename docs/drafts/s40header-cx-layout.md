# S40header · CX 私有头布局

## 对象与边界

S40blood 候选 13 的 H0 表中，CX-X1 有 958 个编译动作。按每个动作内唯一输入计，496 个读取 949,743 字节的 `nlohmann/json.hpp`，458 个读取 `src/cx.hpp`、`src/filesystem.hpp` 和 `src/machine.hpp`。这三个私有头的消费者集合相同。前端实际展开量、磁盘读取量和处理时间需要分别测量。

- `src/document.hpp` 面向编辑器和 MSVC 记录的生产者与消费者。它通过现有 `cx/json_profile.hpp` 使用唯一的 JSON 配置，定义 JSON、字符串集合、失败对象及其抛出函数，声明字符串整理操作。它不依赖选项、工程、依赖计划或编译器对象。`cx.hpp` 继续公开这些名字。路径别名、转换与包含关系声明由 `filesystem.hpp` 提供。
- `src/cps_values.hpp` 面向 CPS 引用解析、搜索、路径重定位及两种文本导出。它只需要路径、计数、字符串、向量和 `expected`。搜索计数仍在 `cps_search_work.hpp`，JSON 表示归命令实现。`cps.hpp` 仍包含文档模型并保留完整调用入口。
- 试验目录和响应文件读取各自声明所需的标准类型。编辑器协议、DAP 与 TSP 客户端使用 `<iosfwd>` 声明流引用，流对象、读写及状态操作所在处包含具体流头。IPC 和创建 TSP 会话的入口仍可读取完整命令选项。
- 哈希实现的 Native 分支直接使用已有 SDK 提供者。宿主分支仍使用原有摘要上下文。仅被一个源文件消费的安装函数和标准库索引表分别归入 `cps_command.cpp`、`doc_standard.cpp`，删除 `cps_native_install.hpp`、`doc_standard.hpp`。原函数体及静态表逐字保留，`src` 下递归统计的 `.hpp` 仍为 541 份。没有新公开 SDK 头或清单变化。

## 宿主复测

从 CX 根目录运行下列命令。将 `blood` 指向同一份 S40blood 发布目录，`python3` 与编译器均在宿主执行。

```sh
python3 tests/s40header_cx_layout.py --compiler clang++
blood=../../S40blood
out=$(mktemp -d)
mkdir "$out/h0"
tar -xzf "$blood/头文件基线/输入与两次对比-13.tar.gz" -C "$out/h0"
python3 tests/s40header_cx_layout.py --compiler clang++ \
    --baseline "$blood/CX" --report "$out/h0" --directory "$out/pair"
```

第一条命令可单独运行。它检查八个独立接口的实际依赖，要求下列八个源文件在只有 `-Isrc` 的工程搜索路径下编译，并用真实路径实现链接同一测试客户端。

```text
src/feature_catalog.cpp
src/msvc_response_reader.cpp
src/msvc_link_argument_roles.cpp
src/cps_component.cpp
src/cps_search.cpp
src/cps_relocatable_install_paths.cpp
src/cps_cmake_consumer.cpp
src/cps_pkgconfig_export.cpp
```

配对模式校验 H0 汇总与三张输入表的 SHA-256、基线头和消费者源码哈希。它按测试中 `LEAVES` 的全部消费者取并集，另计组件引用和路径转换实现。保留仍使用总头的调用方。动作号和完整消费者集合写入 `actions.json`。两版都使用同一组 Apple Clang 21.0.0、C++23 和工程包含参数，`-E -P` 计输出字节，`-MMD` 计每个动作内唯一的工程头，逐项数据在 `preprocess.json`。

| 观测量 | S40blood | 本次布局 |
| --- | ---: | ---: |
| 同源动作 | 124 | 124 |
| 展开字节 | 603,703,837 | 567,780,219 |
| `src/` 头计次 | 1,218 | 1,163 |
| 读取 `cx.hpp` 的动作 | 124 | 42 |
| 读取 JSON 大头的动作 | 124 | 116 |
| 其中 84 个编辑器协议消费者的展开字节 | 416,935,435 | 399,002,804 |
| 其中 84 个编辑器协议消费者读取 `cx.hpp` 的动作 | 84 | 27 |

展开总量下降 5.95%。101 个动作减少，23 个动作增加，单个最大增加 207 字节。仍使用总头的其他动作会多读一份 `document.hpp`。这组选择不能推算全图头计次、CXC Native 成本或冷启动用时。

两版客户端检查试验目录、语言要求、引号与响应参数、非法字节、组件与配置、搜索命中和拒绝、路径重定位、文本导出和非法元数据。输出各 20,114 字节，逐字相等，SHA-256 为 `7bfdeab01655c2cde6363bfcfa7d0be7612c971ce224a9fb21483eba0dc65ca0`。另在宿主通过原有 `editor_wire_boundaries`、`editor_dap_client_deferred`、`editor_semantic_delta`、`msvc_module_partitions`、`msvc_incremental` 和 `cps_relocatable_install_paths` 实际链接运行。

## 已知限制

历史 CP39 脚本要求当时的一对源码逐字匹配，应继续配原快照。当前 `main.cpp` 仍经 `editor_cli.hpp` 调用两个编辑器入口。macOS 的 `runner.cpp` 在两版均因 libc++ 路径迭代器返回临时值而无法通过语法检查，表中仅计预处理。Mac 未验证 Linux 安装分支、Windows 包装器及 libarchive 索引实现。

原有 CPS 单测还暴露出三处独立问题。CMake 导出遇到尾部方括号时闭合符冲突，pkg-config 描述中的空格被转义，大小写不敏感卷会将同一候选返回为两种拼写。旧版搜索测试还需在独立副本中显式导入 `cx::Path` 才能观察其路径输出。上述行为在本次布局调整中保留，三项均未计为通过。

## Linux Native 布局对照

保持 H1 采集器、工具、工作目录、目标、SDK、搜索顺序及输出选项相同，用只读覆盖将新旧源码映射到同一路径。按 H0 的实际读取和未命中候选取改动文件的所有消费者，加上编辑过的源文件，共计 458 个动作。初次比较发现两个命令函数的可见性变化，已恢复 `cx::native_cps_install` 和 `cx::cps::search_work_json` 的原命名空间、签名与 `inline` 属性。最后仅 `cps_command.cpp` 有变化，单独重编覆盖该条结果。

| 动作内合计 | 进入值 | 当前布局 |
| --- | ---: | ---: |
| 唯一物理头计次 | 80,521 | 79,160 |
| 唯一头逻辑字节 | 816,131,828 | 798,426,698 |
| 展开词元 | 112,551,549 | 109,816,630 |
| 展开字节 | 408,266,421 | 398,636,842 |
| 搜索候选 | 2,472,533 | 2,419,837 |
| 读取 nlohmann/json.hpp 的动作 | 458 | 449 |

458 份诊断逐字一致。321 份对象逐字一致。其余 137 份对象删除了 3,063 处弱定义及 116 处未定义引用，没有增加定义或未定义引用，没有删除强定义。21 处强函数、35 处弱函数的重定位符号记录有变化，指令字节一致。按可见符号及递归引用的本地符号核对 271,194 对定义，保留段对齐差异后没有其他无法解释的内容或重定位变化。两个对象的 `.rodata` 段对齐从 8 降到 1 或 4，涉及 263 对符号。这项检查只覆盖匹配的定义与可追溯的引用。还需全量链接、实际执行及项目验收。

新旧版本分别保存动作、完整依赖、诊断、包含事件与对象摘要。新布局另存不同的对象。逻辑字节按每个动作中的物理身份去重，不等于块设备流量。这里没有将布局收益计作 H3 性能。
