// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/tensor.hpp>
#include <cx/tensor/matmul.hpp>
#include <cx/tensor/model_tensor_metadata.hpp>

#include <array>
#include <cstddef>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace {
using namespace cx::tensor;

bool report_tensor_error(std::string_view operation, const Error& error) {
    std::cerr << operation << ": " << error.message << '\n';
    return false;
}

bool report_metadata_error(std::string_view operation, ModelTensorMetadataError error) {
    std::cerr << operation << ": metadata error " << static_cast<int>(error) << '\n';
    return false;
}

template<std::size_t N>
bool fill_matrix(Tensor& tensor, const std::array<float, N>& values, std::size_t columns) {
    for (std::size_t i = 0; i < N; ++i) {
        const std::array<std::size_t, 2> index{i / columns, i % columns};
        auto written = write_f32(tensor.view(), index, values[i]);
        if (!written) return report_tensor_error("write_f32", written.error());
    }
    return true;
}

bool same_metadata(const ModelTensorMetadata& a, const ModelTensorMetadata& b) {
    return a.shape == b.shape && a.strides == b.strides && a.dtype == b.dtype &&
           a.device == b.device && a.gguf_name == b.gguf_name && a.parameter == b.parameter;
}

bool run_example() {
    auto a = Tensor::allocate(DType::f32, {2, 3});
    if (!a) return report_tensor_error("allocate A", a.error());
    auto b = Tensor::allocate(DType::f32, {3, 2});
    if (!b) return report_tensor_error("allocate B", b.error());

    constexpr std::array<float, 6> av{1, 2, 3, 4, 5, 6};
    constexpr std::array<float, 6> bv{7, 8, 9, 10, 11, 12};
    if (!fill_matrix(*a, av, 3) || !fill_matrix(*b, bv, 2)) return false;

    auto output = matmul(a->view(), b->view());
    if (!output) return report_tensor_error("matmul", output.error());
    if (output->dtype() != DType::f32 || output->shape() != Shape{2, 2}) {
        std::cerr << "Unexpected output dtype or shape\n";
        return false;
    }

    constexpr std::array<float, 4> expected{58, 64, 139, 154};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const std::array<std::size_t, 2> index{i / 2, i % 2};
        auto value = read_f32(output->view(), index);
        if (!value) return report_tensor_error("read_f32", value.error());
        if (*value != expected[i]) {
            std::cerr << "Unexpected value at " << index[0] << ',' << index[1]
                      << " got " << *value << " expected " << expected[i] << '\n';
            return false;
        }
    }

    constexpr std::string_view identity = "example.matmul.weight";
    auto metadata = model_tensor_metadata(*output, identity, std::nullopt);
    if (!metadata) return report_metadata_error("model_tensor_metadata", metadata.error());
    if (metadata->shape != output->shape() || metadata->strides != output->layout().strides ||
        metadata->dtype != DType::f32 || metadata->device != "cpu" ||
        metadata->gguf_name != std::optional<std::string>{identity} || metadata->parameter) {
        std::cerr << "Output metadata does not describe the expected tensor\n";
        return false;
    }
    auto json = encode_model_tensor_metadata_json(*metadata);
    if (!json) return report_metadata_error("encode metadata", json.error());
    auto decoded = decode_model_tensor_metadata_json(*json);
    if (!decoded) return report_metadata_error("decode metadata", decoded.error());
    if (!same_metadata(*metadata, *decoded)) {
        std::cerr << "Metadata JSON round trip changed the tensor identity or layout\n";
        return false;
    }
    std::cout << *json << '\n';
    return true;
}
} // namespace

int main() {
    return run_example() ? 0 : 1;
}
