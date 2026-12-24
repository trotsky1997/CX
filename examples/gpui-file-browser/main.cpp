#include <cx/gpui/file_dialog.hpp>
#include <iostream>

int main() {
    auto result = cx::gpui::open_file_dialog({}, {{"All files", {"*"}}});
    if (result.status == cx::gpui::FileDialogStatus::selected) {
        std::cout << result.path->string() << '\n';
        return 0;
    }
    if (result.status == cx::gpui::FileDialogStatus::cancelled) return 0;
    std::cerr << result.error << '\n';
    return 1;
}
