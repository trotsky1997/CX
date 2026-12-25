// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt", 19, 3};
    Target target;
    target.name = "sample";
    target.kind = "app";
    target.output = "sample";
    target.origin = origin;
    target.units = {{"main.cpp", origin, {}, false}};
    target.c = 42; // no C unit: metadata is unused and remains omitted.
    target.gnu_c = true;
    for (int mode : {11, 14, 17, 20, 23, 26, 29}) {
        target.cpp = mode;
        auto cfg = target.config();
        assert(cfg.at("cpp") == mode);
        assert(!cfg.at("native").contains("cStandard") && !cfg.at("native").contains("gnuC"));
        assert(target.data().at("config") == cfg);
    }
    target.cpp = 23;
    target.units.push_back({"helper.c", origin, {}, true});
    for (int mode : {90, 99, 11, 17, 23}) {
        target.c = mode;
        auto cfg = target.config();
        assert(cfg.at("cpp") == 23 && cfg.at("native").at("gnuC") == true);
        if (mode == 17) assert(!cfg.at("native").contains("cStandard"));
        else assert(cfg.at("native").at("cStandard") == mode);
    }
    auto rejects = [&](const Target& specimen, const string& message, bool report) {
        bool rejected = false;
        try {
            if (report) (void)specimen.data();
            else (void)specimen.config();
        }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-standard");
            const auto& d = e.evidence.at("diagnostics").at(0);
            assert(d.at("file") == "CMakeLists.txt" && d.at("line") == 19 &&
                   d.at("column") == 3 && d.at("message") == message);
            rejected = true;
        }
        assert(rejected);
    };
    for (int mode : {0, 98, 21, 32}) {
        auto bad = target;
        bad.cpp = mode;
        rejects(bad, "unsupported C++ standard " + std::to_string(mode), false);
    }
    for (int mode : {-1, 0, 18, 29}) {
        auto bad = target;
        bad.c = mode;
        rejects(bad, "unsupported C standard " + std::to_string(mode), true);
    }
}
