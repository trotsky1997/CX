// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"

namespace cx::cps {

enum class LockErrorCode {
    invalid_record,
    package_not_found,
    version_mismatch,
    component_mismatch,
    configuration_mismatch,
    platform_mismatch
};

struct LockError {
    LockErrorCode code;
    string message;
};

template<class T> using LockResult = std::expected<T, LockError>;

// An owning snapshot. All strings and JSON values are copied from the supplied
// Package and Resolution; usage arrays retain their original order.
struct LockRecord {
    string descriptor; // Logical descriptor identity, not a filesystem lookup.
    string name;
    string version;
    string version_schema;
    string component;
    string configuration;
    Json platform = Json::object();
    Usage usage;
};

// Build records for the components selected by resolution. Each selected row
// must identify a package by "package" or "name" and may supply "component"
// and "configuration". Package and resolution objects are not modified.
LockResult<std::vector<LockRecord>> make_lock_records(
    const std::vector<Package>& packages, const Resolution& resolution);

Json lock_record_json(const LockRecord& record);
LockResult<LockRecord> lock_record_from_json(const Json& value);

// Restore only from the supplied package set, requiring exact package name,
// version, component, configuration, and platform equality. No filesystem or
// hash checks are performed.
LockResult<std::size_t> restore_lock_record(
    const LockRecord& record, const std::vector<Package>& packages);

} // namespace cx::cps
