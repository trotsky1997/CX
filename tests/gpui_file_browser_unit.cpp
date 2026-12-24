#include "cx/gpui/file_browser.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

struct Fixture {
    std::filesystem::path root;
    Fixture() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = std::filesystem::temp_directory_path() / ("cx-gpui-file-browser-" + std::to_string(stamp));
        std::filesystem::create_directories(root / "Folder");
        std::ofstream(root / "z.txt").put('x');
        std::ofstream(root / "a.TXT").put('x');
        std::ofstream(root / "ignore.bin").put('x');
    }
    ~Fixture() { std::error_code ec; std::filesystem::remove_all(root, ec); }
};

} // namespace

int main() {
    Fixture fixture;
    cx::gpui::FileBrowser::Options options;
    options.max_entries = 2;
    options.max_history = 4;
    options.suffixes = {"txt"};
    cx::gpui::FileBrowser browser(fixture.root, options);

    assert(browser.error().empty());
    assert(browser.entries().size() == 2); // Directory first, then the first sorted matching file.
    assert(browser.entries()[0].is_directory);
    assert(browser.entries()[1].name == "a.TXT");
    const auto selected = browser.entries()[1].path;
    assert(browser.select(selected));
    assert(browser.selected_path() && *browser.selected_path() == selected);
    assert(browser.refresh());
    assert(browser.selected_path() && *browser.selected_path() == selected);

    assert(browser.navigate_to(fixture.root / "Folder"));
    assert(browser.back());
    assert(browser.current_directory() == std::filesystem::absolute(fixture.root).lexically_normal());
    assert(browser.forward());
    assert(browser.current_directory() == std::filesystem::absolute(fixture.root / "Folder").lexically_normal());
    assert(!browser.navigate_to(fixture.root / "missing"));
    assert(!browser.error().empty());
    return 0;
}
