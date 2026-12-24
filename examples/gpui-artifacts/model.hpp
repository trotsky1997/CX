// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/model/build_artifacts.hpp>
#include <cx/gpui/state.hpp>
#include <string>
#include <vector>
namespace artifact_example {
using Report=::cx::model::build_artifacts::Report;
struct ArtifactRow {
    std::string component,package,path,role;
    std::uint32_t cpp;
};
// UI state owns all decoded strings and lists. Renderers may subscribe to state()
// without retaining the transport Buffer or a borrowed Cap'n Proto Reader.
class ArtifactViewModel {
    ::cx::gpui::State<Report> report_{Report{}};
    std::string error_;
public:
    ::cx::gpui::State<Report>& state() noexcept { return report_; }
    const std::string& error() const noexcept { return error_; }
    ::cx::model::result<void> receive(::cx::Bytes message, ::cx::model::capnp::CodecOptions options={}) {
        auto decoded=::cx::model::capnp::decode_model<Report>(message,options);
        if (!decoded) { error_=decoded.error().json(); return std::unexpected(std::move(decoded.error())); }
        report_.set(std::move(*decoded)); error_.clear(); return {};
    }
    std::vector<ArtifactRow> rows() const {
        std::vector<ArtifactRow> rows;
        for (const auto& artifact:report_.get().artifacts)
            rows.push_back({artifact.component,artifact.package,artifact.path,artifact.role,artifact.cpp});
        return rows;
    }
};
} // namespace artifact_example
