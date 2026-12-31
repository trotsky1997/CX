// SPDX-License-Identifier: Apache-2.0
#include "manifest.hpp"

using namespace cx;

namespace {
bool reject(const string &input, const string &key, const Json &value, const string &code) {
    try {
        (void)edit_toml(input, "dependencies", key, value);
    } catch (const internal::Failure &error) {
        return error.code == code;
    }
    return false;
}
}

int main() {
    const string bom = "\xef\xbb\xbf";
    const string header = bom + "[dependencies] # retain\r\n# standalone\r\n";
    const auto added = edit_toml(header, "dependencies", "x", "workspace");
    if (added != bom + "[dependencies] # retain\r\nx = \"workspace\"\r\n# standalone\r\n" ||
        edit_toml(added, "dependencies", "x", nullptr) != header)
        return 1;
    const string dotted = bom + "\"dependencies\".\"\xe7\x8c\xab.\\u0062\" = '1#x'  # trailing\r\n";
    const auto dotted_added = edit_toml(dotted, "dependencies", "x", "1");
    if (dotted_added != bom + "dependencies.x = \"1\"\r\n" + dotted.substr(3) ||
        edit_toml(dotted_added, "dependencies", "x", nullptr) != dotted ||
        edit_toml(dotted, "dependencies", "\xe7\x8c\xab.b", nullptr) != bom + "# trailing\r\n")
        return 2;
    const string inlined = "dependencies = {} # local\n";
    const auto local = edit_toml(inlined, "dependencies", "x.y", Json{{"path", "p#1"}});
    if (local != "dependencies = { \"x.y\" = { path = \"p#1\" } } # local\n" ||
        edit_toml(local, "dependencies", "x.y", nullptr) != inlined)
        return 3;
    const string nested =
        "[registries.team] # header\r\nurl = \"\"\"a\r\n#b\"\"\" # after\r\n"
        "[package]\r\nname='stay'\r\n[registries.team.auth]\r\n"
        "ids = [1, # inside\r\n 2]\r\n[registries.else]\r\npath = '.'\r\n";
    if (edit_toml(nested, "registries", "team", nullptr) !=
        "# header\r\n# after\r\n[package]\r\nname='stay'\r\n[registries.else]\r\npath = '.'\r\n")
        return 4;
    const auto reg = edit_toml(nested, "registries", "org", Json{{"path", "."}});
    if (reg != nested + "\r\n[registries.org]\r\npath = \".\"\r\n")
        return 5;
    const string implicit = "[package]\nname='p'\n[dependencies.one]\npath='.'";
    const auto extended = edit_toml(implicit, "dependencies", "more", "2");
    if (extended != "dependencies.more = \"2\"\n" + implicit ||
        edit_toml(extended, "dependencies", "more", nullptr) != implicit)
        return 6;
    const string promoted = "[dependencies.one]\npath='.'\n[dependencies] # tail";
    if (edit_toml(promoted, "dependencies", "two", "2") != promoted + "\ntwo = \"2\"\n" ||
        edit_toml(promoted, "dependencies", "one", nullptr) != "[dependencies] # tail")
        return 7;
    if (edit_toml("dependencies.x.path='.'\n# keep\ndependencies.x.version='1'",
                  "dependencies", "x", nullptr) != "# keep\n")
        return 8;
    if (!reject("dependencies.x=1", "x", "duplicate", "dependency") ||
        !reject(header, "x", nullptr, "dependency") ||
        !reject("dependencies=42", "x", "value", "dependency") ||
        !reject("dependencies.x=1\n[bad", "x", nullptr, "toml") ||
        !reject("dependencies.x=1\nother=nan", "x", nullptr, "toml") ||
        !reject("dependencies.x=1\nother=1900-01-01", "x", nullptr, "toml") ||
        !reject("dependencies.x=1\nother=\"\\u0000\"", "x", nullptr, "toml"))
        return 9;
    const string interleaved = "dependencies.x.a.path='a'\ndependencies.x.b.path='b' # b\n"
                               "dependencies.y='stay'\ndependencies.x.a.tag='tag'\n";
    if (edit_toml(interleaved, "dependencies", "x", nullptr) != "# b\ndependencies.y='stay'\n")
        return 10;
    if (edit_toml("[package]\nname='p'", "dependencies", "x", "v") !=
        "[package]\nname='p'\n\n[dependencies]\nx = \"v\"\n")
        return 11;
    return 0;
}
