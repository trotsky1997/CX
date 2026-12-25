// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_decomposition.hpp"
#include "editor_native_type_graph.hpp"
#include <cx/analyzer/type_decomposition.hpp>

namespace cx::editor {
Json native_type_decomposition(const Session& session, const Json& params) {
    const auto graph = native_type_graph(session, params);
    auto result = cx::analyzer::type_decomposition(params.at("typeId"), graph.at("nodes"),
                                                 graph.at("truncated").get<bool>());
    result["snapshot"] = graph.at("snapshot");
    result["compilerMaterial"] = graph.at("compilerMaterial");
    for (const char* field : {"compileUnit", "reportUnit", "primaryUri"})
        if (graph.contains(field)) result[field] = graph.at(field);
    return result;
}
}
