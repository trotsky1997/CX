// SPDX-License-Identifier: Apache-2.0
#include "editor_native_callable_signature.hpp"
#include "editor_native_type_graph.hpp"
#include <cx/analyzer/callable_signature.hpp>

namespace cx::editor {
Json native_callable_signature(const Session& session, const Json& params) {
    const auto graph = native_type_graph(session, params);
    auto result = cx::analyzer::callable_signature(params.at("typeId"), graph.at("nodes"), graph.at("truncated").get<bool>());
    result["snapshot"] = graph.at("snapshot");
    result["compilerMaterial"] = graph.at("compilerMaterial");
    for (const char* field : {"compileUnit", "reportUnit", "primaryUri"})
        if (graph.contains(field)) result[field] = graph.at(field);
    return result;
}
}
