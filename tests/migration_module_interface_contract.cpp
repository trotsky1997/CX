// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt", 9, 3};
    Target target;
    target.name = "sample";
    target.kind = "static";
    target.output = "sample.a";
    target.origin = origin;
    target.units = {{"src/public.cppm", origin, {}, false},
                    {"src/private.cppm", origin, {}, false},
                    {"src/ordinary.cpp", origin, {}, false}};
    auto ordinary = target.config().at("native");
    assert(!ordinary.contains("moduleInterfaces") && !ordinary.contains("modules"));
    target.named_modules = true;
    auto module_consumer = target.config().at("native");
    assert(module_consumer.at("moduleInterfaces") == Json::object() && module_consumer.at("modules") == true);
    target.module_interfaces = {{"src/public.cppm", "PUBLIC"}, {"src/private.cppm", "PRIVATE"}};
    auto declared = target.config().at("native");
    assert(declared.at("moduleInterfaces") == Json(target.module_interfaces));
    assert(declared.at("sources") == ordinary.at("sources"));
    assert(target.data().at("config").at("native") == declared);
    auto consumer = target;
    consumer.module_interfaces.clear();
    consumer.units = {{"src/ordinary.cpp", origin, {}, false}};
    assert(consumer.config().at("native").at("moduleInterfaces").empty());

    auto rejects = [&](const Target& specimen, const char* msg, bool report) {
        bool rejected = false;
        try {
            if (report) (void)specimen.data();
            else (void)specimen.config();
        }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-file-set");
            auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 9 &&
                   diag.at("column") == 3 && diag.at("message") == msg);
            rejected = true;
        }
        assert(rejected);
    };
    auto disabled = target;
    disabled.named_modules = false;
    rejects(disabled, "module interfaces require named-module mode", false);
    auto missing = target;
    missing.module_interfaces["absent.cppm"] = "PUBLIC";
    rejects(missing, "module interface must name an active source: absent.cppm", true);
    for (const auto* scope : {"INTERFACE", "public", ""}) {
        auto invalid = target;
        invalid.module_interfaces["src/private.cppm"] = scope;
        rejects(invalid, "module interface requires PUBLIC or PRIVATE scope: src/private.cppm", false);
    }
    assert(target.config().at("native") == declared);
}
