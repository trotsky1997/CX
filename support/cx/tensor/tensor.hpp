#pragma once
#include "layout.hpp"
#include <cx/core/buffer.hpp>
#include <utility>

namespace cx::tensor {

struct TensorView {
    Layout layout;
    cx::Bytes storage;
    DType dtype() const noexcept { return layout.dtype; }
    const Shape& shape() const noexcept { return layout.shape; }
};
struct MutableTensorView {
    Layout layout;
    cx::MutableBytes storage;
    DType dtype() const noexcept { return layout.dtype; }
    const Shape& shape() const noexcept { return layout.shape; }
    operator TensorView() const { return {layout, storage}; }
};

// Owning CPU tensor. Views borrow storage and remain valid while the owner
// lives; moves preserve the allocation. A Tensor does not resize in place.
class Tensor {
    Layout layout_;
    cx::Buffer storage_;
    static Result<Tensor> allocate_layout(Layout, std::size_t);
    Tensor(Layout layout, cx::Buffer storage)
        : layout_(std::move(layout)), storage_(std::move(storage)) {}
public:
    Tensor(Tensor&&) noexcept = default;
    Tensor& operator=(Tensor&&) noexcept = default;
    Tensor(const Tensor&) = delete;
    Tensor& operator=(const Tensor&) = delete;
    static Result<Tensor> allocate(DType, Shape, std::size_t max_bytes = default_max_bytes);
    static Result<Tensor> zeros(DType dtype, Shape shape, std::size_t max_bytes=default_max_bytes) { return allocate(dtype,std::move(shape),max_bytes); }
    DType dtype() const noexcept { return layout_.dtype; }
    const Shape& shape() const noexcept { return layout_.shape; }
    static Result<Tensor> from_bytes(DType, Shape, cx::Bytes, std::size_t max_bytes = default_max_bytes);
    Result<Tensor> clone() const;
    const Layout& layout() const noexcept { return layout_; }
    TensorView view() const & { return {layout_, storage_.bytes()}; }
    MutableTensorView view() & { return {layout_, storage_.bytes()}; }
    TensorView view() const && = delete;
    MutableTensorView view() && = delete;
};
Result<Tensor> pack(TensorView, std::size_t max_bytes=default_max_bytes);
Result<float> read_f32(TensorView, std::span<const std::size_t>);
Result<void> write_f32(MutableTensorView, std::span<const std::size_t>, float);
} // namespace cx::tensor
