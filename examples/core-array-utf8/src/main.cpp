// SPDX-License-Identifier: Apache-2.0
import cx.core;

int main() {
    auto view = cx::TextView::check("a\0b");
    auto owned = cx::Text::from_utf8("a\0b");
    if (!view || !owned || view->byte_size() != 3 || owned->byte_size() != 3 ||
        view->utf8()[1] != '\0' || owned->utf8()[2] != 'b') return 1;
    auto rejected = cx::Path::from_utf8("a\0b");
    if (rejected || rejected.error().kind() != cx::PathErrorCode::embedded_nul ||
        !rejected.error().has_offset() || rejected.error().offset() != 1) return 2;
    const char raw[2] = {'x', 'y'};
    auto path = cx::Path::from_utf8(raw);
    if (!path) return 3;
    auto text = path->to_text();
    if (!text || text->utf8().compare("xy") != 0) return 4;
    auto empty = cx::TextView::check("");
    auto empty_path = cx::Path::from_utf8("");
    return empty && empty->empty() && empty_path && empty_path->empty() ? 0 : 5;
}
