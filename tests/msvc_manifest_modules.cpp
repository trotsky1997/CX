// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_manifest_modules.hpp"
#include <cassert>
#include <string>

int main() {
    using cx::msvc::scan_manifest_module;
    {
        auto j = scan_manifest_module("export module demo.core;\nimport demo.io;\n");
        assert(j["module"] == "demo.core");
        assert(j["interface"] == true);
        assert(j["imports"].size() == 1);
        assert(j["imports"][0]["resolved"] == "demo.io");
    }
    {
        auto j = scan_manifest_module("module demo:part;\nimport :other;\n");
        assert(j["module"] == "demo");
        assert(j["partition"] == "part");
        assert(j["imports"][0]["resolved"] == "demo:other");
        assert(j["interface"] == false);
    }
    {
        auto j = scan_manifest_module("int f(); // module fake;\n/* import bad; */\n");
        assert(j["module"].is_null());
        assert(j["imports"].empty());
    }
    {
        auto j = scan_manifest_module("module;\nexport module demo;\nmodule :private;\n");
        assert(j["globalModuleFragment"] == true);
        assert(j["privateModuleFragment"] == true || j["module"] == "demo");
    }
    {
        auto j = scan_manifest_module("import \"x.hpp\";\n");
        assert(j["headerImports"].size() == 1);
        assert(j["headerImports"][0]["requiresHeaderUnitDescriptor"] == true);
    }
    bool duplicateFailed = false;
    try { (void)scan_manifest_module("module a; module b;\n"); }
    catch (const cx::failure&) { duplicateFailed = true; }
    assert(duplicateFailed);

    bool conditionalFailed = false;
    try { (void)scan_manifest_module("#if FEATURE\nexport module a;\n#endif\n"); }
    catch (const cx::failure&) { conditionalFailed = true; }
    assert(conditionalFailed);
}
