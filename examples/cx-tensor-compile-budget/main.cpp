// SPDX-License-Identifier: Apache-2.0
#include <cx/app/capture.hpp>
#include <cx/compile_device_selection.hpp>
#include <cx/model.hpp>
#include <cx/tensor/compile_device_budget.hpp>
#include <cx/tensor/tensor.hpp>
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>\n#include <limits>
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
    constexpr std::size_t tensor_bytes = 4 * sizeof(float);
    if (error || source_bytes > (std::numeric_limits<std::size_t>::max)() - tensor_bytes)
        return fail("Could not obtain the explicit CXC stage input size");
    const auto stage_bytes = static_cast<std::size_t>(source_bytes);
    const auto cpu = BudgetResource::cpu();
    auto coordinator = CompileDeviceBudgetCoordinator::create(tensor_bytes + stage_bytes);
    auto tensor_lease = coordinator.reserve_tensor(tensor_bytes,cpu,false,"owned matrix");
    if (!tensor_lease.ok() || !tensor_lease.lease) return fail(tensor_lease.reason);
    auto tensor = Tensor::allocate(DType::f32,{2,2});
    if (!tensor) return fail(tensor.error().message);
    const std::array<std::size_t,2> index{0,0};
    if (!write_f32(tensor->view(),index,7.0f)) return fail("Could not write matrix value");
    if (tensor->view().storage.size() != tensor_bytes) return fail("Matrix storage charge differs");
    auto matrix_value = read_f32(tensor->view(),index);
    if (!matrix_value) return fail(matrix_value.error().message);

    CompileStageBudgetRequest request;
    request.selection = {"cpu","cxc","cpu","native","explicit local byte classification"};
    request.bytes = stage_bytes;
    request.stage_name = "byte-classification";
    auto stage_lease = coordinator.reserve_compile_stage(request);
    if (!stage_lease.ok() || !stage_lease.lease) return fail(stage_lease.reason);
    if (coordinator.used(cpu) != tensor_bytes + stage_bytes ||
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
        actual->stage != "byte-classification" || actual->device != "cpu")
        return fail("Unexpected native CXC classification report");

    stage_lease.lease->release();
    if (coordinator.used(cpu) != tensor_bytes) return fail("Stage charge was not released");
    auto next = coordinator.reserve_compile_stage(request);
    if (!next.ok() || !next.lease) return fail("Released stage budget was not reusable");
    next.lease->release();
    std::cout << report << "tensor[0,0]=" << *matrix_value << " stage_device=" << actual->device << '\n';
    return true;
}
}
int main(int argc,char** argv) {
    if (argc != 3) { std::cerr << "usage: cx-tensor-compile-budget-example <stage> <source>\n"; return 2; }
    return run_example(argv[1],argv[2]) ? 0 : 1;
}
