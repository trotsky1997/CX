// SPDX-License-Identifier: Apache-2.0
#include <string_view>
struct CustomTraits : std::char_traits<wchar_t> {};
int main() { std::basic_string_view<wchar_t, CustomTraits> rejected; return 0; }
