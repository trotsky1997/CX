// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_catalog.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace cx::upstream_native {

enum class LocalExportFormat {
    jsonl,
    csv,
};

struct LocalExportOptions {
    LocalExportFormat format = LocalExportFormat::jsonl;
    std::size_t max_output_bytes = 16u * 1024u * 1024u;
    std::size_t max_records = 100000;
};

// Export the records selected by query_catalog as owned text. The projection
// has stable identity columns and a platform availability object. A record
// that would exceed either output bound is rejected; output is never truncated.
Json export_catalog_local(const std::vector<Catalog>& catalogs,
                          const Query& query,
                          const LocalExportOptions& options = {});

} // namespace cx::upstream_native
