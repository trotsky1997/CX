// SPDX-License-Identifier: Apache-2.0
#include "unit.hpp"
#include "capnp_artifacts.hpp"
#include "examples/gpui-artifacts/model.hpp"
#include <fstream>
#include <iostream>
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
int main(int argc, char** argv) {
    CHECK(argc==1 || argc==2 || argc==4);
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
    std::cout << "sample_rows=" << before.size() << " sample_updates=" << updates
              << " malformed_report_errors=" << errors.error().errors.size() << '\n';
    auto state_invalid=original; state_invalid["artifacts"][0]["state"]="unexpected";
    CHECK(!cx::encode_artifact_report(state_invalid));
    auto graph_invalid=original; graph_invalid["graph"]={{"edgeModel","native-plan-deps"},{"roots",Json::array()},{"nodes",Json::array()},{"unexpected",true}};
    CHECK(!cx::encode_artifact_report(graph_invalid));
    if (argc >= 2) {
        // A real build-report JSON is passed unchanged. argc==4 consumes actual
        // public binary outputs; argc==2 exercises the modified native codec.
        std::ifstream source(argv[1]);
        Json real; source >> real; CHECK(source);
        auto expected = cx::parse_artifact_report(real);
        CHECK(expected && !expected->artifacts.empty() && expected->graph && !expected->graph->nodes.empty());
        std::size_t edges=0, state_fields=0;
        for (const auto& node:expected->graph->nodes) edges+=node.dependencies.size();
        for (const auto& item:expected->artifacts) if(item.state) ++state_fields;
        CHECK(state_fields==expected->artifacts.size());
        artifact_example::ArtifactViewModel real_view;
        std::size_t observed_updates=0, wire_bytes=0, owned_frames=0;
        auto observed=real_view.state().subscribe([&](const auto& result) {
            ++observed_updates; CHECK(result==*expected);
        });
        for (int i=2; i<4; ++i) {
            cx::model::capnp::CodecOptions mode; mode.packed=(i==3);
            std::string bytes;
            if (argc==4) {
                std::ifstream file(argv[i], std::ios::binary);
                CHECK(file);
                bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
            } else {
                auto actual=cx::encode_artifact_report(real,mode); CHECK(actual);
                bytes.assign(reinterpret_cast<const char*>(actual->bytes().data()),actual->size());
            }
            auto data=std::as_bytes(std::span(bytes.data(),bytes.size()));
            auto decode=cx::decode_artifact_report_json(data,mode);
            CHECK(decode && *decode==real);
            CHECK(real_view.receive(data,mode));
            wire_bytes+=bytes.size();
            bytes.clear(); bytes.shrink_to_fit();
            auto rows=real_view.rows();
            CHECK(rows.size()==expected->artifacts.size());
            CHECK(rows.front().component==expected->artifacts.front().component);
            CHECK(rows.front().path==expected->artifacts.front().path);
            ++owned_frames;
        }
        CHECK(observed_updates==2 && owned_frames==2);
        CHECK(!real_view.receive(bad) && observed_updates==2 && !real_view.error().empty());
        CHECK(real_view.rows().size()==expected->artifacts.size());
        std::cout << "actual_build_rows=" << expected->artifacts.size() << " wire_bytes=" << wire_bytes << " graph_nodes=" << expected->graph->nodes.size()
                  << " dependency_edges=" << edges << " observed_states=" << state_fields
                  << " view_updates=" << observed_updates << " owning_frames=" << owned_frames
                  << " failed_receive_preserved=1 source_mode=" << (argc==4?"public":"native") << "\n";
    }
}
