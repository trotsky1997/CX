# 在第二个 Linux 工作区执行构建

`cx remote` 和 `cx worker` 通过标准输入和输出交换一份 JSON 请求和一份 JSON 响应。连接程序由操作者指定。工作端使用已配置的独立检出目录和本地工具链，不从请求下载或解包源代码，不接受自定义命令。

## 在一台机器上试用

需要 Linux、bubblewrap、GNU timeout 和可以运行的 CX。示例在临时目录中创建项目，两个目录使用同一份源码和锁文件。

```bash
set -eu
base=$(mktemp -d)
cd "$base"
cx new hello
cd hello
cx pkg fetch --dev
cp -a . ../worker
cat > "$base/transport" <<'SH'
#!/bin/sh
set -eu
cd "$(dirname "$0")/worker"
exec cx worker --json --allow-build --allow-tests --allow-artifacts -j 2
SH
chmod 700 "$base/transport"
cx remote check --dry-run --json
cx remote check --via "$base/transport" --json
cx remote build --via "$base/transport" --out "$base/programs" --json
cx remote build --via "$base/transport" --json
```

本地测试应确保 `cx` 作为可执行文件在 `PATH` 中，Shell 函数和别名不会继承到传输脚本中。工作端返回已核对的产物大小与 SHA-256。只有请求 `--out` 且工作端指定 `--allow-artifacts` 才会传输文件内容。总大小限制为 8 MiB，目标目录须不存在。接收端不会运行返回的程序。建议先核对工作端身份、工具链和发布策略再授权执行。

## 配置远程机器

先部署相同版本的 CX、目标 SDK 和一份受控的工作区。由工作端管理员预取并核验相应选择的依赖，例如 `cx pkg fetch --locked --offline --dev`。远程账户应限制在该工作区，使用独立的构建用户并限定 CPU、内存和磁盘配额。连接、身份验证、访问控制和传输保密性由外层传输负责。摘要用于绑定请求与结果，不能替代对工作端身份的验证。

工作端管理员可预置一个固定入口 `cx-worker`。以下示例面向一组已获准构建该项目的同事。

```sh
#!/bin/sh
set -eu
cd /srv/build/hello
exec /opt/cx/bin/cx worker --json --allow-build --timeout 180 -j 4
```

客户端传输程序可以委托给已经配置了主机密钥验证的 SSH。把该脚本的绝对路径传给 `--via`。示例中的主机别名和工作目录需要对应实际部署。

```sh
#!/bin/sh
exec ssh -T -o BatchMode=yes -o StrictHostKeyChecking=yes team-builder cx-worker
```

## 权限、缓存与范围

| 能力 | 工作端授权 | 客户端选择 |
|---|---|---|
| 语法检查与构建 | `--allow-build` | `remote check` 或 `remote build` |
| 运行测试 | 再加 `--allow-tests` | `remote test` |
| 执行清单生成器 | 再加 `--allow-tools` | 对本次请求显式加 `--allow-tools` |
| 返回应用产物 | 再加 `--allow-artifacts` | `remote build --out 新目录` |

工作端每次只处理一个 `cx-remote-request/1`。请求包含输入摘要、锁文件摘要、目标和命令设置。`--dry-run --json` 可在传输前审阅。工作端验证输入一致后，才运行 `--offline --locked` 动作。执行视图仅挂载系统工具、受选源码、临时目录和独立的 `.cx/worker/` 状态，子任务隔离网络。工作端自己的编译缓存可以跨请求复用，客户端不会导入工作端的 SQLite 数据库。

当前工作端执行本机目标。使用 `--target` 时需选用对应架构的工作端。工作区摘要不包含隐藏文件、`build/`、`out/`、`target/` 或 `node_modules/`。它们也不会出现在执行视图中。输入总量上限 512 MiB、80,000 个文件，不接受符号链接。项目所需文件应放在纳入摘要的目录中。仅在已审阅的受控检出目录启用工作端，不要将凭据放进工程。工作端不会将项目发给客户端，但生成程序和测试仍可能读取工程数据。

成功及已执行的失败都返回 `cx-remote-result/1`，包括请求摘要、执行状态、工作端身份信息、编译／缓存计数或测试摘要。默认不回传诊断原文和测试日志。无权限、锁不匹配或输入改变时返回非零结果。连接超时和截断结果不会发布产物。客户端与工作端使用各自的 `--timeout`，客户端默认 210 秒，工作端默认 180 秒。
