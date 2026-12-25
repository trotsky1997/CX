// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include <cassert>
#include <string>

using namespace cx;

namespace {
Json request() {
    return {{"target","arm64"}, {"family","clang-cl"}, {"toolsetVersion","14.40.33807"},
            {"runtime","MDd"}, {"packages",Json::array({
                Json{{"name","api"}, {"libraryKind","import"}, {"path","api.lib"},
                     {"crossesDllBoundary",true}, {"usesStlAcrossBoundary",true}}
            })}};
}
bool observation(const Json& report, const char* code) {
    for (const auto& warning : report.at("compatibility").at("observations"))
        if (warning.at("code") == code) return true;
    return false;
}
void expect_invalid(const Json& input) {
    try {
        (void)msvc::abi_profile(input);
        assert(false && "expected invalid ABI profile");
    } catch (const internal::Failure& error) {
        assert(error.code == "invalid-abi-profile");
    }
}
}

int main() {
    auto input = request();
    // A syntactically nonempty but whitespace-only declaration is no contract.
    input["packages"][0]["boundaryContract"] = " \t\r\n\v\f";
    const auto blank = msvc::abi_profile(input);
    assert(blank.at("format") == "cx-msvc-abi/1");
    assert(blank.at("abi").at("target") == "arm64");
    assert(blank.at("abi").at("runtime") == "MDd");
    assert(blank.at("abi").at("debug") == true);
    assert(blank.at("abi").at("crt") == "dynamic");
    assert(blank.at("packages")[0].at("boundaryContractRequired") == true);
    assert(!blank.at("packages")[0].contains("boundaryContract"));
    assert(observation(blank, "boundary-contract-required"));
    assert(observation(blank, "cross-dll-cpp-abi-sensitive"));
    assert(blank.at("compatibility").at("binaryInspected") == false);
    assert(blank.at("compatibility").at("abiProven") == false);

    // A nonblank declaration is preserved, but is not ABI proof.
    input["packages"][0]["boundaryContract"] = " caller owns buffers ";
    const auto specified = msvc::abi_profile(input);
    assert(specified.at("packages")[0].at("boundaryContract") == " caller owns buffers ");
    assert(specified.at("packages")[0].at("boundaryContractRequired") == false);
    assert(!observation(specified, "boundary-contract-required"));
    assert(observation(specified, "cross-dll-cpp-abi-sensitive"));
    assert(specified.at("compatibility").at("abiProven") == false);

    // The profile parser does not accept inconsistent CRT/debug or invalid
    // target names or cross-DLL claims without an explicit DLL crossing.
    auto wrong = input;
    wrong["debug"] = false;
    expect_invalid(wrong);
    wrong = input;
    wrong["target"] = "windows-arm64";
    expect_invalid(wrong);
    wrong = input;
    wrong["packages"][0]["crossesDllBoundary"] = false;
    expect_invalid(wrong);
}
