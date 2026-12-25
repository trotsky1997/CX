// SPDX-License-Identifier: Apache-2.0

#if defined(__has_include)
#  if __has_include("cx/tensor/compile_device_budget.hpp")
#    include "cx/tensor/compile_device_budget.hpp"
#  elif __has_include("compile_device_budget.hpp")
#    include "compile_device_budget.hpp"
#  else
#    include "../support/cx/tensor/compile_device_budget.hpp"
#  endif
#else
#  include "../support/cx/tensor/compile_device_budget.hpp"
#endif

#include <cstdio>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::fprintf(stderr, "CHECK FAILED at line %d: %s\n", line, expr);
        ++g_failures;
    }
}

#define CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)

::cx::CompileDeviceSelection make_selection(
    const char* requested,
    const char* family,
    const char* device,
    const char* backend,
    const char* reason = "") {
    ::cx::CompileDeviceSelection sel;
    sel.requested = requested;
    sel.family = family;
    sel.device = device;
    sel.backend = backend;
    sel.reason = reason;
    return sel;
}

void test_compile_device_resolution() {
    using namespace cx::tensor;

    {
        ::cx::CompileDeviceSelection empty;
        const auto resolved = resolve_compile_device_resource(empty);
        CHECK(resolved.valid);
        CHECK(!resolved.is_gpu_target);
        CHECK(resolved.resource == BudgetResource::cpu());
    }

    {
        const auto sel = make_selection("cpu", "cpu", "cpu", "cpu");
        const auto resolved = resolve_compile_device_resource(sel, 1);
        CHECK(resolved.valid);
        CHECK(!resolved.is_gpu_target);
        CHECK(resolved.resource == BudgetResource::cpu());
    }

    {
        // Structured selection that was downgraded to host CPU must honor device/backend.
        const auto sel = make_selection("cuda", "gpu", "cpu", "cpu", "hosted fallback");
        const auto resolved = resolve_compile_device_resource(sel, 0);
        CHECK(resolved.valid);
        CHECK(!resolved.is_gpu_target);
        CHECK(resolved.resource == BudgetResource::cpu());
    }

    {
        const auto sel = make_selection("cuda", "gpu", "cuda", "cuda");
        const auto resolved = resolve_compile_device_resource(sel, 2);
        CHECK(resolved.valid);
        CHECK(resolved.is_gpu_target);
        CHECK(resolved.resource == BudgetResource::cuda(2));
    }

    {
        const auto sel = make_selection("cuda:1", "gpu", " CUDA:1 ", "nvptx");
        const auto resolved = resolve_compile_device_resource(sel, 0);
        CHECK(resolved.valid);
        CHECK(resolved.is_gpu_target);
        CHECK(resolved.resource == BudgetResource::cuda(1));
    }

    {
        const auto sel = make_selection("gpu", "gpu", "", "ptx");
        const auto resolved = resolve_compile_device_resource(sel, 3);
        CHECK(resolved.valid);
        CHECK(resolved.is_gpu_target);
        CHECK(resolved.resource == BudgetResource::cuda(3));
    }

    {
        const auto invalid_idx = make_selection("cuda:-1", "gpu", "cuda:-1", "cuda");
        const auto resolved = resolve_compile_device_resource(invalid_idx, 0);
        CHECK(!resolved.valid);
    }

    {
        const auto bad_idx = make_selection("cuda:abc", "gpu", "cuda:abc", "cuda");
        const auto resolved = resolve_compile_device_resource(bad_idx, 0);
        CHECK(!resolved.valid);
    }

    {
        const auto unsupported = make_selection("vulkan", "gpu", "vulkan:0", "spirv");
        const auto resolved = resolve_compile_device_resource(unsupported, 0);
        CHECK(!resolved.valid);
    }
}

