// SPDX-License-Identifier: Apache-2.0
#include "editor_module_dependency_context.hpp"
#include <cassert>

using namespace cx::editor;

// Source-only fixture for the normalized explicit project-context contract.
// The fixture includes an owning module, a partition, and concrete header/source
// locations; query results must retain the supplied records and selected target.
int main() {
    Session session;
    session.snapshot = 7;
    session.documents = Json{{"file:///work/math.cpp", Json{{"version", 3}, {"text", "import math;\n"}}}};
    session.provider_facts = Json{{"snapshot", 7}, {"documents", Json{{"file:///work/math.cpp", Json{{"version", 3}, {"sourceText", "import math;\n"}}}}}};
    session.project_context = Json{{"contexts", Json::array({Json{
        {"target", "math-lib"}, {"configuration", "Debug"}, {"source", "file:///work/math.cpp"},
        {"compileContext", Json{
            {"modules", Json::array({Json{{"name", "math"}, {"owner", "math-lib"}, {"interface", "file:///work/math.cppm"}, {"partition", "core"}}})},
            {"headers", Json::array({Json{{"path", "include/math.hpp"}, {"location", Json{{"uri", "file:///work/include/math.hpp"}}}}})},
            {"sources", Json::array({Json{{"path", "src/math.cpp"}, {"location", Json{{"uri", "file:///work/src/math.cpp"}}}}})}
        }}
    }})}};
    session.project_selection = std::make_shared<ProjectContextSelection>();
    const auto selected = session.project_selection->select(session, Json{{"target", "math-lib"}, {"configuration", "Debug"}, {"source", "file:///work/math.cpp"}});
    assert(selected.has_value());
    assert(session.snapshot == 8 && session.provider_facts.empty());
    session.provider_facts = Json{{"snapshot", session.snapshot}, {"documents", Json{{"file:///work/math.cpp", Json{{"version", 3}, {"sourceText", "import math;\n"}}}}}};

    const Json actual = editor_module_dependency_context(session, Json{
        {"textDocument", Json{{"uri", "file:///work/math.cpp"}, {"version", 3}}}, {"snapshot", session.snapshot}
    });
    const Json expected = Json{
        {"status", "resolved"}, {"snapshot", session.snapshot}, {"source", "file:///work/math.cpp"}, {"version", 3},
        {"target", "math-lib"}, {"profile", "Debug"},
        {"modules", Json::array({Json{{"name", "math"}, {"owner", "math-lib"}, {"interface", "file:///work/math.cppm"}, {"partition", "core"}}})},
        {"headers", Json::array({Json{{"path", "include/math.hpp"}, {"location", Json{{"uri", "file:///work/include/math.hpp"}}}}})},
        {"sources", Json::array({Json{{"path", "src/math.cpp"}, {"location", Json{{"uri", "file:///work/src/math.cpp"}}}}})}
    };
    assert(actual == expected);
    return 0;
}
