# 将上游全量包元数据引入 cx-index

本设计跟踪于 [roadmap 01.19–01.23](../ROADMAP.md)，尚未实现。目标是让 cx-index 同时提供 CX 原生发布与各上游包管理器的完整目录视图，供搜索、详情、版本选择、依赖解析及离线查询使用。它是统一索引，实际消费仍按来源与材料能力判断。

## 采集与覆盖

纳入 vcpkg、BCR、xmake-repo、Conan Center 及登记的远端、Homebrew/Linuxbrew、conda-forge、WinGet、Chocolatey、Scoop，以及符合约定的 Git 注册表和独立库。每个采集源以确定的 Git 提交或发布快照为边界，分别报告包名、版本、修订、构建变体及平台的覆盖。当前目录全量与历史版本全量分别验收；上游已删除、未公开或不可枚举的记录不能被推断出来。

- Git 注册表批量读取固定提交中的目录、版本数据库和配方；历史导入按来源支持的版本记录或可取得的 Git 历史进行，保留每条记录的来源身份。
- Homebrew 的 [Formula API](https://formulae.brew.sh/docs/api/) 提供当前全部 core formula 与 cask 元数据；当前目录 API 本身不证明全部历史版本已经收录。
- conda-forge 按 channel/subdir 读取 repodata，覆盖所声明的平台和 noarch。较小的 `current_repodata.json` 是筛选后的数据，不能作为全部版本索引，见 [Conda 索引说明](https://docs.conda.io/projects/conda-build/en/24.5.x/concepts/generating-index.html)。采用分片或增量资料时仍须核对其快照及覆盖语义。
- WinGet 使用社区仓库中的 [版本化清单](https://github.com/microsoft/winget-pkgs/blob/master/doc/manifest/README.md)；Scoop 等以 bucket 当前清单和可取得的历史记录分别建索引。
- Chocolatey 的[官方 API 文档](https://docs.chocolatey.org/en-us/community-repository/api/)规定一次查询及其分页最多返回 10,000 项，定期取得完整列表需联系上游。全量导入采用可用的官方批量源或导出约定；无法取得时报告 partial/blocked，不把分页截断结果报告为完整。

## cx-index 中的统一记录

沿用 [统一包记录](registries.md)和 `cx-package/1` 的约定，扩展 cx-index 的清单与 Schema，使原生发布和上游衍生记录进入同一检索与解析视图，并保持既有锁与原生接口的兼容性。

包身份至少保留 provider、registry、原包名、版本、修订和目标/构建变体。原始版本比较规则、条件与角色依赖、撤回状态、源码或载荷、摘要、Git 提交、源快照、适配器版本及未解释的语义均需保留。同名包不自动归并；跨上游等价关系需要可核对映射，不能掩盖补丁、编译选项和 ABI 差异。

逐记录报告能力：已索引、可构建源码、可消费二进制或仅元数据。索引完整并不意味着每个包都有 CX 可执行的构建配方。解析与添加阶段核对所选材料及适配能力；无法可靠解释的安装脚本、缺失来源和未知步骤明确拒绝消费。

## 建立、更新和分发

维护端先建立完整来源快照，再依据 Git 变更、批量 API、repodata 或支持的增量资料更新；所有结果绑定原始快照和生成配方。流水线处理限流、重试、断点、删除、撤回和恢复，并在校验完成后原子发布。覆盖报告列出请求范围、实际范围、完成状态、包/版本数及失败，部分成功保留具体来源错误。

cx-index 的来源清单、目录分片和客户端查询索引分别版本化。全量元数据以可校验的压缩分片发布，客户端可以按需获取，也能完整同步后离线查询。源码与二进制载荷仅在消费或显式离线收集时下载；基础 CX 安装无需预装所有包的载荷。客户端查询绑定快照身份，搜索及依赖结果提供 JSON、来源与覆盖状态。

## 验收

各上游分别保留真实全目录导入、来源计数与抽样内容对照、平台及版本覆盖报告。测试增量与完整重建一致、删除/撤回、断点恢复、损坏与截断拒绝、原生记录混合、旧锁及离线查询，并测量分片、下载量、构建索引与查询开销。现有 Homebrew/Conda 目录缓存、Git 快照和单包适配作为实现基础，不能直接作为这组全量统一索引任务的完成证据。
