#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace cx::gpui {

// A model for an in-app file picker. It performs metadata queries only; it
// never reads file contents or changes the filesystem.
class FileBrowser {
public:
    struct Options {
        std::size_t max_entries{1000};
        std::size_t max_history{64};
        // Empty means every ordinary file. Suffixes may include or omit the
        // leading dot and are matched case-insensitively; directories remain visible.
        std::vector<std::string> suffixes;
    };

    struct Entry {
        std::filesystem::path path;
        std::string name;
        bool is_directory{};
    };

    explicit FileBrowser(std::filesystem::path starting_directory);
    FileBrowser(std::filesystem::path starting_directory, Options options);

    [[nodiscard]] bool refresh();
    [[nodiscard]] bool navigate_to(const std::filesystem::path& directory);
    [[nodiscard]] bool navigate_up();
    [[nodiscard]] bool back();
    [[nodiscard]] bool forward();

    // Only a currently listed regular file can be selected. Selecting a
    // directory returns false; the caller may navigate to it explicitly.
    [[nodiscard]] bool select(const std::filesystem::path& path);
    void clear_selection() noexcept;

    [[nodiscard]] const std::filesystem::path& current_directory() const noexcept { return current_; }
    [[nodiscard]] const std::vector<Entry>& entries() const noexcept { return entries_; }
    [[nodiscard]] const std::optional<std::filesystem::path>& selected_path() const noexcept { return selected_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

private:
    bool set_directory(const std::filesystem::path& directory, bool add_history);
    bool show_history(std::size_t index);
    [[nodiscard]] bool accepts_file(const std::filesystem::path& path) const;

    Options options_;
    std::filesystem::path current_;
    std::vector<Entry> entries_;
    std::vector<std::filesystem::path> history_;
    std::size_t history_index_{};
    std::optional<std::filesystem::path> selected_;
    std::string error_;
};

} // namespace cx::gpui
