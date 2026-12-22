# cxcore 包版本生命周期

`support/cx` 是开发源码；`cx-index/sources` 中已封存的版本是不可变发行材料。当前 `ACTIVE_RELEASE` 为 `0.6.0`，同时存在于 `PUBLISHED_RELEASES`：它的十六文件、完整 index release record（包括原始 `metadataTarget`）及 source digest 已固定。该版本在0.5能力基础上修复直接 char-array UTF-8 定界入口，并在 Linux、Windows 的离线 Strict C++29 用户工程中完成 add、lock、build 和 run。这里的 published 表示材料已封存供发布，不表示同步工具执行了网络发布。

`python -I tools/sync_cxcore.py --write --json` 对这个已封存的 active 版本只执行只读核对，成功为零写入 no-op。canonical 头、包文件或版本记录任一漂移都会在写入前失败并要求新版本；不能靠刷新同一版本的 hash 覆盖旧材料。`activePublished` 报告当前状态。`0.1.0` 的七文件、`0.2.0` 的八文件、`0.3.0` 的十文件、`0.4.0` 的十四文件、`0.5.0` 的十六文件及各自记录也继续原样核对。

下一次开发变更按以下顺序处理：

1. 保留 `PUBLISHED_RELEASES` 内的 `0.1.0`、`0.2.0`、`0.3.0`、`0.4.0`、`0.5.0`、`0.6.0` 精确记录和文件，创建独立目录 `cx-index/sources/cxcore-0-7-0`，其中 package name 仍为 `cxcore`，version 为 `0.7.0`。
2. 把 `ACTIVE_RELEASE` 切为 `0.7.0` / `cxcore-0-7-0`，在 index 追加该版本的独立 source.project/path 记录。不要把尚在开发的版本加入 `PUBLISHED_RELEASES`。现有已封存版本继续只读核对。
3. 修改 canonical 头后用 `--write` 同步这个尚未封存的 active 版本，并核对包清单、模块及目标消费行为；它只更新新目录和新版本摘要。
4. 准备发布时，把该版本的精确文件清单和 hash、source digest、source.project/path、cpp/exports/metadataTarget 追加为新的 `PublishedReleaseSpec`。此后相同版本的 `--write` 自动变为只读 no-op；任何新修改再次 bump version。

工具保留既有静态路径预检；这里不宣称抵抗任意其他进程同时替换目录的 OS 级原子事务。同步和封存不替代发行审核，也不会自动发布注册表或改变旧版本材料。
