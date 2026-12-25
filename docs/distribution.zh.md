# 用 CX 开发自己的项目

从对应平台的发布记录取得 **应用开发包**，核对压缩包的 SHA-256 后完整解压。将解压目录下的 `bin` 加入当前终端的命令搜索路径。目录可以整体移动，须保留工具相对路径。CX 会在编译前检查所需组件，复用已有缓存时还会检查输入。

## 第一个离线项目

在一个空目录中执行下列命令。

```bash
cx new hello
cd hello
cx run --offline
cx build --release --offline --json
cx toolchain show --json
```

可以先在自己的程序里使用宿主标准库。没有系统编译器的机器也可以运行这组命令。与包管理器联网、构建外部依赖、使用图形系统和 GPU 有各自的准备条件。通过内置索引添加 `cx-model` 或 `aurora-image` 的例子见[用户应用测试](../tests/core_sdk.py)。

### Linux x86-64 和 WSL

默认启动器使用包内的用户空间、工具和运行库，需要内核允许创建用户与挂载命名空间，并能访问 `/proc`。请在可执行的 Linux 文件系统解压。

如果用户命名空间不可用，对可信项目可以显式执行 `export CX_LINUX_MODE=host-glibc`。主机需提供兼容的加载器和 glibc。编译器、头文件、目标系统库和链接器仍取自包内。此模式允许程序直接访问主机文件系统。若 `--sandbox` 所需的隔离不可用，CX 会中止。用 `unset CX_LINUX_MODE` 恢复默认模式。见[受限环境测试](../tests/linux_glibc.py)。

### Windows x64

直接使用解压目录的 `bin\cx.exe`。不需要打开 Visual Studio 开发者终端。原生宿主和生成的程序使用 Windows 系统服务。托管 C++ 运行库采用静态或共享链接时，应用需要部署的 DLL 可能不同，见 [Windows 指南](windows.md)。

## 选用自研运行库

对可用标准库接口有限制的独立程序，可以从空目录开始。

```bash
cx new signal --runtime freestanding
cd signal
cx toolchain show --json
cx run --release --offline
```

核对 `freestandingStd` 是否为 `cxlibcpp/2`。如果 `freestandingConditionVariable` 为 `true`，把 `src/main.cpp` 替换为下面的程序，重新运行 `cx run --release --offline` 应得到 `42`。示例依靠等待谓词和互斥量同步，无需用休眠猜测线程运行顺序。

```cpp
import std;

struct Channel {
    std::mutex mutex;
    std::condition_variable ready;
    int result = 0;
};

int main() {
    auto channel = std::make_shared<Channel>();
    std::thread worker([channel] {
        std::unique_lock lock(channel->mutex);
        channel->result = 42;
        std::notify_all_at_thread_exit(channel->ready, std::move(lock));
    });
    {
        std::unique_lock lock(channel->mutex);
        channel->ready.wait(lock, [channel] { return channel->result != 0; });
    }
    worker.join();
    std::println("{}", channel->result);
    return 0;
}
```

独立运行库在 Linux x86-64 上使用系统调用，在 Windows x64 上用 Kernel32。它支持标准模块的子集。需要异常、RTTI、完整的流和语言环境接口时使用默认配置。检查器会核对条件变量头文件、TLS 回调和定时等待符号。随意混用另一版本的库会导致启动检查或锁定检查失败。查看[实际测试](../tests/runtime.py)和[已导出接口](https://github.com/trotsky1997/CXC/blob/main/sdk/runtime/include/cx/std.cppm)。

| 组件 | 服务对象 | 负责的工作 |
| --- | --- | --- |
| `cxrt`、`cxabi` | CX 进程 | 根据可用资源安排构建任务，提供供 CLI 使用的调度 ABI |
| `libcxc`、`cxclinker` | CXC 的驱动 | 共享编译器引擎与原生目标链接。托管 GNU 路径仍有独立目标链接工具 |
| `cxlibc`、`cxlibcpp` | 用户程序 | 内存、字符串、分配、等待队列、容器、格式化和标准模块子集 |
| `cxcabi`、`cxcrt`、`cxcunwind` | 用户程序 | 生命周期与线程退出回调、启动和平台服务、整数辅助函数和诊断栈帧采集 |

同一工具链若报告 `freestandingLatchBarrier = true`，还可以用 `std::latch` 与 `std::barrier` 实现分阶段交接，见[双线程示例](../manual/zh/runtime.mdx)。此项依赖条件变量实现。CX 核对七个头文件、模块接口和所用归档，旧版整套缺少这些接口时仍可运行原项目。新接口的部分文件缺失、被替换或未记录在清单时会阻止构建。

## 发行与缓存

应用包只提供本机用户开发所需文件。可选的 Wasm、WASI、跨平台目标、外部分析工具和 GPU 工具单独准备。重建 CX 和 CXC 的工具、编译器源码、内部构建树及训练权重不属于用户的安装步骤。[维护者说明](bootstrap.md)列出了双代构建和生成发布包的方法。

CX 将目标运行库按平台装入发行目录。首次使用标准模块或内置模块时按实际编译配置生成接口和目标文件，其他项目可复用经核对的结果。锁文件和构建记录会记录相关工具、库或输入的身份。建议在两个独立项目的 `cx build --offline --json` 结果中核对 `units[].moduleCache`，同时记录构建参数和冷、热状态。

### 与 Zig 的关系

Zig 的[安装指南](https://ziglang.org/intro/getting-started/)描述了可执行文件与相对定位的 `lib/` 目录。[交叉编译示例](https://ziglang.org/learn/overview/)展示按目标构建 musl 并复用缓存。其 [glibc 支持说明](https://github.com/ziglang/zig/blob/master/lib/libc/glibc/README.md)解释了如何按 ABI 信息生成供链接使用的共享库桩。相应程序在目标机器运行时仍需真正的 glibc。

CX 同样采用可移动目录。现有发行版将已构建的目标库和必要的模块源码放进对应包，常用模块按项目配置编译并缓存。当前没有按需从源码构建任意 libc、自动生成任意 glibc 版本链接桩或支持全部目标的承诺。
