# 统一的本地目录工具入口

`tools/catalog.py` 将各个维护者工具接到同一个入口，不执行 shell 或安装
脚本，也不隐式下载来源。它保留每个子命令原有参数、错误和 JSON 协议。

```text
catalog.py collect <provider> [该来源的参数]
catalog.py query [统一查询参数]
catalog.py delta [增量参数]
catalog.py shards [分片参数]
catalog.py pipeline [批量任务参数]
```

`collect` 的 provider 包括 vcpkg、xmake、bcr、scoop、conan、homebrew、
linuxbrew、conda、winget、chocolatey、git。linuxbrew 共用 tap 采集器，
其来源／平台标签仍按该工具的显式参数指定。Conan 入口当前处理本地
Conan Center Index，不宣称已取得任意远端服务器的完整目录。

| 操作 | 说明 |
| --- | --- |
| 采集 | [各来源输入与覆盖边界](upstream-collectors-implementation.md) |
| query | [本地统一搜索、详情、版本与依赖观察](catalog-query.md) |
| delta | [固定目录的增量表示与应用](catalog-delta.md) |
| shards | [有界压缩分片与本地同步](catalog-shards.md) |
| pipeline | [批量执行、恢复与状态](catalog-pipeline.md) |

这些工具推进 01.19–01.22 的源码能力，尚未替代 CX 原生客户端或公开索引
服务。本轮没有运行上述命令、导入上游、生成真实索引快照或执行校验。
