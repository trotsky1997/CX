// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_aliases.hpp"
#include <cassert>
#include <stdexcept>

using namespace cx::upstream_native;

namespace {
Json record(const string& provider, const string& registry, const string& name, const string& version) {
    return {{"id", provider + "/" + registry + "/" + name},
            {"identity", {{"provider", provider}, {"registry", registry}, {"name", name}, {"version", version}}},
            {"package", {{"name", name}, {"version", version}}}};
}
const char* declarations = R"({"format":"cx-catalog-aliases/1","aliases":[{"name":"crypto","scope":"review-42","provenance":"Maintainer confirms these package coordinates represent the requested crypto API.","coordinates":[{"provider":"vcpkg","registry":"main","package":"openssl","version":"3.0"},{"provider":"conan","registry":"center","package":"OpenSSL/3.0"}]}]})";
} // namespace

int main() {
    const Json originals = Json::array({record("vcpkg", "main", "openssl", "3.0"),
                                        record("conan", "center", "OpenSSL/3.0", "3.0"),
                                        record("vcpkg", "main", "openssl", "2.0")});
    AliasDocument doc = parse_catalog_aliases(declarations);
    assert(doc.aliases.size() == 1);
    assert(describe_catalog_aliases(doc).at("format") == "cx-catalog-aliases/1");
    // Without a declared alias the distinct provider coordinates stay distinct.
    AliasDocument empty;
    assert(query_catalog_alias(empty, "openssl", "review-42", originals).error == AliasError::missing);
    // The explicit alias returns both original records without rewriting either.
    AliasQueryResult matched = query_catalog_alias(doc, "crypto", "review-42", originals);
    assert(matched.error == AliasError::ambiguous && matched.originals.size() == 2);
    assert(matched.originals[0].at("identity").at("provider") == "vcpkg");
    assert(matched.originals[1].at("identity").at("provider") == "conan");
    assert(query_catalog_alias(doc, "crypto", "other-scope", originals).error == AliasError::scope_mismatch);

    const char* duplicate = R"({"format":"cx-catalog-aliases/1","aliases":[{"name":"x","scope":"s","provenance":"explicit","coordinates":[{"provider":"p","registry":"r","package":"a"}]},{"name":"x","scope":"s","provenance":"explicit","coordinates":[{"provider":"q","registry":"r","package":"b"}]}]})";
    bool rejected = false;
    try { (void)parse_catalog_aliases(duplicate); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}
