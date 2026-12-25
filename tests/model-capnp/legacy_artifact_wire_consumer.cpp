// SPDX-License-Identifier: Apache-2.0
#include "capnp_artifacts.hpp"
#include "examples/gpui-artifacts/model.hpp"
#include <cassert>
#include <fstream>
#include <iostream>

int main(int argc,char**argv) {
    assert(argc==4);
    std::ifstream json_input(argv[1]);
    nlohmann::json expected; json_input >> expected; assert(json_input);
    artifact_example::ArtifactViewModel view;
    std::size_t notifications=0, bytes_count=0;
    auto observed=view.state().subscribe([&](const auto& report){
        assert(!report.graph && report.artifacts.size()==1 && !report.artifacts[0].state);
        ++notifications;
    });
    for(int i=2;i<4;++i){
        std::ifstream frame(argv[i],std::ios::binary);assert(frame);
        std::string bytes((std::istreambuf_iterator<char>(frame)),std::istreambuf_iterator<char>());
        cx::model::capnp::CodecOptions options;options.packed=(i==3);
        auto data=std::as_bytes(std::span(bytes.data(),bytes.size()));
        auto decoded=cx::decode_artifact_report_json(data,options);
        assert(decoded && *decoded==expected);
        assert(!decoded->contains("graph") && !decoded->at("artifacts").at(0).contains("state"));
        assert(view.receive(data,options));
        bytes_count+=bytes.size();
        bytes.clear();bytes.shrink_to_fit();
        const auto rows=view.rows();
        assert(rows.size()==1 && rows[0].component=="legacy-library" && rows[0].path=="target/liblegacy.a");
    }
    assert(notifications==2);
    std::cout<<"legacy_wire_bytes="<<bytes_count<<" old_layout_frames=2 new_decoder_graph_absent=2 state_absent=2 view_updates="
             <<notifications<<" owning_after_release=2\n";
}
