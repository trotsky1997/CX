// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    auto make=[](const char* id,const char* output,int line) {
        GeneratorAction a; a.id=id; a.program="fixture-tool"; a.outputs={output};
        a.origin={"CMakeLists.txt",line,3}; return a;
    };
    Graph graph;
    graph.generators={make("header","gen/header.hpp",11),
                      make("stamp","gen/sub/../stamp",22)};
    const Json change={{"program","replacement"}};
    auto check=[&](const Json& overrides,int index) {
        auto result=generated_action_specification(graph,overrides);
        const auto& rows=result.at("actions");
        assert(rows[index].at("program")=="replacement" && rows[1-index].at("program")=="fixture-tool");
        assert(rows[index].at("id")==graph.generators[index].id);
        assert(rows[index].at("outputs")==Json(graph.generators[index].outputs));
    };
    check(Json{{"header",change}},0);
    check(Json{{"gen//header.hpp",change}},0);
    check(Json{{"./gen/header.hpp",{{"id","header"},{"program","replacement"}}}},0);
    check(Json::array({Json{{"id","gen/stamp"},{"program","replacement"}}}),1);
    check(Json{{"gen/./stamp",{{"id","gen/./stamp"},{"program","replacement"}}}},1);
    auto rejects=[&](const Graph& specimen,const Json& overrides,int line,const char* msg) {
        bool rejected=false;
        try { (void)generated_action_specification(specimen,overrides); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==line &&
                   d.at("column")==3 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected);
    };
    rejects(graph,Json{{"gen/header.hpp",change},{"gen//header.hpp",change}},11,
            "multiple command overrides for represented action: header");
    rejects(graph,Json{{"header",change},{"./gen/header.hpp",change}},11,
            "multiple command overrides for represented action: header");
    auto collision=graph;
    collision.generators[1].id="gen//header.hpp";
    rejects(collision,Json{{"gen//header.hpp",change}},22,
            "ambiguous command override alias: gen//header.hpp");
    collision=graph;
    collision.generators[1].outputs={"gen/./header.hpp"};
    rejects(collision,Json{{"gen/header.hpp",change}},22,
            "ambiguous command override alias: gen/header.hpp");
    rejects(graph,Json{{"../gen/header.hpp",change}},11,
            "command override does not name a represented action: ../gen/header.hpp");
    rejects(graph,Json{{"./header",change}},11,
            "command override does not name a represented action: ./header"); // IDs remain exact.
    assert(graph.generators[0].program=="fixture-tool" && graph.generators[1].program=="fixture-tool");
}
