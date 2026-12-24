#include <cx/fs/temporary.hpp>

int main(int argc, char **argv) {
    if (argc < 2)
        return 1;
    auto parent = cx::Path::native(std::filesystem::path(argv[1]));
    if (!parent)
        return 1;

    auto temporary = cx::fs::TemporaryFile::create(*parent, "cx-example");
    if (!temporary)
        return 1;

    // The path is owned by temporary and is removed when it leaves scope.
    const cx::Path &created_path = temporary->path();
    (void)created_path;
    return 0;
}
