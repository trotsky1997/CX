// SPDX-License-Identifier: Apache-2.0
import cx.core;
import cx.fs;

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    auto path = cx::fs::Path::from_utf8(argv[1]);
    if (!path) return 1;
    auto opened = cx::fs::open_read(*path);
    if (!opened) return 1;
    cx::fs::File file = std::move(*opened);
    cx::io::LineReader lines(file);
    for (;;) {
        auto line = lines.next();
        if (!line) return 1;
        if (!*line) break;
        const auto view = (**line).utf8();
        (void)view;
    }
    return 0;
}
