#include "cx.hpp"
#include "output.hpp"
#include "capnp_artifacts.hpp"
#include <cx/model/capnp_schema.hpp>
#include <cx/model/capnp_specialize.hpp>
#include <cx/model/capnp_schema_codegen.hpp>
#include <cx/model/capnp_schema_emit.hpp>
#include <cx/model/capnp_schema_layout.hpp>
#include <cx/model/capnp_bound_codegen.hpp>
#include <cx/model/capnp_import_graph.hpp>
#include <cx/model/capnp_interface.hpp>
#include <cx/model/capnp_interface_codegen.hpp>
#include <cx/model/capnp_link_imports.hpp>
#include <cx/model/capnp_dynamic_read.hpp>
#include <cx/model/capnp_schema_constants.hpp>
#include <cx/model/capnp_pointer_constants.hpp>
#include <cx/model/capnp_module_codegen.hpp>
#include <cx/model/capnp_codegen_index.hpp>
#include <cx/model/capnp_schema_docs.hpp>
#include <cx/model/capnp_interface_index.hpp>
#include <functional>
#include <iomanip>
#include <sstream>

namespace cx {
namespace {
namespace schema = model::capnp::schema;

string hex_id(std::uint64_t id) {
    std::ostringstream text;
    text << "0x" << std::hex << id;
    return text.str();
}

Json location(const schema::Location& value) {
    return {{"offset", value.offset}, {"line", value.line}, {"column", value.column}};
}

Json type_info(const schema::Type& type) {
    Json children = Json::array();
    for (const auto& arg : type.arguments) children.push_back(type_info(arg));
    return {{"name", type.name}, {"arguments", children}};
}

const char* annotation_target(schema::AnnotationTarget target) {
    switch(target) {
    case schema::AnnotationTarget::file: return "file";
    case schema::AnnotationTarget::structure: return "struct";
    case schema::AnnotationTarget::field: return "field";
    case schema::AnnotationTarget::enumeration: return "enum";
    case schema::AnnotationTarget::enumerator: return "enumerant";
    }
    return "unknown";
}
Json annotation_applications(const std::vector<schema::AnnotationApplication>& applications) {
    Json result=Json::array();
    for(const auto& annotation:applications) {
        Json value{{"name",annotation.name},{"location",location(annotation.location)}};
        if(annotation.expression) value["expression"]=*annotation.expression;
        result.push_back(std::move(value));
    }
    return result;
}

Json declaration_info(const schema::Declaration& value) {
    Json fields = Json::array(), enumerators = Json::array(), nested = Json::array();
    for (const auto& field : value.fields) {
        Json row{{"name", field.name}, {"ordinal", field.ordinal}, {"type", type_info(field.type)},
                 {"unionMember", field.union_member}, {"location", location(field.location)}};
        if (field.default_expression) row["default"] = *field.default_expression;
        if (!field.annotations.empty()) row["annotations"]=annotation_applications(field.annotations);
        fields.push_back(std::move(row));
    }
    for (const auto& entry : value.enumerators)
        enumerators.push_back({{"name", entry.name}, {"ordinal", entry.ordinal},
                               {"location", location(entry.location)},{"annotations",annotation_applications(entry.annotations)}});
    for (const auto& child : value.nested) nested.push_back(declaration_info(child));
    Json result{{"kind", value.kind == schema::Kind::structure ? "struct" : "enum"},
                {"name", value.name}, {"location", location(value.location)},
                {"fields", fields}, {"enumerators", enumerators}, {"nested", nested}, {"annotations",annotation_applications(value.annotations)}};
    if (value.id) result["id"] = hex_id(*value.id);
    if (!value.generic_parameters.empty()) result["genericParameters"]=value.generic_parameters;
    return result;
}

Json document_info(const schema::Document& document) {
    Json declarations = Json::array(), imports = Json::array();
    for (const auto& item : document.declarations) declarations.push_back(declaration_info(item));
    for (const auto& item : document.imports)
        imports.push_back({{"alias", item.alias}, {"path", item.path},
                           {"location", location(item.location)}});
    Json annotations=Json::array();
    for(const auto& item:document.annotation_declarations) {
        Json targets=Json::array();
        for(const auto target:item.targets) targets.push_back(annotation_target(target));
        annotations.push_back({{"name",item.name},{"id",hex_id(item.id)},{"targets",targets},
            {"type",type_info(item.value_type)},{"location",location(item.location)}});
    }
    return {{"format", "cx-capnp-schema/1"}, {"fileId", hex_id(document.file_id)},
            {"declarations", declarations}, {"imports", imports},
            {"annotations",annotation_applications(document.annotations)},{"annotationDeclarations",annotations}};
}

[[noreturn]] void schema_failure(const Path& input, const schema::Error& reason) {
    internal::Failure failure("capnp-schema", reason.message);
    failure.diagnostics = Json::array({{{"code", "capnp-schema"}, {"severity", "error"},
                                         {"message", reason.message}, {"source", u8(input)},
                                         {"line", reason.location.line},
                                         {"column", reason.location.column},
                                         {"byteOffset", reason.location.offset}}});
    throw failure;
}
struct LocalSchemaImports {
    Path root_file;
    schema::ImportSourceLoader load;
};
LocalSchemaImports local_schema_imports(const Path& input,const Options& options,const schema::ParseLimits& limits) {
    const auto import_root=fs::canonical(options.capnp_import_root.empty()?input.parent_path():path(options.capnp_import_root));
    const auto root_file=fs::canonical(input);
    auto within=[import_root](const Path& candidate) {
        const auto relative=candidate.lexically_relative(import_root);
        return !relative.empty() && !relative.is_absolute() && *relative.begin()!="..";
    };
    if (!within(root_file)) fail("capnp-schema","root schema lies outside the explicit import directory");
    return {root_file,[import_root,within,max_bytes=limits.max_bytes](std::string_view key,std::string_view containing)
        -> std::expected<schema::ImportSource,schema::Error> {
        try {
            const bool rooted=key.starts_with("/");
            if (rooted) key.remove_prefix(1);
            const auto base=rooted?import_root:path(string(containing)).parent_path();
            const auto file=fs::canonical(base/path(string(key)));
            if (!within(file) || !fs::is_regular_file(file) || fs::file_size(file)>max_bytes)
                return std::unexpected(schema::Error{{},"import is outside the allowed directory or exceeds the byte limit"});
            return schema::ImportSource{u8(file),read(file)};
        } catch (const std::exception& e) {
            return std::unexpected(schema::Error{{},e.what()});
        }
    }};
}
schema::ImportGraph load_import_graph(const Path& input,const string& source,const Options& options,const schema::ParseLimits& limits) {
    const auto local=local_schema_imports(input,options,limits);
    auto graph=schema::parse_import_graph(u8(local.root_file),source,local.load);
    if(!graph) schema_failure(input,graph.error());
    return std::move(*graph);
}
} // namespace

int capnp_command(const Options& options) {
    if (options.capnp_input.empty()) fail("capnp-schema", "--from requires an explicit local input file");
    const auto input = fs::absolute(path(options.capnp_input)).lexically_normal();
    if (options.capnp_operation == "artifacts-encode" || options.capnp_operation == "artifacts-decode") {
        model::capnp::CodecOptions codec;
        codec.packed = options.capnp_packed;
        if (!fs::is_regular_file(input) || fs::file_size(input) > codec.model.max_bytes)
            fail("capnp-model", "input exceeds the model byte budget or is not a file");
        const auto raw = read(input);
        string output;
        if (options.capnp_operation == "artifacts-encode") {
            auto report = Json::parse(raw, nullptr, false);
            if (report.is_discarded()) fail("capnp-model", "invalid build artifact JSON");
            if (report.is_object() && report.contains("artifactReport")) {
                Json artifact_report = report.at("artifactReport");
                report = std::move(artifact_report);
            }
            auto encoded = encode_artifact_report(report, codec);
            if (!encoded) fail("capnp-model", encoded.error().json());
            auto bytes = encoded->bytes();
            output.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        } else {
            auto bytes = std::as_bytes(std::span(raw.data(), raw.size()));
            auto decoded = decode_artifact_report_json(bytes, codec);
            if (!decoded) fail("capnp-model", decoded.error().json());
            output = json_text(*decoded);
        }
        if (options.out.empty()) {
            if (options.json && options.capnp_operation == "artifacts-encode")
                fail("capnp-model", "binary output with --json requires --out");
            cout.write(output.data(), static_cast<std::streamsize>(output.size()));
        } else {
            write(path(options.out), output);
            if (options.json) cout << json_text({{"format", "cx-capnp-result/1"}, {"ok", true},
                                                {"out", options.out}, {"packed", codec.packed},
                                                {"operation", options.capnp_operation}});
        }
        return 0;
    }
    const schema::ParseLimits limits;
    if (!fs::is_regular_file(input) || fs::file_size(input) > limits.max_bytes)
        fail("capnp-schema", "input must be a regular .capnp file within the parser byte limit");
    const auto source = read(input);
    if (options.capnp_operation == "constants") {
        auto parsed = schema::parse_constants(source, {limits});
        if (!parsed) schema_failure(input, {parsed.error().location, parsed.error().message});
        auto layout = schema::layout_document(parsed->schema);
        if (!layout) schema_failure(input, layout.error());
        Json rows = Json::array();
        for (const auto& constant : parsed->constants) {
            Json row{{"name", constant.name}, {"type", type_info(constant.type)},
                     {"expression", constant.source_value}, {"location", location(constant.location)}};
            auto resolved = schema::resolve_constant(constant, *layout);
            if (resolved) {
                row["resolved"] = Json{{"typeKind", static_cast<int>(resolved->kind)}, {"bits", resolved->bits},
                                        {"enumName", resolved->enum_name}};
            } else {
                auto pointer=schema::resolve_pointer_constant(constant,*layout);
                if(pointer) {
                    auto to_json=[&](auto&& self,const schema::DefaultValue& value)->Json{
                        Json bytes=Json::array(),elements=Json::array();
                        for(unsigned char byte:value.text)bytes.push_back(byte);
                        for(const auto& child:value.elements)elements.push_back(self(self,child));
                        return Json{{"bits",value.bits},{"bytes",bytes},{"elements",elements},{"names",value.names}};
                    };
                    row["resolvedPointer"]=Json{{"typeKind",static_cast<int>(pointer->type.kind)},
                        {"declaration",pointer->type.declaration},{"value",to_json(to_json,pointer->value)}};
                } else row["diagnostic"] = pointer.error().message;
            }
            rows.push_back(std::move(row));
        }
        const auto output = json_text({{"format", "cx-capnp-constants/1"}, {"constants", rows}});
        if (options.out.empty()) cout << output;
        else write(path(options.out), output);
        return 0;
    }
    if (options.capnp_operation == "codegen-index") {
        auto graph = load_import_graph(input, source, options, limits);
        auto index = schema::build_codegen_index(graph, {options.capnp_namespace});
        if (!index) schema_failure(input, index.error());
        Json rows = Json::array();
        for (const auto& file : index->files) {
            Json row{{"identity", file.identity}, {"module", file.module_name},
                     {"header", file.header_name}, {"dependencies", file.dependencies}};
            if (file.generated_source) row["source"] = *file.generated_source;
            else if (file.generation_error) row["diagnostic"] = file.generation_error->message;
            rows.push_back(std::move(row));
        }
        auto output = json_text({{"format", "cx-capnp-codegen-index/1"}, {"root", index->root_identity},
                                 {"files", rows}});
        if (options.out.empty()) cout << output;
        else write(path(options.out), output);
        return 0;
    }
    if (options.capnp_operation == "imports") {
        auto graph = load_import_graph(input, source, options, limits);
        Json documents = Json::array();
        for (const auto& node : graph.nodes) {
            Json imports = Json::array();
            for (const auto& edge : node.imports)
                imports.push_back({{"alias", edge.alias}, {"path", edge.key},
                                   {"target", edge.target_identity}, {"location", location(edge.location)}});
            documents.push_back({{"identity", node.identity}, {"schema", document_info(node.document)},
                                 {"imports", std::move(imports)}});
        }
        Json report{{"format", "cx-capnp-imports/1"}, {"root", graph.root_identity},
                    {"documents", std::move(documents)}};
        if (!options.out.empty()) write(path(options.out), json_text(report));
        else cout << json_text(report);
        return 0;
    }
    if (options.capnp_operation == "interface" || options.capnp_operation == "generate-interface") {
        namespace iface = model::capnp::interface_model;
        auto parsed = iface::parse(source);
        if (!parsed) {
            const auto& error = parsed.error();
            schema_failure(input, {{error.location.offset, error.location.line, error.location.column}, error.message});
        }
        if (options.capnp_operation == "generate-interface") {
            namespace codegen = model::capnp::interface_codegen;
            std::expected<string,codegen::Error> rendered;
            if (parsed->imports.empty()) rendered=codegen::generate(*parsed,{options.capnp_namespace});
            else {
                const auto local=local_schema_imports(input,options,limits);
                rendered=codegen::generate(*parsed,u8(local.root_file),local.load,{options.capnp_namespace});
            }
            if (!rendered) {
                const auto& error = rendered.error();
                schema_failure(input, {{error.location.offset, error.location.line, error.location.column}, error.message});
            }
            if (!options.out.empty()) {
                write(path(options.out), *rendered);
                if (options.json) cout << json_text({{"format", "cx-capnp-result/1"}, {"operation", options.capnp_operation}, {"ok", true}, {"out", options.out}});
            } else if (options.json) {
                cout << json_text({{"format", "cx-capnp-result/1"}, {"operation", options.capnp_operation}, {"ok", true}, {"content", *rendered}});
            } else cout << *rendered;
            return 0;
        }
        std::function<Json(const iface::Type&)> type = [&](const iface::Type& value) {
            Json args = Json::array();
            for (const auto& child : value.arguments) args.push_back(type(child));
            return Json{{"name", value.name}, {"arguments", std::move(args)}};
        };
        auto parameters = [&](const std::vector<iface::Parameter>& values) {
            Json result = Json::array();
            for (const auto& parameter : values)
                result.push_back({{"name", parameter.name}, {"type", type(parameter.type)},
                    {"location", {{"offset", parameter.location.offset}, {"line", parameter.location.line},
                                  {"column", parameter.location.column}}}});
            return result;
        };
        Json methods = Json::array();
        const auto& declaration = parsed->declaration;
        for (const auto& method : declaration.methods)
            methods.push_back({{"name", method.name}, {"ordinal", method.ordinal},
                {"parameters", parameters(method.parameters)}, {"results", parameters(method.results)},
                {"location", {{"offset", method.location.offset}, {"line", method.location.line},
                              {"column", method.location.column}}}});
        Json imports=Json::array();
        for (const auto& import:parsed->imports) imports.push_back({{"alias",import.alias},{"path",import.path},
            {"location",{{"offset",import.location.offset},{"line",import.location.line},{"column",import.location.column}}}});
        Json report{{"format", "cx-capnp-interface/1"}, {"fileId", hex_id(parsed->file_id)}, {"imports",std::move(imports)},
                    {"name", declaration.name}, {"extends", declaration.extends}, {"location", {{"offset", declaration.location.offset}, {"line", declaration.location.line}, {"column", declaration.location.column}}}, {"methods", std::move(methods)}};
        if (!options.out.empty()) write(path(options.out), json_text(report));
        else cout << json_text(report);
        return 0;
    }
    auto result = schema::parse(source, limits);
    if (!result) schema_failure(input, result.error());
    std::optional<schema::LinkedDocument> linked;
    Json provenance=Json::array();
    const auto operation=options.capnp_operation;
    if (!result->imports.empty() && (operation=="layout" || operation=="generate" || operation=="generate-bound" || operation=="generate-module" || operation=="docs" ||
                                    operation=="dynamic-encode" || operation=="dynamic-decode")) {
        const auto graph=load_import_graph(input, source, options, limits);
        auto resolved=schema::link_import_graph(graph);
        if (!resolved) schema_failure(input, resolved.error());
        linked=std::move(*resolved);
        for (const auto& declaration:linked->provenance)
            provenance.push_back({{"origin",declaration.origin},{"originalName",declaration.original_qualified_name},
                {"linkedName",declaration.linked_qualified_name},{"location",location(declaration.location)}});
    }
    const auto& effective=linked?linked->document:*result;
    if (operation == "dynamic-encode" || operation == "dynamic-decode") {
        namespace dynamic = model::capnp::dynamic;
        namespace wire = model::capnp::impl;
        if (options.capnp_data.empty() || options.capnp_type.empty())
            fail("capnp-schema", "dynamic operations require --data and --type");
        auto layout = schema::layout_document(effective);
        if (!layout) schema_failure(input, layout.error());
        dynamic::Options dynamic_options;
        const auto data_file = fs::absolute(path(options.capnp_data)).lexically_normal();
        if (!fs::is_regular_file(data_file) || fs::file_size(data_file) > dynamic_options.wire.max_message_bytes)
            fail("capnp-schema", "data input must be a regular file within the message byte limit");
        const auto data = read(data_file);
        string output;
        if (operation == "dynamic-encode") {
            auto value = ::cx::json::parse(data);
            if (!value) fail("capnp-schema", "invalid input JSON at " + std::to_string(value.error().offset) +
                                           ": " + string(value.error().message));
            auto encoded = dynamic::encode(*value, *layout, options.capnp_type, dynamic_options);
            if (!encoded) fail("capnp-schema", encoded.error().path + ": " + encoded.error().message);
            if (options.capnp_packed) {
                auto packed = wire::pack(encoded->bytes(), dynamic_options.wire);
                if (!packed) fail("capnp-schema", string(packed.error().message));
                *encoded = std::move(*packed);
            }
            const auto bytes = encoded->bytes();
            output.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            if (options.out.empty() && options.json)
                fail("capnp-schema", "binary output with --json requires --out");
        } else {
            auto bytes = std::as_bytes(std::span(data.data(), data.size()));
            ::cx::Buffer unpacked;
            if (options.capnp_packed) {
                auto result = wire::unpack(bytes, dynamic_options.wire);
                if (!result) fail("capnp-schema", string(result.error().message));
                unpacked = std::move(*result);
                bytes = unpacked.bytes();
            }
            auto decoded = dynamic::decode(bytes, *layout, options.capnp_type, dynamic_options);
            if (!decoded) fail("capnp-schema", decoded.error().path + ": " + decoded.error().message);
            output = ::cx::json::stringify(*decoded) + "\n";
        }
        if (options.out.empty()) cout.write(output.data(), static_cast<std::streamsize>(output.size()));
        else {
            write(path(options.out), output);
            if (options.json) cout << json_text({{"format", "cx-capnp-result/1"}, {"ok", true},
                {"operation", operation}, {"type", options.capnp_type}, {"out", options.out},
                {"packed", options.capnp_packed}});
        }
        return 0;
    }
    if (operation == "specialize") {
        if (options.capnp_generic_name.empty() || options.capnp_specialized_name.empty())
            fail("capnp-schema", "specialize requires --generic and --as");
        schema::Specialization request;
        request.generic_name = options.capnp_generic_name;
        request.name = options.capnp_specialized_name;
        for (const auto& argument : options.capnp_type_arguments) {
            // Use the native parser for the same nested type grammar as schema files.
            auto fragment = schema::parse("@0xded1c0decafef00d; struct Argument { value @0 :" + argument + "; }",limits);
            if (!fragment || fragment->declarations.size() != 1 ||
                fragment->declarations.front().fields.size() != 1 ||
                fragment->declarations.front().fields.front().default_expression)
                fail("capnp-schema", "invalid specialization type argument: " + argument);
            request.arguments.push_back(std::move(fragment->declarations.front().fields.front().type));
        }
        auto derivative = schema::specialize(*result, request);
        if (!derivative) schema_failure(input, derivative.error());
        for (auto& declaration : result->declarations) {
            if (declaration.name == request.generic_name) {
                declaration = std::move(*derivative);
                break;
            }
        }
        auto rendered = schema::emit(*result);
        if (!rendered) schema_failure(input, rendered.error());
        if (!options.out.empty()) {
            write(path(options.out), *rendered);
            if (options.json) cout << json_text({{"format","cx-capnp-result/1"},{"operation",operation},{"ok",true},{"out",options.out}});
        } else if (options.json) {
            cout << json_text({{"format","cx-capnp-result/1"},{"operation",operation},{"ok",true},{"content",*rendered}});
        } else {
            cout << *rendered;
        }
        return 0;
    }
    if (options.capnp_operation == "layout") {
        auto layout = schema::layout_document(effective);
        if (!layout) schema_failure(input, layout.error());
        Json structures = Json::array();
        for (const auto& structure : layout->structures) {
            Json fields = Json::array();
            for (const auto& field : structure.fields) {
                Json row{{"name", field.name}, {"ordinal", field.ordinal},
                         {"storage", field.storage == schema::FieldStorage::data ? "data" :
                                     field.storage == schema::FieldStorage::pointer ? "pointer" : "none"},
                         {"typeKind", static_cast<int>(field.type.kind)},
                         {"typeDeclaration", field.type.declaration}, {"location", location(field.location)},
                         {"defaultBits", field.default_value.bits}, {"defaultExplicit",field.default_value.explicit_value}};
                if (field.storage == schema::FieldStorage::data) row["bitOffset"] = field.bit_offset;
                if (field.storage == schema::FieldStorage::pointer) row["pointerIndex"] = field.pointer_index;
                if (field.discriminant) row["discriminant"] = *field.discriminant;
                if(field.default_value.explicit_value){Json bytes=Json::array();for(unsigned char b:field.default_value.text)bytes.push_back(b);row["defaultBytes"]=bytes;row["defaultElements"]=field.default_value.elements.size();}
                fields.push_back(std::move(row));
            }
            Json row{{"name", structure.name}, {"dataWords", structure.sections.data_words},
                     {"pointerCount", structure.sections.pointer_count}, {"fields", fields}};
            if (structure.discriminant_bit_offset) row["discriminantBitOffset"] = *structure.discriminant_bit_offset;
            structures.push_back(std::move(row));
        }
        Json report{{"format", "cx-capnp-layout/1"}, {"fileId", hex_id(layout->file_id)}, {"structures", structures}};
        if (linked) report["linkedDeclarations"]=provenance;
        if (!options.out.empty()) write(path(options.out), json_text(report));
        else cout << json_text(report);
        return 0;
    }
    if (options.capnp_operation == "parse") {
        auto report = document_info(*result);
        if (!options.out.empty()) write(path(options.out), json_text(report));
        else cout << json_text(report);
        return 0;
    }
    std::expected<string, schema::Error> rendered;
    if (options.capnp_operation == "docs") {
        auto layout = schema::layout_document(effective);
        if (!layout) schema_failure(input, layout.error());
        rendered = schema::generate_markdown(effective, *layout);
    } else if (options.capnp_operation == "format")
        rendered = schema::emit(*result);
    else if (options.capnp_operation == "generate")
        rendered = schema::generate_cpp(effective, options.capnp_namespace);
    else if (options.capnp_operation == "generate-module") {
        string name=options.capnp_namespace;
        for(auto at=name.find("::");at!=string::npos;at=name.find("::",at+1))name.replace(at,2,".");
        rendered=schema::generate_module_cpp(effective,{name,options.capnp_namespace});
    }
    else if (options.capnp_operation == "generate-bound")
        rendered = schema::generate_bound_cpp(effective, options.capnp_namespace);
    else
        fail("capnp-schema", "unknown Cap'n Proto operation: " + options.capnp_operation);
    if (!rendered) schema_failure(input, rendered.error());
    if (!options.out.empty()) {
        write(path(options.out), *rendered);
        if (options.json)
            cout << json_text({{"format", "cx-capnp-result/1"}, {"operation", options.capnp_operation},
                               {"out", options.out}, {"ok", true}});
    } else if (options.json) {
        cout << json_text({{"format", "cx-capnp-result/1"}, {"operation", options.capnp_operation},
                          {"content", *rendered}, {"ok", true}});
    } else {
        cout << *rendered;
    }
    return 0;
}

} // namespace cx
