// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_dynamic_write.hpp"
#include <cstddef>
#include <vector>

namespace cx::model::capnp::dynamic {

// Owns the encoded values until finish(). The output is an ordinary,
// unpacked message whose root pointer addresses an inline-composite list.
class StructListBuilder {
    impl::StructLayout layout_;
    Options options_;
    std::vector<std::vector<std::byte>> values_;
public:
    explicit StructListBuilder(impl::StructLayout layout, Options options = {});

    // The declared layout must match the struct produced by encode().
    Result<void> append(const ::cx::json::value& value,
                        const schema::LayoutDocument& schema,
                        std::string_view root_name);

    // Also accepts an ordinary message with a struct root. Copies its bytes.
    Result<void> append_message(::cx::Bytes message);
    Result<::cx::Buffer> finish() const;
    std::size_t size() const noexcept { return values_.size(); }
    void clear() noexcept { values_.clear(); }
};

} // namespace cx::model::capnp::dynamic
