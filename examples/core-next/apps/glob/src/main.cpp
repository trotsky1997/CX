#include <cx/fs/glob.hpp>

#include <iostream>
#include <string_view>

int main() {
    auto root = cx::Path::from_utf8("assets");
    auto pattern = cx::TextView::check("**/*.png");
    if (!root || !pattern)
        return 1;

    auto found = cx::fs::glob(*root, *pattern);
    if (!found) {
        std::cerr << "glob failed: " << static_cast<unsigned>(found.error().code_id()) << '\n';
        return 1;
    }
    for (const auto &path : *found) {
        auto text = path.to_text();
        if (text)
            std::cout << text->utf8() << '\n';
    }
}
