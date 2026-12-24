#pragma once
// SPDX-License-Identifier: Apache-2.0

#include <cstddef>
#include <string>
#include <string_view>

namespace cx::upstream_native {

// Encode one nonempty shard as a single gzip stream. Limits are in bytes.
// Throws cx::internal::Failure with code catalog_compression for invalid input,
// exceeded limits, or compression errors. Allocation failures may propagate.
std::string encode_catalog_gzip(std::string_view input,
                                std::size_t max_expanded,
                                std::size_t max_compressed);

} // namespace cx::upstream_native
