// SPDX-License-Identifier: Apache-2.0
#include "editor_cxtsp_readonly.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <array>

namespace cx::editor {

struct CxtspReadonlyFactory::Material {
    Path root;
    Json documents;
    Json facts;
    Json configuration;
    std::uint64_t snapshot;
    Json provider_facts;
    Json analyzer_materials;
    Json local_documents;
    Json project_context;

    explicit Material(const Session& source)
        : root(source.root), documents(source.documents), facts(source.facts),
          configuration(source.configuration), snapshot(source.snapshot),
          provider_facts(source.provider_facts),
          analyzer_materials(source.analyzer_materials),
          local_documents(source.local_documents), project_context(source.project_context) {
        if (!documents.is_object()) documents = Json::object();
        if (!provider_facts.is_object() || provider_facts.value("snapshot",std::uint64_t{})!=snapshot ||
            !provider_facts.contains("documents") || !provider_facts.at("documents").is_object()) return;
        for (const auto& [uri,fact] : provider_facts.at("documents").items()) {
            if (!fact.is_object() || !fact.contains("sourceText") || !fact.at("sourceText").is_string() ||
                !fact.contains("version") || !fact.at("version").is_number_integer()) continue;
            if (editor_document(documents,uri)) continue;
            const auto language=fact.value("language",string("cpp"));
            if (language!="cpp" && language!="cpp2" && language!="c" && language!="c++") continue;
            documents[document_uri_key(uri)]={{"text",fact.at("sourceText")},{"version",fact.at("version")},{"languageId",language}};
        }
    }
};

CxtspReadonlyFactory::CxtspReadonlyFactory(const Session& source)
    : material_(std::make_shared<const Material>(source)) {
    if (!source.local_provider || !source.native_tsp) throw RpcFault(-32602,"Read-only connections require a native CXTSP publication");
}

Session CxtspReadonlyFactory::connect() const {
    Session connection;
    connection.root = material_->root;
    connection.documents = material_->documents;
    connection.facts = material_->facts;
    connection.configuration = material_->configuration;
    connection.snapshot = material_->snapshot;
    connection.provider_facts = material_->provider_facts;
    connection.analyzer_materials = material_->analyzer_materials;
    connection.local_documents = material_->local_documents;
    connection.project_context = material_->project_context;
    connection.local_provider = true;
    connection.native_tsp = true;
    connection.read_only_tsp = true;
    return connection;
}

bool cxtsp_readonly_method(std::string_view method) noexcept {
    static constexpr std::string_view methods[]={
        "typeServer/getSupportedProtocolVersion","typeServer/getSnapshot",
        "typeServer/getComputedType","typeServer/getDeclaredType","typeServer/getExpectedType",
        "cx/capabilities","cx/typeSnapshot","cx/typeSnapshot/acquire","cx/typeSnapshot/get","cx/typeSnapshot/release",
        "cx/nativeConstraints","cx/nativeModuleFacts","cx/projectContext","cx/analyze","cx/analyzerQuery",
        "cx/analyzerCapabilities","cx/nativeTypeGraph","cx/nativeTypeUses","cx/nativeCallableSignature", "cx/nativeTypeDecomposition","cx/nativeTypeAliasChain","cx/nativeOverloadSet",
        "cx/nativeConversion","cx/nativeToolchainContext","cx/cpp2TypeOccurrences","cx/typeOccurrences",
        "cx/analyzerWorkspaceDiagnostics","cx/moduleDependencyContext","cx/cpp2GeneratedLocations"
    };
    return std::find(std::begin(methods),std::end(methods),method)!=std::end(methods);
}

} // namespace cx::editor
