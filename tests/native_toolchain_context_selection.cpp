// SPDX-License-Identifier: Apache-2.0
#include "native_toolchain_context_selection.hpp"
#include <cassert>

namespace {
using namespace cx;
using Status = NativeToolchainSelectionStatus;

Json native_row(const string& source, const string& executable) {
    return {{"kind", "native"}, {"project", "app"}, {"target", "windows-x64"},
            {"profile", "dev"}, {"source", source},
            {"compiler", {{"family", "msvc"}, {"executable", executable},
                          {"directory", "C:/work dir"},
                          {"arguments", Json::array({"/c", "/DNAME=a b", "", "unit.cpp"})}}}};
}

void selection_tests() {
    NativeToolchainContextKey key{"app", "windows-x64", "dev", "unit.cpp"};
    Json rows = Json::array({native_row("other.cpp", "other-cl.exe"),
                             native_row("unit.cpp", "C:/tools/cl.exe")});
    rows[1]["cpp2Origin"] = {{"source", "unit.cpp2"}, {"generated", "unit.cpp"}};
    auto selected = select_native_toolchain_context(rows, key);
    assert(selected.status == Status::selected && selected.context);
    assert(selected.context->executable == fs::u8path("C:/tools/cl.exe"));
    assert(selected.context->directory == fs::u8path("C:/work dir"));
    assert(selected.context->arguments == Strings({"/c", "/DNAME=a b", "", "unit.cpp"}));
    assert(selected.context->compiler_family == "msvc");
    rows[1]["cpp2Origin"]["source"] = "changed";
    rows[1]["compiler"]["arguments"] = Json::array();
    assert(selected.context->cpp2_origin->at("source") == "unit.cpp2");
    assert(selected.context->arguments.size() == 4);

    auto other = key;
    other.profile = "release";
    assert(select_native_toolchain_context(rows, other).status == Status::not_found);
    other = key;
    other.project = "other";
    assert(select_native_toolchain_context(rows, other).status == Status::not_found);
    other = key;
    other.target = "windows-arm64";
    assert(select_native_toolchain_context(rows, other).status == Status::not_found);
    other = key;
    other.source = "UNIT.cpp";
    assert(select_native_toolchain_context(rows, other).status == Status::not_found);

    rows.push_back(rows[1]);
    auto ambiguous = select_native_toolchain_context(rows, key);
    assert(ambiguous.status == Status::ambiguous && !ambiguous.context);
    rows.erase(rows.begin() + 2);
    rows[1]["compiler"]["arguments"] = Json::array({"/c", 42});
    auto invalid = select_native_toolchain_context(rows, key);
    assert(invalid.status == Status::invalid_row && !invalid.context);
    rows[1].erase("compiler");
    assert(select_native_toolchain_context(rows, key).status == Status::invalid_row);
    rows[1] = native_row("unit.cpp", "cl.exe");
    rows[1]["kind"] = "interface";
    assert(select_native_toolchain_context(rows, key).status == Status::not_found);
    rows[1]["kind"] = "native";
    auto plain = select_native_toolchain_context(rows, key);
    assert(plain.context && !plain.context->cpp2_origin);
    other = key;
    other.source.clear();
    assert(select_native_toolchain_context(rows, other).status == Status::invalid_request);
    assert(select_native_toolchain_context(Json::object(), key).status == Status::invalid_request);
}
} // namespace

int main() {
    selection_tests();
}
