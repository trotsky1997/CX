// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

namespace cx::native_generator_namespace {
namespace fs = std::filesystem;
// Before the compiler's input observation starts, only explicitly declared
// regular outputs and their needed ordinary parent directories may change.
class Guard {
    using Path = fs::path;
    using Identity = std::function<std::string(const Path&)>;
    using Names = std::map<Path, std::pair<fs::file_type, std::string>>;
    Path root;
    std::set<Path> outputs, parents;
    Identity identity, stable_identity;
    struct Observation {
        Names names;
        std::map<Path,std::string> ancestors;
    };
    Observation before;

    Observation observe() const {
        Observation result;
        result.ancestors.emplace(Path{}, stable_identity(root));
        for (auto it = fs::recursive_directory_iterator(root); it != fs::recursive_directory_iterator(); ++it) {
            const auto file = it->path();
            const auto relative = file.lexically_relative(root);
            if (it.depth() > 96) throw std::runtime_error("workspace include names exceed depth limit");
            if (file.filename() == ".cx" || file.filename() == ".git") {
                it.disable_recursion_pending();
                continue;
            }
            const auto type = it->symlink_status().type();
            if (outputs.contains(relative)) {
                if (type != fs::file_type::regular)
                    throw std::runtime_error("declared generator output is not an ordinary file");
                continue;
            }
            if (parents.contains(relative)) {
                if (type != fs::file_type::directory)
                    throw std::runtime_error("declared generator output parent is not an ordinary directory");
                // Parent metadata changes when a declared file is created;
                // traverse its children and retain every other name. Existing
                // parent objects must still have their original stable ID.
                result.ancestors.emplace(relative, stable_identity(file));
                continue;
            }
            std::string stamp;
            if (type == fs::file_type::directory)
                stamp = identity(file);
            else if (type == fs::file_type::symlink) {
                stamp = fs::read_symlink(file).generic_string();
                std::error_code ec;
                const auto target = fs::status(file, ec);
                if (!ec && fs::is_directory(target)) stamp += "\n" + identity(file);
                else stamp += "\n" + std::to_string(static_cast<int>(target.type()));
            }
            result.names.emplace(relative, std::make_pair(type, std::move(stamp)));
        }
        return result;
    }

  public:
    Guard(Path workspace, std::set<Path> declared, Identity stamp, Identity stable)
        : root(std::move(workspace)), outputs(std::move(declared)), identity(std::move(stamp)),
          stable_identity(std::move(stable)) {
        for (const auto &output : outputs) {
            if (output.empty() || output.has_root_path() || output != output.lexically_normal() || output == ".")
                throw std::invalid_argument("invalid declared generator output");
            for (const auto &part : output)
                if (part == "..") throw std::invalid_argument("invalid declared generator output");
            for (auto parent = output.parent_path(); !parent.empty(); parent = parent.parent_path())
                parents.insert(parent);
        }
        before = observe();
    }
    bool matches() const {
        const auto after = observe();
        if (after.names != before.names)
            return false;
        for (const auto &[parent, id] : before.ancestors) {
            const auto it = after.ancestors.find(parent);
            if (it == after.ancestors.end() || id.empty() || it->second != id)
                return false;
        }
        return true;
    }
};
} // namespace cx::native_generator_namespace
