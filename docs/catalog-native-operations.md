# 本地统一目录命令

本轮交付源码与单元测试源码，未编译、未运行测试。

显式目录查询可以使用上游目录、原生 index.json 或增量元数据视图。每条记录保留 provider、registry、原版本、修订和变体。

```text
cx pkg search fmt --catalog ./catalog --provider vcpkg --json
cx pkg info fmt@10.2.1 --catalog ./catalog --provider vcpkg --json
cx registry catalog versions fmt --catalog ./catalog --json
cx registry catalog index --catalog ./catalog --database ./catalog.sqlite --json
cx registry catalog query-index --database ./catalog.sqlite --query fmt --json
cx registry catalog sync --from ./fixed-catalog --store ./local-store --offline --json
cx registry catalog native-index --from ./native/index.json --out ./native-view.json --json
```

`cx registry catalog update` 读取单一目录和显式 JSON request；request 可以包含 `deltaFile` 与 `snapshot`。输出 `cx-catalog-view/1` 可以继续交给查询和候选选择。它保存记录与覆盖信息，不包含新的出版分片。

`cx registry catalog pipeline` 的输入为 `steps` 数组；每步显式声明 `id`、`operation`、`request`、`dependsOn` 和有界 `maxRetries`，通过 `--state` 保存恢复状态。可调用的维护操作包括 sync/import/index/publish/update。

出版操作只搬运已有目录声明的清单与分片；增量视图没有这些材料，需回到原目录建立出版材料。元数据候选本身不授予构建或二进制消费权限。实际材料使用显式 `format=catalog` 注册表的 adapter/native-index 转交原解析器，见 catalog-registry-use.md。

单元测试：tests/catalog_registry.cpp 与 tests/fixtures/catalog-registry。可选 CMake 目标 cx-catalog-registry-test 链接正常实现，不使用解析替身；本轮没有运行它。
