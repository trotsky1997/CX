// SPDX-License-Identifier: Apache-2.0
#include <cx/core/result.hpp>
#include <type_traits>

static_assert(sizeof(cx::Error) == 2);
static_assert(std::is_trivially_copyable_v<cx::Error>);
static_assert(std::is_standard_layout_v<cx::Error>);
static_assert(std::is_same_v<cx::Result<int>::value_type,int>);
static_assert(std::is_same_v<cx::Result<int>::error_type,cx::Error>);
static_assert(std::is_trivially_copyable_v<cx::Error::FormatResult>);
static_assert(static_cast<unsigned>(cx::ErrorCode::out_of_range) == 0);
static_assert(static_cast<unsigned>(cx::ErrorCode::invalid_shift) == 3);
static_assert(static_cast<unsigned>(cx::CoreOperation::none) == 0);
static_assert(static_cast<unsigned>(cx::CoreOperation::try_mul) == 5);
static_assert(static_cast<unsigned>(cx::CoreOperation::slice) == 10);
static_assert(noexcept(cx::Error::overflow().format_into(std::span<char>{})));
static_assert(cx::Error::overflow(cx::CoreOperation::try_mul).code() == "cx.core.overflow");
static_assert(cx::Error::overflow(cx::CoreOperation::try_mul).domain() == "cx.core");
static_assert(cx::Error::overflow(cx::CoreOperation::try_mul).operation() == "try_mul");

constexpr bool matches(cx::Error error, std::string_view expected) {
    const auto empty = error.format_into(std::span<char>{});
    if (empty.written != 0 || empty.required != expected.size())
        return false;
    const std::array<std::size_t, 4> capacities{0, 3, expected.size(), expected.size() + 1};
    for (const auto capacity : capacities) {
        std::array<char, 64> storage{};
        storage.fill('#');
        const auto result = error.format_into(std::span<char>(storage).subspan(1, capacity));
        const auto wanted = capacity < expected.size() ? capacity : expected.size();
        if (result.written != wanted || result.required != expected.size())
            return false;
        for (std::size_t i = 0; i < storage.size(); ++i) {
            const char want = i > 0 && i <= wanted ? expected[i - 1] : '#';
            if (storage[i] != want)
                return false;
        }
    }
    return true;
}

static_assert(matches(cx::Error::out_of_range(), "cx.core.out_of_range"));
static_assert(matches(cx::Error::overflow(cx::CoreOperation::try_mul),
                      "cx.core.overflow [try_mul]"));
static_assert(matches(cx::Error::division_by_zero(cx::CoreOperation::try_div),
                      "cx.core.division_by_zero [try_div]"));
static_assert(matches(cx::Error::invalid_shift(cx::CoreOperation::try_shl),
                      "cx.core.invalid_shift [try_shl]"));
static_assert(matches(cx::Error::out_of_range(cx::CoreOperation::bounded_make),
                      "cx.core.out_of_range [Bounded::make]"));
constexpr auto unknown_code = static_cast<cx::ErrorCode>(255);
constexpr auto unknown_operation = static_cast<cx::CoreOperation>(255);
static_assert(matches(cx::Error(unknown_code), "cx.core.unknown"));
static_assert(matches(cx::Error(unknown_code, cx::CoreOperation::try_add),
                      "cx.core.unknown [try_add]"));
static_assert(matches(cx::Error(cx::ErrorCode::overflow, unknown_operation),
                      "cx.core.overflow"));

int main(int argc, char **) {
    const auto operation = argc > 1 ? cx::CoreOperation::try_mul : cx::CoreOperation::none;
    const auto expected = argc > 1 ? "cx.core.overflow [try_mul]" : "cx.core.overflow";
    return matches(cx::Error::overflow(operation), expected) ? 0 : 1;
}
