# Aurora 的两份构建脚本

`CMakeLists.txt` 和手写 `build.ninja` 使用同一套 C++ 源码。两者构建 `aurora_image` 静态库、`thumb` 和 `image_test`。CMake 还注册了 `edge.alpha` 测试和 `thumb` 的安装规则。另有使用命名模块的 [CX 原生 Aurora](../aurora/)。

## 直接编译到 CX 配置

在本目录中选择尚未创建的输出目录。

```sh
cx migrate cmake --json
cx migrate ninja --json
cx migrate cmake --rules migration.toml --out ../from-cmake --json
cx migrate ninja --out ../from-ninja --json
cx migrate verify ../from-cmake --allow-build --allow-tests --json
cx migrate verify ../from-ninja --allow-build --json
```

进入各候选目录，运行 `cx run -p thumb --offline`。两个程序都应输出 `128`。原脚本仍保留在此目录。`migration.toml` 展示了如何选择根目标和重命名成员。

## 可选的上游对照实验

从本目录执行以下命令。需要 CMake 3.24 或更新版本、Ninja、支持 C++23 的 GCC 和 Python 3。脚本只复制这份示例到临时目录，在副本中运行 CMake、CTest 和两个本地可执行文件。运行前应检查示例源码。

```sh
python3 observe.py
```

默认退出后清理临时副本。提供一个尚不存在的绝对目录可以保留采集结果，便于使用 CX 只读分析两套配置。

```sh
python3 observe.py /tmp/aurora-cmake-lab
cd /tmp/aurora-cmake-lab/source
cx migrate cmake --from-build ../out/dev --from-build ../out/prod --json
```

预期两边都输出 `128`，均通过测试 `edge.alpha`。只有 Debug 的静态库有 `AURORA_CHECKS=1`，程序和测试不得继承这个宏。安装目录应能独立运行 `bin/thumb`。测试用例只覆盖透明度平均值的舍入。

用 `cx migrate ninja --from-build ../out/dev --json` 可进一步比较这份由 CMake 生成的 Ninja 图与手写图。
