// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include <cassert>

using namespace cx;
using namespace cx::editor;

Json range(int begin, int end) {
    return {{"start", {{"line", 0}, {"character", begin}}},
            {"end", {{"line", 0}, {"character", end}}}};
}

int main() {
    Session s;
    const string original = "file:///source.cpp2", generated = "file:///generated.cpp";
    s.documents[original] = {{"version", 1}, {"text", "abcd"}};
    s.documents[generated] = {{"version", 1}, {"text", "abcd xyz"}};
    const auto normal = Json{{"range", range(0, 2)}, {"message", "mapped"},
        {"relatedInformation", Json::array({
            {{"location", {{"uri", generated}, {"range", range(2,4)}}}, {"message", "mapped related"}},
            {{"location", {{"uri", generated}, {"range", range(5,7)}}}, {"message", "unmapped related"}}
        })}};
    s.facts = {{"documents", {{original, {{"version", 1}, {"diagnostics", Json::array()}}},
                             {generated, {{"version", 1}, {"diagnostics", Json::array({
                                 normal, {{"range", range(5, 7)}, {"message", "unmapped"}}})}}}}},
               {"sourceMaps", Json::array({{{"originalUri", original}, {"generatedUri", generated},
                                           {"originalRange", range(0,4)}, {"generatedRange", range(0,4)}}})}};
    const auto notices = diagnostic_notifications(s, original);
    const auto& out = notices[0].at("params").at("diagnostics");
    assert(out.size() == 1 && out[0]["message"] == "mapped" && out[0]["range"] == range(0,2));
    const auto& related = out[0]["relatedInformation"];
    assert(related.size() == 1 && related[0]["location"]["uri"] == original &&
           related[0]["location"]["range"] == range(2,4));
    assert(s.facts["documents"][generated]["diagnostics"][0] == normal);
}
