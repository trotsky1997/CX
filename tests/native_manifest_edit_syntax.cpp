// SPDX-License-Identifier: Apache-2.0
#include "manifest_edit_syntax.hpp"

using namespace cx;
using namespace cx::toml_native;
using manifest_edit::Site;

namespace {
std::string_view bytes(std::string_view source, manifest_edit::Range range) {
    return source.substr(range.begin, range.end - range.begin);
}
}

int main() {
    Site site;
    ParseDiagnostic error;
    const std::string_view dotted =
        "\xef\xbb\xbf" "  \"dependencies\".\"\xe7\x8c\xab.\\u0062\" = '1#2'  # keep\r\n";
    if (!manifest_edit::locate(dotted, "dependencies", "\xe7\x8c\xab.b", site, error) ||
        !site.present || site.origin != TableOrigin::dotted || site.nested ||
        bytes(dotted, site.section) != "\"dependencies\"" || site.removal.size() != 1 ||
        site.removal[0].begin != 3 || dotted.substr(site.removal[0].end) != "# keep\r\n")
        return 1;
    const std::string_view inlined = "dependencies = { 'a.b' = {path='\xce\xb2'} }  # keep";
    if (!manifest_edit::locate(inlined, "dependencies", "a.b", site, error) ||
        site.origin != TableOrigin::inline_table || !site.removal.empty() ||
        bytes(inlined, site.section) != "{ 'a.b' = {path='\xce\xb2'} }")
        return 2;
    const std::string_view nested =
        "[registries.team] # header\r\nurl = \"\"\"a\r\n#b\"\"\" # after\r\n"
        "[package]\r\nname='stay'\r\n[registries.team.auth]\r\n"
        "ids = [1, # inside\r\n 2]\r\n[registries.else]\r\npath = '.'\r\n";
    if (!manifest_edit::locate(nested, "registries", "team", site, error) ||
        !site.nested || site.origin != TableOrigin::implicit_header || site.removal.size() != 4 ||
        bytes(nested, site.removal[0]) != "[registries.team] " ||
        bytes(nested, site.removal[1]) != "url = \"\"\"a\r\n#b\"\"\" " ||
        bytes(nested, site.removal[2]) != "[registries.team.auth]\r\n" ||
        bytes(nested, site.removal[3]) != "ids = [1, # inside\r\n 2]\r\n")
        return 3;
    const std::string_view promoted =
        "[dependencies.x]\npath='.'\n[dependencies] # parent\nx2={ version='3' }";
    if (!manifest_edit::locate(promoted, "dependencies", "x2", site, error) ||
        site.origin != TableOrigin::explicit_header || !site.nested ||
        bytes(promoted, site.section) != "[dependencies]" || site.removal.size() != 1 ||
        bytes(promoted, site.removal[0]) != "x2={ version='3' }")
        return 4;
    const std::string_view array =
        "[[dependencies.x.parts]]\nname='y'\n[[dependencies.x.parts]]\nname='z'";
    if (!manifest_edit::locate(array, "dependencies", "x", site, error) ||
        site.removal.size() != 4 || bytes(array, site.removal[3]) != "name='z'")
        return 5;
    if (manifest_edit::locate("[dependencies]\nx=1\n'x'=2", "dependencies", "x", site, error) ||
        site.present || !site.removal.empty() || error.code != ParseError::duplicate_key)
        return 6;
    if (!manifest_edit::locate("dependencies=42", "dependencies", "x", site, error) ||
        site.present || !site.removal.empty())
        return 7;
    if (manifest_edit::locate("[dependencies]\nx=1\n[broken", "dependencies", "x", site, error) ||
        site.present || !site.removal.empty() || error.point.line != 3)
        return 8;
    const char bad[] = "[dependencies]\nx=1\n#\0";
    if (manifest_edit::locate(std::string_view(bad, sizeof bad - 1), "dependencies", "x", site, error) ||
        site.present || !site.removal.empty() || error.code != ParseError::lexical)
        return 9;
    const std::string_view multiline = "dependencies.x = \"\"\"a\n#b\n\"\"\" # keep\n# next\n";
    if (!manifest_edit::locate(multiline, "dependencies", "x", site, error) ||
        site.removal.size() != 1 || multiline.substr(site.removal[0].end) != "# keep\n# next\n")
        return 10;
    const std::string_view adjacent = "dependencies.x = 1\r\n# next\r\n";
    if (!manifest_edit::locate(adjacent, "dependencies", "x", site, error) ||
        site.removal.size() != 1 || adjacent.substr(site.removal[0].end) != "# next\r\n")
        return 11;
    return 0;
}
