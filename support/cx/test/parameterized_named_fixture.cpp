// SPDX-License-Identifier: Apache-2.0
#include "cx/test/parameterized_named_fixture.hpp"

namespace cx::test::detail {

std::string named_fixture_test_name(std::string_view base, std::string_view name) {
    return parameterized_name(base, named_case_label(name));
}

} // namespace cx::test::detail
