// SPDX-License-Identifier: Apache-2.0
#include "unit.hpp"
#include "capnp_artifacts.hpp"
#include "../../examples/gpui-artifacts/model.hpp"
using Json=nlohmann::json;
Json sample() {
    Json target={{"node","cxlibc@0.1.0"},{"component","cxlibc"},{"package","cxlibc"},{"version","0.1.0"},
        {"cpp",29},{"kind","static"},{"path","C:/project/target/libcxlibc.a"},{"configuration","dev"},
        {"role","target"},{"target","windows-x64"},{"targetTriple","x86_64-pc-windows-msvc"},
        {"sourceKind","workspace"},{"sourceDirectory","C:/project/sdk/packages/cxlibc"},
        {"workspaceMember","sdk/packages/cxlibc"},{"linkStatus","linked"}};
    Json host=target; host["node"]="codegen@0.1.0"; host["component"]="codegen"; host["package"]="codegen";
    host["role"]="host"; host["targetTriple"]=""; host.erase("linkStatus");
    return {{"format","cx-build-artifacts/1"},{"command","build"},{"status","produced"},{"ok",true},
        {"workspace","C:/project"},{"target","windows-x64"},{"targetTriple","x86_64-pc-windows-msvc"},
        {"configuration","dev"},{"artifacts",Json::array({target,host})}};
}
int main() {
    auto original=sample();
    auto owner=cx::parse_artifact_report(original); CHECK(owner); CHECK(owner->artifacts.size()==2);
    CHECK(owner->artifacts[0].cpp==29); CHECK(owner->artifacts[0].link_status=="linked"); CHECK(!owner->artifacts[1].link_status);
    CHECK(cx::artifact_report_json(*owner)==original);
    for (bool packed:{false,true}) {
        cx::model::capnp::CodecOptions options; options.packed=packed; options.preferred_segment_words=8;
        auto encoded=cx::encode_artifact_report(original,options); CHECK(encoded);
        auto decoded=cx::decode_artifact_report(encoded->bytes(),options); CHECK(decoded); CHECK(*decoded==*owner);
        auto json=cx::decode_artifact_report_json(encoded->bytes(),options); CHECK(json); CHECK(*json==original);
        CHECK(!(*json)["artifacts"][1].contains("linkStatus"));
        encoded->clear(); CHECK(decoded->artifacts[0].path=="C:/project/target/libcxlibc.a");
    }
    // The public JSON protocol remains JSON; binary selection is a separate interface.
    auto malformed=original; malformed["format"]="other/1"; auto version=cx::encode_artifact_report(malformed); CHECK(!version);
    CHECK(version.error().errors.front().type=="artifact_report_format");
    malformed=original; malformed["artifacts"][0]["cpp"]="29"; malformed["artifacts"][1].erase("path");
    auto errors=cx::encode_artifact_report(malformed); CHECK(!errors); CHECK(errors.error().errors.size()>=2);
    CHECK(std::get<std::string>(errors.error().errors[0].loc[0])=="artifacts"); CHECK(std::get<std::size_t>(errors.error().errors[0].loc[1])==0);
    malformed=original; malformed["unexpected"]=true; CHECK(!cx::encode_artifact_report(malformed));
    auto invalid=sample(); invalid["ok"]=false; CHECK(!cx::encode_artifact_report(invalid));
    cx::model::capnp::CodecOptions limited; limited.model.max_items=1; CHECK(!cx::encode_artifact_report(original,limited));
    limited={}; limited.model.max_bytes=8; CHECK(!cx::encode_artifact_report(original,limited));
    auto encoded=cx::encode_artifact_report(original); CHECK(encoded);
    CHECK(!cx::decode_artifact_report(encoded->bytes().first(encoded->size()-1)));
    // GPUI receives a completed owning report: source bytes may be released after set().
    artifact_example::ArtifactViewModel view; int updates=0;
    auto subscription=view.state().subscribe([&](const auto& value) { ++updates; CHECK(value.artifacts.size()==2); });
    CHECK(view.receive(encoded->bytes())); encoded->clear(); CHECK(updates==1); CHECK(view.rows()[0].component=="cxlibc");
    const auto before=view.rows(); std::array<std::byte,1> bad{std::byte{0}};
    CHECK(!view.receive(bad)); CHECK(!view.error().empty()); CHECK(updates==1); CHECK(view.rows().size()==before.size());
}
