// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
bool signature_parameter_offsets_supported(const Json& capabilities);
Json adapt_native_signature_active_parameters(Json result, std::size_t active_parameter,
                                              const Json& capabilities);
enum class NativeSignatureStatus { unavailable, available, conflicting };
struct NativeSignatureSelection {
    NativeSignatureStatus status = NativeSignatureStatus::unavailable;
    Json value = nullptr;
};
NativeSignatureSelection select_native_signature(const Json& native_document, const string& text,
                          std::size_t callee_offset, const string& name,
                          std::size_t active_parameter, bool label_offsets = false);
Json signature_help_for_model(const Json& model, const Json* native_document, const string& text,
                              std::size_t offset, const Json& capabilities);
Json signature_from_facts(const Json& native_document, const string& text,
                          std::size_t callee_offset, const string& name,
                          std::size_t active_parameter, bool label_offsets = false);
}
