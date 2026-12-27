// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <iosfwd>

namespace cx {
enum class Digest { sha256, sha384, sha512 };
// Raw digest bytes. Keep the wire encoding separate (hexadecimal or SRI).
string file_digest(const Path &file, Digest algorithm);
// Hash exactly the declared number of bytes and inspect at most one more.
// The bound remains effective when an input grows without reaching EOF.
string bounded_digest(std::istream &input, Digest algorithm, uint64_t size);
string bounded_file_hash(const Path &file, uint64_t size);
#ifdef _WIN32
string checked_file_hash(const Path &file, uint64_t size, const Path &destination);
#endif
} // namespace cx