void test_shared_tensor_and_compile_stage_leases() {
    using namespace cx::tensor;

    DeviceBudget cpu_budget(4096, BudgetResource::cpu());
    DeviceBudget gpu0_budget(1024, BudgetResource::cuda(0));
    DeviceBudget gpu1_budget(2048, BudgetResource::cuda(1));

    CompileDeviceBudgetCoordinator coordinator(
        cpu_budget, {gpu1_budget, gpu0_budget});

    CHECK(coordinator.has_resource(BudgetResource::cpu()));
    CHECK(coordinator.has_resource(BudgetResource::cuda(0)));
    CHECK(coordinator.has_resource(BudgetResource::cuda(1)));
    CHECK(!coordinator.has_resource(BudgetResource::cuda(2)));
    CHECK(coordinator.limit(BudgetResource::cuda(0)) == 1024);
    CHECK(coordinator.available(BudgetResource::cuda(0)) == 1024);

    // Reserve real bytes for a CX Tensor placeholder on CUDA device 0.
    auto tensor_res = coordinator.reserve_tensor(
        600, BudgetResource::cuda(0), false, "tensor.weights");
    CHECK(tensor_res.ok());
    CHECK(!tensor_res.fell_back());
    CHECK(tensor_res.lease.has_value());
    CHECK(tensor_res.lease->active());
    CHECK(tensor_res.lease->size() == 600);
    CHECK(tensor_res.lease->owner() == BudgetLeaseOwner::tensor);
    CHECK(tensor_res.lease->resource() == BudgetResource::cuda(0));
    CHECK(gpu0_budget.used() == 600);
    CHECK(gpu0_budget.available() == 424);

    // Reserve remaining real bytes for a compiler GPU stage on the same device.
    CompileStageBudgetRequest stage_req;
    stage_req.selection = make_selection("cuda:0", "gpu", "cuda:0", "cuda");
    stage_req.bytes = 424;
    stage_req.stage_name = "cxc.ptx.codegen";
    auto stage_res = coordinator.reserve_compile_stage(stage_req);
    CHECK(stage_res.ok());
    CHECK(stage_res.lease.has_value());
    CHECK(stage_res.lease->active());
    CHECK(stage_res.lease->size() == 424);
    CHECK(stage_res.lease->owner() == BudgetLeaseOwner::compile_stage);
    CHECK(stage_res.lease->resource() == BudgetResource::cuda(0));
    CHECK(gpu0_budget.used() == 1024);
    CHECK(gpu0_budget.available() == 0);

    CHECK(coordinator.active_lease_count() == 2);
    CHECK(coordinator.active_lease_count(BudgetLeaseOwner::tensor) == 1);
    CHECK(coordinator.active_lease_count(BudgetLeaseOwner::compile_stage) == 1);
    CHECK(coordinator.active_bytes(BudgetLeaseOwner::tensor, BudgetResource::cuda(0)) == 600);
    CHECK(coordinator.active_bytes(BudgetLeaseOwner::compile_stage, BudgetResource::cuda(0)) == 424);

    const auto snapshot = coordinator.active_leases();
    CHECK(snapshot.size() == 2);
    CHECK(snapshot[0].label == "tensor.weights");
    CHECK(snapshot[1].label == "cxc.ptx.codegen");

    // Denied capacity when full and fallback disabled.
    CompileStageBudgetRequest overflow_req;
    overflow_req.selection = make_selection("cuda:0", "gpu", "cuda:0", "cuda");
    overflow_req.bytes = 1;
    overflow_req.stage_name = "cxc.cubin.link";
    overflow_req.allow_cpu_fallback = false;
    auto denied = coordinator.reserve_compile_stage(overflow_req);
    CHECK(!denied.ok());
    CHECK(denied.denied());
    CHECK(denied.status == BudgetAcquireStatus::denied_capacity);
    CHECK(!denied.lease.has_value());
    CHECK(gpu0_budget.used() == 1024);
    CHECK(cpu_budget.used() == 0);

    // Zero-byte reservation succeeds even when budget is full (matches DeviceBudget).
    auto zero_res = coordinator.reserve_tensor(
        0, BudgetResource::cuda(0), false, "tensor.empty");
    CHECK(zero_res.ok());
    CHECK(zero_res.lease.has_value());
    CHECK(zero_res.lease->active());
    CHECK(zero_res.lease->size() == 0);
    zero_res.lease->release();
    CHECK(!zero_res.lease->active());
    CHECK(zero_res.lease->released());

    // Release tensor lease and confirm shared DeviceBudget availability returns.
    tensor_res.lease->release();
    CHECK(tensor_res.lease->released());
    CHECK(tensor_res.lease->size() == 0);
    CHECK(tensor_res.lease->requested_bytes() == 600);
    CHECK(gpu0_budget.used() == 424);
    CHECK(gpu0_budget.available() == 600);

    // External reservation directly on shared DeviceBudget also coordinates capacity.
    auto direct_res = gpu0_budget.reserve(500);
    CHECK(direct_res.has_value());
    CHECK(coordinator.available(BudgetResource::cuda(0)) == 100);

    auto blocked_tensor = coordinator.reserve_tensor(
        200, BudgetResource::cuda(0), false, "tensor.blocked");
    CHECK(blocked_tensor.status == BudgetAcquireStatus::denied_capacity);

    direct_res->release();
    stage_res.lease->release();
    CHECK(gpu0_budget.used() == 0);
    CHECK(coordinator.active_lease_count() == 0);
}

