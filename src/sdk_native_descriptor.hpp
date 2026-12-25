// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
namespace cx {
// Declaration shape only: no SDK files, compiler or identity verification.
inline bool sdk_descriptor_string(const Json &doc, const char *key, const string &expected) {
    return doc.is_object() && doc.contains(key) && doc.at(key).is_string() &&
           doc.at(key) == expected;
}
inline void sdk_require_host_descriptor(const Json &doc, const string &host) {
    if (!sdk_descriptor_string(doc, "platform", host) ||
        !doc.contains("files") || !doc.at("files").is_object())
        fail("sdk", "an SDK for " + host + " is required");
}
inline void sdk_require_native_descriptor(const Json &doc, const string &host, const string &entry) {
    if (!sdk_descriptor_string(doc, "format", "cx-sdk/1") ||
        !sdk_descriptor_string(doc, "entry", entry))
        fail("sdk", "use a native CX SDK for " + host);
}
// Cross-pack identity metadata only; these are the existing native
// provider coordinates, not evidence that a cross compiler is installed.
inline void sdk_require_native_cross_descriptor(const Json &doc, const string &target,
                                                 bool windows) {
    const bool common = sdk_descriptor_string(doc, "format", "cx-target/1") &&
                        sdk_descriptor_string(doc, "target", target);
    const bool specific = windows
        ? sdk_descriptor_string(doc, "entry", "bin/cxc") &&
          sdk_descriptor_string(doc, "triple", "x86_64-w64-mingw32") &&
          sdk_descriptor_string(doc, "runner", "external")
        : target == "linux-arm64" &&
          sdk_descriptor_string(doc, "entry", "bin/aarch64-linux-gnu-g++-16") &&
          sdk_descriptor_string(doc, "runner", "bin/qemu-aarch64-static");
    if (!common || !specific)
        fail("target", "this target pack cannot build for " + target);
}
} // namespace cx
