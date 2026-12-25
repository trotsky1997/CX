# 显式本地调试材料与源位置查询

`cx dev debug symbols` 在进入项目构建之前读取明确选中的本地工程产物。它不构建、
启动或附加到程序，也不打开调试材料里记录的源文件或符号路径。

```console
cx dev debug symbols --root C:/project --program build/app.exe --symbols build/app.pdb --json
cx dev debug symbols --root /home/me/project --program build/app --source src/main.cpp --line 25 --json
cx dev debug symbols --root /home/me/project --program build/app --offset 0x401008 --json
cxdbg symbols --root C:/project --program build/app.exe --symbols build/app.pdb --json
```

以上是后续使用入口；本轮没有执行这些命令。`--program` 必须显式提供。
`--symbols` 是显式 PDB 文件，而非搜索目录。程序和符号文件都必须在所选本地
workspace root 内；相对文件名以该 root 为基准。缺少 root 时使用当前工作目录。

报告格式为 `cxdbg-symbols/1`，包含 artifactFormat、addressKind、status、metadata、
sources、ranges 和 issues。每个范围包含 offset、length、source、line、可为空的
column，以及报告该范围的 unit。范围为半开区间。未知列号是 null，不补为 1。
错误位置保留实际 offsetDomain：program-file、symbols-file、dbi-stream、
module-stream 或 c13-stream；无法提供位置时不补造偏移。

`--source` 是调试材料中的源路径身份，只用于匹配记录，不触发文件访问。
`--source` 与正整数 `--line` 必须一起使用；`--column` 只匹配材料中真实存在的列。
斜线与反斜线拼写可以等价匹配，不按 basename 猜测另一个源文件，也不搜索目录。
`--offset` 接受 unsigned decimal 或 `0x` hexadecimal，不能与 source/line 查询混用。
没有命中时保留空 matches 和 unavailableReason，并返回非零状态。

地址含义由 `addressKind` 明确规定：

| 产物 | 地址空间 | 当前解析范围 |
| --- | --- | --- |
| ELF | `elf-link-time-virtual-address` | ELF64 little-endian，未压缩的嵌入式 DWARF32 line program v2–v4；程序或 shared image |
| PE + 显式 PDB | `pe-rva` | PE section/RSDS、MSF7 DBI、模块内可独立解析的 C13 string/file/line tables，通过 PE section 映射到 RVA |

这些值不是当前进程的运行时地址。当前没有应用 ASLR/load bias，也没有由此设置
源码断点。ELF32、big-endian、压缩行节、DWARF5、relocatable ELF 需要的 relocation、
独立 ELF debug companion、PDB C11/type-server/global `/names` 间接解析等缺项，
都会通过解析范围与具体 issues 保留。函数、变量类型、栈展开不由这些行表提供。

PE RSDS 中的 PDB 路径和 age 只记录在 metadata.recordedPdb；`opened` 为 false。
即使该路径碰巧存在，也不自动读取。`--symbols` 只建立调用者明确选择的材料配对，
不代表已经证明两份文件的身份一致。没有符号服务器、目录搜索、下载或摘要核验。
可解析容器但缺行表时返回 metadata-only；某些模块有范围而其他模块不可用时返回
partial，具体原因仍在 issues 中。

CX 自有调试配置生成器中的显式 `pdb` 现在映射为 CXDAP launch 的 `symbolFile`：

```json
{
  "command": "launch",
  "arguments": {
    "program": "C:/project/build/app.exe",
    "cwd": "C:/project",
    "symbolFile": "C:/project/build/app.pdb",
    "stopOnEntry": true
  }
}
```

CXDBG 引擎成功启动该会话的程序之后，CXDAP 才加载这份程序与显式 symbolFile。
`supportsLoadedSourcesRequest` 对应实际 `loadedSources` 方法。返回的 Source 包含
名称和 adapterData.recordedPath，没有可以触发隐式读取的 path/sourceReference。
因此客户端可以列出来源；`source` 内容请求仍明确失败。

同一已启动会话还提供三个明确的 CXDAP 查询：

| command | arguments | 结果 |
| --- | --- | --- |
| `cxdbg/symbols` | `{}` | 当前已拥有程序的材料报告 |
| `cxdbg/lineToOffsets` | `{"source":"src/main.cpp","line":25,"column":3}` | 精确已记录的源位置范围；column 可省略 |
| `cxdbg/offsetToSource` | `{"offset":"0x1008"}` | 所报告地址空间内的半开范围命中 |

这些查询不接受另一个 program、PID 或任意内存引用。原有 attach/readMemory/
writeMemory、源码单步、源码断点和 sourceMap 消费范围保持原能力声明。

测试源码包括 `tests/cxdbg_materials.cpp`、`tests/cxdap_materials.cpp`，以及共享的
微型 ELF/DWARF、PE/MSF/DBI/C13 字节 fixture `tests/cxdbg_material_fixture.hpp`。
`tests/cxdbg_symbols_cli.py` 提供显式已构建 CX/CXDBG 的 CLI 测试入口。它们覆盖
普通产品分流、地址范围、未知列、显式 PDB、内嵌路径不读取、同会话所有权与
unsupported/missing 原因。本轮只写源码，没有编译、运行测试、校验、哈希核验、
交叉审查或建立基线。
