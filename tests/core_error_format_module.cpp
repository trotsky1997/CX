// SPDX-License-Identifier: Apache-2.0
import cx.core;

static_assert(sizeof(cx::Error) == 2);
constexpr bool format_contract() {
    char output[32]{};
    for (auto& byte : output) byte = '#';
    const auto error = cx::Error::overflow(cx::CoreOperation::try_mul);
    const auto result = error.format_into(output);
    constexpr char expected[] = "cx.core.overflow [try_mul]";
    if (result.written != sizeof(expected) - 1 || result.required != sizeof(expected) - 1)
        return false;
    for (decltype(result.written) i = 0; i < result.written; ++i)
        if (output[i] != expected[i]) return false;
    return output[result.written] == '#';
}
static_assert(format_contract());
int main() { return format_contract() ? 0 : 1; }
