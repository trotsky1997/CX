# CX-Index：网站、数据库与公共 API 产品设计

状态：设计草稿，尚未实现、未部署；落实和验收见 CX-roadmap 01.26–01.29。
以 [统一上游索引方案](upstream-index.zh.md)、[注册表协议](registries.md)、[目录查询](catalog-query.md) 和现有 cx-index/1 为契约，不改变 01.19–01.23 的采集/分发职责。

## 产品定位与边界

CX-Index 是 C++ 生态的统一包目录：类似 crates.io、PyPI 的包发现/详情入口，同时面向 CX 原生包与 vcpkg、BCR、Conan、xmake、Homebrew、conda、WinGet、Chocolatey、Scoop 等受支持来源。不是所有条目都能由 CX 构建或安装；原生、源码可构建、二进制可消费、仅元数据、未知或已撤回必须分别显示。相同名称、版本字符串或 upstream URL 不意味着同一包、可交换 ABI 或材料已获消费授权。

- P0 提供匿名只读检索、版本/变体、依赖、证据和快照及 API；不依赖登录，不经网站自动执行 build/install。
- P1 提供快照历史、跨来源比较、显式目标的解析预览及客户端离线同步；页面与 API/CLI 使用同一身份、查询语义，保留旧锁与本地 index。
- P2 原生发布、维护端入库、账号/组织、令牌及审核按单独授权实施；只开发本地和隔离测试，未授权不对外部署/发布、不采集私有源、不付费或更改公共资产。
- UI 可按与 CX 文档站一致的视觉语言开发，但应用目录 `cx-index/web/` 与现有 `site/` 文档资产、`cx-index/index.json` 本机索引、`cx-index/sources/` 不相互覆盖。服务端优先使用自身 `cx-api` 运行时与 typed/OpenAPI 能力，先在 localhost 实际验证，缺功能按第32项独立补齐。前端可渐进：服务端可索引 HTML + 增强交互，不必提前引入大型前端框架或分布式架构。

## 1. 页面及交互设计

### 信息架构

| 路由 | 关键内容 | 主要操作 | 状态/例外 |
|---|---|---|---|
| `/` | 顶部 CX-Index，统一搜索框、来源目录、当前快照/更新时间、真实覆盖概况、简短 CX 使用入口 | 搜索、按来源浏览、转 Docs/API | 统计只来自当前快照；未知不写 0；不虚构下载量或流行度 |
| `/search?q=&provider=&registry=&target=&capability=&snapshot=` | 结果列表、来源/注册表/目标/材料能力/覆盖状态过滤、精确匹配优先 | URL 持久化筛选、分页、切换来源、复制确切坐标 | 同名按独立 package ID 显示，空/部分/失败分开；过期快照提示 |
| `/packages/{packageId}` | 包名、原始坐标、提供方、简介、许可、主页、源码/documentation 链接、当前稳定版本候选及状态；版本、依赖、被依赖、来源标签 | 在有证据的版本和 target 下生成 CX 命令；查看版本或官方上游 | 仅元数据/不可消费时显示原因及上游链接，不显示可安装承诺 |
| `/packages/{packageId}/versions` | 原始版本、比较方案、修订、历史、撤回/恢复标记及时间 | 确切版本选择、筛选可用目标 | 不同规则的版本不可排序成全局 SemVer；未知版本不擅称最新 |
| `/releases/{releaseId}` | 版本+配方修订+精确构建变体、目标 OS/arch/triple、ABI/编译器/模式、features/settings/options、材料接口/CPS | 查看 variant、依赖、原始材料来源/已有授权、复制精准坐标 | 同版本多个 ABI/变体不能折叠为一个；仅真实已提供/许可的材料才有消费按钮 |
| `/releases/{releaseId}/dependencies` 与 `/packages/{id}/dependents` | 按 host/build/tool/runtime/link 等角色分组，原始 constraint、条件/feature、候选/未解析/冲突 | 展开有界图或表，选择目标与配置，查看反向依赖 | 部分图、循环、深度边界可见；不给未证明边造成功能 |
| `/releases/{releaseId}/provenance` | provider/registry、checkpoint、上游版本与原始清单 locator、采集适配器、observed/源时间、覆盖及许可/材料状态 | 复制公开快照/原始路径、查看 source coverage | 私有来源和凭据不可见；不冒称验证摘要或归并身份 |
| `/sources`、`/sources/{sourceId}` | 各提供方与注册表、current/history/target 分开计数、范围、数据新鲜度、最近成功/失败、缺口原因 | 按快照查看、前往官方源 | partial/blocked/failed 清楚显示，不能推断全量 |
| `/snapshots`、`/snapshots/{snapshotId}` | 不可变公开快照、来源覆盖、变更/撤回/恢复、可获取分片和导出说明 | 比较两个快照、复制固定查询、下载 manifest/元数据分片 | current 是导航别名；深链和游标绑定固定快照；只列实际发布材料 |
| `/docs`、`/docs/api`、`/status` | CX-Index 术语、统一坐标、CLI/API 指南、OpenAPI 参考、公开服务健康与各采集来源状态 | 可运行示例、复制 API 调用 | 不泄露维护端日志/路径/隐私；服务健康不等于目录完整 |
| 后续维护端（独立授权） | 登陆、组织、CX 原生发布草稿、审核/撤回、导入任务及发布预览 | 只给授权维护者操作 | 与匿名只读 API/公开站点分离；未批准发布前不接真实外部写入 |

### 页面层次与视觉（npmjs.com × crates.io 为主）

