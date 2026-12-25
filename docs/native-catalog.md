# CX 原生本地目录客户端源码

本批将维护者 Python producer 的本地资料接到 CX 原生 CLI。源码包含 catalog/ingest 读取、有界 none/gzip 分片、来源限定的查询、目录差分与显式本地存储。所有入口都是本地元数据操作，不自动访问上游、执行配方或消费二进制。记录中的摘要只作为原样元数据保留。

以下为本轮源码构建后才可使用的命令示意，本轮未执行：

```text
cx registry catalog search --catalog CATALOG_DIR --query fmt --json
cx registry catalog versions fmt --catalog CATALOG_DIR --provider vcpkg --json
cx registry catalog dependencies fmt --catalog CATALOG_DIR --json
cx registry catalog dependents fmt --catalog CATALOG_DIR --provider vcpkg --json
cx registry catalog exports --catalog CATALOG_DIR --query cx.core --json
cx registry catalog diff --catalog OLD_DIR --catalog NEW_DIR --json
cx registry catalog import --from CATALOG_DIR --store STORE_DIR
cx registry catalog list --store STORE_DIR --json
```

查询可重复指定 `--catalog`，或选择显式 `--store`。`--provider/--registry/--name/--version/--id/--role` 限定记录，`--limit` 限定返回量，`--include-package` 包含原始包元数据，导入使用 `--replace` 显式请求替换。相同名字不自动合并来源，依赖只是原始声明观察，不代表已经解析或可构建。

`src/native_catalog*.cpp` 与 `cmake/CXCatalog.cmake` 是集成入口。压缩复用现有 libarchive，未引入用户 Python 依赖。目录覆盖、历史和平台的 partial/blocked 状态保留，整行 01.20–01.23 仍未完成。尚未生成真实全量目录或新的 CX 可执行文件；本批没有编译、运行、测试、哈希核验或其他校验。
