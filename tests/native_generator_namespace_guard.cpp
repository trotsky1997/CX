// SPDX-License-Identifier: Apache-2.0
#include "native_generator_namespace.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/stat.h>

namespace fs = std::filesystem;
using cx::native_generator_namespace::Guard;

int main(int argc,char** argv) {
    assert(argc==2);
    const fs::path root=argv[1];
    const auto put=[](const fs::path& file) {
        fs::create_directories(file.parent_path());
        std::ofstream(file)<<"owned test fixture\n";
    };
    const auto stamp=[](const fs::path& file) {
        return std::to_string(fs::last_write_time(file).time_since_epoch().count());
    };
    const auto stable=[](const fs::path& file) {
        struct stat data{};
        if (::stat(file.c_str(), &data) != 0) return std::string{};
        return std::to_string(data.st_dev)+":"+std::to_string(data.st_ino);
    };
    put(root/"source/main.cpp");
    const std::set<fs::path> declared{"generated/nested/value.cpp","generated/seed.txt"};
    const Guard cold(root,declared,stamp,stable);
    put(root/"generated/nested/value.cpp");
    put(root/"generated/seed.txt");
    assert(cold.matches());
    const Guard warm(root,declared,stamp,stable);
    put(root/"generated/nested/value.cpp");
    assert(warm.matches());
    put(root/"generated/unlisted.hpp");
    assert(!warm.matches());
    fs::remove(root/"generated/unlisted.hpp");
    const Guard other(root,declared,stamp,stable);
    put(root/"source/other.hpp");
    assert(!other.matches());
    fs::remove(root/"source/other.hpp");
    const Guard deleted(root,declared,stamp,stable);
    fs::remove(root/"source/main.cpp");
    assert(!deleted.matches());
    put(root/"source/main.cpp");
    const Guard wrong(root,declared,stamp,stable);
    fs::remove(root/"generated/seed.txt");
    fs::create_directory(root/"generated/seed.txt");
    bool rejected=false;
    try{(void)wrong.matches();}catch(const std::runtime_error&){rejected=true;}
    assert(rejected);
    fs::remove(root/"generated/seed.txt");
    put(root/"generated/seed.txt");
    const Guard replacement(root,declared,stamp,stable);
    fs::rename(root/"generated/nested",root/"generated/previous");
    put(root/"generated/nested/value.cpp");
    fs::remove_all(root/"generated/previous");
    assert(!replacement.matches());
}
