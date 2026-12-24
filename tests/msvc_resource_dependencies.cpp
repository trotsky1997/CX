// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_resource_dependencies.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
namespace fs = std::filesystem;
void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    assert(out);
    out << text;
    assert(out.good());
}
}

int main() {
    const auto root = fs::temp_directory_path() / "cx-msvc-resource-dependencies-fixture";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "src");
    fs::create_directories(root / "inc");
    write(root / "src" / "app.rc", R"RC(#include "local.h" // comment
/* #include "ignored.h" */
#include "shared.h"
IDI_APP ICON "icons/app.ico"
IDB_BG BITMAP "images/bg.bmp"
IDC_POINTER CURSOR "pointer.cur"
IDR_DATA RCDATA "payload.bin"
1 MANIFEST "app.manifest"
IDR_MACRO RCDATA RESOURCE_FILE
)RC");
    write(root / "src" / "local.h", "// fixture\n");
    write(root / "inc" / "shared.h", "// fixture\n");
    write(root / "src" / "icons" / "app.ico", "ico");
    write(root / "src" / "images" / "bg.bmp", "bmp");
    write(root / "src" / "pointer.cur", "cur");
    write(root / "src" / "payload.bin", "data");
    write(root / "src" / "app.manifest", "<assembly/>\n");

    const auto result = cx::msvc::resource_dependencies(root / "src" / "app.rc",
        cx::Json::array({cx::u8(root / "inc")}));
    assert(result.at("format") == "cx-msvc-resource-dependencies/1");
    assert(result.at("includes").size() == 2);
    assert(result.at("includes")[0] == cx::u8((root / "src" / "local.h").lexically_normal()));
    assert(result.at("includes")[1] == cx::u8((root / "inc" / "shared.h").lexically_normal()));
    assert(result.at("resources").size() == 5);
    assert(result.at("diagnostics").size() == 1);
    assert(result.at("diagnostics")[0].at("kind") == "RCDATA");
    assert(result.at("diagnostics")[0].at("position").at("line") == 11);

    // Quoted comment markers remain part of the path, while ordinary comments
    // and quoted text that merely mentions a directive do not create edges.
    write(root / "src" / "comments.rc", R"RC(// #include "missing.h"
/* ICON "missing.ico" */
1 ICON "missing//icon.ico"
)RC");
    write(root / "src" / "missing" / "icon.ico", "ico");
    const auto comments = cx::msvc::resource_dependencies(root / "src" / "comments.rc", cx::Json::array());
    assert(comments.at("resources").size() == 1);
    assert(comments.at("diagnostics").empty());

    // Missing literal paths retain their source location and unresolved spelling.
    write(root / "src" / "missing.rc", "1 BITMAP \"absent.bmp\"\n");
    const auto missing = cx::msvc::resource_dependencies(root / "src" / "missing.rc", cx::Json::array());
    assert(missing.at("diagnostics").size() == 1);
    assert(missing.at("diagnostics")[0].at("path") == "absent.bmp");
    assert(missing.at("diagnostics")[0].at("position").at("column") == 10);
    fs::remove_all(root, ec);
}
