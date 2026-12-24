#include <array>
#include <cstdint>
#include <iostream>
#include <string_view>

#include "cx/core/error_context.hpp"
#include "cx/core/result.hpp"

// A domain error can remain the root while safe numeric context is added.
struct DecodeError {
    constexpr std::string_view code() const noexcept { return "app.decode.invalid"; }
};

int main() {
    auto error = cx::with_context(DecodeError{}, {cx::ContextKey::stage, 3});
    (void)error.push_context({cx::ContextKey::byte_offset, 128});
    std::array<char, 96> text{};
    const auto formatted = error.format_into(text);
    std::cout.write(text.data(), static_cast<std::streamsize>(formatted.written));
    std::cout << '\n';

    auto core_error = cx::with_context(
        cx::Error::overflow(cx::CoreOperation::try_mul),
        {cx::ContextKey::item_index, 12});
    (void)core_error.push_context({cx::ContextKey::limit, 4096});
    // If later frames exceed the fixed bound, push_context returns false and
    // format_into appends a truncation marker while preserving the root error.
}
