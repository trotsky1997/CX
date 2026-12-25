// SPDX-License-Identifier: Apache-2.0
#include "openapi.hpp"
#include "openapi_path_parameters.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <stdexcept>
#include <utility>

namespace cx::api {
namespace {
using cx::json::value;
using cx::json::array;
using cx::json::object;

[[noreturn]] void invalid(std::string_view reason) {
    throw std::invalid_argument("OpenAPI metadata: "+std::string(reason));
}
object external_docs_json(const OpenApiExternalDocs& docs) {
    if (docs.url.empty()) invalid("external documentation URL is required");
    object result{{"url", docs.url}};
    if (!docs.description.empty()) result["description"] = docs.description;
    return result;
}

array servers_json(const std::vector<OpenApiServer>& servers) {
    array result;
    for (const auto& server : servers) {
        if (server.url.empty()) invalid("server URL is required");
        std::set<std::string> placeholders;
        for (std::size_t i = 0; i < server.url.size(); ++i) {
            if (server.url[i] == '}') invalid("unmatched server URL variable brace");
            if (server.url[i] != '{') continue;
            const auto close = server.url.find('}', i + 1);
            if (close == std::string::npos || close == i + 1)
                invalid("invalid server URL variable placeholder");
            auto name = server.url.substr(i + 1, close - i - 1);
            if (name.find('{') != std::string::npos)
                invalid("nested server URL variable placeholder");
            placeholders.insert(std::move(name));
            i = close;
        }
        if (placeholders.size() != server.variables.size())
            invalid("server URL placeholders and variables do not match");
        object variables;
        for (const auto& name : placeholders) {
            const auto found = server.variables.find(name);
            if (found == server.variables.end())
                invalid("server URL placeholder lacks a variable declaration");
            const auto& variable = found->second;
            object declaration{{"default", variable.default_value}};
            if (!variable.description.empty()) declaration["description"] = variable.description;
            if (!variable.choices.empty()) {
                std::set<std::string> distinct;
                array choices;
                for (const auto& choice : variable.choices) {
                    if (!distinct.insert(choice).second)
                        invalid("duplicate server variable enum value");
                    choices.emplace_back(choice);
                }
                if (!distinct.contains(variable.default_value))
                    invalid("server variable default must belong to enum");
                declaration["enum"] = std::move(choices);
            }
            variables.emplace(name, std::move(declaration));
        }
        object entry{{"url", server.url}};
        if (!server.description.empty()) entry["description"] = server.description;
        if (!variables.empty()) entry["variables"] = std::move(variables);
        result.emplace_back(std::move(entry));
    }
    return result;
}

std::string pointer_token(std::string_view key) {
    std::string out;
    for(char c:key) {
        if(c=='~') out+="~0";
        else if(c=='/') out+="~1";
        else out.push_back(c);
    }
    return out;
}
void rebase_refs(value& item,const std::string& root) {
    if(item.is<object>()) {
        for(auto& [key,child]:item.as<object>()) {
            if(key=="$ref" && child.is<std::string>()) {
                auto& ref=child.as<std::string>();
                if((ref=="#" || ref.starts_with("#/")) && !ref.starts_with("#/components/"))
                    ref=root+ref.substr(1);
            } else rebase_refs(child,root);
        }
    } else if(item.is<array>()) {
        for(auto& child:item.as<array>()) rebase_refs(child,root);
    }
}
class Schemas {
    object components_;
    std::size_t next_=0;
public:
    explicit Schemas(value given) {
        if(!given.is<object>()) invalid("schemas must be an object");
        for(auto& [name,schema]:given.as<object>()) {
            if(name.empty() || !std::all_of(name.begin(),name.end(),[](unsigned char c) {
                return std::isalnum(c) || c=='_' || c=='.' || c=='-';
            })) invalid("invalid schema component name");
            if(!schema.is<object>() && !schema.is<bool>()) invalid("invalid schema component");
            rebase_refs(schema,"#/components/schemas/"+pointer_token(name));
            components_.emplace(name,std::move(schema));
        }
    }
    value reference(value schema) {
        if(!schema.is<object>() && !schema.is<bool>()) invalid("schema must be an object or boolean");
        if(schema.is<object>()) {
            const auto& fields = schema.as<object>();
            if(fields.empty()) return schema;
            if(fields.size()==1) {
                const auto ref=fields.find("$ref");
                if(ref!=fields.end() && ref->second.is<std::string>()) {
                    const auto& target=ref->second.as<std::string>();
                    if(target.starts_with("#/components/") || !target.starts_with("#"))
                        return schema;
                }
            }
        }
        std::string name;
        do { name="cx_schema_"+std::to_string(next_++); } while(components_.contains(name));
        const auto target="#/components/schemas/"+pointer_token(name);
        rebase_refs(schema,target);
        components_.emplace(name,std::move(schema));
        return object{{"$ref",target}};
    }
    object take() { return std::move(components_); }
};
const char* location_name(ParameterLocation location) {
    switch(location) {
    case ParameterLocation::path: return "path";
    case ParameterLocation::query: return "query";
    case ParameterLocation::header: return "header";
    case ParameterLocation::cookie: return "cookie";
    }
    invalid("unknown parameter location");
}
std::string method_name(std::string method) {
    for(char& c:method) c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if(method!="get" && method!="post" && method!="put" && method!="delete" && method!="patch" &&
       method!="head" && method!="options" && method!="trace") invalid("unsupported HTTP method");
    return method;
}
object content(const BodySpec& body,Schemas& schemas) {
    if(body.media_type.empty()) invalid("empty media type");
    return object{{body.media_type,object{{"schema",schemas.reference(body.schema)}}}};
}
object security_scheme_json(const OpenApiSecurityScheme& scheme) {
    if(scheme.name.empty()) invalid("empty security scheme name");
    object result;
    if(scheme.type==OpenApiSecuritySchemeType::bearer) {
        result["type"]="http";
        result["scheme"]="bearer";
        if(!scheme.bearer_format.empty()) result["bearerFormat"]=scheme.bearer_format;
    } else if(scheme.type==OpenApiSecuritySchemeType::basic) {
        result["type"]="http";
        result["scheme"]="basic";
    } else if(scheme.type==OpenApiSecuritySchemeType::api_key) {
        if(scheme.api_key_name.empty()) invalid("empty apiKey parameter name");
        result["type"]="apiKey";
        result["name"]=scheme.api_key_name;
        switch(scheme.api_key_location) {
        case OpenApiApiKeyLocation::header: result["in"]="header"; break;
        case OpenApiApiKeyLocation::query: result["in"]="query"; break;
        case OpenApiApiKeyLocation::cookie: result["in"]="cookie"; break;
        default: invalid("unknown apiKey location");
        }
    } else invalid("unknown security scheme type");
    if(!scheme.description.empty()) result["description"]=scheme.description;
    return result;
}
array security_json(const std::vector<OpenApiSecurityRequirement>& requirements,
                    const std::set<std::string>& schemes) {
    array result;
    for(const auto& requirement:requirements) {
        object item;
        for(const auto& [name,scopes]:requirement) {
            if(!schemes.contains(name)) invalid("security requirement references an unknown scheme");
            array scope_values;
            for(const auto& scope:scopes) scope_values.emplace_back(scope);
            item.emplace(name,std::move(scope_values));
        }
        result.emplace_back(std::move(item));
    }
    return result;
}
}

value openapi_document(std::span<const RouteSpec> routes,OpenApiInfo info,value given) {
    if(info.title.empty() || info.version.empty()) invalid("title and version are required");
    Schemas schemas(std::move(given));
    object paths;
    std::set<std::string> operation_ids;
    std::set<std::string> hidden_operations;
    for(const auto& route:routes) {
        if(!route.include_in_schema) { hidden_operations.insert(route.operation_id); continue; }
        if(route.operation_id.empty() || !operation_ids.insert(route.operation_id).second)
            invalid("missing or duplicate operationId");
        const auto method=method_name(route.method);
        (void)openapi_path_parameters(route);
        object operation{{"operationId",route.operation_id}};
        if(!route.summary.empty()) operation["summary"]=route.summary;
        if(!route.description.empty()) operation["description"]=route.description;
        if(route.deprecated) operation["deprecated"]=true;
        if (route.external_docs) operation["externalDocs"] = external_docs_json(*route.external_docs);
        if (!route.servers.empty()) operation["servers"] = servers_json(route.servers);
        if(!route.tags.empty()) {
            array tags;
            for(const auto& tag:route.tags) {
                if(tag.empty()) invalid("empty tag");
                tags.emplace_back(tag);
            }
            operation["tags"]=std::move(tags);
        }
        std::set<std::pair<ParameterLocation,std::string>> keys;
        array parameters;
        for(const auto& parameter:route.parameters) {
            if(parameter.name.empty() || !keys.emplace(parameter.location,parameter.name).second)
                invalid("empty or duplicate parameter");
            object item{{"name",parameter.name},{"in",location_name(parameter.location)},
                        {"required",parameter.location==ParameterLocation::path || parameter.required},
                        {"schema",schemas.reference(parameter.schema)}};
            if(!parameter.description.empty()) item["description"]=parameter.description;
            if(parameter.deprecated) item["deprecated"]=true;
            parameters.emplace_back(std::move(item));
        }
        if(!parameters.empty()) operation["parameters"]=std::move(parameters);
        if(route.request_body) {
            operation["requestBody"]=object{{"required",route.request_body->required},
                                        {"content",content(*route.request_body,schemas)}};
        }
        object responses;
        for(const auto& response:route.responses) {
            if(response.status<100 || response.status>599 || response.description.empty())
                invalid("invalid response metadata");
            object item{{"description",response.description}};
            object media;
            auto add_content=[&](const BodySpec& body) {
                auto representation=content(body,schemas);
                if(!media.emplace(body.media_type,std::move(representation.begin()->second)).second)
                    invalid("duplicate response media type");
            };
            if(response.body) add_content(*response.body);
            for(const auto& body:response.additional_bodies) add_content(body);
            if(!media.empty()) item["content"]=std::move(media);
            object headers;
            std::set<std::string> names;
            for(const auto& header:response.headers) {
                if(!cx::http::detail::is_valid_header_name(header.name)) invalid("invalid response header");
                auto canonical=header.name;
                for(auto& c:canonical) c=cx::http::detail::ascii_lower(c);
                if(!names.insert(std::move(canonical)).second) invalid("duplicate response header");
                object description{{"required",header.required},{"schema",schemas.reference(header.schema)}};
                if(!header.description.empty()) description["description"]=header.description;
                headers.emplace(header.name,std::move(description));
            }
            if(!headers.empty()) item["headers"]=std::move(headers);
            if(!responses.emplace(std::to_string(response.status),std::move(item)).second) invalid("duplicate response");
        }
        if(responses.empty()) invalid("operation has no responses");
        operation["responses"]=std::move(responses);
        auto [entry,fresh]=paths.try_emplace(route.path,object{});
        (void)fresh;
        if(!entry->second.as<object>().emplace(method,std::move(operation)).second) invalid("duplicate operation");
    }

    std::set<std::string> scheme_names;
    object security_schemes;
    for(const auto& scheme:info.security_schemes) {
        if(!scheme_names.insert(scheme.name).second) invalid("duplicate security scheme");
        security_schemes.emplace(scheme.name,security_scheme_json(scheme));
    }
    if(!info.security.empty()) {
        if(scheme_names.empty()) invalid("security requirements need declared schemes");
        for(auto& [path,methods]:paths) {
            (void)path;
            for(auto& [method,operation]:methods.as<object>()) {
                (void)method;
                operation.as<object>()["security"]=security_json(info.security,scheme_names);
            }
        }
    }
    for(const auto& [operation_id,requirements]:info.operation_security) {
        bool found=false;
        for(auto& [path,methods]:paths) {
            (void)path;
            for(auto& [method,operation]:methods.as<object>()) {
                (void)method;
                if(operation.at("operationId").as<std::string>()==operation_id) {
                    found=true;
                    if(!requirements.empty() && scheme_names.empty()) invalid("security requirements need declared schemes");
                    operation.as<object>()["security"]=security_json(requirements,scheme_names);
                }
            }
        }
        if(!found && !hidden_operations.contains(operation_id)) invalid("security override references an unknown operationId");
    }

    object information{{"title",info.title},{"version",info.version}};
    if(!info.description.empty()) information["description"]=info.description;
    if (!info.summary.empty()) information["summary"] = info.summary;
    if (!info.terms_of_service.empty()) information["termsOfService"] = info.terms_of_service;
    if (info.license) {
        if (info.license->name.empty()) invalid("license name is required");
        object license{{"name", info.license->name}};
        if (!info.license->identifier.empty())
            license["identifier"] = info.license->identifier;
        information["license"] = std::move(license);
    }
    if (info.contact) {
        object contact;
        if (!info.contact->name.empty()) contact["name"] = info.contact->name;
        if (!info.contact->email.empty()) contact["email"] = info.contact->email;
        if (!info.contact->url.empty()) contact["url"] = info.contact->url;
        if (!contact.empty()) information["contact"] = std::move(contact);
    }
    object result{{"openapi","3.1.0"},{"info",std::move(information)},{"paths",std::move(paths)}};
    if (info.external_docs) result["externalDocs"] = external_docs_json(*info.external_docs);
    if (!info.servers.empty()) result["servers"] = servers_json(info.servers);
    if (!info.tags.empty()) {
        array tags;
        std::set<std::string> names;
        for (const auto& tag : info.tags) {
            if (tag.name.empty() || !names.insert(tag.name).second)
                invalid("empty or duplicate top-level tag");
            object entry{{"name", tag.name}};
            if (!tag.description.empty()) entry["description"] = tag.description;
            if (tag.external_docs) entry["externalDocs"] = external_docs_json(*tag.external_docs);
            tags.emplace_back(std::move(entry));
        }
        result["tags"] = std::move(tags);
    }
    if(!info.security.empty()) result["security"]=security_json(info.security,scheme_names);
    object components;
    auto schema_components=schemas.take();
    if(!schema_components.empty()) components["schemas"]=std::move(schema_components);
    if(!security_schemes.empty()) components["securitySchemes"]=std::move(security_schemes);
    if(!components.empty()) result["components"]=std::move(components);
    value document=std::move(result);
    if(!info.examples.empty())apply_openapi_examples(document,routes,info.examples);
    return document;
}
value openapi_document(const App& app,OpenApiInfo info,value schemas) {
    return openapi_document(std::span<const RouteSpec>(app.routes()),std::move(info),std::move(schemas));
}
}
