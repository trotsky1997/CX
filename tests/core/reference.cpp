// SPDX-License-Identifier: Apache-2.0
#include "core_reference.hpp"
#include <cx/core/model.hpp>
#include <cassert>
#include <fstream>

namespace cx {
string read(const Path &p) {
    std::ifstream file(p);
    return string(std::istreambuf_iterator<char>(file), {});
}
} // namespace cx

using cx::Json;
namespace api = cx::core_reference_detail;

template<class F> void rejects(F f) {
    try {
        f();
    } catch (const cx::Error &e) {
        assert(e.code == "reference");
        return;
    }
    assert(false && "malformed reference or report unexpectedly accepted");
}

Json sample() {
    const std::string digest(64, 'a');
    Json row{{"package","core"}, {"id","add.bound"}, {"instance","model"},
             {"statement","Spec.accepted"}, {"theorem","CX.Core.accepted"},
             {"minimum","model"}, {"achieved","model"}, {"status","passed"},
             {"proofDigest",digest}, {"bindingDigest",nullptr},
             {"axioms",Json::array()}, {"diagnostics",Json::array()}};
    return Json{{"format","cx-formal-check/1"}, {"command","formal check"},
                {"selection","subset"}, {"toolchainDigest",digest}, {"policyDigest",digest},
                {"ok",true}, {"exitCode",0}, {"results", Json::array({row})}};
}

void evidence(const cx::Path &support) {
    auto doc = sample();
    api::parse_report(doc.dump());
    auto mutate = [&](auto update) {
        auto copy = doc;
        update(copy, copy["results"][0]);
        rejects([&] { api::parse_report(copy.dump()); });
    };
    mutate([](auto &d, auto &) { d.erase("policyDigest"); });
    mutate([](auto &d, auto &) { d["toolchainDigest"] = "bad"; });
    mutate([](auto &d, auto &) { d["format"] = "cx-formal-check/2"; });
    mutate([](auto &d, auto &) { d["command"] = "formal search"; });
    mutate([](auto &d, auto &) { d["selection"] = "partial"; });
    mutate([](auto &d, auto &) { d["ok"] = false; });
    mutate([](auto &d, auto &) { d["exitCode"] = 1; });
    mutate([](auto &d, auto &) { d["results"].clear(); });
    mutate([](auto &d, auto &r) { auto dup = r; d["results"].push_back(dup); });
    mutate([](auto &, auto &r) { r.erase("statement"); });
    mutate([](auto &, auto &r) { r["proofDigest"] = std::string(64,'g'); });
    mutate([](auto &, auto &r) { r["bindingDigest"] = "short"; });
    mutate([](auto &, auto &r) { r["axioms"] = {"a","a"}; });
    mutate([](auto &, auto &r) { r["status"] = "unknown"; });
    mutate([](auto &, auto &r) { r["minimum"] = "transform"; });
    mutate([](auto &, auto &r) { r["achieved"] = "source"; });
    mutate([](auto &, auto &r) { r["achieved"] = "none"; });
    mutate([](auto &, auto &r) { r["diagnostics"] = {{{"code","CXF103"},{"message","stale"}}}; });
    rejects([] { api::parse_report(R"({"ok":true,"ok":false})"); });
    rejects([] { api::parse_report("{"); });
    auto raw = doc.dump();
    raw.push_back('\0');
    rejects([&] { api::parse_report(raw); });

    // Never treat an unsigned report as authorization, even if it claims an
    // exact theorem name, a transform proof, or a trusted result.
    auto &row = doc["results"][0];
    row["trusted"] = true;
    row["achieved"] = "transform";
    row["bindingDigest"] = std::string(64,'b');
    row["proofs"] = {"forged"};
    auto stale = row;
    stale["instance"] = "another-target";
    stale["status"] = "stale";
    stale["diagnostics"] = {{{"code","CXF103"},{"message","private file name"}}};
    doc["results"].push_back(stale);
    doc["ok"] = false;
    doc["exitCode"] = 1;
    auto response = cx::core_reference(support, "cx::Bounded::make");
    api::attach(response, api::parse_report(doc.dump()));
    auto &entry = response.at("matches").at(0);
    assert(entry.at("proofs").empty() && entry.at("reported").size() == 2);
    assert(response.at("report").at("trusted") == false);
    assert(response.at("report").at("selection") == "subset");
    assert(entry.at("reported").at(0).at("trusted") == false);
    assert(entry.at("reported").at(1).at("status") == "stale");
    assert(entry.at("reported").at(1).at("diagnosticCodes").at(0) == "CXF103");
    assert(response.dump().find("private file name") == std::string::npos);
    assert(response.dump().find("forged") == std::string::npos);
    mutate([](auto &d, auto &) { d["results"][1]["diagnostics"].clear(); });
    mutate([](auto &d, auto &) { d["results"][1]["diagnostics"][0].erase("message"); });
    mutate([](auto &d, auto &) { d["ok"] = true; d["exitCode"] = 0; });
}

int main(int argc, char **argv) {
    assert(argc == 2);
    const cx::Path support(argv[1]);
    auto hits = cx::core_reference(support, "cx::write").at("matches");
    assert(hits.size() == 4);
    assert(cx::core_reference(support, "cx::core::write").at("matches") == hits);
    auto catalogue = Json::parse(cx::read(support / "cx/core/contracts.json"));
    for (const auto &entry : catalogue.at("symbols")) {
        auto sig = entry.at("signature").get<std::string>();
        auto report = cx::core_reference(support, sig);
        assert(report.at("matches").size() == 1);
        assert(report.at("matches")[0].at("diagnostics").size() == entry.at("errors").size());
    }
    auto diagnostic = cx::core::Error{cx::core::Errc::range}.code();
    auto by_code = cx::core_reference(support, std::string(diagnostic));
    assert(by_code.at("matches").size() > 1);
    for (const auto &entry : by_code.at("matches")) {
        auto &errors = entry.at("diagnostics");
        assert(errors.size() == 1 && errors[0].at("code") == std::string(diagnostic));
        assert(errors[0].at("symbol") == entry.at("name"));
    }
    rejects([&] { cx::core_reference(support, "cx::missing"); });
    evidence(support);
}
