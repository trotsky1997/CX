# Core 正则与 cx.toml 模式字段开发源码

本地 cxcore-regex / cx.regex 包提供可复用的 Regex 编译、整串匹配、搜索、捕获、连续匹配、分割与替换。首批使用标准库 ECMAScript 字节正则，支持 ignore-case/multiline；位置是输入字节偏移，不宣称 Unicode 字符类、命名捕获、任意 PCRE 语法或硬执行时间上限。

`apps/regex` 是 Core 调用示例；`manifest-example` 是新增 native.sources/exclude 模式字段用法，需要先由本轮源码构建 CX。配置支持字面字符串或 `{ regex = '...', mode = "full"/"search", flags = [...] }`；普通字符串仍是原有精确路径。release 源列表独立展开，exclude 在所选列表上做减法。工作区/测试/诊断的更多字段仍由 18.12–18.13 跟进。

提供源码包、CX workspace 和独立 CMake 目标。本文中的入口本轮没有执行；没有编译、运行、测试、哈希核验、基线或其他校验。源码能力与未来的平台兼容、Strict 编译、取消支持及最终发行分别记录。
