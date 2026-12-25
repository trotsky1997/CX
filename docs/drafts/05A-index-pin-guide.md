# CX-Index explicit snapshot pinning / CX-Index 显式快照固定（草稿）

This is an ordinary, read-only API workflow. It describes the published wire contract only; it does not claim installation, publication, or a running hosted service. / 这是普通的只读 API 工作流，只描述已发布的线协议；不宣称安装、发布或已有运行中的托管服务。

## 1. Read the published parent chain / 读取已发布的父链

The actual history route is `GET /api/v1/snapshots`. It returns the server-observed published parent chain. On the first request, omitting `snapshot` may bind the current published snapshot; for a historical read, use the concrete snapshot ID explicitly. `limit` is bounded and the returned `cursor` is opaque. / 实际历史路由是 `GET /api/v1/snapshots`，返回服务器观察到的已发布父链。首次请求可以省略 `snapshot` 以绑定当前已发布快照；读取历史时必须显式使用具体快照 ID。`limit` 有界，返回的 `cursor` 是不透明值。

```http
GET /api/v1/snapshots?limit=25
GET /api/v1/snapshots?snapshot=<SNAPSHOT_ID>&limit=25&cursor=<CURSOR>
```

Do not treat time or version text as an ordering rule. The second request is historical because it carries the exact selected snapshot. / 不要把时间或版本文本当作排序规则；第二个请求因为携带精确的选定快照而是历史读取。

## 2. Search packages with the same pin / 在同一固定快照中搜索包

Use the concrete snapshot ID returned or selected above. The package query supports bounded literal filters and a supported `sort`; a cursor is bound to the snapshot, filters, order, limit, and last key. / 使用上一步返回或选定的具体快照 ID。包查询支持有界的字面过滤条件和受支持的 `sort`；游标绑定快照、过滤条件、排序、limit 及上一条键。

```http
GET /api/v1/packages?snapshot=<SNAPSHOT_ID>&query=<QUERY>&provider=<PROVIDER>&registry=<REGISTRY>&name=<NAME>&sort=relevance&limit=25
GET /api/v1/packages?snapshot=<SNAPSHOT_ID>&query=<QUERY>&provider=<PROVIDER>&registry=<REGISTRY>&name=<NAME>&sort=relevance&limit=25&cursor=<CURSOR>
```

The cursor is opaque: copy it, do not decode or manufacture it. / 游标是不透明的：应原样复制，不要解码或伪造。

### Actual in-process S1/S2 recipe / 实际进程内 S1/S2 配方

The native SQLite fixture uses `query=fmt`, `sort=relevance`, and `limit=2` for both pages. It pins S1, publishes S2, continues the pinned S1 cursor, then binds S2 with an unpinned request. / 原生 SQLite fixture 在两页使用 `query=fmt`、`sort=relevance`、`limit=2`：先固定 S1，再发布 S2，继续固定 S1 游标，然后用不带固定的请求绑定 S2。

```http
# actual-s1-first
GET /api/v1/packages?snapshot=S1&query=fmt&sort=relevance&limit=2
# actual-s1-continuation
GET /api/v1/packages?snapshot=S1&query=fmt&sort=relevance&limit=2&cursor=<S1_CURSOR>
# intentionally-current-s2 (only current request; historical requests remain pinned)
GET /api/v1/packages?query=fmt&sort=relevance&limit=2
```

The fixture rejects an S1 cursor with the S2 pin or a changed filter set as a cursor conflict. / fixture 会拒绝把 S1 游标用于 S2 固定或改变过滤条件的游标冲突。

