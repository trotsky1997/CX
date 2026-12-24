// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_linker_diagnostic_context.hpp"

#include <cassert>
#include <string>

namespace {

// Plain text fixture: the message is deliberately retained as emitted, while
// the stable LNK code and archive member are exposed as structured fields.
constexpr char fixture[] =
    "sample.lib(codec.obj) : error LNK2019: unresolved external symbol ?decode@@YAHXZ referenced in function main\n"
    "app.obj : warning LNK4099: PDB 'app.pdb' was not found\n"
    "LINK : fatal error LNK1104: cannot open file 'missing.lib'\n";

void test_msvc_linker_diagnostic_context() {
    const cx::Json parsed = cx::msvc::linker_diagnostic_context(
        fixture, cx::path("build"));
    assert(parsed.at("format") == "cx-msvc-linker-diagnostic-context/1");
    assert(parsed.at("records").size() == 3U);

    const cx::Json& unresolved = parsed.at("records").at(0);
    assert(unresolved.at("code") == "LNK2019");
    assert(unresolved.at("archiveMember") == "codec.obj");
    assert(unresolved.at("symbol") == "?decode@@YAHXZ");
    assert(unresolved.at("message") ==
           "unresolved external symbol ?decode@@YAHXZ referenced in function main");
    assert(unresolved.at("path") == cx::u8(cx::path("build/sample.lib").lexically_normal()));

    const cx::Json& warning = parsed.at("records").at(1);
    assert(warning.at("code") == "LNK4099");
    assert(warning.at("message") == "PDB 'app.pdb' was not found");
    assert(warning.contains("path"));

    const cx::Json& unlocated = parsed.at("records").at(2);
    assert(unlocated.at("code") == "LNK1104");
    assert(!unlocated.contains("path"));
}

} // namespace
