// SPDX-License-Identifier: Apache-2.0
#include "manifest.hpp"
#include "project_model_work.hpp"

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
    const string base = "[dependencies]\n";
    const string with_other = base + "keep='yes' # preserve\n";
    const auto array = edit_toml(with_other, "dependencies", "items", Json::array({"alpha", 2, true}));
    if (array != base + "items = [\"alpha\", 2, true]\nkeep='yes' # preserve\n" ||
        edit_toml(array, "dependencies", "items", nullptr) != with_other)
        return 12;
    const string repeated =
        "[dependencies]\n[[dependencies.x.parts]]\nname='one'\n[[dependencies.x.parts]]\nname='two'\n";
    if (edit_toml(repeated, "dependencies", "x", nullptr) != base ||
        edit_toml(repeated.substr(base.size()), "dependencies", "x", nullptr) != "")
        return 13;
    const Json special{{"quote", "say \"hi\""}, {"slash", "a\\b"}, {"controls", "\x01\x1f\x7f"},
                       {"nonbmp", "😀"}, {"multiline", "first\nsecond"}};
    const string key = "café/猫";
    const auto escaped = edit_toml(base, "dependencies", key, special);
    if (escaped.find("\\u007F") == string::npos ||
        parse_toml(escaped, "test").at("dependencies").at(key) != special ||
        edit_toml(escaped, "dependencies", key, nullptr) != base ||
        !reject(base, "x", string("a\0b", 3), "toml"))
        return 14;
    const auto values = parse_toml(
        "min=-9223372036854775808\nmax=9223372036854775807\nreal=-1.5e2\nzero=-0.0\n", "bounds");
    if (values.at("min") != -9223372036854775807LL - 1 || values.at("max") != 9223372036854775807LL ||
        values.at("real") != -150.0 || emit_toml(values).find("zero = -0.0") == string::npos ||
        !reject(base, "x", 18446744073709551615ULL, "toml"))
        return 15;
    if (edit_toml(base, "dependencies", "", "v") != base + "\"\" = \"v\"\n" ||
        edit_toml(base, "dependencies", "a\"b", "q\tr") != base + "\"a\\\"b\" = \"q\\tr\"\n" ||
        !reject(base + "x = 1\n[dependencies]\n", "y", "v", "toml"))
        return 16;
    try {
        (void)parse_toml("# retained\n\"猫\"=1\n\"猫\"=2", "duplicate.toml");
        return 17;
    } catch (const ManifestProblem &problem) {
        const auto &d = problem.diagnostic;
        if (d.at("file") != "duplicate.toml" || d.at("line") != 3 ||
            d.at("column") != 1 || d.at("related").at(0).at("line") != 2)
            return 18;
    }
    {
        ProjectModelScope scope;
        (void)parse_toml("[table]\nvalues=[1,2]", "metered.toml");
        const Json report = scope.work().report();
        if (report.at("manifestNodes") != 5 || report.at("manifestFiles") != 0 ||
            !report.at("elapsedNs").is_number_unsigned())
            return 19;
    }
    return 0;
}
