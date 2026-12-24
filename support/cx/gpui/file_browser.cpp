#include "file_browser.hpp"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace cx::gpui {
namespace {

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool name_less(const FileBrowser::Entry& a, const FileBrowser::Entry& b) {
    if (a.is_directory != b.is_directory) return a.is_directory;
    const auto al = lower(a.name);
    const auto bl = lower(b.name);
    return al == bl ? a.name < b.name : al < bl;
}

} // namespace

FileBrowser::FileBrowser(std::filesystem::path starting_directory)
    : FileBrowser(std::move(starting_directory), Options{}) {}

FileBrowser::FileBrowser(std::filesystem::path starting_directory, Options options)
    : options_(std::move(options)) {
    if (options_.max_entries == 0) options_.max_entries = 1;
    if (options_.max_history == 0) options_.max_history = 1;
    for (auto& suffix : options_.suffixes) {
        if (!suffix.empty() && suffix.front() != '.') suffix.insert(suffix.begin(), '.');
        suffix = lower(std::move(suffix));
    }
    (void)set_directory(starting_directory, true);
}

bool FileBrowser::accepts_file(const std::filesystem::path& path) const {
    if (options_.suffixes.empty()) return true;
    const auto name = lower(path.filename().string());
    return std::any_of(options_.suffixes.begin(), options_.suffixes.end(), [&](const auto& suffix) {
        return name.size() >= suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
    });
}

bool FileBrowser::refresh() {
    error_.clear();
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(current_, ec);
    if (ec || !std::filesystem::is_directory(status)) {
        error_ = ec ? ec.message() : "Current path is not an ordinary directory";
        entries_.clear();
        return false;
    }

    std::vector<Entry> next;
    std::filesystem::directory_iterator it(current_, std::filesystem::directory_options::none, ec), end;
    if (ec) {
        error_ = ec.message();
        entries_.clear();
        return false;
    }
    for (; it != end; it.increment(ec)) {
        if (ec) {
            error_ = ec.message();
            entries_.clear();
            return false;
        }
        std::error_code item_ec;
        const auto status_item = it->symlink_status(item_ec);
        if (item_ec || std::filesystem::is_symlink(status_item)) continue;
        const bool directory = std::filesystem::is_directory(status_item);
        if (!directory && !std::filesystem::is_regular_file(status_item)) continue;
        if (!directory && !accepts_file(it->path())) continue;
        if (next.size() == options_.max_entries) break;
        next.push_back({it->path(), it->path().filename().string(), directory});
    }
    std::sort(next.begin(), next.end(), name_less);
    entries_ = std::move(next);
    if (selected_) {
        const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& entry) {
            return !entry.is_directory && entry.path == *selected_;
        });
        if (found == entries_.end()) selected_.reset();
    }
    return true;
}

bool FileBrowser::set_directory(const std::filesystem::path& directory, bool add_history) {
    error_.clear();
    std::error_code ec;
    auto absolute = std::filesystem::absolute(directory, ec).lexically_normal();
    if (ec) {
        error_ = ec.message();
        return false;
    }
    const auto status = std::filesystem::symlink_status(absolute, ec);
    if (ec || !std::filesystem::is_directory(status)) {
        error_ = ec ? ec.message() : "Path is not an ordinary directory";
        return false;
    }
    current_ = std::move(absolute);
    selected_.reset();
    if (add_history) {
        if (history_.empty() || history_[history_index_] != current_) {
            history_.erase(history_.begin() + static_cast<std::ptrdiff_t>(history_index_ + (history_.empty() ? 0 : 1)), history_.end());
            history_.push_back(current_);
            if (history_.size() > options_.max_history) history_.erase(history_.begin());
            history_index_ = history_.size() - 1;
        }
    }
    return refresh();
}

bool FileBrowser::navigate_to(const std::filesystem::path& directory) { return set_directory(directory, true); }

bool FileBrowser::navigate_up() {
    const auto parent = current_.parent_path();
    return !parent.empty() && parent != current_ && set_directory(parent, true);
}

bool FileBrowser::show_history(std::size_t index) {
    if (index >= history_.size()) return false;
    const auto target = history_[index];
    if (!set_directory(target, false)) return false;
    history_index_ = index;
    return true;
}

bool FileBrowser::back() { return history_index_ > 0 && show_history(history_index_ - 1); }
bool FileBrowser::forward() { return history_index_ + 1 < history_.size() && show_history(history_index_ + 1); }

bool FileBrowser::select(const std::filesystem::path& path) {
    const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& entry) {
        return !entry.is_directory && entry.path == path;
    });
    if (found == entries_.end()) {
        error_ = "Selection is not a listed file";
        return false;
    }
    selected_ = found->path;
    error_.clear();
    return true;
}

void FileBrowser::clear_selection() noexcept { selected_.reset(); }

} // namespace cx::gpui