Validation (native TestClient build required): run the existing stdlib contract check, then the distinct authored-recipe runner, not the older generic package test. The runner extracts the three labelled GET lines from this actual file, parses their literal query pairs, and substitutes only the real opaque S1 cursor returned by the first App response. It uses the canonical S1/S2 importer fixture and a trusted fixture-only publication trigger between first and continuation (not an API GET). It compares exact materialized request/query/response and independent canonical export identity, including replay of S1 after publication and changed-pin/filter 409 controls. / 验证需真实 TestClient 构建：先运行现有合同测试，再运行独立的文档配方测试，不代理旧 package 测试；实际从本文件三个标记 GET 解析查询，只替换首个响应真实返回的不透明游标，由受信任 fixture 触发 S2 发布，再核对固定 S1 与当前 S2 的实际响应、导出和拒绝条件。

    python3 tests/cx_index_pin_guide_contract.py
    python3 tests/cx_index_pin_guide_native_fixture.py --db-source cx-index/db --guide docs/drafts/05A-index-pin-guide.md --schema schema/cx-index-http.schema.json --directory OWNED_OUTPUT --unit BUILT_NATIVE_UNIT

The native recipe test is source-ready; actual execution evidence must be recorded separately. The other generic examples above/below remain contract illustrations only, not this executable three-request recipe. / 原生配方测试源码已就绪，实际运行证据另记；其余通用示例仍是合同说明，不属于这三条可执行配方。

## 3. Open exact package detail / 打开精确包详情

The package ID is an opaque source-qualified public identity, not a name or database row number. / `packageId` 是带来源限定的不透明公共身份，不是名称或数据库行号。

```http
GET /api/v1/packages/<PACKAGE_ID>?snapshot=<SNAPSHOT_ID>
```

## 4. Read versions and release details / 读取版本和发布详情

Use the same package identity and pin for the version page. Each returned release identity can then be requested directly; do not infer version ordering or installation capability from the ID or metadata. / 版本页继续使用相同的包身份和快照固定。返回的每个 release 身份都可以直接请求；不要从 ID 或元数据推断版本顺序或安装能力。

```http
GET /api/v1/packages/<PACKAGE_ID>/versions?snapshot=<SNAPSHOT_ID>&limit=25
GET /api/v1/packages/<PACKAGE_ID>/versions?snapshot=<SNAPSHOT_ID>&limit=25&cursor=<CURSOR>
GET /api/v1/releases/<RELEASE_ID>?snapshot=<SNAPSHOT_ID>
```

The examples deliberately show no response bodies: actual IDs and values must come from the selected published data. / 示例特意不展示响应体；实际 ID 和值必须来自选定的已发布数据。

## Evidence boundary / 证据边界

The relevant native evidence is in-process App/JSON or TestClient evidence, including the SQLite snapshot test’s pinned historical requests and cursor-binding controls. That is not socket acceptance, browser acceptance, or proof of a deployed service. / 相关原生证据是进程内的 App/JSON 或 TestClient 证据，包括 SQLite 快照测试中固定历史请求及游标绑定控制；这不是 socket 验收、浏览器验收，也不是已部署服务的证明。

### Actual authored recipe acceptance / 文档配方实际验收

The repaired guide's stdlib contract check passed, then three real native translation units compiled and the genuine v19 normal API-archive profile linked successfully. The independent recipe runner extracted exactly the three labelled GET examples from this document and executed them using real in-process App/TestClient. S1 first page, trusted fixture publication of S2, actual original cursor continuation still S1, unpinned current S2, exact S1 replay and changed-pin / changed-filter typed 409 all passed. The original S1 cursor was copied directly, never decoded or manufactured. Independent real SQLite importer/export/schema oracle matched source-qualified package IDs, retained history, extracted URI/query pairs and actual response bodies. No source fixture changes to manufacture the case; no generic prior unit inclusion/delegation. This is actual scoped in-process authored-recipe acceptance, not real network HTTP, browser or deployment acceptance. / 修复后的文档合同测试通过，三个真实 C++ 翻译单元及真实 v19 API 库链接成功。独立配方测试从本文件实际提取三个标记 GET，经真实进程内 App/TestClient 运行：S1 首页、受信任 fixture 发布 S2、原游标续页仍绑定 S1、不固定的当前请求绑定 S2、重放原 S1 与错误 pin/filter 409 全部通过。直接复制原游标，不解码/伪造。真实 SQLite 导入、导出和 schema 独立核对来源限定 ID、保留历史、实际查询与响应。没有包含/代理旧单元测试，不宣称网络 HTTP、浏览器或部署验收。
