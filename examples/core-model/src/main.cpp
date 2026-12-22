import cx.core.model;

namespace model = cx::model;

struct Workspace {
    cx::Text title;
    cx::Path path;

    static constexpr auto cx_fields() {
        return model::fields(
            model::field<&Workspace::title>("title").length(2, 3),
            model::field<&Workspace::path>("path"));
    }
};

int main() {
    // Three Unicode scalar values, rather than ten UTF-8 bytes.
    auto parsed = model::validate_json<Workspace>(
        R"({"title":"小满🚀","path":"src/小满"})");
    if (!parsed || parsed->title.code_points() != 3) return 1;
    auto path_text = parsed->path.to_text();
    if (!path_text || path_text->utf8().compare("src/小满") != 0) return 2;

    auto encoded = model::dump(*parsed);
    auto dumped = model::dump_json(*parsed);
    if (!encoded || !dumped) return 3;
    auto round_trip = model::validate_json<Workspace>(*dumped);
    if (!round_trip || round_trip->title.utf8().compare("小满🚀") != 0) return 4;

    const auto schema = model::schema<Workspace>();
    const auto schema_text = model::schema_json<Workspace>();
    const auto& props = schema.at("properties");
    if (props.at("title").at("minLength").integer() != 2 ||
        props.at("title").at("maxLength").integer() != 3 ||
        props.at("path").at("x-cx-type").string().compare("cx.Path") != 0 ||
        schema_text.empty()) return 5;

    auto short_title = model::validate_json<Workspace>(
        R"({"title":"🚀","path":"src"})");
    if (short_title || short_title.error().errors.size() != 1 ||
        short_title.error().errors.at(0).type.compare("string_too_short") != 0)
        return 6;

    auto nul_path = model::validate_json<Workspace>(
        R"({"title":"ok","path":"dir/\u0000PRIVATE_PATH"})");
    if (nul_path || nul_path.error().errors.size() != 1) return 7;
    const auto& issue = nul_path.error().errors.at(0);
    const auto failure = nul_path.error().as_value();
    if (issue.type.compare("cx.path.embedded_nul") != 0 ||
        issue.loc.size() != 1 ||
        failure.at("errors").at(0).at("loc").at(0).string().compare("path") != 0 ||
        !issue.offset ||
        *issue.offset != 4 ||
        nul_path.error().json().find("PRIVATE_PATH") != schema_text.npos) return 8;
    return 0;
}
