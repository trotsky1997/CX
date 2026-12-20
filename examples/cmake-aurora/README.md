# Aurora 旧工程 · CMake 迁移夹具

这是[迁移设计](../../../CX-cmake-migration.md)中用于核验生成器表达式、私有宏、头文件传播、测试与安装的旧工程。它与使用命名模块的 [CX 原生 Aurora](../aurora/) 分开保存。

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

测试本身不会替换旧工程的构建系统。CX 只读报告的工作范围见 [README](../../README.md)。
