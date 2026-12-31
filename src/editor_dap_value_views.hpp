// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "document.hpp"
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::editor {

// Owned debugger values supplied by the local provider. No addresses or target
// memory are consulted. Containers own their descendants by value.
class DapLocalValue {
public:
    enum class Kind { scalar, text, object, array, result, unavailable, optimized };
    using Fields = std::vector<std::pair<string, DapLocalValue>>;
    using Elements = std::vector<DapLocalValue>;

    static DapLocalValue scalar(string display, string type);
    static DapLocalValue text(string value);
    static DapLocalValue object(Fields fields, string type = "object");
    static DapLocalValue array(Elements elements, string type = "array");
    static DapLocalValue result(bool ok, DapLocalValue payload);
    static DapLocalValue unavailable(string reason = {});
    static DapLocalValue optimized(string reason = {});
    // Convert a cx-model JSON value, copying its contents. Object keys follow
    // the iteration order of Json. Binary/discarded values are unsupported.
    static DapLocalValue from_json(const Json& value);
    Kind kind() const noexcept { return kind_; }

private:
    explicit DapLocalValue(Kind kind) : kind_(kind) {}
    Kind kind_;
    string display_, type_;
    Fields fields_;
    Elements elements_;
    friend class DapValueViews;
};

class DapValueReferenceError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// One instance per DAP session, used on its session thread. References remain
// stable until clear() or begin_stop(). Reference numbers are never recycled
// during the instance's lifetime, including across stops.
class DapValueViews {
public:
    using Reference = std::int64_t;
    DapValueViews() = default;
    DapValueViews(const DapValueViews&) = delete;
    DapValueViews& operator=(const DapValueViews&) = delete;

    // Invalidate the preceding stop before publishing any new frames.
    void begin_stop();
    // Invalidate all references on resume, disconnect, or session shutdown.
    void clear();
    // Publish one owned locals snapshot for a frame. Frame IDs must be unique
    // within a stop. Returns the positive variablesReference for its scope.
    Reference add_frame(std::int64_t frame_id, DapLocalValue::Fields locals);
    Reference frame_reference(std::int64_t frame_id) const;
    // Return the DAP response body {"variables": [...]}. Empty filter means
    // both kinds. start/count apply after filtering; count zero means all
    // remaining children. Negative values and unknown filters are rejected.
    Json variables(Reference reference, const string& filter = {},
                   std::int64_t start = 0, std::int64_t count = 0);
    // Look up an exact name among the frame's immediate locals. Missing or
    // duplicate names return nullopt. Unknown, stale, and non-root references
    // throw DapValueReferenceError. Compound values retain their DAP handles.
    std::optional<Json> lookup_local(Reference locals_reference, std::string_view name);

private:
    struct Frame {
        DapLocalValue root;
        Reference reference = 0;
    };
    struct Entry {
        const DapLocalValue* value;
        Reference reference;
    };
    std::map<std::int64_t, Frame> frames_;
    std::map<Reference, const DapLocalValue*> references_;
    std::map<const DapLocalValue*, Reference> reverse_;
    Reference next_ = 1;
    bool stopped_ = false;

    Reference reference_for(const DapLocalValue& value);
    Json describe(const string& name, const DapLocalValue& value);
    static DapLocalValue from_json_at(const Json& value, unsigned depth);
    friend class DapLocalValue;
};

} // namespace cx::editor
