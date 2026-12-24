// SPDX-License-Identifier: Apache-2.0
#include "cps_pkgconfig_export.hpp"

#include <cassert>
#include <string>

using cx::cps::PkgConfigExportOptions;
using cx::cps::Usage;
using cx::cps::pkgconfig_export;

int main() {
    Usage public_usage;
    public_usage.includes = {"/opt/acme sdk/include", "/opt/acme sdk/generated"};
    public_usage.definitions = {"ACME_API=1"};
    public_usage.compile_flags = {"-pthread"};
    public_usage.link_libraries = {"acme_core", "/opt/acme sdk/lib/libacme_support.a"};
    public_usage.link_flags = {"-Wl,--as-needed"};

    Usage private_usage;
    private_usage.link_libraries = {"z", "pthread"};

    PkgConfigExportOptions options;
    options.name = "acme-core";
    options.description = "Acme core SDK";
    options.url = "https://example.invalid/acme";
    options.version = "2.4.1";
    options.installation_prefix = "/opt/acme sdk";
    options.prefix_from_pcfile = "../..";

    auto result = pkgconfig_export(public_usage, private_usage, options);
    assert(result);
    const std::string expected =
        "prefix=${pcfiledir}/../..\n"
        "Name: acme-core\n"
        "Description: Acme core SDK\n"
        "URL: https://example.invalid/acme\n"
        "Version: 2.4.1\n"
        "Cflags: -I${prefix}/include -I${prefix}/generated -DACME_API=1 -pthread\n"
        "Libs: -lacme_core ${prefix}/lib/libacme_support.a -Wl,--as-needed\n"
        "Libs.private: -lz -lpthread\n";
    assert(*result == expected);

    Usage ordered;
    ordered.link_libraries = {"first", "second"};
    auto no_prefix = options;
    no_prefix.installation_prefix.clear();
    no_prefix.prefix_from_pcfile = ".";
    auto ordered_result = pkgconfig_export(ordered, Usage{}, no_prefix);
    assert(ordered_result);
    assert(ordered_result->find("Libs: -lfirst -lsecond\n") != std::string::npos);

    auto invalid = options;
    invalid.name.clear();
    auto invalid_result = pkgconfig_export(public_usage, private_usage, invalid);
    assert(!invalid_result);
    assert(invalid_result.error().code == "pkgconfig.invalid_name");
    return 0;
}
