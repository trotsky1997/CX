#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "logger.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace cx::logging {

// An absent replacement drops the field. An engaged replacement supplies
// the fixed value permitted for that field, including std::monostate.
struct FieldRedaction {
    std::string name;
    std::optional<FieldValue> replacement;
};

// Message replacement applies only when the category matches exactly.
struct MessageRedaction {
    std::string category;
    std::string replacement;
};

struct RedactionOptions {
    std::vector<FieldRedaction> fields;
    std::vector<MessageRedaction> messages;
};

// Owns the downstream sink and an immutable copy of the rules. Field names
// and categories are matched byte for byte, with no pattern interpretation.
class RedactingSink final : public Sink {
    const std::shared_ptr<Sink> sink_;
    const RedactionOptions options_;

    RedactingSink(std::shared_ptr<Sink>, RedactionOptions);

public:
    // Rejects a null sink, empty or duplicate rule keys, and valueless
    // replacement variants. Empty replacement strings are permitted.
    static Result<std::shared_ptr<RedactingSink>> create(std::shared_ptr<Sink>, RedactionOptions = {});

    Result<void> write(const Event&) override;
    Result<void> flush() override;
};

} // namespace cx::logging
