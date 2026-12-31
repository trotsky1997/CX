# S40blood B5 调度、事务和超时复验

[场景记录的时钟服务](s40blood-scenario-services.md) 提供单调时间及带检查的时间差。
`src/native_api_worker_launch.cpp` 在启动时检查读数，监视线程通过
`src/worker_deadline.hpp` 判断运行预算。读数失败或倒退会请求停止，等待工作组和监视线程回收，
并返回错误。禁用期限不轮询时间。正常超时保留退出状态 124。

## 真实路径和观察范围

- `tests/s40blood_schedule_probe.cpp` 在独立目录中调用 `NativeDagTransaction`。
  `a`、`b` 声明输出，`A`、`B` 写入已声明的非空产物，`e` 写空文件，
  `x` 写未声明的文件，`c` 尝试提交，`!` 通过抛出异常离开作用域。
  按长度枚举一至三步。异常是最后一步，首次尝试提交后不再直接打开暂存路径写未声明文件。
  每步观察最终目录是否可见。作用域退出后再次独立读取文件名、内容和残留暂存目录。
- 调度使用 `make_package_schedule`、`PackageSchedule::run`、`dispatch_graph` 和真实
  CX ABI 工作线程。对编号提供者枚举所有从小编号到大编号的边集，为末端产品添加共同根，
  由生产调度器添加链接动作。对各图取一至三路并发，分别执行成功和逐动作注入失败。
  扩展样本由种子生成更大图、让出处理器的次数和失败点。每项操作检查前置文件后真实写入。
  这些文件只用来观察发布语义，不作为可链接对象。
- `tests/s40blood_schedule.py` 检查调度顺序、最长下游链和扇出优先级、依赖、实际并发数、
  失败取消、已开始动作回收、作用域退出和发布。失败动作会先写暂存文件再抛错，断言未发布。
  已经提交之后再抛错仍保留可见的完整一代。发现违反性质时，脚本尝试删除事务操作或提供者、
  降低并发和移除让步，保存仍触发同类错误的输入。并发条件下的缩减不保证全局最短。
- `tests/s40blood_schedule_replay.py` 将设置中的种子重新生成完整输入序列，按记录的序号重放
  实际就绪、启动和结束选择，复核回调生命周期以及磁盘观察。它重新运行并缩减一个刻意错误的
  假设，即作用域抛错总能撤销已经提交的目录。六步 `aaAAc!` 会缩减为三步 `Ac!`。
  这三步分别对应写入、成功提交和异常退出，缺一不可。
- `tests/s40blood_worker_deadline.cpp` 通过受控时钟覆盖禁用、999、1000、1001 微秒、
  倒退和读失败。随后启动同一程序作为独立子进程，用真实控制通道报告就绪并等待停止信号。
  生产监视器设置两秒预算。要求子进程收到信号并正常退出，父进程收集输出和退出状态，未强制杀死。

## 复验命令

在仓库根目录，使用已有的 Linux GNU 15 维护工具链，令 `work` 指向独立目录。

```sh
mkdir -p "$work"
g++ -std=c++23 -DCXRT_HOSTED_MAINTENANCE=1 -Isrc -Isupport -Ithird_party/include -pthread \
  tests/s40blood_schedule_probe.cpp src/runtime/cxabi.cpp src/runtime/cxrt.cpp -o "$work/probe"
python3 tests/s40blood_schedule.py --probe "$work/probe" --seed 1431 --bound 4 --samples 64 --output "$work/cases"
python3 tests/s40blood_schedule_replay.py --probe "$work/probe" --records "$work/cases" --output "$work/review"
python3 tests/s40blood_schedule.py --probe "$work/probe" --replay "$work/review/post-commit.json" --output "$work/reduced"
```

两个脚本的 `--output` 都必须是新路径。`settings.json` 保留种子、边界和探针摘要，
`records.jsonl` 包含每步操作、调度序号和磁盘观察。重放保存的序号与重新执行同一输入分开。
操作系统可以在重新执行时选择另一条合法并发顺序。

已有完整维护构建依赖时，也可以用 `BUILD_TESTING=ON` 和 `CX_FEATURE_UNIT_TESTS=ON`
生成 `cx-next-s40blood-schedule-probe`、`cx-next-s40blood-worker-deadline` 和
`cx-next-s40blood-scenario-services`。后两个对应同名的 `cx.next.s40blood-*` CTest，
其中工作组用例要求 `CX::APIWorkerControl`。直接运行子进程测试时传入独占的控制名称，
例如 `cx-next-s40blood-worker-deadline cx_b5_local`。

Native Linux x86-64 用 CXC C++29 的系统 ABI、项目的 include 路径和已有 Native 归档。
调度探针链接 CX 的 cxabi 和 cxrt。超时探针额外编译 `src/native_api_worker_launch.cpp`，
沿用 CX 生产归档顺序并启用 `CX_HAS_IPC=1`。跨架构运行时两个 Python 脚本均接受
共享同一绝对路径的 `--runner`。Native 的输入参数为 `--seed 4005 --bound 3 --samples 32`。

## 此次实测

| 路径 | 事务序列 | 调度 | 注入失败 | 失败后仍有活动任务完成 | 峰值 | 篡改拒绝 |
|---|---:|---:|---:|---:|---:|---:|
| Linux x86-64 CXC Native | 435 | 227 | 189 | 35 | 3 | 8 |
| Linux GNU 15 维护构建 | 435 | 1603 | 1369 | 231 | 4 | 8 |

两个构建均将上述反例缩减到 `Ac!` 并再次执行。Native 工作组返回 124，子进程退出 0，
`deadlineReached`、`stopRequested` 为真，`forced` 和 `startupTimedOut` 为假。
表中的并发观察值可能因调度变化而不同。枚举只覆盖表述范围内的输入图和操作序列，
没有枚举操作系统的全部线程交错，也没有重建整个 CX。
