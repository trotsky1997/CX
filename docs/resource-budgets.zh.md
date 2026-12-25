# 让场景同时检查结果和资源

假设一行像素只需一次四字节复制。一次改动让函数复制两次，返回值还是 42。可以把复制次数引起的额外流量写进验收条件，在测试、冻结评审和 CI 里检查同一条限制。

## 声明测量范围

以下片段放在 `cx.toml` 中。省略某一项就不检查该项。上限可以为零，等于上限时通过。

```toml
[scenarios.scratch]
entry = "render"
sample = { want = 42 }

[scenarios.scratch.budget]
baseline = "One row, one instrumented copy, one uncontended lock"
peak-extra-bytes = 16
allocated-bytes = 16
allocation-count = 1
remaining-bytes = 0
copied-bytes = 4
blocking-call-count = 1
test-binary-bytes = 100_000_000
```

用 `cx::resource_scenario` 包住要测的代码。每个计量器只在一个线程使用。调用者可以提供 `std::pmr::memory_resource`，并保证它在整个测量期间存活。这里的返回值会参与 `want` 比对。

```cpp
#include <cx/test.hpp>
#include <array>
#include <mutex>

int main(int argc, char** argv) {
    std::array<std::byte, 512> buffer{};
    std::pmr::monotonic_buffer_resource arena(
        buffer.data(), buffer.size(), std::pmr::null_memory_resource());

    return cx::resource_scenario(argc, argv, "render",
        [](const cx::json&, cx::resource_measurement& m) {
            std::pmr::vector<std::byte> row(&m.memory);
            row.resize(16);
            row[0] = std::byte{42};
            std::mutex gate;
            auto lock = m.blocking_call([&] { return std::unique_lock(gate); });
            std::span pixels(row);
            m.copy_bytes(pixels.subspan(1), pixels.first(4));
            return std::to_integer<int>(row[1]);
        }, arena);
}
```

该例假设向量一次申请 16 字节，实际容量策略取决于标准库。要固定所请求的字节数，可直接用 `m.memory.allocate(16)` 和匹配的 `deallocate`。可执行的[双平台测试](../tests/resources.py)使用后者。

| 计量项 | 读数来自哪里 | 解读限制 |
| --- | --- | --- |
| `peakExtraBytes`、`allocatedBytes`、`allocationCount`、`remainingBytes` | 经过 `m.memory` 的并存峰值、累计申请量、申请次数及结束时仍存活的字节 | 只统计该资源的请求。上游可能复用预分配区域，也可能保留已归还的内存。测试助手要求结束时无未释放请求。 |
| `copiedBytes` | `copy_bytes` 的源区间长度，或 `record_copy(n)` 显式报告的量 | `copy_bytes` 检查目标长度、支持重叠。不要给同一次复制重复记账。 |
| `blockingCallCount` | 经过 `blocking_call` 的潜在阻塞调用，每次进入计一次 | 即使立即成功或抛出异常也计数。要判断等待时长还需独立计时。 |
| `testBinaryBytes` | CX 读取测试可执行文件大小 | 它包含测试框架，未计入动态依赖或其他交付文件。被测程序无法用同名字段覆盖该值。 |

## 在 CI 中读取结果

```sh
cx test --offline --json
cx evidence change save budget --offline
cx evidence change compare budget --overlay edit.json --offline --json
cx ci --offline --out evidence --json
```

用 `cases["pixels/scratch/sample"].resourceChecks` 定位测试结果。冻结评审从 `candidates[i].cases` 读取，CI 从 `tests` 读取。若一次改动产生额外复制，单个读数可以是以下形式。

```json
{
  "copiedBytes": {
    "source": "reported",
    "actual": 8,
    "limit": 4,
    "status": "exceeded"
  }
}
```

`passed` 表示提供了满足上限的读数。`exceeded` 表示超限。`insufficient` 表示缺失有效证据，该字段省略 `actual` 并阻止通过。捕获计数器溢出异常后继续执行也无法得到通过记录。保留 `source`，这样自动化流程能区分测试上报值和执行器实测值。

未插桩的分配器、其他线程、外部库和未执行路径不会自动进入这些计数。即使所有检查通过，也只能说明这个样本在声明的范围内符合预算。对不受信任的程序，需独立采集进程级证据。

更多入口见[测量助手](../support/cx/test.hpp)、[自动化协议](../schema/automation.schema.json)和[冻结评审](../src/review.cpp)。
