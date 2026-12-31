#pragma once
#include <cx/json_profile.hpp>
#include "json_file.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace cx {
// A developer session exchanges owned JSON values across process boundaries.
// Calling publish after initialization also acknowledges a successful restart.
class dev_session {
    using json = nlohmann::json;
    std::filesystem::path dir_;
    std::string format_;
    unsigned version_, generation_ = 0;
    json previous_;

  public:
    dev_session(std::string format, unsigned version)
        : format_(std::move(format)), version_(version) {
#ifdef _WIN32
        auto env = _wgetenv(L"CX_DEV_DIR");
#else
        const char *env = std::getenv("CX_DEV_DIR");
#endif
        if (!env || !*env)
            return;
        dir_ = env;
        if (!dir_.is_absolute() || !std::filesystem::is_directory(dir_))
            throw std::runtime_error("invalid CX development session");
        auto input = dir_ / "input.json";
        if (std::filesystem::exists(input)) {
            if (std::filesystem::is_symlink(input) || !std::filesystem::is_regular_file(input) ||
                std::filesystem::file_size(input) > 4 * 1024 * 1024)
                throw std::runtime_error("invalid CX state file");
            std::string bytes;
            JsonBytesWork work;
            if(read_json_file_bytes(input,4u*1024u*1024u,bytes,work)!=JsonBytesStatus::ok)
                throw std::runtime_error("cannot read CX state file");
            auto parsed=json::parse(bytes);
            if (parsed.at("schema") != "cx-state/1" || parsed.at("format") != format_ ||
                !parsed.at("payload").is_object())
                throw std::runtime_error("incompatible state format");
            previous_=std::move(parsed);
        }
    }
    bool active() const { return !dir_.empty(); }
    bool has_previous() const { return !previous_.is_null(); }
    unsigned previous_version() const {
        return has_previous() ? previous_.at("version").get<unsigned>() : 0;
    }
    const json &previous() const { return previous_.at("payload"); }

    void publish(const json &payload, std::string restore = {},
                 const std::vector<std::string> &omitted = {}) {
        if (!active())
            return;
        if (!payload.is_object())
            throw std::runtime_error("session state must be an object");
        if (restore.empty())
            restore = has_previous() ? "restored" : "fresh";
        if (!has_previous() && restore != "fresh")
            throw std::runtime_error("no state to restore");
        if (has_previous() && restore != "migrated" && restore != "reset" &&
            (restore != "restored" || previous_version() != version_))
            throw std::runtime_error("state version changed. Explicitly migrate or reset");
        json record = {{"schema", "cx-state/1"},    {"format", format_},  {"version", version_},
                       {"revision", ++generation_}, {"restore", restore}, {"omitted", omitted},
                       {"payload", payload}};
        auto bytes = record.dump() + "\n";
        if (bytes.size() > 4 * 1024 * 1024)
            throw std::runtime_error("state exceeds 4 MiB");
        auto tmp =
            dir_ / ("pending-" + std::to_string(::getpid()) + "-" + std::to_string(generation_));
        std::ofstream file(tmp, std::ios::binary);
        file << bytes;
        file.close();
        if (!file)
            throw std::runtime_error("cannot save state");
#ifdef _WIN32
        if (!MoveFileExW(tmp.c_str(), (dir_ / L"state.json").c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("cannot replace application state");
#else
        std::filesystem::rename(tmp, dir_ / "state.json");
#endif
    }
};
} // namespace cx
