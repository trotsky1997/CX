#pragma once
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace cx::tensor {

enum class DType { f32, f64, f16, bf16, i32, i64, i8, u8 };
enum class ErrorCode { invalid_shape, overflow, dtype, index, bounds, noncontiguous,
                       invalid_axis, incompatible_shape, allocation, unsupported, device,
                       cancelled, graph, invalid_data, io };
struct Error { ErrorCode code; std::string message; };
template<class T> using Result = std::expected<T, Error>;
using Shape = std::vector<std::size_t>;
inline constexpr std::size_t max_rank = 8;
inline constexpr std::size_t default_max_bytes = 512u * 1024u * 1024u;

// Row-major logical shape, byte strides and byte offset into the backing storage.
struct Layout {
    DType dtype = DType::f32;
    Shape shape;
    std::vector<std::size_t> strides;
    std::size_t offset = 0;
};

std::size_t element_size(DType) noexcept;
Result<std::size_t> elements(const Shape&);
Result<Layout> contiguous_layout(DType, Shape);
Result<std::size_t> required_bytes(const Layout&);
bool is_contiguous(const Layout&);
Result<std::size_t> locate(const Layout&, std::span<const std::size_t> index, std::size_t storage_size);
Result<Layout> reshape(const Layout&, Shape);
Result<Layout> transpose(const Layout&, std::span<const std::size_t> permutation);
// Empty slices retain the parent byte offset: they contain no element address.
Result<Layout> slice(const Layout&, std::size_t axis, std::size_t first,
                     std::size_t last, std::size_t step = 1);
Result<Shape> broadcast_shape(const Shape&, const Shape&);
Shape broadcast_index(std::span<const std::size_t> output_index, const Shape& input_shape);
Shape index_from_linear(const Shape&, std::size_t linear);

} // namespace cx::tensor
