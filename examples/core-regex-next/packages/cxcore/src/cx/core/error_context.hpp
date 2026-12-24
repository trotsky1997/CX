#pragma once
// SPDX-License-Identifier: Apache-2.0

#if !defined(CX_CORE_BUILDING_MODULE)
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#endif

namespace cx {

enum class ContextKey : std::uint8_t {
    operation,
    stage,
    byte_offset,
    item_index,
    limit,
    attempt,
};

struct ContextEntry {
    ContextKey key{};
    std::uint64_t value{};
    constexpr bool operator==(const ContextEntry&) const noexcept = default;
};

template <class E, std::size_t Capacity = 4>
class ErrorContext {
    static_assert(Capacity <= 32, "ErrorContext capacity is limited to 32 frames");
    E root_;
    std::array<ContextEntry, Capacity> frames_{};
    std::size_t size_{};
    bool truncated_{};

    static constexpr std::string_view key_name(ContextKey key) noexcept {
        switch (key) {
        case ContextKey::operation: return "operation";
        case ContextKey::stage: return "stage";
        case ContextKey::byte_offset: return "byte_offset";
        case ContextKey::item_index: return "item_index";
        case ContextKey::limit: return "limit";
        case ContextKey::attempt: return "attempt";
        }
        return "unknown";
    }

    struct Writer {
        std::span<char> output;
        std::size_t written{};
        std::size_t required{};
        constexpr void put(char c) noexcept {
            if (written < output.size()) output[written++] = c;
            if (required != std::numeric_limits<std::size_t>::max()) ++required;
        }
        constexpr void append(std::string_view s) noexcept {
            for (char c : s) put(c);
        }
        constexpr void number(std::uint64_t value) noexcept {
            char digits[20];
            std::size_t count = 0;
            do { digits[count++] = static_cast<char>('0' + value % 10); value /= 10; } while (value != 0);
            while (count != 0) put(digits[--count]);
        }
    };

  public:
    using FormatResult = struct { std::size_t written; std::size_t required; };
    static constexpr std::size_t capacity = Capacity;

    template <class U>
        requires std::constructible_from<E, U&&>
    constexpr explicit ErrorContext(U&& root) noexcept(std::is_nothrow_constructible_v<E, U&&>)
        : root_(std::forward<U>(root)) {}

    ErrorContext(const ErrorContext&) = default;
    ErrorContext(ErrorContext&&) noexcept(std::is_nothrow_move_constructible_v<E>) = default;
    ErrorContext& operator=(const ErrorContext&) = default;
    ErrorContext& operator=(ErrorContext&&) noexcept(std::is_nothrow_move_assignable_v<E>) = default;

    [[nodiscard]] constexpr const E& cause() const& noexcept { return root_; }
    const E& cause() const&& = delete;

    [[nodiscard]] constexpr std::span<const ContextEntry> frames() const& noexcept {
        return {frames_.data(), size_};
    }
    std::span<const ContextEntry> frames() const&& = delete;

    [[nodiscard]] constexpr std::size_t size() const noexcept { return size_; }
    [[nodiscard]] constexpr bool truncated() const noexcept { return truncated_; }

    [[nodiscard]] constexpr bool push_context(ContextEntry entry) & noexcept {
        if (size_ == Capacity) { truncated_ = true; return false; }
        frames_[size_++] = entry;
        return true;
    }

    [[nodiscard]] constexpr auto code() const noexcept(noexcept(std::declval<const E&>().code()))
        requires requires(const E& e) { e.code(); }
    { return root_.code(); }

    [[nodiscard]] constexpr FormatResult format_into(std::span<char> buffer) const noexcept {
        Writer w{buffer};
        if constexpr (requires(const E& e) { e.code(); }) w.append(root_.code());
        else w.append("cx.context.unknown");
        for (std::size_t i = 0; i < size_; ++i) {
            w.append(i == 0 ? " [" : ", ");
            w.append(key_name(frames_[i].key)); w.put('='); w.number(frames_[i].value);
        }
        if (size_ != 0) w.put(']');
        if (truncated_) w.append(" [truncated]");
        return {w.written, w.required};
    }
};

template <class E>
[[nodiscard]] constexpr auto with_context(E&& error, ContextEntry entry)
    noexcept(std::is_nothrow_constructible_v<std::remove_cvref_t<E>, E&&>) {
    using Root = std::remove_cvref_t<E>;
    ErrorContext<Root> result(std::forward<E>(error));
    (void)result.push_context(entry);
    return result;
}

} // namespace cx
