// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include "cxfmt_json.hpp"
#include "cxfmt_editorconfig_path.hpp"
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#endif

namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
fs::path path(const std::string& value) { return fs::path(std::u8string(value.begin(), value.end())); }
std::string read(std::istream& input) {
    std::string output;
    char buffer[8192];
    while (input) {
        input.read(buffer, sizeof(buffer));
        const auto count = static_cast<std::size_t>(input.gcount());
        if (count > 32u*1024*1024-output.size()) throw std::runtime_error("input exceeds 32 MiB");
        output.append(buffer, count);
    }
    if (!input.eof()) throw std::runtime_error("cannot finish reading input");
    return output;
}
std::string read(const fs::path& file) {
    if (fs::is_symlink(file) || !fs::is_regular_file(file)) throw std::runtime_error("input must be an ordinary file");
    std::ifstream stream(file, std::ios::binary);
    if (!stream) throw std::runtime_error("cannot open input");
    return read(stream);
}
std::size_t number(const std::string& value) {
    std::size_t result = 0;
    const auto parsed = std::from_chars(value.data(), value.data()+value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data()+value.size()) throw std::runtime_error("byte offsets must be nonnegative integers");
    return result;
}
void replace_file(const fs::path& file, const std::string& before, const std::string& after) {
    auto temporary = file;
    temporary += ".cxfmt.tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    bool created = false;
    try {
        {
            std::ofstream output(temporary, std::ios::binary | std::ios::out | std::ios::noreplace);
            if (!output) throw std::runtime_error("cannot create a formatter temporary file");
            created = true;
            if (!output.write(after.data(), static_cast<std::streamsize>(after.size())) || !output.flush()) throw std::runtime_error("cannot write formatted source");
        }
        fs::permissions(temporary, fs::status(file).permissions());
        if (read(file) != before) throw std::runtime_error("file changed during formatting");
#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("cannot replace formatted source");
#else
        fs::rename(temporary, file);
#endif
        created = false;
    } catch (...) {
        if (created) { std::error_code ignored; fs::remove(temporary, ignored); }
        throw;
    }
}
} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    bool json = false, check = false, write = false, diff = false, edits = false;
    for (int i = 1; i < argc; ++i) if (std::string_view(argv[i]) == "--json") json = true;
    try {
        std::string input, configuration_file, language;
        std::optional<std::size_t> begin, end;
        bool positional = false;
        for (int i = 1; i < argc; ++i) {
            const std::string value(argv[i]);
            auto argument = [&]() -> std::string {
                if (++i >= argc) throw std::runtime_error("missing argument for " + value);
                return argv[i];
            };
            if (!positional && value == "--") { positional = true; continue; }
            if (!positional && (value == "--help" || value == "-h")) {
                std::cout << "CXFMT: cxfmt [file|-] [--language c|cpp|cpp2|toml|capnp|json|markdown] [--config file]\n"
                             "       [--check|--diff|--edits|--write] [--json] [--start-byte N --end-byte N]\n"
                             "Without --write, output is formatted text or the requested preview.\n";
                return 0;
            }
            if (!positional && value == "--version") { std::cout << "cxfmt 0.1\n"; return 0; }
            if (!positional && value == "--capabilities") { std::cout << cx::fmt::json_detail::capabilities().dump(2) << '\n'; return 0; }
            if (!positional && value == "--json") json = true;
            else if (!positional && value == "--check") check = true;
            else if (!positional && (value == "--write" || value == "-i")) write = true;
            else if (!positional && value == "--diff") diff = true;
            else if (!positional && value == "--edits") edits = true;
            else if (!positional && value == "--language") language = argument();
            else if (!positional && value == "--config") configuration_file = argument();
            else if (!positional && value == "--start-byte") begin = number(argument());
            else if (!positional && value == "--end-byte") end = number(argument());
            else if (!positional && value != "-" && value.starts_with('-')) throw std::runtime_error("unknown option: " + value);
            else { if (!input.empty()) throw std::runtime_error("select one input file or stdin per invocation"); input = value; }
        }
        if (write && (check || diff || edits)) throw std::runtime_error("--write cannot be combined with a preview mode");
        if (begin.has_value() != end.has_value()) throw std::runtime_error("a range requires --start-byte and --end-byte");
        const bool standard_input = input.empty() || input == "-";
        if (write && standard_input) throw std::runtime_error("--write requires an explicit input file");
        auto selected = standard_input ? std::optional(cx::fmt::Language::cpp) : cx::fmt::language_for_path(input);
        if (!language.empty()) {
            if (language == "c") selected = cx::fmt::Language::c;
            else if (language == "cpp" || language == "c++") selected = cx::fmt::Language::cpp;
            else if (language == "cpp2") selected = cx::fmt::Language::cpp2;
            else if (language == "toml") selected = cx::fmt::Language::toml;
            else if (language == "capnp") selected = cx::fmt::Language::capnp;
            else if (language == "json") selected = cx::fmt::Language::json;
            else if (language == "markdown" || language == "md") selected = cx::fmt::Language::markdown;
            else throw std::runtime_error("language must be c, cpp, cpp2, toml, capnp, json or markdown");
        }
        if (!selected) throw std::runtime_error("unsupported file extension; select an explicit --language");
        cx::fmt::Configuration configuration;
        if (configuration_file.empty() && fs::is_regular_file(".cxfmt.toml")) configuration_file = ".cxfmt.toml";
        if (!configuration_file.empty()) configuration = cx::fmt::parse_config(read(path(configuration_file)));
        if (!configuration.ok) {
            if (json || edits) std::cout << Json{{"format", "cxfmt/1"}, {"ok", false}, {"exitCode", 2}, {"status", "configuration-error"},
                {"diagnostics", cx::fmt::json_detail::diagnostics(configuration.diagnostics)}}.dump(2) << '\n';
            else for (const auto& error : configuration.diagnostics) std::cerr << configuration_file << ':' << error.position.line << ':' << error.position.column << ": " << error.code << ": " << error.message << '\n';
            return 2;
        }
        if (!standard_input && configuration_file.empty()) {
            const auto file=fs::absolute(path(input)).lexically_normal();
            auto root=fs::current_path();
            const auto relative=file.lexically_relative(root);
            if (relative.empty() || relative.is_absolute() || *relative.begin()=="..") root=file.parent_path();
            auto configured=cx::fmt::editorconfig::style_for_file(root,file,configuration.style);
            if (!configured.ok()) {
                const auto& problem=configured.diagnostics.front();
                throw std::runtime_error(problem.path.string()+":"+std::to_string(problem.line)+": "+problem.message);
            }
            configuration.style=std::move(configured.style);
        }
        const auto before = standard_input ? read(std::cin) : read(path(input));
        const auto formatted = cx::fmt::format(before, *selected, configuration.style,
            begin ? std::optional<cx::fmt::ByteRange>(cx::fmt::ByteRange{*begin, *end}) : std::nullopt);
        const int status = !formatted.ok ? 2 : check && !formatted.edits.empty() ? 1 : 0;
        bool saved = false;
        if (formatted.ok && write && !formatted.edits.empty()) {
            const auto file = path(input);
            replace_file(file, before, formatted.text); saved = true;
        }
        if (json || edits) {
            auto report = cx::fmt::json_detail::result(formatted);
            report["ok"] = status == 0;
            report["format"] = "cxfmt/1"; report["backend"] = "cxfmt"; report["language"] = cx::fmt::language_name(*selected);
            report["file"] = standard_input ? "<stdin>" : input; report["written"] = saved;
            report["exitCode"] = status; report["status"] = !formatted.ok ? "error" : status ? "needs-format" : saved ? "formatted" : "passed";
            if (diff) report["diff"] = cx::fmt::unified_diff(before, formatted.text, standard_input ? "stdin" : input);
            if (formatted.ok && !check && !write && !edits) report["text"] = formatted.text;
            std::cout << report.dump(2) << '\n';
        } else if (!formatted.ok) {
            for (const auto& error : formatted.diagnostics) std::cerr << (standard_input ? "<stdin>" : input) << ':' << error.position.line << ':' << error.position.column << ": " << error.code << ": " << error.message << '\n';
        } else if (diff) std::cout << cx::fmt::unified_diff(before, formatted.text, standard_input ? "stdin" : input);
        else if (!check && !write) std::cout << formatted.text;
        return status;
    } catch (const std::exception& error) {
        if (json || edits) std::cout << Json{{"format", "cxfmt/1"}, {"ok", false}, {"status", "error"}, {"exitCode", 2},
            {"diagnostics", Json::array({{{"code", "CXFMT300"}, {"severity", "error"}, {"message", error.what()}}})}}.dump(2) << '\n';
        else std::cerr << "cxfmt: " << error.what() << '\n';
        return 2;
    }
}
