// SPDX-License-Identifier: Apache-2.0
#pragma once
namespace cx {
struct Options;
// Actual CLI entry; configuration and regex ownership stay in their providers.
int pattern_command(const Options&);
}
