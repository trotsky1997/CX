#include <cstdio>

import cx.fs;

int main(int argc, char **argv) {
    if (argc != 2) {
        std::puts("Usage: core-file-content <utf8-path-to-existing-file>");
        return 0;
    }

    auto source = cx::fs::file(argv[1]);
    if (!source)
        return 1;

    auto bytes = source->bytes();
    if (!bytes)
        return 2;

    auto text = source->text();
    if (!text)
        return 3;

    auto captured = cx::fs::snapshot(*source);
    if (!captured)
        return 4;

    auto first_reader = captured->reader();
    auto second_reader = captured->reader();
    auto scratch = cx::Buffer::with_size(1);
    auto first_step = first_reader.read_some(scratch.bytes());
    auto first_next_step = first_reader.read_some(scratch.bytes());
    auto second_step = second_reader.read_some(scratch.bytes());
    if (!first_step || !first_next_step || !second_step)
        return 5;

    std::printf("FileRef bytes: %zu; UTF-8 text bytes: %zu; snapshot bytes: %zu\n",
                bytes->size(), text->byte_size(), captured->size());
    std::printf("Independent reader positions: %zu and %zu\n", first_reader.position(),
                second_reader.position());
    return 0;
}
