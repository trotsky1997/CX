# S40blood B3 场景记录的时钟与文件服务

`src/scenario.cpp` 在 `record_call` 里为 `cx evidence call --save` 和场景重放选择
`services::SystemClock` 与 `scenario_observation::Disk`。它们只在一次调用内借用。
`cx evidence scenario history` 通过同一读取接口打开已经过路径检查的记录。
场景描述和历史记录仍以两空格缩进和结尾换行保存。写入复用 `cx::write` 的临时文件、
关闭检查、原子替换和失败清理。历史目录筛选、合同身份检查和排序仍由原命令负责。

## 错误边界

- `src/service_clock.hpp` 将单调时钟与带墙上时间的观测时钟分开。前者可单独用于超时。
  两者均返回带 `ClockError` 的 `std::expected`。Native 读取与 SDK 相同的纳秒计数，
  在系统调用失败或超出表示范围时将错误交给命令。时间倒退或耗时无法表示时拒绝记录。
- `src/scenario_observation.hpp` 要求读写能力分别返回带 `FileError` 的字节或写入结果。
  单纯返回字符串或 `void` 的接口无法满足约束。调用者缺少服务时在解引用前失败。
  服务返回错误时直接进入命令现有的 `fail` 路径。没有空字节或零耗时回退值。
- 子进程的非零退出状态仍是可保存的观察。文件写入失败会阻止命令报告成功。
  一次调用不保证场景描述与历史记录作为一个整体提交。

## 定向复验

在 CX 仓库根目录使用支持 C++23 的宿主编译器，设 `work` 为独立工作目录，`cx` 为
含本次 `src/scenario.cpp` 的可执行文件。以下磁盘用例使用 Linux GNU 链接器。

```sh
mkdir -p "$work"
g++ -std=c++23 -Isrc -Isupport -Ithird_party/include tests/s40blood_scenario_services.cpp -o "$work/probe"
python3 tests/s40blood_scenario_history.py --cx "$cx" --probe "$work/probe" --output "$work/history"
g++ -std=c++23 -Isrc -Isupport -Ithird_party/include -ffunction-sections -fdata-sections -Wl,--gc-sections \
  tests/s40blood_scenario_disk.cpp src/system.cpp src/system_primitives.cpp src/path_conversion.cpp src/codec.cpp \
  -o "$work/disk"
"$work/disk" "$work/disk-case"
```

跨架构时，`--runner` 指定共享绝对路径和当前目录的启动器。启动器需能运行
`--cx` 和 `--probe` 两个产物。输出目录必须是新路径。

本轮 Apple Clang C++23 与 Linux x86-64 CXC Native C++29 均编译真实
`src/scenario.cpp`，并运行服务用例。固定时间为 1700100200123 毫秒，耗时为 1.25 毫秒。
用例还覆盖时钟与文件服务缺失、开始和结束读数失败、时钟倒退、内存文件读写、空间不足及
真实时钟。Linux GNU 15 的磁盘用例验证真实替换失败后无残留临时文件，原记录可再次读取。
用本次对象和既有 Native 其余对象重链的 CX 读取两条倒序历史，忽略临时文件和符号链接，
遇到异合同记录返回 1。这里没有重建全仓。`cx evidence call --compiler cxc` 仍受
现有 Native 命令范围检查约束，本轮未验证该命令端到端生成表达式程序。
