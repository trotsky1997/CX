#pragma once
// SPDX-License-Identifier: Apache-2.0
namespace cx::test {
// Actual scalar storage of each bounded ordinary Native test case:
// admitted assertions, failures, assertion-limit flag, invalid diagnostic flag.
using NativeTestResultStorage = unsigned int[4];
}
