#pragma once

#include <cstddef>
#include <expected>
#include <functional>
#include <string>
#include <string_view>

namespace cx::gpui {

// Providers run only for an explicit copy/cut/paste. Binding this owning
// callback pair performs no clipboard read or write.
struct TextClipboard {
    std::function<std::expected<std::string,std::string>(std::size_t)> read;
    std::function<std::expected<void,std::string>(std::string_view)> write;
};

} // namespace cx::gpui
