// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/model/build_artifacts.hpp>
#include <cx/json_profile.hpp>
namespace cx {
using BuildArtifact=::cx::model::build_artifacts::Artifact;
using BuildArtifactReport=::cx::model::build_artifacts::Report;
model::result<BuildArtifactReport> parse_artifact_report(const nlohmann::json& input, model::options options={});
nlohmann::json artifact_report_json(const BuildArtifactReport& report);
model::result<Buffer> encode_artifact_report(const nlohmann::json& report, model::capnp::CodecOptions options={});
model::result<BuildArtifactReport> decode_artifact_report(Bytes input, model::capnp::CodecOptions options={});
model::result<nlohmann::json> decode_artifact_report_json(Bytes input, model::capnp::CodecOptions options={});
} // namespace cx
