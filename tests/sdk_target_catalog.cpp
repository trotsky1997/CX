// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include <cassert>
#include <set>

using namespace cx;

int main() {
    const auto catalog = target_catalog();
    assert(catalog.is_array());
    std::set<string> spellings, ids;
    for (const auto& entry: catalog) {
        const auto id = entry.at("id").get<string>();
        assert(ids.insert(id).second);
        assert(spellings.insert(id).second);
        const auto canonical = machine(id);
        assert(canonical.id == id);
        for (const auto* field: {"os","arch","abi"})
            assert(entry.at(field) == canonical.data().at(field));
        assert(!entry.contains("installed") && !entry.contains("execution"));
        for (const auto& alias: entry.value("aliases",Strings{})) {
            assert(spellings.insert(alias).second);
            const auto target = machine(alias);
            assert(target.id == id && target.data() == canonical.data());
        }
    }
    assert(ids.size() == 12 && spellings.size() == 17);
    const auto gnu = machine("x86_64-w64-mingw32");
    const auto msvc = machine("windows-x64-msvc");
    assert(gnu.id == "windows-x64-gnu" && gnu.abi == "gnu");
    assert(msvc.abi == "msvc" && msvc.arch == gnu.arch);
    assert(ids.contains("windows-x86-msvc") && ids.contains("windows-arm64-msvc"));
    assert(machine("windows-x86-msvc").arch == "x86");
    assert(machine("windows-arm64-msvc").arch == "aarch64");
    assert(machine("wasm32-wasip1").id == "wasm32-wasi");
    assert(machine("wasm32-wasip2").abi != machine("wasm32-wasip1").abi);
    try {
        (void) machine("not-an-sdk-target");
        assert(false && "expected target error");
    } catch (const internal::Failure& error) {
        assert(error.code == "target");
        assert(string(error.what()).find("windows-arm64-msvc") != string::npos);
    }
}