void test_cpu_fallback_and_unavailable_resources() {
    using namespace cx::tensor;

    auto coordinator = CompileDeviceBudgetCoordinator::create(
        1024, {{0, 256}});

    // Fill 200 bytes on GPU 0.
    auto gpu_hold = coordinator.reserve_tensor(
        200, BudgetResource::cuda(0), false, "tensor.hold");
    CHECK(gpu_hold.ok());
    CHECK(coordinator.available(BudgetResource::cuda(0)) == 56);

    // Compiler stage requests 512 bytes on CUDA 0 with CPU fallback enabled.
    CompileStageBudgetRequest stage_req;
    stage_req.selection = make_selection("cuda", "gpu", "cuda", "cuda");
    stage_req.bytes = 512;
    stage_req.stage_name = "cxc.lower.gpu";
    stage_req.preferred_cuda_device = 0;
    stage_req.allow_cpu_fallback = true;

    auto fallback_res = coordinator.reserve_compile_stage(stage_req);
    CHECK(fallback_res.ok());
    CHECK(fallback_res.fell_back());
    CHECK(fallback_res.status == BudgetAcquireStatus::fell_back_to_cpu);
    CHECK(fallback_res.requested_resource == BudgetResource::cuda(0));
    CHECK(fallback_res.granted_resource == BudgetResource::cpu());
    CHECK(fallback_res.lease.has_value());
    CHECK(fallback_res.lease->resource() == BudgetResource::cpu());
    CHECK(fallback_res.lease->requested_resource() == BudgetResource::cuda(0));
    CHECK(coordinator.used(BudgetResource::cuda(0)) == 200);
    CHECK(coordinator.used(BudgetResource::cpu()) == 512);

    // Unregistered CUDA device without fallback -> denied_unavailable_resource.
    auto unavail = coordinator.reserve_tensor(
        128, BudgetResource::cuda(7), false, "tensor.unavail");
    CHECK(!unavail.ok());
    CHECK(unavail.denied());
    CHECK(unavail.status == BudgetAcquireStatus::denied_unavailable_resource);

    // Unregistered CUDA device with CPU fallback -> fell_back_to_cpu.
    auto unavail_fallback = coordinator.reserve_tensor(
        256, BudgetResource::cuda(7), true, "tensor.fallback");
    CHECK(unavail_fallback.ok());
    CHECK(unavail_fallback.fell_back());
    CHECK(coordinator.used(BudgetResource::cpu()) == 768);

    // When CPU fallback also lacks capacity -> denied_capacity and no accounting change.
    auto both_full = coordinator.reserve_tensor(
        512, BudgetResource::cuda(0), true, "tensor.too_big");
    CHECK(!both_full.ok());
    CHECK(both_full.status == BudgetAcquireStatus::denied_capacity);
    CHECK(coordinator.used(BudgetResource::cpu()) == 768);
    CHECK(coordinator.used(BudgetResource::cuda(0)) == 200);
}

void test_raii_move_and_lifetime() {
    using namespace cx::tensor;

    DeviceBudget cpu_budget(1024, BudgetResource::cpu());
    BudgetLease surviving_lease;

    {
        CompileDeviceBudgetCoordinator coordinator(cpu_budget);
        auto r1 = coordinator.reserve_tensor(300, BudgetResource::cpu(), false, "t1");
        auto r2 = coordinator.reserve_tensor(400, BudgetResource::cpu(), false, "t2");
        CHECK(r1.ok() && r2.ok());
        CHECK(cpu_budget.used() == 700);

        // Move-assigning r1 over active surviving_lease (initially empty), then r2 over r1.
        surviving_lease = std::move(*r1.lease);
        CHECK(surviving_lease.active());
        CHECK(!r1.lease->valid());
        CHECK(cpu_budget.used() == 700);

        // Move-assign r2 onto surviving_lease releases the 300-byte lease first.
        surviving_lease = std::move(*r2.lease);
        CHECK(surviving_lease.active());
        CHECK(surviving_lease.size() == 400);
        CHECK(cpu_budget.used() == 400);
    }

    // Lease safely outlives destroyed coordinator and releases on explicit release().
    CHECK(surviving_lease.active());
    CHECK(cpu_budget.used() == 400);
    surviving_lease.release();
    CHECK(!surviving_lease.active());
    CHECK(surviving_lease.released());
    CHECK(cpu_budget.used() == 0);
}

