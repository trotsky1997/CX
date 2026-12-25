// SPDX-License-Identifier: Apache-2.0
#include <cx/app/capture.hpp>
#include <cx/compile_device_selection.hpp>
#include <cx/model.hpp>
#include <cx/tensor/compile_device_budget.hpp>
#include <cx/tensor/tensor.hpp>
#include <cx/tensor/matmul.hpp>
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <limits>
#include <string>

namespace {
using namespace cx::tensor;
struct StageReport {
    std::string schema;
    bool ok = false;
    std::string stage, requested, device;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&StageReport::schema>("schema"),
            cx::model::field<&StageReport::ok>("ok"), cx::model::field<&StageReport::stage>("stage"),
            cx::model::field<&StageReport::requested>("requested"), cx::model::field<&StageReport::device>("device"));
    }
};
bool fail(std::string_view reason) { std::cerr << reason << '\n'; return false; }

bool run_example(std::string_view stage_path, std::string_view source_path) {
    const auto file = std::filesystem::u8path(source_path);
    std::error_code error;
    const auto source_bytes = std::filesystem::file_size(file, error);
    constexpr std::size_t matrix_bytes = 4 * sizeof(float);
    constexpr std::size_t tensor_bytes = 3 * matrix_bytes;
    if (error || source_bytes > (std::numeric_limits<std::size_t>::max)() - tensor_bytes)
        return fail("Could not obtain the explicit CXC stage input size");
    const auto stage_bytes = static_cast<std::size_t>(source_bytes);
    const auto cpu = BudgetResource::cpu();
    auto coordinator = CompileDeviceBudgetCoordinator::create(tensor_bytes + stage_bytes);
    auto tensor_lease = coordinator.reserve_tensor(tensor_bytes,cpu,false,"owned matrix operands and product");
    if (!tensor_lease.ok() || !tensor_lease.lease) return fail(tensor_lease.reason);
    auto left = Tensor::allocate(DType::f32,{2,2},matrix_bytes);
    auto right = Tensor::allocate(DType::f32,{2,2},matrix_bytes);
    if (!left || !right) return fail("Could not allocate CPU matrix operands");
    const std::array<float,4> a{1,2,3,4}, b{1,0,3,2}, expected{7,4,15,8};
    for (std::size_t i=0;i<a.size();++i) {
        const std::array<std::size_t,2> index{i/2,i%2};
        if (!write_f32(left->view(),index,a[i]) || !write_f32(right->view(),index,b[i]))
            return fail("Could not write matrix value");
    }
    auto tensor = matmul(left->view(),right->view(),matrix_bytes);
    if (!tensor || tensor->shape()!=Shape{2,2}) return fail("CPU F32 matrix multiplication failed");
    if (left->view().storage.size()+right->view().storage.size()+tensor->view().storage.size()!=tensor_bytes)
        return fail("Matrix storage charge differs");
    for (std::size_t i=0;i<expected.size();++i) {
        const auto value=read_f32(tensor->view(),std::array<std::size_t,2>{i/2,i%2});
        if (!value || *value!=expected[i]) return fail("CPU matrix product differs");
    }
    // Independent output remains owned if either input is later changed.
    if (!write_f32(left->view(),std::array<std::size_t,2>{0,0},-1.0f))
        return fail("Could not mutate source matrix");
    auto matrix_value = read_f32(tensor->view(),std::array<std::size_t,2>{0,0});
    if (!matrix_value || *matrix_value!=expected[0]) return fail("CPU matrix result is not independent");

    CompileStageBudgetRequest request;
    request.selection = {"cpu","cxc","cpu","native","explicit local byte classification"};
    request.bytes = stage_bytes;
    request.stage_name = "byte-classification";
    auto stage_lease = coordinator.reserve_compile_stage(request);
    if (!stage_lease.ok() || !stage_lease.lease) return fail(stage_lease.reason);
    const auto full_charge = coordinator.used(cpu);
    if (!full_charge || *full_charge != tensor_bytes + stage_bytes ||
        !coordinator.reserve_tensor(1,cpu).denied()) return fail("Shared resource admission failed");

    cx::app::ProcessCommand command;
    auto executable = cx::Text::from_utf8(stage_path);
    if (!executable) return fail("Stage executable must be UTF-8");
    command.executable = std::move(*executable);
    for (std::string_view arg : {std::string_view("classify"),std::string_view("--device"),std::string_view("cpu"),source_path}) {
        auto text = cx::Text::from_utf8(arg);
        if (!text) return fail("Stage argument must be UTF-8");
        command.argv.push_back(std::move(*text));
    }
    cx::app::CaptureOptions options;
    options.deadline = std::chrono::steady_clock::now() + std::chrono::seconds{15};
    const auto captured = cx::app::run_capture(command,options);
    if (!captured) return fail("Could not run the local CXC stage");
    if (!captured->status.exited() || captured->status.value != 0 || captured->stdout_truncated || captured->stderr_truncated) {
        const auto err = captured->stderr_bytes.bytes();
        if (!err.empty()) std::cerr.write(reinterpret_cast<const char*>(err.data()),err.size());
        return fail("CXC stage did not complete successfully");
    }
    const auto bytes = captured->stdout_bytes.bytes();
    const std::string report(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    cx::model::options model;
    model.extra_fields = cx::model::extra::ignore;
    const auto actual = cx::model::validate_json<StageReport>(report,model);
    if (!actual || !actual->ok || actual->schema != "cxc.gpu-stage.v1" ||
        actual->stage != "byte-classification" || actual->requested != "cpu" || actual->device != "cpu")
        return fail("Unexpected native CXC classification report");

    stage_lease.lease->release();
    const auto released_charge = coordinator.used(cpu);
    if (!released_charge || *released_charge != tensor_bytes) return fail("Stage charge was not released");
    auto next = coordinator.reserve_compile_stage(request);
    if (!next.ok() || !next.lease) return fail("Released stage budget was not reusable");
    const auto retry_charge = coordinator.used(cpu);
    next.lease->release();
    const auto final_charge = coordinator.used(cpu);
    if (!retry_charge || !final_charge || *retry_charge != *full_charge || *final_charge != tensor_bytes)
        return fail("Retry did not preserve budget ownership");
    std::cout << report << "tensor[0,0]=" << *matrix_value << " stage_device=" << actual->device
              << " tensor_bytes=" << tensor_bytes << " stage_bytes=" << stage_bytes
              << " shared_charge=" << *full_charge << " after_release=" << *released_charge
              << " retry_charge=" << *retry_charge << " after_retry_release=" << *final_charge << '\n';
    return true;
}
}
int main(int argc,char** argv) {
    if (argc != 3) { std::cerr << "usage: cx-tensor-compile-budget-example <stage> <source>\n"; return 2; }
    return run_example(argv[1],argv[2]) ? 0 : 1;
}
