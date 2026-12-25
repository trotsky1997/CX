// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
namespace cx {
// Descriptor-only contract. This does not read files, verify identities or
// establish installation, execution, compiler ABI or physical SDK validity.
inline string sdk_profile_name(const Json &doc, bool cross) {
    if (!doc.is_object()) fail("sdk", "SDK descriptor must be an object");
    if (doc.contains("profile") && !doc.at("profile").is_string())
        fail("sdk", "SDK profile must be a string");
    const auto profile = doc.value("profile", string("full"));
    if (profile != "full" && !(profile == "core" && !cross))
        fail("sdk", "unsupported SDK profile");
    if (!cross && (!doc.contains("cxc") || !doc.at("cxc").is_string() ||
                   doc.at("cxc").get_ref<const string &>().empty()))
        fail("sdk", "a complete CX SDK requires CXC and its built-in Cpp2 frontend");
    return profile;
}
// Validate the declared WASM target pack contract without consulting any
// installed files. The ordered target list is part of the existing format.
inline void sdk_require_wasm_target_descriptor(const Json &doc, const string &target,
                                               const string &pack, const string &entry,
                                               const string &runner) {
    auto matches = [&](const char *key, const string &expected) {
        return doc.is_object() && doc.contains(key) && doc.at(key).is_string() &&
               doc.at(key) == expected;
    };
    const Json expected_targets =
        Strings{"wasm32-wasi", "wasm32-wasip2", "wasm32-wasip3", "wasm32-unknown-unknown"};
    if (!matches("format", "cx-target/1") || !matches("target", pack) ||
        !matches("entry", entry) || !matches("runner", runner) ||
        !doc.contains("targets") || doc.at("targets") != expected_targets)
        fail("target", "this target pack cannot build for " + target);
}
inline void sdk_require_declared_materials(const Json &files, const Strings &required) {
    if (!files.is_object()) fail("sdk", "SDK files must be an object");
    for (const auto &entry : required) {
        if (!files.contains(entry))
            fail("sdk", "required component missing from manifest: " + entry);
        if (!files.at(entry).is_object())
            fail("sdk", "invalid required component record: " + entry);
    }
}
} // namespace cx
