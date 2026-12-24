// SPDX-License-Identifier: Apache-2.0
#include "cps_runtime_stage.hpp"
#include <map>
#include <set>
#include <system_error>

namespace cx::cps {
namespace {
Error stage_error(string code, string message, Path source = {}) {
    return {std::move(code), std::move(message), std::move(source)};
}
bool local_spelling(const Path& value) {
    const auto text = u8(value);
    if (text.starts_with("\\\\?\\") || text.starts_with("//?/")) {
        const auto drive = text.size() > 6 ? text[4] : '\0';
        return ((drive >= 'A' && drive <= 'Z') || (drive >= 'a' && drive <= 'z')) &&
            text[5] == ':' && (text[6] == '\\' || text[6] == '/');
    }
    return !text.starts_with("//") && !text.starts_with("\\\\") && text.find("://") == string::npos;
}
string key(const Path& value, bool windows) {
    auto result = value.lexically_normal().generic_string();
    if (windows) for (auto& c : result) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a'-'A'));
    return result;
}
Result<void> destination_parents(const Path& absolute) {
    Path current = absolute.root_path();
    for (const auto& part : absolute.relative_path()) {
        current /= part;
        std::error_code error;
        const auto status = fs::symlink_status(current, error);
        if (error == std::errc::no_such_file_or_directory || (!error && !fs::exists(status))) continue;
        if (error) return std::unexpected(stage_error("cps-stage-destination", error.message(), current));
        if (fs::is_symlink(status) || !fs::is_directory(status))
            return std::unexpected(stage_error("cps-stage-destination", "destination parent must be an ordinary directory", current));
    }
    return {};
}
struct PreparedFile {
    Path source, resolved_source, destination;
};
} // namespace

Result<Json> stage_runtime(const RuntimePlan& plan, const RuntimeStageOptions& options) {
    if (options.destination_directory.empty())
        return std::unexpected(stage_error("cps-stage-destination", "an explicit destination directory is required"));
    if (!local_spelling(options.destination_directory))
        return std::unexpected(stage_error("cps-stage-destination", "runtime stage requires a local filesystem directory, not a URI or UNC/device endpoint", options.destination_directory));
    std::error_code error;
    const auto destination = fs::absolute(options.destination_directory, error).lexically_normal();
    if (error) return std::unexpected(stage_error("cps-stage-destination", error.message(), options.destination_directory));
    if (auto parents = destination_parents(destination); !parents) return std::unexpected(parents.error());
    if (!plan.target.is_object() || (plan.target.contains("kernel") && !plan.target.at("kernel").is_string()))
        return std::unexpected(stage_error("cps-stage-target", "runtime target must be an object with a string kernel"));
    const bool windows = plan.target.value("kernel", string{}) == "windows";
    std::vector<PreparedFile> files;
    std::map<string,Path> destinations;
    for (const auto& file : plan.files) {
        if (!file.source.is_absolute() || file.source.filename().empty() || !local_spelling(file.source))
            return std::unexpected(stage_error("cps-stage-source", "runtime source must be an absolute local file", file.source));
        const auto source = fs::canonical(file.source, error);
        if (error) return std::unexpected(stage_error("cps-stage-source", error.message(), file.source));
        if (!fs::is_regular_file(source, error) || error)
            return std::unexpected(stage_error("cps-stage-source", "runtime source is not a regular local file", file.source));
        const auto output = destination / file.source.filename();
        const auto declared_output = fs::absolute(file.destination, error).lexically_normal();
        if (error || key(output, windows) != key(declared_output, windows))
            return std::unexpected(stage_error("cps-stage-destination", "runtime file destination escapes or differs from the explicit directory mapping", file.destination));
        const auto [previous, inserted] = destinations.emplace(key(output, windows), source);
        if (!inserted) {
            if (previous->second == source) continue;
            return std::unexpected(stage_error("cps-stage-destination-conflict", "distinct runtime sources map to one destination", output));
        }
        const auto status = fs::symlink_status(output, error);
        if (error != std::errc::no_such_file_or_directory && error)
            return std::unexpected(stage_error("cps-stage-destination", error.message(), output));
        error.clear();
        if (fs::exists(status)) {
            if (fs::is_symlink(status) || !fs::is_regular_file(status))
                return std::unexpected(stage_error("cps-stage-destination", "runtime destination must not be a link or directory", output));
            if (fs::equivalent(source, output, error) && !error)
                return std::unexpected(stage_error("cps-stage-source-destination", "runtime source and destination are the same file", output));
            if (error) return std::unexpected(stage_error("cps-stage-destination", error.message(), output));
            if (!options.replace)
                return std::unexpected(stage_error("cps-stage-destination-exists", "existing runtime destination requires explicit --replace", output));
        }
        files.push_back({file.source, source, output});
    }
    // Include aliases of every source, not only a file's own destination.
    for (const auto& file : files) {
        const bool exists = fs::exists(file.destination, error);
        if (error) return std::unexpected(stage_error("cps-stage-destination", error.message(), file.destination));
        if (!exists) continue;
        for (const auto& source : files) {
            if (fs::equivalent(file.destination, source.resolved_source, error) && !error)
                return std::unexpected(stage_error("cps-stage-source-destination", "a destination aliases a selected runtime source", file.destination));
            if (error) return std::unexpected(stage_error("cps-stage-destination", error.message(), file.destination));
        }
    }
    if (error) return std::unexpected(stage_error("cps-stage-destination", error.message(), destination));
    fs::create_directories(destination, error);
    if (error) return std::unexpected(stage_error("cps-stage-destination", error.message(), destination));
    Json rows = Json::array(), errors = Json::array();
    std::size_t copied = 0;
    for (const auto& file : files) rows.push_back({{"source",u8(file.source)},
        {"resolvedSource",u8(file.resolved_source)},{"destination",u8(file.destination)},{"status","pending"}});
    for (std::size_t index = 0; index < files.size(); ++index) {
        const auto& file = files[index];
        Path temporary;
        bool temporary_created = false;
        error.clear();
        // Previously delivered names can expose host-filesystem aliases that
        // were not present during preparation (for example Unicode case aliases).
        for (std::size_t previous = 0; previous < index; ++previous) {
            if (fs::exists(file.destination, error) && !error &&
                fs::equivalent(file.destination, files[previous].destination, error) && !error) {
                error = std::make_error_code(std::errc::file_exists);
                break;
            }
            if (error) break;
        }
        if (!error && options.replace) {
            temporary = destination / path(".cx-stage-" + nonce() + ".tmp");
            const bool delivered = fs::copy_file(file.resolved_source, temporary, fs::copy_options::none, error);
            temporary_created = delivered;
            if (!error && !delivered) error = std::make_error_code(std::errc::file_exists);
            if (!error) fs::rename(temporary, file.destination, error);
        } else if (!error) {
            const bool delivered = fs::copy_file(file.resolved_source, file.destination, fs::copy_options::none, error);
            if (!error && !delivered) error = std::make_error_code(std::errc::file_exists);
        }
        if (temporary_created) {
            std::error_code cleanup;
            fs::remove(temporary, cleanup);
        }
        if (error) {
            rows[index]["status"] = "failed";
            errors.push_back({{"code","cps-stage-copy"},{"source",u8(file.source)},
                {"destination",u8(file.destination)},{"message",error.message()}});
            break;
        }
        rows[index]["status"] = "copied";
        ++copied;
        std::error_code size_error;
        const auto bytes = fs::file_size(file.destination, size_error);
        if (!size_error) rows[index]["bytes"] = bytes;
        rows[index]["bytesKnown"] = !size_error;
    }
    return Json{{"format","cx-cps-runtime-stage/1"},{"ok",errors.empty()},
        {"configuration",plan.configuration},{"target",plan.target},{"destinationDirectory",u8(destination)},
        {"copiedFiles",copied},{"files",std::move(rows)},{"errors",std::move(errors)},{"executed",false}};
}
} // namespace cx::cps
