// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
enum class Digest { sha256, sha384, sha512 };
// Raw digest bytes. Keep the wire encoding separate (hexadecimal or SRI).
string file_digest(const Path &file, Digest algorithm);
#ifdef _WIN32
string checked_file_hash(const Path &file, uint64_t size, const Path &destination);
#endif
} // namespace cx
