// SPDX-License-Identifier: Apache-2.0
#include "command.hpp"
#include "detail.hpp"
#include <fstream>
#include <sstream>
namespace cx::analyzer {
namespace {
constexpr std::size_t budget = 16u * 1024u * 1024u;
Path path(const std::string& text) { return Path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size())); }
std::string read_stream(std::istream& input) {
    std::string bytes; char chunk[8192];
    while (input) { input.read(chunk, sizeof(chunk)); const auto count = static_cast<std::size_t>(input.gcount()); if (count > budget - bytes.size()) throw Error("input_limit", "Analyzer input exceeds 16 MiB"); bytes.append(chunk, count); }
    if (!input.eof()) throw Error("input_read", "Cannot finish reading explicit analyzer input"); return bytes;
}
std::string read_file(const Path& file, const Path& directory, std::istream& input) {
    if (file == Path("-")) return read_stream(input);
    const auto identity = detail::source(detail::utf8(file), directory);
    if (identity.empty()) throw Error("input_path", "Analyzer inputs must be explicit local files");
    std::ifstream stream(path(identity), std::ios::binary);
    if (!stream) throw Error("input_read", "Cannot open explicit analyzer input: " + identity);
    return read_stream(stream);
}
Json json_text(const std::string& bytes) {
    auto parsed = Json::parse(bytes, nullptr, false); if (!parsed.is_discarded()) return parsed;
    Json records = Json::array(); std::istringstream lines(bytes); std::string line;
    while (std::getline(lines, line)) {
        if (line.find_first_not_of(" \r\t") == std::string::npos) continue;
        if (records.size() >= 16384) throw Error("record_limit", "Analyzer JSONL input exceeds its record budget");
        auto record = Json::parse(line, nullptr, false);
        if (!record.is_object()) throw Error("input_json", "Analyzer input must be JSON or structured JSONL records");
        records.push_back(std::move(record));
    }
    if (records.empty()) throw Error("input_json", "Analyzer input contains no JSON material"); return records;
}
void add_documents(Snapshot& snapshot, const Json& value) {
    const auto add = [&](const Json& row, std::string source) {
        if (!row.is_object()) throw Error("document_binding", "Document binding must be an object");
        if (source.empty()) source = detail::text(row, "source");
        if (source.empty()) source = detail::text(row, "uri");
        const char* text_field = row.contains("text") ? "text" : "sourceText";
        if (source.empty() || !row.contains(text_field) || !row.at(text_field).is_string() || !row.contains("version") || !row.at("version").is_number_integer())
            throw Error("document_binding", "Explicit source, text and version are required; embedded paths are never opened");
        snapshot.documents.push_back({std::move(source), row.at(text_field).get<std::string>(), row.at("version").get<std::int64_t>(), detail::text(row, "language").empty() ? "cpp" : detail::text(row, "language")});
    };
    if (value.is_array()) for (const auto& row : value) add(row, {});
    else if (value.is_object()) for (const auto& [source, row] : value.items()) add(row, source);
    else throw Error("document_binding", "documents must be an array or source-keyed object");
}
}
std::string usage() {
    return "CxAanalyzer: native CPP/C++ and CPP2/Cpp2 compiler-facts analysis\n"
        "Usage: cxanalyzer [analyze|typecheck|query|capabilities] [--root PATH]\n"
        "       [--from REQUEST.json] [--facts REPORT.json|REPORT.jsonl ...]\n"
        "       [--documents BINDINGS.json] [--source FILE ...] [--query QUERY.json] [--json|--text]\n"
        "This engine reads explicit local facts; it does not run a compiler or claim full C++ checking.\n";
}
Command parse_arguments(const std::vector<std::string>& argv) {
    Command command; bool operation = false;
    for (std::size_t i = 1; i < argv.size(); ++i) {
        const auto& argument = argv[i];
        if (argument == "--json") { command.json = true; continue; }
        if (argument == "--text") { command.json = false; continue; }
        if (argument == "--help" || argument == "-h") { command.operation = "help"; continue; }
        if (argument == "--version") { command.operation = "version"; continue; }
        if (!argument.starts_with('-')) {
            if (operation) throw Error("cli_argument", "Only one analyzer operation is accepted");
            command.operation = argument; operation = true; continue;
        }
        const auto equal = argument.find('='); const auto key = argument.substr(0, equal);
        if (key != "--root" && key != "--from" && key != "--facts" && key != "--documents" && key != "--source" && key != "--query") throw Error("cli_argument", "Unknown analyzer option: " + key);
        std::string value;
        if (equal != std::string::npos) value = argument.substr(equal + 1);
        else if (i + 1 < argv.size() && !argv[i + 1].starts_with("--")) value = argv[++i];
        else throw Error("cli_argument", "Missing value for " + key);
        if (value.empty()) throw Error("cli_argument", "Empty value for " + key);
        if (key == "--root") command.directory = path(value);
        else if (key == "--from") command.input = path(value);
        else if (key == "--documents") command.documents = path(value);
        else if (key == "--query") command.query = path(value);
        else if (key == "--facts") command.facts.push_back(path(value));
        else command.sources.push_back(path(value));
    }
    return command;
}
int run_command(const Command& command, std::istream& input, std::ostream& output, std::ostream& errors) {
    try {
        if (command.operation == "help") { output << usage(); return 0; }
        if (command.operation == "version") { output << "CxAanalyzer 1\n"; return 0; }
        if (command.operation == "capabilities") { output << Context::capabilities().dump(2) << '\n'; return 0; }
        if (command.operation != "analyze" && command.operation != "typecheck" && command.operation != "query") throw Error("cli_operation", "Use analyze, typecheck, query or capabilities");
        Snapshot snapshot;
        snapshot.directory = command.directory.empty() ? std::filesystem::current_path() : std::filesystem::absolute(command.directory);
        Json specification = command.input.empty() ? Json::object() : json_text(read_file(command.input, snapshot.directory, input));
        if (!specification.is_object()) throw Error("input_specification", "Analyzer --from requires a request object");
        if (specification.contains("format") && specification.at("format") != "cx-analyzer-request/1") throw Error("input_specification", "Unsupported analyzer request format");
        if (specification.contains("snapshot")) { if (!detail::natural(specification.at("snapshot"))) throw Error("invalid_snapshot", "snapshot must be nonnegative"); snapshot.id = specification.at("snapshot").get<std::uint64_t>(); }
        if (specification.contains("documents")) add_documents(snapshot, specification.at("documents"));
        if (!command.documents.empty()) {
            const auto bindings = json_text(read_file(command.documents, snapshot.directory, input));
            if (bindings.is_object() && bindings.contains("snapshot")) {
                if (!detail::natural(bindings.at("snapshot")) || (specification.contains("snapshot") && bindings.at("snapshot") != snapshot.id)) throw Error("invalid_snapshot", "Document bindings carry another snapshot");
                snapshot.id = bindings.at("snapshot").get<std::uint64_t>();
            }
            add_documents(snapshot, bindings.is_object() && bindings.contains("documents") ? bindings.at("documents") : bindings);
        }
        for (const auto& file : command.sources) snapshot.documents.push_back({detail::utf8(file), read_file(file, snapshot.directory, input), 0, file.extension() == Path(".cpp2") ? "cpp2" : "cpp"});
        Context context(std::move(snapshot));
        if (specification.contains("reports")) {
            if (!specification.at("reports").is_array()) throw Error("input_reports", "reports must be an array of explicit material objects");
            for (const auto& material : specification.at("reports")) {
                if (!material.is_object() || !material.contains("report")) throw Error("input_reports", "Each material must own its report");
                context.import_report(material.at("report"), detail::text(material, "material"), path(detail::text(material, "directory")));
            }
        }
        for (const auto& file : command.facts) context.import_report(json_text(read_file(file, command.directory.empty() ? std::filesystem::current_path() : command.directory, input)), detail::utf8(file));
        Json result;
        if (command.operation == "query") {
            const auto query = command.query.empty() ? specification.value("query", Json{}) : json_text(read_file(command.query, command.directory.empty() ? std::filesystem::current_path() : command.directory, input));
            if (query.is_null()) throw Error("input_query", "query requires --query or an explicit request.query");
            result = context.query(query);
        } else {
            result = context.analyze();
            if (command.operation == "typecheck") result["typecheckScope"] = "explicit-compiler-facts-subset-no-complete-language-decision";
        }
        if (command.json) output << result.dump(2) << '\n';
        else {
            output << "CxAanalyzer: " << detail::text(result, "status") << '\n';
            if (result.contains("diagnostics")) for (const auto& diagnostic : result.at("diagnostics")) output << detail::text(diagnostic, "source") << ':' << diagnostic.at("location").at("line").dump() << ':' << diagnostic.at("location").at("column").dump() << ": " << detail::text(diagnostic, "severity") << ": " << detail::text(diagnostic, "message") << " [" << detail::text(diagnostic, "rule") << "]\n";
            if (command.operation == "query") output << result.dump(2) << '\n';
        }
        if (detail::text(result, "status") == "reported-errors") return 1;
        return command.operation == "typecheck" && detail::text(result, "status") == "unknown" ? 2 : 0;
    } catch (const Error& error) { if (command.json) output << Json{{"format", "cx-analyzer-error/1"}, {"code", error.code}, {"message", error.what()}}.dump(2) << '\n'; else errors << "CxAanalyzer[" << error.code << "]: " << error.what() << '\n'; return 2; }
      catch (const std::exception& error) { errors << "CxAanalyzer: " << error.what() << '\n'; return 2; }
}
}
