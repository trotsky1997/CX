# Replay the WebAssembly release checks

[中文说明](#复测-webassembly-发行包)

Run [the matrix](../tests/wasm_matrix.py) from a CX checkout with Python 3 and the unpacked host SDK and target pack. The test needs no installed Clang, Wasmtime, Node or Python packages. Run on each native host with its own artifacts. Verify both archives against a trusted release inventory before extraction. The commands below read the SHA-256 of each unpacked `toolchain.json` from the respective release checksums.

## Linux x64

```sh
sdk=$(cut -d ' ' -f1 cx-linux-x64-core.toolchain.sha256)
target=$(cut -d ' ' -f1 cx-linux-x64-wasm32-target.toolchain.sha256)
python3 -I tests/wasm_matrix.py --cx ./cx-sdk/bin/cx --sdk-sha256 "$sdk" \
  --pack ./wasm32-wasi --sha256 "$target" --work ./scratch --json ./linux-wasm.json
```

## Windows x64

```powershell
$sdk = (Get-Content -LiteralPath .\cx-windows-x64-core.toolchain.sha256).Split(' ')[0]
$target = (Get-Content -LiteralPath .\cx-windows-x64-wasm32-target.toolchain.sha256).Split(' ')[0]
python -I tests\wasm_matrix.py --cx .\cx-sdk\bin\cx.exe --sdk-sha256 $sdk --pack .\wasm32-wasi --sha256 $target --work .\scratch --json .\windows-wasm.json
```

Pass `--repeats 5` for five additional warm passes. Development executables without a host inventory may omit `--sdk-sha256`. Only runs with that option verify every host SDK file. The target manifest digest is always required.

## Reading a run

Each invocation starts in a new directory with spaces in its name, an empty search path and separate stores. The harness modifies only the installed test copy and generated outputs. It uses synthetic values and local files. A failure returns a nonzero exit status and writes a partial report. Compare `commands` and `links` in the JSON for the same run. Paths participate in the cache key, so different checkouts or operating systems can have different keys.

| Observation | Expected result |
| --- | --- |
| Cold release build | Two translation units and one link per target |
| Repeated builds and metadata-only changes | No compilation, two cache hits, the same link key and identical output bytes |
| Same-size module edit preserving write time | All four programs change from 128 to 16. Undo restores the original products from cache |
| Same-size change to the Preview 2 signal library | Both build and full verification reject it with `integrity`. Restoring its bytes permits reuse |
| Damaged program | Restore the verified cached bytes. When the cached copy is damaged too, link again and repair the cache |
| Directory and environment grants | A guest reads and writes the test directory only with a grant. A fresh sandboxed run sees neither the grant nor its environment value |
| Runner and resource limits | A missing runner is rejected on both hosts. Linux also checks the execute bit. Too little memory or fuel stops the guest |

The bare target exposes a core `blend` function. WASI Preview 1 has a core command entry point. Previews 2 and 3 expose distinct `wasi:cli/run` component interfaces. The checks use the packaged Wasmtime with network access disabled. They inspect the network policy without contacting external services. They cover the four named targets and this command interface. An arbitrary component or a different engine may require other host capabilities. The broader [Wasm suite](../tests/wasm.py) also exercises text conversion, reactors, exceptions and optional standard modules.

## 复测 WebAssembly 发行包

在 CX 源码根目录中，按上方对应系统的命令运行。先按可信发布清单校验宿主包和目标包的压缩文件，再解压到 `cx-sdk` 和 `wasm32-wasi`。命令读取的是解压后两份 `toolchain.json` 的摘要。只需要 Python 3 标准库。测试从目标包调用 Clang 和 Wasmtime。开发版独立程序可以省略 `--sdk-sha256`，此时不执行宿主包的完整文件校验。目标包摘要始终必填。

每次运行都会新建含空格的临时目录、独立目标库和空的程序搜索路径。仅修改临时安装的目标包副本与测试产物。默认按逆序额外热构建两轮，也可以传入 `--repeats 5` 增加到五轮。失败时程序返回非零并保留部分 JSON。比较同一份报告的 `commands` 和 `links` 即可。路径参与缓存键计算，跨系统或不同工作目录的键可以不同。

- 四个目标冷构建各编译两个单元。重复构建和只改时间戳应复用两个单元及链接结果，产物字节保持一致。
- 修改模块时保留长度和写入时间。四个程序都应从输出 128 变为 16。撤销后应从缓存恢复原始字节。以相同方式修改 Preview 2 的信号模拟库，构建和完整校验都应报告 `integrity`，还原后才能复用。
- 损坏程序时应恢复已经校验的缓存副本。连缓存副本也损坏时应重新链接并修复缓存。两个系统都要拒绝缺少运行器的情况。Linux 额外检查执行位。
- WASI 程序只在显式授权后读写指定测试目录。下一次沙箱运行无法继承该目录和来宾环境变量。测试核对禁用网络的配置，不访问外部网络。
- 裸模块导出 `blend`。Preview 1 使用核心模块命令入口。Preview 2 和 3 各自导出对应版本的 `wasi:cli/run` 组件接口。范围限于随包 Wasmtime 和这些命令接口，不能据此推断任意组件或其他宿主的兼容性。
