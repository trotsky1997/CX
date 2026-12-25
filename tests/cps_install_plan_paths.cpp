// SPDX-License-Identifier: Apache-2.0
#include "cps_install_manifest.hpp"
#include <cassert>
using namespace cx::cps;
using cx::Path;
using cx::string;
int main() {
    InstallManifestOptions input{"Sample", "1.0", "staging/prefix",
                                 "share/./cps/Sample.cps",
                                 {{"owned/header.hpp", "./include/./sample.hpp", "header", "headers"}}};
    auto planned = installation_plan(input);
    assert(planned && planned->descriptor == Path("share/cps/Sample.cps"));
    assert(planned->records[0].destination == Path("include/sample.hpp"));
    auto manifest = owning_manifest(*planned);
    assert(manifest && manifest->at("descriptor") == "share/cps/Sample.cps");
    assert(manifest->at("files")[0].at("destination") == "include/sample.hpp");
    auto manual = *planned;
    manual.descriptor = "./share/./cps/Sample.cps";
    manual.records[0].destination = "include/./sample.hpp";
    manifest = owning_manifest(manual);
    assert(manifest && manifest->at("descriptor") == "share/cps/Sample.cps" &&
           manifest->at("files")[0].at("destination") == "include/sample.hpp");

    std::vector<string> unsafe{".", "share/", "share/.", "../outside",
                                    "C:foreign", "C:/foreign",
                                    "include/bad\nname.hpp", string("bad\0name", 8),
                                    "/absolute/name"};
#ifndef _WIN32
    // The native Win32 path representation recognizes backslash as a
    // separator; this case tests foreign spelling only on a POSIX host.
    unsafe.push_back("foreign\\name");
#endif
    for (const auto& spelling : unsafe) {
        const Path invalid(spelling);
        auto bad = input;
        bad.artifacts[0].destination = invalid;
        auto result = installation_plan(bad);
        assert(!result && result.error().code == "invalid-destination");
        bad = input;
        bad.descriptor = invalid;
        result = installation_plan(bad);
        assert(!result && result.error().code == "invalid-descriptor");

        auto supplied = *planned;
        supplied.records[0].destination = invalid;
        auto exported = owning_manifest(supplied);
        assert(!exported && exported.error().code == "invalid-plan");
        supplied = *planned;
        supplied.descriptor = invalid;
        exported = owning_manifest(supplied);
        assert(!exported && exported.error().code == "invalid-plan");
    }
    auto duplicate = input;
    duplicate.artifacts.push_back({"owned/other.hpp", "include/sample.hpp", "header", "other"});
    auto result = installation_plan(duplicate);
    assert(!result && result.error().code == "duplicate-destination");
}
