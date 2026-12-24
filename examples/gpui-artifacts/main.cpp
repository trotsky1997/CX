// SPDX-License-Identifier: Apache-2.0
#include "model.hpp"
#include <cstdio>
int main() {
    artifact_example::Report report;
    report.workspace="/project"; report.target="linux-x64"; report.target_triple="x86_64-unknown-linux-gnu"; report.configuration="dev";
    cx::model::build_artifacts::Artifact artifact;
    artifact.node="app@0.1.0"; artifact.component="app"; artifact.package="app"; artifact.version="0.1.0";
    artifact.cpp=29; artifact.kind="executable"; artifact.path="/project/target/app";
    artifact.configuration="dev"; artifact.role="target"; artifact.target=report.target; artifact.target_triple=report.target_triple;
    artifact.source_kind="workspace"; artifact.source_directory="/project/packages/app"; artifact.workspace_member="packages/app";
    report.artifacts.push_back(std::move(artifact));
    auto transport=cx::model::capnp::encode_model(report);
    if (!transport) return 1;
    artifact_example::ArtifactViewModel view;
    auto subscription=view.state().subscribe([](const auto& current) {
        std::printf("%zu owning artifact rows for %s\n",current.artifacts.size(),current.target.c_str());
    });
    if (!view.receive(transport->bytes())) return 1;
    transport->clear();
    for (const auto& row:view.rows()) std::printf("%s: %s\n",row.component.c_str(),row.path.c_str());
    return 0;
}
