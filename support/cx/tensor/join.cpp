// SPDX-License-Identifier: Apache-2.0
#include "join.hpp"
#include "cpu_detail.hpp"
#include <limits>
namespace cx::tensor {
namespace {
Result<void> join_inputs(std::span<const TensorView> inputs, DType dtype) {
    for (const auto& input : inputs) {
        if (input.dtype() != dtype)
            return detail::fail(ErrorCode::dtype, "Join inputs must have matching dtypes");
        if (auto status = detail::view_status(input); !status)
            return std::unexpected(status.error());
    }
    return {};
}

Result<void> copy_join_element(const TensorView& input, const MutableTensorView& output,
                               const Shape& source, const Shape& destination) {
    auto from = locate(input.layout, source, input.storage.size());
    if (!from) return std::unexpected(from.error());
    auto to = locate(output.layout, destination, output.storage.size());
    if (!to) return std::unexpected(to.error());
    std::memcpy(output.storage.data() + *to, input.storage.data() + *from,
                element_size(input.dtype()));
    return {};
}
}

Result<Tensor> concatenate(std::span<const TensorView> inputs, std::size_t axis,
                           std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        if (inputs.empty()) return detail::fail(ErrorCode::invalid_shape, "Concatenate needs at least one input");
        const auto dtype = inputs.front().dtype();
        if (auto status = join_inputs(inputs, dtype); !status) return std::unexpected(status.error());
        Shape shape = inputs.front().shape();
        if (axis >= shape.size()) return detail::fail(ErrorCode::invalid_axis, "Concatenate axis is outside rank");
        std::size_t extent = 0;
        for (const auto& input : inputs) {
            if (input.shape().size() != shape.size())
                return detail::fail(ErrorCode::incompatible_shape, "Concatenate input ranks differ");
            for (std::size_t d = 0; d < shape.size(); ++d)
                if (d != axis && input.shape()[d] != shape[d])
                    return detail::fail(ErrorCode::incompatible_shape, "Concatenate non-axis dimensions differ");
            if (input.shape()[axis] > std::numeric_limits<std::size_t>::max() - extent)
                return detail::fail(ErrorCode::overflow, "Concatenate axis extent overflows");
            extent += input.shape()[axis];
        }
        shape[axis] = extent;
        auto output = Tensor::allocate(dtype, shape, max_bytes);
        if (!output) return std::unexpected(output.error());
        auto destination = output->view();
        std::size_t offset = 0;
        for (const auto& input : inputs) {
            auto count = elements(input.shape());
            if (!count) return std::unexpected(count.error());
            for (std::size_t i = 0; i < *count; ++i) {
                const auto source = index_from_linear(input.shape(), i);
                auto target = source;
                target[axis] += offset;
                if (auto status = copy_join_element(input, destination, source, target); !status)
                    return std::unexpected(status.error());
            }
            offset += input.shape()[axis];
        }
        return std::move(*output);
    });
}

Result<Tensor> stack(std::span<const TensorView> inputs, std::size_t axis,
                     std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        if (inputs.empty()) return detail::fail(ErrorCode::invalid_shape, "Stack needs at least one input");
        const auto dtype = inputs.front().dtype();
        if (auto status = join_inputs(inputs, dtype); !status) return std::unexpected(status.error());
        Shape shape = inputs.front().shape();
        if (axis > shape.size()) return detail::fail(ErrorCode::invalid_axis, "Stack axis is outside insertion range");
        if (shape.size() == max_rank) return detail::fail(ErrorCode::invalid_shape, "Stack output rank exceeds maximum");
        for (const auto& input : inputs)
            if (input.shape() != shape) return detail::fail(ErrorCode::incompatible_shape, "Stack input shapes differ");
        auto count = elements(shape);
        if (!count) return std::unexpected(count.error());
        shape.insert(shape.begin() + axis, inputs.size());
        auto output = Tensor::allocate(dtype, shape, max_bytes);
        if (!output) return std::unexpected(output.error());
        auto destination = output->view();
        for (std::size_t k = 0; k < inputs.size(); ++k) {
            for (std::size_t i = 0; i < *count; ++i) {
                const auto source = index_from_linear(inputs[k].shape(), i);
                auto target = source;
                target.insert(target.begin() + axis, k);
                if (auto status = copy_join_element(inputs[k], destination, source, target); !status)
                    return std::unexpected(status.error());
            }
        }
        return std::move(*output);
    });
}
Result<Tensor> pad(TensorView input,std::span<const std::size_t> before,std::span<const std::size_t> after,float value,std::size_t max_bytes){return detail::guard([&]()->Result<Tensor>{
    if(auto status=detail::f32_view(input);!status)return std::unexpected(status.error());const auto rank=input.layout.shape.size();if(before.size()!=rank||after.size()!=rank)return detail::fail(ErrorCode::invalid_shape,"Padding dimensions differ from input rank");Shape shape(rank);for(std::size_t i=0;i<rank;++i){const auto extent=input.layout.shape[i];if(before[i]>std::numeric_limits<std::size_t>::max()-extent||after[i]>std::numeric_limits<std::size_t>::max()-extent-before[i])return detail::fail(ErrorCode::overflow,"Padded extent overflows");shape[i]=before[i]+extent+after[i];}
    auto output=Tensor::allocate(DType::f32,shape,max_bytes);if(!output)return std::unexpected(output.error());auto count=elements(shape);if(!count)return std::unexpected(count.error());auto destination=output->view();for(std::size_t i=0;i<*count;++i){auto index=index_from_linear(shape,i);Shape source(rank);bool inside=true;for(std::size_t d=0;d<rank;++d){if(index[d]<before[d]||index[d]-before[d]>=input.layout.shape[d]){inside=false;break;}source[d]=index[d]-before[d];}float item=value;if(inside){auto original=read_f32(input,source);if(!original)return std::unexpected(original.error());item=*original;}auto written=write_f32(destination,index,item);if(!written)return std::unexpected(written.error());}return std::move(*output);
});}
}
