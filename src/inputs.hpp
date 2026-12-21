#pragma once
#include "cx.hpp"
#include <array>
#include <atomic>
#include <mutex>
#include <future>
#include <unordered_map>

namespace cx {
struct InputBlocks;
struct InputSearchObservation {
    std::set<string> roots;
    string watch, identity;
    bool matches() const;
};
// One instance per build. Files shared by different targets are hashed once.
// For an unknown header namespace we conservatively invalidate dependency lists.
struct Inputs {
    struct Part {
        std::mutex lock;
        std::unordered_map<string, string> digests, guards;
    };
    std::array<Part, 61> parts;
    string directories, environment, all_names, symlinks;
    InputSearchObservation search;
    std::unordered_map<string, string> names;
    string guard(const string &file, const string &contents) const;
    string input_digest(const string &name);
    std::atomic<size_t> reads{0}, hits{0}, prefetched{0};
    std::unique_ptr<InputBlocks> blocks;
    std::atomic<size_t> block_hits{0}, block_misses{0}, reused_paths{0};
    bool prefetch_enabled;
    bool system_cached = false, project_cached = false;
    double scan_ms = 0;
    // Declared last so an exceptional exit joins the scan before its data is destroyed.
    std::future<void> scan;
    explicit Inputs(const Path &root, const Compiler &compiler, bool background = false);
    ~Inputs();
    void ready() {
        if (scan.valid())
            scan.get();
    }
    string digest(const string &name);
    string key(const string &identity, const string &deps);
    // Copy only digests already observed while validating this action's deps.
    // Missing/volatile evidence is rejected instead of hashing a new input now.
    Json observed(const string &deps);
    void prefetch(const Path &file);
};
string calendar_before();
string dated_inputs(string deps, const string &diagnostics, const Path &cwd, const string &before);
string dependencies(const Path &depfile, const Path &cwd);
string file_identity(const Path &file);
struct Receipt {
    string id, dirs, key, output, deps;
    static Receipt load(const Path &file);
    void save(const Path &file) const;
    void remember(const Path &file, const Receipt &previous, bool keep_keys = false) const;
    void share(const Path &root) const;
    static Receipt shared(const Path &root, const string &identity, const string &dirs);
    static constexpr unsigned history_limit = 4;
};
} // namespace cx
