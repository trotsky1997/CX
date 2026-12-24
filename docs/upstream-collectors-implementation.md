# 多上游全目录采集器源码

本批推进 01.19，采集器与统一 producer 保持同一套元数据协议。所有新增
实现只交付源码，本轮未采集真实上游目录或执行校验。

| 来源 | 文档 | 实际输入 |
| --- | --- | --- |
| xmake-repo | [xmake](xmake-catalog.md) | 固定本地 Git 提交 |
| BCR | [BCR](bcr-catalog.md) | 本地固定提交与列出的版本文件 |
| Scoop | [Scoop](scoop-catalog.md) | 本地 bucket 固定提交 |
| Conan Center | [Conan](conan-catalog.md) | recipes 固定提交，静态元数据 |
| Homebrew/Linuxbrew | [tap](homebrew-catalog.md) | Formula/Cask 固定提交 |
| Conda/conda-forge | [repodata](conda-catalog.md) | 显式本地 subdir 快照清单 |
| WinGet | [WinGet](winget-catalog.md) | manifests 固定提交 |
| Chocolatey | [feed 导出](chocolatey-catalog.md) | 显式本地批量页与清单 |
| Git 注册表 | [Git](git-registry-catalog.md) | packages 或 cx-index 显式布局 |

每个来源保留原始配方和坐标，目录枚举、已列版本、历史、修订与平台分别
报告。动态 Ruby/Lua/Python/Starlark 和安装脚本保持原文，不执行。缺少可
求值配方或材料时保持 metadata-only，不能通过这些记录直接消费软件。

Python 维护者依赖是现有 producer 使用的 jsonschema；YAML 来源另外使用
PyYAML。源获取、真实全量导入、原生客户端、快照增量与发布各自独立推进。
本轮不宣称 01.19–01.23 已完成。
