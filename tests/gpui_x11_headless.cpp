// SPDX-License-Identifier: Apache-2.0
// Link the real window owner in a Linux test process with DISPLAY unset.
#include <cx/gpui/window.hpp>
#include <cstdlib>
#include <string>

int main() {
    if (std::getenv("DISPLAY")) return 1;
    std::string error;
    auto window = cx::gpui::Window::open({}, error);
    if (window) return 2;
    if (error != "cannot open X11 display") return 3;
    return 0;
}
