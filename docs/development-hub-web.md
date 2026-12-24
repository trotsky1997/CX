# 本机 Development Hub 看板与 API

`tools/dev_hub_web.py` 使用 Python 标准库提供本机网页。它只调用固定的短 CLI，
调度和 provider 生命周期由主 hub 管理。Python 是维护工具依赖，不是 CX 运行时依赖。

```powershell
python tools/dev_hub_web.py --state-dir C:/path/to/dev-army-state --port 8765
```

打开启动 JSON 中的 `url`。首次 GET `/` 设置本机 HttpOnly、SameSite=Strict cookie；
页面 JavaScript 不接触 token。`--bind` 只接受 `127.0.0.1` 或 `::1`，`--port 0`
可由操作系统选择端口。此命令前台保持运行，主项目可在外层提供隐藏的 detached start。
不会启动、安装或登录任何外部 agent。

可用 `--hub-cli` 和 `--python` 指定主工具及解释器。项目观察使用独立的
`--projects-cli`，默认同目录的 `dev_hub_projects.py`；只调用 `status` 读取缓存，
不在 HTTP 路径调用 Git、网络或 refresh。后台刷新由项目追踪工具管理。

页面每两秒独立读取任务状态、增量事件与项目缓存。一个服务暂不可用时，其余面板仍会更新。
看板提供 roadmap 标签筛选、provider 容量、heartbeat、blocked reason、日志和 artifact 路径、
待验收任务、JSON task 创建、accept/reject、调度启停及 GC 预览。事件使用 cursor 增量拉取，
不刷新整个页面。项目进度从真实观察缓存呈现，包括 source revision、每条 roadmap 和
deferred 标记。Checklist 完成数与 job 的 accepted 状态分开，也不隐含依赖关系。

## 固定 HTTP 接口

所有 API 都需要认证。成功返回 `{"ok":true,"data":...}`；失败统一返回
`{"ok":false,"error":{"code":"...","message":"..."}}` 并使用对应 HTTP 状态。

| 路由 | 固定后端操作 |
| --- | --- |
| GET `/api/status` | `dev_hub.py --state-dir STATE status` |
| GET `/api/events?after=N` | `events --after N` |
| GET `/api/projects` | `dev_hub_projects.py --state-dir STATE status` |
| POST `/api/tasks`，task spec object | `enqueue --file OWNED_TEMP_SPEC` |
| POST `/api/reviews`，`id/decision/reason` | `review ID --decision accept\|reject --reason TEXT` |
| POST `/api/scheduler/start`，`{}` | `start` |
| POST `/api/scheduler/stop`，`{}` | `stop` |
| POST `/api/gc/plan`，`{}` | `gc plan` |
| POST `/api/gc/apply`，`plan_id` | `gc apply OWNED_PLAN_FILE` |

`CliBackend` 也可由测试注入 callable `(operation, payload)`。命令通过精确 argv 数组、
`shell=False` 执行，不接受任意 CLI verb 或用户提供的 executable。输入 spec 使用私有临时文件，
调用后移除。stdout/stderr 用临时文件承接，响应上限 1 MiB，默认 5 秒 deadline。
超时时仅终止本次自己创建的短 CLI process，不操作保存的任意 PID。exit 0 但没有合法 JSON
仍是失败；后端 stderr、原始异常、prompt 和完整 argv 不输出到网页。

## 本机安全边界

- Host 必须精确匹配绑定地址和实际端口。跨 Origin、跨站 fetch 与 CORS preflight 被拒绝。
  浏览器顶层导航可打开固定根页面壳；该例外不允许静态 fetch 或 API 访问。
- API 可使用 state 目录 `web-token` 中的随机 Bearer token，或根页面设置的 HttpOnly cookie。
  Cookie 认证的 POST 还必须带精确的本机 Origin。token 不出现在 HTML、JS、日志或 URL 中。
- JSON body 上限 256 KiB，仅接受明确的 Content-Length 和 application/json，不处理 chunked body。
- 只服务三个固定静态资源，没有任意文件下载、路径浏览或日志文件读取路由。
- GC apply 只接受本页面创建并保存在 `STATE/web/plans` 的方案标识或对应 owned planfile。
  不接受任意本机路径。真正删除及过期方案/保护验证仍由 GC 工具负责。
- 前端使用 `textContent`、DOM 元素及固定属性呈现任务和项目数据，不使用 HTML 字符串插入。
  页面设有 CSP、frame-ancestors、nosniff 和 no-referrer。
- HTTP 访问日志不记录请求行或 query；API 移除常见 credential、prompt、argv、nonce 字段。
  Provider 日志仍由主 hub 保存在本机，网页仅显示路径。

自动回收由独立的 `dev_hub_housekeeping.py` 管理。默认每 300 秒规划一次，保留期为
86400 秒；默认只规划，`configure --auto-apply` 明确启用自动应用。规划只读，不占用
派发或状态变更锁；真正应用仍要取得状态锁，重新核对当时的注册与完整计划。

```powershell
python tools/dev_hub_housekeeping.py --state-dir STATE configure --hub-cli tools/dev_hub.py --auto-apply
python tools/dev_hub_housekeeping.py --state-dir STATE start
python tools/dev_hub_housekeeping.py --state-dir STATE status
```

后台 worker 保留每轮日志、方案、应用结果和收据；锁忙记录为 skipped，部分回收保留
真实 residual。`stop` 合作式停止，等待当前周期完成。项目观察也可独立后台启动：

```powershell
python tools/dev_hub_projects.py --state-dir STATE add --id cx --root C:/path/to/CX --title CX
python tools/dev_hub_projects.py --state-dir STATE start --git C:/path/to/git.exe
```

本机版本保留明确验收，运行中的任务不会因暂停派发而终止。Windows 状态目录由当前用户控制。

## 复验

```powershell
python -I tests/dev_hub_web.py
```

测试启动真实 loopback HTTP server 并注入 mock backend，覆盖 Host/Origin/auth、cookie、
bad JSON/body limit、固定路由、事件 cursor、项目缓存、GC owned-plan、XSS text-only 渲染、
并发请求、固定 CLI argv、deadline 和 exit-0-empty-output。不会调用外部 agent、删除真实文件
或构建 CX/CXC。主 hub 和 GC CLI 的最终 schema 可在固定 adapter 层独立调整。
