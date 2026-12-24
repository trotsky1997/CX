// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/core/buffer.hpp>
#include <cx/core/result.hpp>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace cx::model::capnp::impl {
struct Position {
    std::uint32_t segment = 0;
    std::uint64_t word = 0;
    std::size_t byte = 0;
    constexpr bool operator==(const Position&) const = default;
};
enum class ErrorCode {
    truncated, trailing_data, invalid_frame, limit, invalid_pointer, out_of_bounds,
    wrong_kind, invalid_text, unsupported_capability, invalid_layout, expired_builder,
    foreign_builder, invalid_packed, stream_finished, invalid_value, io_error
};
struct Error {
    ErrorCode kind;
    Position position{};
    std::string_view message;
    std::string_view code() const noexcept;
};
template<class T> using Result = ::cx::Result<T, Error>;
struct Limits {
    std::size_t max_message_bytes = 64 * 1024 * 1024;
    std::size_t max_segment_words = 8 * 1024 * 1024;
    std::size_t max_segments = 512;
    std::size_t max_depth = 64;
    std::uint64_t traversal_words = 8 * 1024 * 1024;
    std::size_t max_list_elements = 1000000;
};
struct StructLayout {
    std::uint16_t data_words = 0;
    std::uint16_t pointer_count = 0;
    constexpr bool operator==(const StructLayout&) const = default;
};
enum class ElementSize : std::uint8_t {
    empty = 0, bit = 1, byte = 2, two_bytes = 3, four_bytes = 4,
    eight_bytes = 5, pointer = 6, composite = 7
};
namespace detail {
struct ReadState;
struct BuildState;
struct Object {
    std::uint32_t segment = 0;
    std::uint64_t word = 0;
    StructLayout layout{};
    ElementSize element = ElementSize::empty;
    std::uint64_t count = 0;
    std::uint64_t words = 0;
    std::uint64_t data_bits = 0;
    std::uint8_t bit_start = 0;
    std::uint64_t landing = 0;
    bool has_landing = false;
    bool null = true;
    bool list = false;
};
Result<std::uint64_t> read_bits(const std::shared_ptr<ReadState>&, const Object&,
                              std::uint64_t offset, unsigned width);
Result<void> write_bits(const std::weak_ptr<BuildState>&, const Object&,
                        std::uint64_t offset, unsigned width, std::uint64_t bits);
template<class T> concept Scalar = (std::integral<T> || std::floating_point<T> || std::is_enum_v<T>) && sizeof(T) <= 8;
template<Scalar T> constexpr std::uint64_t bits(T value) noexcept {
    if constexpr (std::is_enum_v<T>) return bits(static_cast<std::underlying_type_t<T>>(value));
    else if constexpr (std::same_as<T, bool>) return value ? 1 : 0;
    else if constexpr (std::floating_point<T>) {
        if constexpr (sizeof(T) == 4) return std::bit_cast<std::uint32_t>(value);
        else return std::bit_cast<std::uint64_t>(value);
    } else return static_cast<std::uint64_t>(static_cast<std::make_unsigned_t<T>>(value));
}
template<Scalar T> constexpr T from_bits(std::uint64_t value) noexcept {
    if constexpr (std::is_enum_v<T>) return static_cast<T>(from_bits<std::underlying_type_t<T>>(value));
    else if constexpr (std::same_as<T, bool>) return value != 0;
    else if constexpr (std::floating_point<T>) {
        if constexpr (sizeof(T) == 4) return std::bit_cast<T>(static_cast<std::uint32_t>(value));
        else return std::bit_cast<T>(value);
    } else if constexpr (std::signed_integral<T>) return std::bit_cast<T>(static_cast<std::make_unsigned_t<T>>(value));
    else return static_cast<T>(value);
}
template<Scalar T> constexpr unsigned width = std::same_as<T, bool> ? 1 : sizeof(T) * 8;
}
class PointerReader;
class StructReader;
class ListReader;
class Reader {
    std::shared_ptr<detail::ReadState> state_;
    std::size_t consumed_ = 0;
    Reader(std::shared_ptr<detail::ReadState> state, std::size_t consumed)
        : state_(std::move(state)), consumed_(consumed) {}
public:
    Reader() = default;
    // Input storage must outlive every Reader and child view. No object bytes are copied.
    static Result<Reader> parse(::cx::Bytes input, Limits limits = {});
    // Reads the first frame; consumed_bytes() identifies the next message.
    static Result<Reader> parse_one(::cx::Bytes input, Limits limits = {});
    static Result<Reader> parse(const ::cx::Buffer& input, Limits limits = {}) { return parse(input.bytes(), limits); }
    static Result<Reader> parse(::cx::Buffer&&, Limits = {}) = delete;
    static Result<Reader> parse(const ::cx::Buffer&&, Limits = {}) = delete;
    static Result<Reader> parse(std::vector<std::byte>&&, Limits = {}) = delete;
    static Result<Reader> parse(const std::vector<std::byte>&&, Limits = {}) = delete;
    static Result<Reader> parse_one(std::vector<std::byte>&&, Limits = {}) = delete;
    static Result<Reader> parse_one(const std::vector<std::byte>&&, Limits = {}) = delete;
    PointerReader root() const;
    std::size_t consumed_bytes() const noexcept { return consumed_; }
    std::size_t segment_count() const noexcept;
    std::uint64_t remaining_traversal_words() const noexcept;
};
class PointerReader {
    std::shared_ptr<detail::ReadState> state_;
    std::uint32_t segment_ = 0;
    std::uint64_t word_ = 0;
    std::size_t depth_ = 0;
    bool absent_ = true;
    PointerReader(std::shared_ptr<detail::ReadState>, std::uint32_t, std::uint64_t,
                  std::size_t, bool absent = false);
    friend class Reader;
    friend class StructReader;
    friend class ListReader;
public:
    PointerReader() = default;
    bool is_null() const noexcept;
    Position position() const noexcept;
    // Capability indices are meaningful only in an explicit RPC payload table.
    Result<std::uint32_t> capability_index() const;
    Result<StructReader> as_struct() const;
    Result<ListReader> as_list() const;
    Result<std::string_view> text(std::string_view default_value = {}) const;
    Result<::cx::Bytes> data(::cx::Bytes default_value = {}) const;
};
class StructReader {
    std::shared_ptr<detail::ReadState> state_;
    detail::Object object_{};
    std::size_t depth_ = 0;
    StructReader(std::shared_ptr<detail::ReadState> state, detail::Object object, std::size_t depth)
        : state_(std::move(state)), object_(object), depth_(depth) {}
    friend class PointerReader;
    friend class ListReader;
public:
    StructReader() = default;
    StructLayout layout() const noexcept { return object_.layout; }
    Position position() const noexcept;
    template<detail::Scalar T> Result<T> scalar(std::uint64_t bit_offset, T default_value = {}) const {
        auto raw = detail::read_bits(state_, object_, bit_offset, detail::width<T>);
        if (!raw) return std::unexpected(raw.error());
        return detail::from_bits<T>(*raw ^ detail::bits(default_value));
    }
    PointerReader pointer(std::size_t index) const;
};
class ListReader {
    std::shared_ptr<detail::ReadState> state_;
    detail::Object object_{};
    std::size_t depth_ = 0;
    ListReader(std::shared_ptr<detail::ReadState> state, detail::Object object, std::size_t depth)
        : state_(std::move(state)), object_(object), depth_(depth) {}
    friend class PointerReader;
public:
    ListReader() = default;
    std::uint64_t size() const noexcept { return object_.count; }
    ElementSize element_size() const noexcept { return object_.element; }
    StructLayout structure_layout() const noexcept { return object_.layout; }
    Position position() const noexcept;
    Result<StructReader> structure(std::size_t index) const;
    Result<PointerReader> pointer(std::size_t index) const;
    template<detail::Scalar T> Result<T> scalar(std::size_t index) const {
        if (index >= size()) return std::unexpected(Error{ErrorCode::out_of_bounds, position(), "List index is outside the list"});
        const unsigned width = detail::width<T>;
        const unsigned actual = element_size() == ElementSize::empty ? 0 : element_size() == ElementSize::bit ? 1 :
            element_size() == ElementSize::byte ? 8 : element_size() == ElementSize::two_bytes ? 16 :
            element_size() == ElementSize::four_bytes ? 32 : element_size() == ElementSize::eight_bytes ? 64 : 0;
        if (element_size() == ElementSize::composite) {
            auto entry = structure(index);
            if (!entry) return std::unexpected(entry.error());
            return entry->template scalar<T>(0);
        }
        if (actual == 0 && element_size() == ElementSize::empty) return T{};
        if (actual != width) return std::unexpected(Error{ErrorCode::wrong_kind, position(), "List scalar width does not match"});
        auto bytes = object_; bytes.layout.data_words = 0;
        auto raw = detail::read_bits(state_, bytes, static_cast<std::uint64_t>(index) * width, width);
        if (!raw) return std::unexpected(raw.error());
        return detail::from_bits<T>(*raw);
    }
};
class PointerBuilder;
class StructBuilder;
class ListBuilder;
class Builder {
    std::shared_ptr<detail::BuildState> state_;
public:
    explicit Builder(Limits limits = {}, std::size_t preferred_segment_words = 1024);
    Builder(const Builder&) = delete;
    Builder& operator=(const Builder&) = delete;
    Builder(Builder&&) noexcept = default;
    Builder& operator=(Builder&&) noexcept = default;
    PointerBuilder root();
    Result<::cx::Buffer> finish() const;
    Result<::cx::Buffer> finish_packed() const;
    std::size_t segment_count() const noexcept;
};
class PointerBuilder {
    std::weak_ptr<detail::BuildState> state_;
    std::uint32_t segment_ = 0;
    std::uint64_t word_ = 0;
    PointerBuilder(std::weak_ptr<detail::BuildState>, std::uint32_t, std::uint64_t);
    friend class Builder;
    friend class StructBuilder;
    friend class ListBuilder;
public:
    PointerBuilder() = default;
    Result<void> clear();
    // Writes a capability index for an explicitly owned RPC payload.
    Result<void> set_capability_index(std::uint32_t index);
    Result<StructBuilder> init_struct(StructLayout layout);
    Result<ListBuilder> init_list(ElementSize element, std::size_t count);
    Result<ListBuilder> init_struct_list(StructLayout layout, std::size_t count);
    Result<void> set_text(std::string_view text);
    Result<void> set_data(::cx::Bytes data);
    // Aliases are permitted within one arena. The reader's traversal/depth budget bounds cycles.
    Result<void> set(const StructBuilder& object);
    Result<void> set(const ListBuilder& object);
};
class StructBuilder {
    std::weak_ptr<detail::BuildState> state_;
    detail::Object object_{};
    StructBuilder(std::weak_ptr<detail::BuildState> state, detail::Object object)
        : state_(std::move(state)), object_(object) {}
    friend class PointerBuilder;
    friend class ListBuilder;
public:
    StructBuilder() = default;
    StructLayout layout() const noexcept { return object_.layout; }
    template<detail::Scalar T> Result<void> set_scalar(std::uint64_t bit_offset, T value, T default_value = {}) {
        return detail::write_bits(state_, object_, bit_offset, detail::width<T>, detail::bits(value) ^ detail::bits(default_value));
    }
    Result<PointerBuilder> pointer(std::size_t index);
};
class ListBuilder {
    std::weak_ptr<detail::BuildState> state_;
    detail::Object object_{};
    ListBuilder(std::weak_ptr<detail::BuildState> state, detail::Object object)
        : state_(std::move(state)), object_(object) {}
    friend class PointerBuilder;
public:
    ListBuilder() = default;
    std::size_t size() const noexcept { return static_cast<std::size_t>(object_.count); }
    ElementSize element_size() const noexcept { return object_.element; }
    Result<StructBuilder> structure(std::size_t index);
    Result<PointerBuilder> pointer(std::size_t index);
    template<detail::Scalar T> Result<void> set_scalar(std::size_t index, T value) {
        if (index >= size()) return std::unexpected(Error{ErrorCode::out_of_bounds, {}, "List index is outside the list"});
        if (object_.element == ElementSize::composite) {
            auto item = structure(index);
            if (!item) return std::unexpected(item.error());
            return item->template set_scalar<T>(0, value);
        }
        const unsigned width = detail::width<T>;
        const unsigned actual = object_.element == ElementSize::bit ? 1 : object_.element == ElementSize::byte ? 8 :
            object_.element == ElementSize::two_bytes ? 16 : object_.element == ElementSize::four_bytes ? 32 :
            object_.element == ElementSize::eight_bytes ? 64 : 0;
        if (actual != width) return std::unexpected(Error{ErrorCode::wrong_kind, {}, "List scalar width does not match"});
        return detail::write_bits(state_, object_, static_cast<std::uint64_t>(index) * width, width, detail::bits(value));
    }
};
Result<::cx::Buffer> pack(::cx::Bytes unpacked, Limits limits = {});
Result<::cx::Buffer> unpack(::cx::Bytes packed, Limits limits = {});
// Owns incomplete transport bytes; next() returns an owning, complete unpacked frame.
// feed() and finish_input() do not manufacture a Reader borrowing temporary storage.
class FrameDecoder {
    Limits limits_;
    bool packed_ = false;
    bool finished_ = false;
    std::vector<std::byte> input_;
    std::vector<std::byte> unpacked_;
    Result<void> expand_available();
public:
    explicit FrameDecoder(bool packed = false, Limits limits = {}) : limits_(limits), packed_(packed) {}
    Result<void> feed(::cx::Bytes input);
    Result<std::optional<::cx::Buffer>> next();
    Result<void> finish_input();
    std::size_t buffered_bytes() const noexcept { return input_.size() + unpacked_.size(); }
};
} // namespace cx::model::capnp::impl
#ifndef CX_MODEL_CAPNP_BUILDING_MODULE
namespace cx::model::capnp {
#include "capnp/names.inc"
}
#endif
