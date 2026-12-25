// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
#include "editor_document_coordinates.hpp"

namespace cx::editor {
// Append while constructing the signature, so repeated parameter text cannot
// select the wrong occurrence. The protocol offsets are UTF-16 string units.
inline void append_signature_parameter(string& label, Json& parameters,
                                       const string& spelling, bool label_offsets) {
    if (!parameters.empty()) label += ", ";
    Json parameter_label = spelling;
    if (label_offsets) {
        const auto start = coordinate_detail::utf16_length(label);
        parameter_label = Json::array({start, start + coordinate_detail::utf16_length(spelling)});
    }
    label += spelling;
    parameters.push_back({{"label", std::move(parameter_label)}});
}
// Build signatureHelp from explicit compiler overload facts associated with the
// selected callee type. Returns null when the facts do not identify a complete
// overload set for this call.
Json signature_from_overloads(const Json& native_document, const string& text,
                              std::size_t callee_offset, const string& name,
                              std::size_t active_parameter,
                              const Json& selected_callee_type, bool label_offsets = false);
} // namespace cx::editor