void test_cancellation_paths() {
    using namespace cx::tensor;

    DeviceBudget cpu_budget(2048, BudgetResource::cpu());
    DeviceBudget gpu0_budget(1024, BudgetResource::cuda(0));
    CompileDeviceBudgetCoordinator coordinator(cpu_budget, {gpu0_budget});

    // 1. Direct lease.cancel().
    auto r1 = coordinator.reserve_tensor(256, BudgetResource::cuda(0), false, "t1");
    CHECK(r1.ok());
    CHECK(gpu0_budget.used() == 256);
    CHECK(r1.lease->cancel());
    CHECK(!r1.lease->cancel());
    CHECK(r1.lease->cancelled());
    CHECK(!r1.lease->active());
    CHECK(r1.lease->size() == 0);
    CHECK(gpu0_budget.used() == 0);

    // Releasing an already-cancelled lease preserves cancelled state.
    r1.lease->release();
    CHECK(r1.lease->cancelled());

    // 2. Coordinator cancel by lease ID.
    auto r2 = coordinator.reserve_tensor(512, BudgetResource::cuda(0), false, "t2");
    CHECK(r2.ok());
    const std::uint64_t r2_id = r2.lease->id();
    CHECK(r2_id != 0);
    CHECK(coordinator.cancel(r2_id));
    CHECK(!coordinator.cancel(r2_id));
    CHECK(r2.lease->cancelled());
    CHECK(!r2.lease->active());
    CHECK(gpu0_budget.used() == 0);
    CHECK(coordinator.active_lease_count() == 0);

    // 3. Cancel by owner (cancel compile_stage leases, preserve tensor leases).
    auto t_keep = coordinator.reserve_tensor(100, BudgetResource::cuda(0), false, "keep");
    CompileStageBudgetRequest s_req;
    s_req.selection = make_selection("cuda:0", "gpu", "cuda:0", "cuda");
    s_req.bytes = 300;
    s_req.stage_name = "stage1";
    auto s1 = coordinator.reserve_compile_stage(s_req);
    s_req.stage_name = "stage2";
    auto s2 = coordinator.reserve_compile_stage(s_req);
    CHECK(t_keep.ok() && s1.ok() && s2.ok());
    CHECK(gpu0_budget.used() == 700);

    CHECK(coordinator.cancel_owner(BudgetLeaseOwner::compile_stage) == 2);
    CHECK(s1.lease->cancelled());
    CHECK(s2.lease->cancelled());
    CHECK(t_keep.lease->active());
    CHECK(gpu0_budget.used() == 100);

    // 4. Pre-cancelled CancelSource prevents reservation.
    CancelSource pre_cancel;
    pre_cancel.cancel();
    CompileStageBudgetRequest cancelled_req;
    cancelled_req.selection = make_selection("cuda:0", "gpu", "cuda:0", "cuda");
    cancelled_req.bytes = 200;
    cancelled_req.stage_name = "never_runs";
    cancelled_req.cancel_token = pre_cancel.token();
    auto pre_res = coordinator.reserve_compile_stage(cancelled_req);
    CHECK(!pre_res.ok());
    CHECK(!pre_res.denied());
    CHECK(pre_res.status == BudgetAcquireStatus::cancelled);
    CHECK(!pre_res.lease.has_value());
    CHECK(gpu0_budget.used() == 100);

    // 5. Mid-flight CancelSource::cancel() immediately cancels attached active leases.
    CancelSource live_cancel;
    auto live_tensor = coordinator.reserve_tensor(
        400, BudgetResource::cuda(0), false, "live.tensor", live_cancel.token());
    CompileStageBudgetRequest live_stage_req;
    live_stage_req.selection = make_selection("cuda:0", "gpu", "cuda:0", "cuda");
    live_stage_req.bytes = 500;
    live_stage_req.stage_name = "live.stage";
    live_stage_req.cancel_token = live_cancel.token();
    auto live_stage = coordinator.reserve_compile_stage(live_stage_req);
    CHECK(live_tensor.ok() && live_stage.ok());
    CHECK(gpu0_budget.used() == 1000);

    live_cancel.cancel();
    CHECK(live_tensor.lease->cancelled());
    CHECK(live_stage.lease->cancelled());
    CHECK(live_tensor.lease->cancellation_requested());
    CHECK(gpu0_budget.used() == 100);

    // 6. cancel_all clears remaining active leases.
    CHECK(coordinator.cancel_all() == 1);
    CHECK(t_keep.lease->cancelled());
    CHECK(gpu0_budget.used() == 0);
    CHECK(coordinator.active_lease_count() == 0);
}

