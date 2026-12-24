// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
#include <memory>

namespace cx::editor {

// Publishes the query material of a local CXTSP session. The source must
// remain stable during construction. Subsequent source changes are independent
// of the publication.
class CxtspReadonlyFactory {
public:
    explicit CxtspReadonlyFactory(const Session& source);

    // Each connection starts with fresh protocol state and private caches.
    // The protocol dispatch enforces read-only operations.
    Session connect() const;
    static constexpr bool read_only = true;

private:
    struct Material;
    std::shared_ptr<const Material> material_;
};

bool cxtsp_readonly_method(std::string_view method) noexcept;

} // namespace cx::editor
