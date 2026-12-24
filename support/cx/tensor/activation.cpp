// SPDX-License-Identifier: Apache-2.0
#include "activation.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>

namespace cx::tensor {

Result<Tensor> activate(TensorView input, ActivationOp operation, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto status = detail::f32_view(input); !status) return std::unexpected(status.error());
        if (static_cast<unsigned>(operation) > static_cast<unsigned>(ActivationOp::relu))
            return detail::fail(ErrorCode::unsupported, "Unknown activation");
        auto result = Tensor::allocate(DType::f32, input.layout.shape, max_bytes);
        if (!result) return std::unexpected(result.error());
        auto count = elements(input.layout.shape);
        if (!count) return std::unexpected(count.error());

        for (std::size_t i = 0; i < *count; ++i) {
            auto index = index_from_linear(input.layout.shape, i);
            auto value = read_f32(input, index);
            if (!value) return std::unexpected(value.error());
            const double x = *value;
            double output;
            if (std::isnan(x)) output = x;
            else if (operation == ActivationOp::relu) output = x > 0 ? x : 0.0;
            else if (operation == ActivationOp::tanh) output = std::tanh(x);
            else {
                const double e = std::exp(x >= 0 ? -x : x);
                const double sigmoid = x >= 0 ? 1 / (1 + e) : e / (1 + e);
                if (operation == ActivationOp::sigmoid) output = sigmoid;
                else if (x == -std::numeric_limits<double>::infinity()) output = -0.0;
                else if (operation == ActivationOp::silu) output = x * sigmoid;
                else output = 0.5 * x * (1 + std::erf(x / std::sqrt(2.0)));
            }
            auto written = write_f32(result->view(), index, static_cast<float>(output));
            if (!written) return std::unexpected(written.error());
        }
        return std::move(*result);
    });
}

} // namespace cx::tensor