void test_constructor_validation_and_concurrency() {
    using namespace cx::tensor;

    bool threw = false;
    try {
        DeviceBudget wrong_cpu(128, BudgetResource::cuda(0));
        CompileDeviceBudgetCoordinator bad(wrong_cpu);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    threw = false;
    try {
        DeviceBudget cpu(128, BudgetResource::cpu());
        DeviceBudget dup0(64, BudgetResource::cuda(0));
        CompileDeviceBudgetCoordinator bad(cpu, {dup0, dup0});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    auto coordinator = CompileDeviceBudgetCoordinator::create(4096, {{0, 2048}});
    std::vector<std::thread> workers;
    for (int t = 0; t < 4; ++t) {
        workers.emplace_back([&coordinator, t]() {
            for (int i = 0; i < 100; ++i) {
                auto tensor_res = coordinator.reserve_tensor(
                    256, BudgetResource::cuda(0), true, "worker.tensor");
                CompileStageBudgetRequest req;
                req.selection = make_selection("cuda:0", "gpu", "cuda:0", "cuda");
                req.bytes = 256;
                req.stage_name = "worker.stage";
                req.allow_cpu_fallback = true;
                auto stage_res = coordinator.reserve_compile_stage(req);
                if ((i + t) % 3 == 0 && stage_res.ok()) {
                    stage_res.lease->cancel();
                }
                if (tensor_res.ok() && (i % 2 == 0)) {
                    tensor_res.lease->release();
                }
            }
        });
    }
    for (auto& w : workers) {
        w.join();
    }

    CHECK(coordinator.active_lease_count() == 0);
    CHECK(coordinator.used(BudgetResource::cpu()) == 0);
    CHECK(coordinator.used(BudgetResource::cuda(0)) == 0);
    CHECK(coordinator.available(BudgetResource::cpu()) == 4096);
    CHECK(coordinator.available(BudgetResource::cuda(0)) == 2048);
}

void test_actual_cpu_owner_shared_with_compile_lease() {
    using namespace cx::tensor;
    DeviceBudget cpu(16,BudgetResource::cpu());
    CompileDeviceBudgetCoordinator coordinator(cpu);
    auto buffer=BudgetedCpuBuffer::allocate(cpu,12);
    CHECK(buffer&&buffer->valid()&&buffer->size()==12);
    if(!buffer)return;
    buffer->bytes()[0]=std::byte{42};
    // Explicit GPU request is only a logical selection label: no device
    // registered or CUDA allocation. Its real CPU fallback lease shares
    // the buffer's actual budget and can be cancelled independently.
    CancelSource cancel;
    CompileStageBudgetRequest request;
    request.selection=make_selection("cuda:0","gpu","cuda:0","cuda");
    request.bytes=4;request.stage_name="compile.host-fallback";
    request.allow_cpu_fallback=true;request.cancel_token=cancel.token();
    auto stage=coordinator.reserve_compile_stage(request);
    CHECK(stage.ok()&&stage.fell_back()&&stage.granted_resource==BudgetResource::cpu());
    CHECK(cpu.used()==16&&coordinator.active_bytes(BudgetLeaseOwner::compile_stage,BudgetResource::cpu())==4);
    CHECK(!BudgetedCpuBuffer::allocate(cpu,1));
    cancel.cancel();
    CHECK(stage.lease&&stage.lease->cancelled());
    CHECK(cpu.used()==12&&coordinator.active_lease_count()==0);
    CHECK(buffer->bytes()[0]==std::byte{42});
    request.cancel_token=CancelToken{};
    auto retry=coordinator.reserve_compile_stage(request);
    CHECK(retry.ok()&&cpu.used()==16);
    if(retry.lease)retry.lease->release();
    CHECK(cpu.used()==12);
    buffer->release();
    CHECK(cpu.used()==0&&coordinator.active_lease_count()==0);
    std::puts("instrumentation: actual CPU owning bytes and structured compiler fallback lease share exact charge; cancellation, retry and release observed");
}
} // namespace

int main() {
    test_compile_device_resolution();
    test_shared_tensor_and_compile_stage_leases();
    test_cpu_fallback_and_unavailable_resources();
    test_raii_move_and_lifetime();
    test_cancellation_paths();
    test_constructor_validation_and_concurrency();
    test_actual_cpu_owner_shared_with_compile_lease();

    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    return 0;
}