产品界面明确参考 **npm 与 Cargo 官方包注册表 crates.io** 的使用习惯，而非复制其商标、配色素材、代码或夸张营销页。npm 官方说明确认全局搜索、排序、结果到详情的发现流程，以及 README 直接在包详情页展示；crates.io 官方首页展示搜索/包列表和开发者入口，官方 [前后端源码与架构](https://github.com/rust-lang/crates.io/blob/main/docs/ARCHITECTURE.md) 和 [API 类型](https://github.com/rust-lang/crates.io/blob/main/crates/crates_io_api_types/src/lib.rs) 用于具体版本、README、features、yank、依赖及材料语义。当前 npm 包页直接抓取受限，crates.io 详情需 JS；以下为基于已确认官方合同的 CX 原创布局设计，不声称当前对方网页像素级复刻。

同一公共域名下建议挂载 `/index`，下表及本文路由以产品根为相对路径；独立域后可使用根路径并保留旧深链，不在当前设计阶段部署域名。网站导航和手册共用 CX 品牌入口，CX-Index 自身是专门的包发现产品，不是文档站第二套技术架构。

**桌面设计稿（信息层级，非实际数据）**

```
┌ CX-Index   [ Search packages, e.g. fmt ____________ ]  Packages | Sources | Snapshots | Docs | API ┐
│                               CURRENT SNAPSHOT · 10 SOURCES & COVERAGE                            │
├ HOMEPAGE ─────────────────────────────────────────────────────────────────────────────────────────┤
│            Discover C++ packages across registries                                                │
│                     [ Search by name, coordinate, keyword ] [Search]                              │
│    [Browse providers] [Native CX packages] [Offline index]                                       │
│    [Recently observed] [Source coverage] [Getting started]  (only real snapshot data)              │
├ SEARCH ───────────────────────────────────────────────────────────────────────────────────────────┤
│ Filters (sticky)     Search results                                     Sort: relevance ▾          │
│ Provider / registry fmt ─────── vcpkg · source scope                Indexed / target evidence      │
│ Target OS / arch     Formatting library                           version/revision, provenance    │
│ Capability           fmt ─────── bcr   · different package ID      Metadata-only / source          │
│ License (known)      ...                                              Next page                   │
├ PACKAGE ──────────────────────────────────────────────────────────────────────────────────────────┤
│ fmt  12.x#rev  [vcpkg]  [Snapshot <id>]     [Select variant]  [Copy supported CX command]            │
│ Formatting library · license / source links                                                      │
│ README | Versions | Features / Variants | Dependencies | Used by | Provenance | Artifacts         │
│ ┌ Main README / tab content ───────────────────────┐  ┌ Install & facts sidebar ───────────────┐  │
│ │ package usage + syntax-highlighted example       │  │ Exact coordinate, resolved target      │  │
│ │ versioned Markdown, headings and links            │  │ Copy CLI/TOML only when supported       │  │
│ │ genuine version table / feature & dep table       │  │ License, repository, documentation     │  │
│ │ expandable source evidence                        │  │ Updates, available targets, coverage   │  │
│ │ bounded dependency graph with accessible table    │  │ Snapshot and upstream provenance       │  │
│ └──────────────────────────────────────────────────┘  └─────────────────────────────────────────┘  │
└────────────────────────────────────────────────────────────────────────────────────────────────────┘
```

- **视觉系统**：npm 式醒目的持续搜索栏、密集而清晰的搜索结果行、README 主列与安装命令右栏；Cargo/crates.io 式低干扰版本表、版本级 features/依赖/反向依赖、下载/材料状态。用 CX 自己的字标、品牌强调色、浅底/暗色可选、系统字体和等宽代码字体；卡片/分隔线克制、强调信息而非堆满渐变。12列容器（桌面 1440px 设计稿，max-width 1160–1200px、约 64px 顶栏、中心搜索框 560–720px）、详情约 780px 主列/290px 侧栏，搜索侧栏约 240px；768px 以下单列、320px 仍可用。Geist/现有 CX 字体、JetBrains Mono/现有等宽字体均以本地可用素材为前提；设计 token（颜色、字号、间距、边框、focus ring、状态）可和 CX 手册共享。具体尺寸/颜色为设计目标，待真实浏览器验收。
- **首页**大搜索框和结果入口，不默认暴露没有来源的数字；可展示最近观察/近期更新、原生可消费包、按来源浏览与明确覆盖。没有可核对的下载量就不显示 npm/crates.io 式热门榜或增长曲线。
- **搜索**结果标题突出 source-qualified name 和描述、版本/修订与能力，引入来源、目标和许可等 C++ 特有筛选。真实精确名称→前缀→全文说明/已证实别名，stable tie-break；不用捏造 popularity。URL 状态、back/forward、取消旧请求、loading/empty/partial/error/retry；snapshot 变更清除 cursor，精确同名多源不合并。
- **详情**默认 README 主栏、精确版本/修订/变体/快照选项与状态卡（npm 式横向 underline tab bar，版本页 crates.io 式紧凑时间序列表），右栏复制实际 `cx add` / `cx.toml` 只在 resolver 真的允许；metadata-only 只提供实际查询命令、明确未支持原因/上游参考。版本标签与依赖分组是有可分享 URL 的真实页面，不是仅视觉 tab。使用经安全渲染的、绑定所选发布版本的 README（缺失源码则说明；禁止执行脚本或默认远程资源），支持代码复制、标题锚点和文档链接。右栏许可/项目仓库/文档、材料类型/平台/ABI、支持快照、来源时间只从已观察证据构造；未知不当 0，owner 仅已证实。
- **移动端**顶部搜索和菜单保持直接可达，过滤 drawer 与单列信息流、详情安装/查询卡移到 README 前，版本和依赖表可横向滚动；页面不依赖 hover。图有可键盘使用的表格替代，基本 SSR/静态 HTML 可以不用 JS 读包名称、文档、分页及状态。离线导出固定 snapshot、本地字体/资产、局部本机搜索，不遥测或自动外部网络；缺分片明确 partial。
- **验收设计**：WCAG 2.2 AA 目标（键盘、焦点、表头标签、对比度、reflow、屏幕阅读器、reduced motion、状态不只靠色彩）；EN/中文 `hreflang`、canonical identity/snapshot 及真实公共 sitemap，filter/query/private 页面 noindex。真实桌面与 320px 移动端，搜索→详情→版本→variant/依赖/来源/快照深链、复制、back/forward、无 JS/离线局部数据，测试 equal fmt 跨来源、metadata-only、撤回/未知/部分以及恶意 Markdown 作为安全渲染的负例。不先做无关性能基线；查询/渲染预算按可运行功能验证。

## 2. 数据库模型

服务端采用 SQLite 规范化关系库（用户确认 2026-12-25；不依赖 PostgreSQL 或其他独立数据库服务），客户端仍保留独立 SQLite 离线投影及 `cx-local-catalog-index/1`、JSON、gzip 分片格式兼容。服务端 SQLite 数据库是 canonical read model 与发布状态的存储，不替代原始采集材料；公用 CLI query core 与 API 投影共享语义，当前 SQLite `metadata(key,value)` / `records(id,provider,registry,name,version,capability,record)` 是离线视图而非权威服务端模型。新 schema `cx-index-db/1` 须显式版本化迁移，无须改变用户安装现有 SQLite。两个数据库文件及职责独立：服务端 canonical schema 不直接替换旧离线索引格式。每个连接启用 foreign_keys；文件数据库使用 WAL、明确 busy timeout 和单写者事务；只读 API 使用只读连接并绑定 snapshot。迁移用事务和 schema version，失败不得推进版本。测试应真实打开文件、使用独立连接观察提交与回滚，并验证关闭重开后的持久化。

### 关系及关键约束（概念逻辑表名，不宣称已建表）

| 表 | 关键字段与关系 | 约束/目的 |
|---|---|---|
| provider, registry | provider id、registry_key、origin、coordinate_rule、comparator_version | registry (provider,key) 唯一，隔离提供方 |
| package | registry_id、namespace、canonical_name、display_name、kind | provider 自身规范化规则；name 同名不自动归并 |
| version | package_id、scheme、raw_version、comparison_family、nullable normalized_order_key | 稳定保留原始版本/比较规则；不可比较族不混排序 |
| revision | version_id、revision_kind、raw_revision、provider_order、recipe_source | vcpkg port-version/Git，Conan recipe revision 等不是版本字符串附会 |
| variant | revision_id、variant_kind、exact_variant_key、OS/arch/triple/ABI/compiler/configuration、settings/options/raw | exact coordinate 唯一，未知/空/不适用用显式 typed presence，不靠 NULL 默认去重 |
| artifact | variant_id、artifact_kind/key、package_revision、build_number、URL、供应者原始摘要字段、size/availability | 仅存供应字段，不声明人工摘要核验；存在 URL 不等于有权消费 |
| feature, component | revision_id、name、default_state / component type | 保存 feature/default-feature 与 CPS component 名称 |
| dependency_clause, dependency_member | owner record/variant/component/feature、ordinal、role、原始 provider/registry/name/version constraint、condition AST/raw、group/alternative、nullable resolved_package_id | 未解析、歧义、候选、条件未知明确表示，不能把未解析直接视为已解析边 |
| alias_relation | from_package、to_package、scope、kind、provenance、status | 显式等价/替代关系另管理，不自动合并记录 |
| source_checkpoint, raw_document | registry/scope、原始提交/ETag/opaque token、collector/schema version、记录材料 locator、raw 内容/引用、来源与 observed 时间 | 供重放；采集 observed 与 upstream event 时间不同 |
| observation | checkpoint_id、stable record ID、source_document、ordinal、原始和规范化数据 | append-only，保留不可解释语义、来源重复/冲突证据 |
| coverage | checkpoint_id、scope/dimension(current/history/target)、actual range/status/count/failure | partial/blocked/failed 不宣布不存在或全量 |
| snapshot, snapshot_scope, snapshot_record | snapshot(parent_id,state,created,published)、scope checkpoint coverage、effective stable_id→observation+availability/capability/evidence | 同一 snapshot 不混多个未经发布的记录，旧 snapshot 不可变；一个 observation 可以被多个快照引用 |
| change_event | from_snapshot、to_snapshot、stable_id、scope、kind(add/update/remove/yank/withdraw/restore)、evidence | yanked/removed/not-observed/not-supported 区别；partial/failed 不删除未观察旧记录 |
| ingest_run, ingest_page | run/scope、cursor、accepted_page、checkpoint、retry/state | 断点恢复、幂等去重，失败不覆盖上次已接受有效记录 |
| material_authorization | release/variant/artifact、policy状态、授权与可核对来源、作用范围 | 与 metadata capability/availability 分离，未知或未授权时拒绝消费 |
| publication, publication_channel | snapshot_id、manifest、relative shards、created、channel active_snapshot | immutable publication + 单一原子 active 指针, 无 staging 暴露 |
| search_doc / dependency_reverse | snapshot_id、stable_id、name_norm、description、tags、search vector、reverse owner/target | 可重建派生索引，不是事实权威；精确坐标/tie-break 稳定 |

稳定外部 ID 由现有 CX record identity 的可逆/opaque 映射产生，不暴露 DB 自增主键；旧 `cx-index/1`、`cx-package/1`、锁及分片读者仍可用。对于 Conan 保留 recipe revision、package ID、package revision 和 settings/options；vcpkg 保留 scheme 和 port-version；conda channel/subdir/build string/build number 区分同文件变体；BCR yanked reason 与 source/patch 信息分离；Homebrew current formula/cask 不生成未观察历史。同包不同 ABI 不折叠。数据库必须约束所有外键、唯一键和枚举/范围，记录原始 comparator，不默认全局 semver。

### 流水线与事务

`collect` → 规范化 observation + coverage → staging snapshot → 生成 derived search/edges/shards → publication ready → 单一事务发布 active 指针。实际发布操作由授权维护端协调，read API 只读已发布 snapshot；并发发布用 SQLite BEGIN IMMEDIATE 写事务及明确 CAS predecessor，冲突或 SQLITE_BUSY 返回有界错误，失败保留上一快照。读事务开始即绑定 snapshot，后续页面/依赖/详细/分页共享该 snapshot，读单一旧快照时不读正在修改的 staging rows。不同来源的 last-known-good scope 在 partial 时保留，不从缺页推断删除；撤回需真实显式事件或同范围完整观察比对。

索引优先 B-tree(provider,registry,canonical_name)、snapshot/stable_id、version/comparison_family、variant dimensions、reverse(owner/target)、derived FTS。SQLite FTS5 在支持时启用，否则明确有界 fallback；统一 exact/prefix 优先和 deterministic binary tie；服务端与离线投影的排序一致性必须经过实测。 游标使用 keyset(lastSortKey, stableId) + snapshot + normalized filter + order；禁止无界 offset/full table export；查询计划仅在实测资源需要时引入额外优化。对 SQLite 本地增量用实际事务及外键约束，分片原格式继续可由旧客户端读取，版本不兼容时报告而非破坏旧数据。

## 3. HTTP/API 设计

P0 匿名只读 REST `/api/v1`，JSON schema ID `cx-catalog-http/1`，OpenAPI 3.1 与 JSON Schema 2020-12 正式契约和可复制示例，使用实际 CX API/Model typed 实现导出 reference，与现有 catalog CLI 的统一 query core/候选规则共享；不让浏览器拼接任意 SQL/文件路径、不让公开请求触发外部采集。示例字段与 ID 暂为设计，未真实发布。

| 方法和路径 | 功能 / 返回 |
|---|---|
| GET /snapshots/current, /snapshots | 当前已发布 snapshot ID，历史列表与 coverage |
| GET /snapshots/{snapshotId}/manifest | pinned publication manifest 与 stable relative shard references |
| GET /snapshots/{snapshotId}/shards/{shardId} | 已发布且有合法 manifest 引用的 metadata shard（非任意路径）；gzip 与独立 material payload |
| GET /sources, /sources/{sourceId} | provider/registry/scope、coverage/current-history-target counts、last accepted checkpoint 及公开故障 |
| GET /packages | query, provider, registry, target, OS/arch, capability, source/version scheme, status, snapshot, limit, cursor, sort；summary pages |
| GET /packages/{packageId}, /packages/{packageId}/versions | exact identity/package data/version/revision/variants, nullable/incomparable status |
| GET /releases/{releaseId}, /releases/{releaseId}/variants, /releases/{releaseId}/artifacts | 精确坐标、目标及 capability、材料是否可消费/授权/来源，不代为下载 |
| GET /releases/{releaseId}/dependencies, /packages/{packageId}/dependents | direct role+conditional clauses；可选 bounded depth/maxNodes，仅在请求给定 target/context 后评估 |
| GET /releases/{releaseId}/exports, /releases/{releaseId}/provenance | 公共 metadata/CPS capabilities, original provider checkpoint 与 locator |
| GET /facets, /suggestions | 同一 pinned filter/snapshot，候选计数/建议、稳定排序 |
| GET /snapshots/{snapshotId}/diff?from=... | scoped immutable added/changed/removed/withdrawn/restored and evidence |
| GET /status, /openapi.json | 公开服务和来源健康状态、实际 OpenAPI contract |
| P1 POST /resolve-preview | 仅有界只读候选解析：explicit target/config/features/constraints，复用本地 resolver；不安装/下载/修改锁 |
| P2 private ingest/publish/account namespace | 独立认证和权限、审批、事务/audit/rollback；不列为公开匿名 API |

请求首次缺 snapshot 时在事务内固定当前 active，并返回 effective snapshot；所有后续页面/游标带该 ID。snapshot 被保留可访问时不随新发布改变；已经不能访问的快照返回 410 与明确恢复入口，绝不静默切 active。opaque cursor 绑定 snapshot、normalized query/filter/order、last key；默认 limit25、最大100（预算实测后可调整，契约先固定），非法长度/不匹配明确报错。递归查询另有深度、节点、边、时间与结果体预算；返回 truncated/partial 区别及已遍历范围。省略和 unknown 与 false 不能混淆；same-name 多源返回多项，不自动合并。包详情 HTTP 不是 release identity 的替代。

响应统一 envelope `format,snapshotId,coverage,items/pagination,warnings,provenance,capability`；不知值 explicit null/unknown；版本或候选关系不可比较时 typed unknown，不用空列表假装没有。HTTP 200 partial 可用数据附 coverage + warnings；不伪装完整。错误采用 RFC 9457 problem+json (type/title/status/detail/instance 与稳定 CX code、fieldPath、snapshotId)。400 非法 query/cursor，404 确切 ID 不存在于所选完整已知范围（未知覆盖标明 unknown），409 游标条件或 snapshot conflict，410 已退役快照，422 不支持约束/目标，429 限流及 Retry-After，503 当前依赖不可用。不可变 URL 使用 ETag/conditional304/Cache-Control、current short TTL/revalidate；服务端自身事实无需新哈希核验，ETag 采用 snapshot 版本标识等稳定 token，不把它冒称完整性验证。所有缓存按 snapshot/filter/view 及授权范围隔离。

公开 API 不暴露私有 raw 记录、凭据、机器路径、用户敏感信息，不接受任意外部 URL 采集、命令或构建。输入域和结果预算、绑定查询参数、只读 DB 权限、CORS 明确范围、请求取消、速率限制与结构化日志阻止公开读影响采集。账户/发布/撤回 P2 只允许经授权的受控操作；不把上游记录误作 CX 原生发布或允许未经授权 re-host 材料。

## 4. 实施及实际验收节奏

- P0 数据层：01B 先编写 schema/migration/normalization/transactions + unit/instrumentation/draft，实际本地 canonical SQLite 文件（非 mock）、多连接事务和原离线 SQLite 迁移/同一 fixture 查询。01.19–23 只需明确首批真实或固定合法资料，不等待所有上游全量；站点要显示 partial。
- P0 API：32A 真实服务运行时/只读事务，32B typed models/OpenAPI、本地实际 HTTP probes；01A 确保现有 CLI 的 snapshot/锁不变，API/CLI/SQLite 同一数据和来源语义。DB 不可用、schema error、边界/取消/断点需正常类别。
- P0 页面：05B 页面设计、组件/适用浏览器 tests、05A 中英文帮助与 API 参考。可先用明示为 test fixture 的数据开发，但只能使用真实本地 API/真实 DB 的端到端执行来勾选；测试页面搜索→包→版本/变体→依赖→来源/快照、无证据禁用安装命令、partial 与 404 区分，键盘/移动端/深链与 URL state。
- P1：01B 快照 history/diff/coverage、真实分片导出/离线 SQLite parity；32B bounded resolve-preview 后置于 resolver 支持，测试旧锁不变和 target-specific candidate；05B 页面快照切换/历史/依赖图中 unresolved/截断提示和表替代。
- P2：受控本地账号与维护端审核/原生发布、删除/撤回、权限边界和可恢复原子操作；实际外部部署、管理员写入或公开发布需明确授权。先功能，后依据实际查询压力与页面数据优化。

共同验收固定至少两个真实可复放 snapshot、同名跨 provider、同版本不同 revision/ABI/conda subdir、vcpkg 不可比 scheme、Conan revision、conditional feature/role、未知约束、metadata-only、withdraw/restored、partial/failed、跨 snapshot cursor 重放、缺材料/无权限、DB 事务中断后 active 保留。真实 local backend 从同一发布导出 SQLite，经真实 CX CLI、HTTP、桌面和移动浏览器对照 exact IDs/版本/coverage/source 和状态；独立 instrumentation 从实际 HTTP statuses/snapshot/cursor、查询行数、事务先后、页面操作与 CLI 锁不修改收集，而非 mock 报告。01B/01A/32A/32B/05A/05B 各自功能及测试源、实际运行和草稿先齐再勾选，04B 维护真实 CX 项目 CI。历史测试只覆盖其已完成范围。

## 5. 一手资料

- Cargo [Registry Index](https://doc.rust-lang.org/cargo/reference/registry-index.html) / [Registry Web API](https://doc.rust-lang.org/cargo/reference/registry-web-api.html)：目录与载荷/API 分离，版本化、稀疏访问与错误。
- [npm 官方包搜索](https://docs.npmjs.com/searching-for-and-choosing-packages-to-download/)、[npm README 页面说明](https://docs.npmjs.com/about-package-readme-files/)、[crates.io 首页](https://crates.io/)、[Rust 官方 crates.io development update](https://blog.rust-lang.org/2026/07/13/crates-io-development-update/)、[crates.io 数据服务/前后端架构](https://github.com/rust-lang/crates.io/blob/main/docs/ARCHITECTURE.md)、[Cargo 搜索](https://doc.rust-lang.org/cargo/commands/cargo-search.html)：UI 信息层次与真实CLI工作流的主要对照，非逐像素复制。
- [PyPI Index API](https://docs.pypi.org/api/index-api/)、[npm registry package metadata](https://github.com/npm/registry/blob/main/docs/responses/package-metadata.md)：最小/完整元数据与版本记录；不复制其排序规则。
- [vcpkg versioning](https://learn.microsoft.com/en-us/vcpkg/users/versioning)、[Conan revisions](https://docs.conan.io/2/tutorial/versioning/revisions.html)、[conda package spec](https://docs.conda.io/projects/conda/en/latest/user-guide/concepts/pkg-specs.html)、[conda index](https://docs.conda.io/projects/conda-build/en/stable/concepts/generating-index.html)、[Bazel registry](https://bazel.build/versions/7.7.0/external/registry)、[Homebrew Formula API](https://formulae.brew.sh/docs/api/)：提供方差异、版本/修订/变体和覆盖。
- [SQLite WAL](https://sqlite.org/wal.html)、[SQLite transactions](https://sqlite.org/lang_transaction.html)、[SQLite foreign keys](https://sqlite.org/foreignkeys.html)、[SQLite FTS5](https://sqlite.org/fts5.html)：事务与本地索引。
- [OpenAPI 3.1.1](https://spec.openapis.org/oas/v3.1.1.html)、[RFC 9457](https://www.rfc-editor.org/rfc/rfc9457.html)、[WCAG 2.2](https://www.w3.org/TR/WCAG22/)：可发现/类型化协议、问题报告、可访问性。

### P0 独立网站本地 fixture 首屏与检索增量

新增 cx-index/web/ 独立静态 HTML/CSS/ES module，采用 CX 品牌、npm/crates.io 式紧凑顶部导航、搜索优先首页、竖向来源区分结果及筛选栏。首版所有五条记录均为明确标注的合成 UI fixture（包含同名 fmt 的两个独立 provider），没有后端或实际索引/API 接入；不展示未经证实的真实统计或安装入口。结果 URL 固定 fixture snapshot；区分空结果、非法筛选/不可用快照以及 partial 覆盖，目标 unknown 不冒称支持。原生表单键盘提交、斜杠搜索焦点、可跳转主内容、可见 focus、移动窄宽样式及无 JS 文本预览已写入。首版无外部依赖安装/请求；node --test tests/*.test.mjs 是 fixture 查询/静态语义测试，非浏览器布局/无障碍审计或真实数据库验收。正式路由、包详情、双语、API 与真实数据绑定仍按 01.26–01.29 推进，不部署。参考官方 npm README 展示与包检索 https://docs.npmjs.com/about-package-readme-files/ 及 crates.io 前端架构 https://github.com/rust-lang/crates.io/blob/main/docs/ARCHITECTURE.md 。

另附既有系统 Chromium / Python Playwright 的可选 loopback 浏览器 fixture，检查真实键盘焦点/提交、来源同名结果、筛选和历史回退、空/错误状态、显式恢复、320px 横向溢出及外部请求为零。只连接临时本机 fixture，不安装依赖、不关闭浏览器 sandbox；若环境不支持则保留待验。

实际本地 Node v24 fixture 查询与静态语义测试 5/5 exit 0：同名来源不合并、明确 unknown 目标/撤回状态过滤、空/不可用快照区别、URL 固定 snapshot 往返、搜索标签及 noindex/no-JS 预览。可选 loopback 浏览器测试实际尝试启动受阻（系统 /usr/bin/chromium 启动脚本指向不存在的 /usr/lib/chromium/chromium，Playwright 默认浏览器亦未安装）；未安装浏览器或绕过 sandbox，故真实浏览器响应式/键盘/无障碍验收仍待环境。仅本地合成 UI fixture，非后端/API/真实索引或部署结果。

### P0 包详情本地 fixture 增量

包名链接进入明确固定 snapshot 与来源身份的详情 query route，npm 风格 README/元数据双栏与 crates.io 风格 versions、variants、features、dependencies、provenance 六个可深链接 section。窄屏单栏，原生导航链接标记当前页面，表头标注 scope，README 仅纯文本，不执行/加载上游内容。版本 withdrawn、ABI unknown、依赖 unresolved、未观察与空列表分别呈现。同名 fmt 的独立来源 revision/target 始终不合并；非法 route/snapshot 与 partial 中未观察记录分别解释；全部安装不可用，无伪造证据。参考 https://docs.npmjs.com/about-package-readme-files/ 和 https://blog.rust-lang.org/2026/07/13/crates-io-development-update/ 。Node 语义与模型测试不等同真实浏览器、实际数据库/API、正式 SSR 路由或部署验收。

实际 Node fixture tests 9/9 exit 0（新增详情 4/4、原搜索/静态 5/5）：来源/修订区分、固定快照与 section URL 往返、非法及 unobserved 区分、历史/未知/空/未解析数据、纯文本渲染及语义标记源码断言。未启动浏览器；真实移动端/键盘/ARIA 运行表现、DB/API 集成仍待验。

### P1 快照历史/来源覆盖 shared-input fixture

新增独立 Snapshots 导航和固定 input-S1/input-S2 的深链接，不改原首页/包详情 source-qualified route。直接读取仓库同源 cx-index/fixtures/snapshot-cursor-contract.json，不重复编造快照；用可访问表格列记录 ID、coordinate、revision、ABI、来源、checkpoint 和 coverage；缺少 history/target coverage 保持 unknown。该共享文档是输入 fixture，不是实际发布或 HTTP envelope；与 CX-Index 的 API OpenAPI Snapshot/Coverage/SourceCoverage 字段语义对齐，绝不伪造发布时间、查询真实 DB、求解依赖或推测撤回。上限为16 fixture snapshots/每快照100记录/256来源，超范围明确错误。旧异步加载通过 request token 不覆盖当前视图；仅同源本地 fixture，可用 cx-index 根静态服务。真实 DB/API、浏览器/键盘、关系图及发布快照 history/diff 仍待验。参考仓库 cx-index/api/openapi.json、https://doc.rust-lang.org/cargo/reference/registry-index.html 和 https://www.w3.org/TR/WCAG22/ 。

实际 Node targeted history tests 2/2 exit 0；从共享原始 JSON 实际观察 S1 3记录/3来源和 S2 4记录/4来源，C 同坐标 r1→r2、ABI abi-one→abi-two，旧快照仍独立，未知/history/target 与 partial 保留；不存在 snapshot、错误 format 和超预算明确拒绝。非真实发布/HTTP/SQLite/浏览器验收。

### P1 依赖/被依赖关系有界 fixture

共享快照输入没有真实非空依赖边，故独立 synthetic-relationship-test fixture 明确标记，仅展示人工测试关系而非生产事实；从现有 detail dependencies 页面在固定 snapshot 中按显式目标 ID 双向投影，来源相同名称仍不合并，role/condition/unknown/unresolved 保留，最多4层/50边（默认2层/12边）。已访问节点防重复扩展，边 ID 去重，depth/edge 截断独立于 partial coverage，缺边不推断无依赖。列表层次关系图与同一结果的可聚焦滚动语义表格，显示原 observation source ID，fixture checkpoint 缺失保留 unknown，不伪造 URL 或下载/安装证据。参考仓库 cx-index/api/openapi.json 的 DependencyObservation/DependencyPage/Provenance 字段语义及 https://www.w3.org/TR/WCAG22/ 。真实 API、数据库、解析器、浏览器/键盘与正式 SVG/交互图仍待验。

实际 targeted Node 3/3 exit 0，保留原 catalog fixture 直接依赖表并区分新增独立关系测试；观测出边3/入边2、扩展2、unknown1/unresolved1，depth/row 均独立截断，循环只扩展2节点；原表和可聚焦命名滚动替代的源码断言通过。非真实浏览器、DB/API 或 resolver 测试。

### P0 API current snapshot 前端接线（依赖解锁前）

显式 ?mode=api 只向同源 /api/v1/snapshots/current GET，不执行其他 route；默认仍是标注 fixture，可明确切换，不自动 fallback。依照仓库 cx-index/api/openapi.json CurrentSnapshot/Coverage/SourceCoverage/Warning，检查字段、类型、枚举、上限、snapshotId 一致和重复 coverage 内容一致，保留 null、unknown、0、partial；显示实际响应字段与 warnings，无伪造发布时间/统计或包数据，失败清除旧内容，旧请求 cancellation/token，不用跨源重定向。未发 conditional 请求，304 无既有缓存可用时明确失败。当前用 Node 注入 transport 验收本地契约，不等同 SQLite/HTTP/浏览器。其他 routes 待服务依赖，真实端到端仍未验收。

实际 targeted Node transport-injected tests 3/3 exit 0：观察单次 GET 的目标/方法/credentials/redirect，partial/unknown/0、严格内外 snapshot 和 coverage 一致、重复 ID/漏字段/错误枚举拒绝；明确 304/404/410/503、media/JSON/contract/cancellation 错误，未触发任何实际 HTTP 请求或 fixture fallback。真实已链接 SQLite API 与浏览器待验。

### P0 API 包检索前端接线（依赖解锁前）

采用 cx-index/api/openapi.json PackagePage/PackageSummary/Pagination 及 API README 的 SQLite 01.28 实际 source contract。仅在 validated CurrentSnapshot 后启用 package form，显式 pin 当前 snapshot，literal query/source provider/registry/sort，默认25；下一页用原提交参数和 opaque nextCursor，不受未提交编辑影响；换 snapshot/刷新清空旧 cursor，旧异步 token 取消，400/409/410/422/503 等失败不换快照或 fallback fixture。严格 response identity、坐标、coverage、null、limit、去重及重复 cursor 拒绝，同名不合并；未完成 target/capability/release detail 不暴露虚构结果，无安装承诺。Node injected transport tests 仅验证接线契约与观测，真实 native SQLite/HTTP/Browser 与 URL history 仍待验。

实际 Node injected tests 3/3 exit0：连续两次 transport call 同 pin S1，第一 A/B 同名独立来源，第二 C，literal query 和 opaque cursor 原样保留，终页不生成下一页；wrong snapshot/重复 ID/超 limit/重复 cursor/unsupported 输入拒绝；400/409/410/422/503 每失败恰一次调用无 current/fixture fallback。没有实际 HTTP 请求，仍待 SQLite reader 链接与浏览器。

### P0 API 包详情前端接线（依赖解锁前）

API search 结果链接进入固定 snapshot/packageId 的 query route，同源 GET /api/v1/packages/{packageId}?snapshot=...，opaque ID 单 segment 百分号编码，不依名称或 row number；严格依据 OpenAPI PackageDetail/PackageSummary 验证外层 pin、内层 ID、coverage/warnings/null description。422 unknown scope、404 known scope absence、410 unavailable snapshot 分别提示，失败不查询 current/切换 fixture，retry 保持 pin；取消旧请求并清旧内容。仅呈现 package summary，release/ABI/license/dependencies/installability 尚无该 route 证据，不伪造。Node injected transport 不等于真实 SQLite/HTTP/browser，原 fixture route 不变。

已对齐实际 cbb0638 源码 src/catalog_http_local.cpp、src/catalog_http_sqlite_data.cpp、tests/catalog_http_sqlite_detail.cpp：原生路径 encodes 既有百分号，UTF-8 byte limit/control 字符拒绝；404 还可能是 snapshot-not-found，不能仅凭 status 断言包不存在。仅匹配所选 snapshot 的 problem+json status/code（package-not-observed / package-coverage-unknown / snapshot-not-found）赋予具体含义；其它保留通用错误。实际 backend 尚未链接。

实际 Node v2 injected 4/4 exit0：一个固定 pin 的 detail request、含已有 %2F / ? # 的 opaque ID 正确单次编码；错误/越界/控制字符/重复 identity 拒绝；404/422/410/503 各一次调用，不 fallback，两个同为404 的 backend problem code 与422 coverage unknown 正确区分。未运行真实 HTTP 或 SQLite。

### P0 API release list 前端接线

按 8a3067c 实际 route 与 tests/catalog_http_sqlite_releases.cpp（OpenAPI 一致），GET /api/v1/packages/{packageId}/versions 而非 /releases alias；validated package summary 后用原 pin/id 请求，limit25、opaque cursor 固定条件。严格 ReleasePage/Release/ReleaseCoordinate/Capability/Availability/Provenance，保留服务原始 stable release identity order（非版本排序），展示 version/revision/variant/unknown/null、capability、availability、yanked、source/checkpoint/locator 纯文本；可聚焦滚动语义表。错误、旧请求 abort/token，无 snapshot substitution/fixture fallback；未支持 target filter、installability、release detail 不推断。Node injected transport 测试非真实 DB/HTTP/browser。

实际 Node transport-injected release tests 3/3 exit0：同 pin/id 第一页 C-r0-unknown/C-r1 → 第二页 C-r1-variant，null 与 ABI 保留、版本不重排，含百分号 package ID 单次编码；错误 snapshot/package/duplicate release/capability/cursor/unsupported sort 拒绝；400/409/422/404/503 各一次请求，无 fallback。app module syntax exit0。未运行真实 HTTP/browser。

### P0 API ReleaseDetail 与真实响应边界 replay

按 965b5e7 实际 src/catalog_http_local.cpp / tests/catalog_http_sqlite_release_detail.cpp，实现 /api/v1/releases/{releaseId}?snapshot=...（raw stable ID 单 segment 编码），来自 versions 记录的 expected packageId 仅客户端核对，非额外 query；严格 ReleaseDetail 与 pin/release/owning package identity，render metadata/variant/provenance，不呈现 artifact payload 或安装。release-not-observed / release-coverage-unknown / snapshot-not-found 以匹配 pin 的 problem code 区分，取消旧请求、不 fallback。另提供 opt-in Node cross-layer contract test，CX_INDEX_NATIVE_EVIDENCE_ROOT 指向 CLI lane 实际 C++ App/TestClient/reader 输出的原始 JSON lines（不生成 mock 内容），Current A/B fixture 与 S1 包链本来独立，明确不谎称 shared pin；S1 page→detail→versions→release detail 检查 exact 身份/response row 同一。真实 response boundary replay，不是新 HTTP socket/browser 端到端。

实际 Node 3/3 exit0、app syntax exit0。独立 native JSON boundary replay 使用未修改的 CLI lane actual stdout：Current A 独立；S1 package pages 2+1→fixture-c percent-encoded canonical package ID→exact PackageSummary→release pages 2+1→C-r1 release detail exact item equality；实际含 slash/% 的 C-variant/explicit%id 记录也通过 contract/path encoding。额外 injected route/error test 通过。原始五个 JSONL 文件独立打包保留，不混淆不同 fixture、不据此声称真实 HTTP/browser。

### P0 API direct DependencyPage

按 f606e85 实际 /api/v1/releases/{releaseId}/dependencies、OpenAPI DependencyObservation 和 tests/catalog_http_sqlite_dependencies.cpp。validated pinned ReleaseDetail 后只读 direct source assertions，role 支持真实 build/host/target/run/test/optional/unknown，cursor 保持 pin/owner/role/limit；真实 raw group/clause/member、condition、source/checkpoint、asserted target state/ID 与 unresolved/null 独立列，consumptionAllowed=false 强约束。未知/空依赖同样呈现 dependency-coverage-unknown warnings，不推断无依赖或已解析。可聚焦滚动语义表，取消旧请求、无 fixture fallback、无 reverse/recursive resolver 或安装承诺。Node injected transport 及 opt-in unmodified native dependency JSONL boundary replay，非 HTTP/socket/browser E2E。

实际 Node 3/3 exit0、app syntax0。原始 native C++ JSONL replay S1 两页 2+1 条、host filter 原样2、group any/unresolved null 保留，下一页 run unresolved true；S2 0 rows 明示 dependency-coverage-unknown。Injected 400/409/422/404/503 同 pin 一次请求，不 fallback；原始 native response 文件另持久。非 HTTP/browser。

### P0 API reverse DependentPage

依据 f79b382 实际 /api/v1/packages/{packageId}/dependents 与 tests/catalog_http_sqlite_dependents.cpp，validated pinned PackageDetail 后展示 source-asserted dependent observation，依赖角色与 opaque cursor 固定 snapshot/target/role/limit。响应必须含 explicit-coordinate raw.sourceTargetPackageId 等于被查询 canonical ID，不以同名匹配推断关系；ownerReleaseId 与 asserted target 独立列，未知/null、condition/group/source/checkpoint 保留，消费许可 false。空列表与 dependency-coverage-unknown warning 不证明没有被依赖。原生键盘可聚焦滚动语义表源码、无 synthetic fallback/解析/安装承诺，旧请求取消。Node injected transport + opt-in 原始 native reverse JSONL boundary replay，非 HTTP/socket/browser。

实际 Node 3/3 exit0、app syntax0；未修改 native actual JSONL replay：S1 canonical fixture-b target 的 A-r1→C-r1 两页 owner，host 1，sourceTargetPackageId exact，unresolved null；另一同名 canonical fixture-c 由原包查询响应取得，S2 empty0 warning dependency-coverage-unknown。Injected invalid target/owner/state/consumption/route/错误状态拒绝，无 fallback。原始 replay 输入持久，非 HTTP/browser。

### P0 API SourcePage/SourceDetail

按 3ea2c16 实际 /api/v1/sources 与 /sources/{sourceId}、OpenAPI Source/Coverage/Provenance：validated current 后固定 pin 分页 opaque cursor；sourceId 独立于 provider/registry，同提供方不同 scope 不合并。严格 envelope/item/provenance identity 和 item 与 coverage.sources 一致，current/history/target、requested/actual scope、nullable count/checkpoint/locator 保留。blocked 不冒称完整；明确 declared-sources-only、404 source-not-declared 与 snapshot-not-found 分开（匹配 problem pin），retry 不换 snapshot、取消旧请求、不 fallback fixture。可聚焦滚动语义表，精确 source 深链。Node injected + actual native JSONL replay，不是 HTTP/browser。

实际 Node 3/3 exit0、app syntax0；原始 native source JSONL replay S1 2+2 distinct scope、S2 5，同 provider/registry blocked source 与 active ID 保持独立，blocked-1 checkpoint 在新快照保留，source detail/item exact；注入 blocked/null/不一致 coverage 及 404 两 code no-fallback 通过。原始 native response 持久，真实 HTTP/browser 仍未验收。

### P0 API SnapshotPage 与明确 pin transition

按最新341b912 实际 /api/v1/snapshots、OpenAPI SnapshotPage、tests/catalog_http_sqlite_snapshots.cpp 的 parent chain 顺序。validated CurrentSnapshot 后显式 pin 读取历史页，不按时间/版本排序，不展示 staging/其他 channel；opaque cursor 固定 pin/limit，第一条必须等于选中 pin 且 coverage 一致。点击历史行导航 ?mode=api&snapshot=ID，读取固定 /snapshots 记录而非 current，历史 pin 失败/无效不自动 fallback；搜索/source 使用该 pin，显式返回 current。每次切换/刷新取消旧 history/current/package/source 异步请求并清 cursor，existing token 防迟到覆盖。表格仅源返回 coverage/publishedAt/ID，声明 scope only；无实际 browser claim。Node injected + archivable 原始 native Snapshot JSONL replay（实际 current-agreement S3 与 S3/S2/S1 同 fixture；之前独立 A/B 非同链）。

实际 Node 3/3 exit0、app syntax0；原 native archive unchanged JSONL replay current=S3 与首行一致，S3 2+1 parent chain S3→S2→S1（explicit S2→S1），unpublished-ready/foreign channel 原生404；独立 injected pin route 只读 /snapshots，非法/404 不退回 current，opaque cursor 保留。历史 link 为正常页面导航，popstate/refresh 源码 abort/token；未声称真实 browser race 或 socket pass。
