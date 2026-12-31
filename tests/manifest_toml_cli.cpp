// SPDX-License-Identifier: Apache-2.0
// Read-only integration driver. Send an edit to stdout or emit comparison
// records for the same operation matrix on explicitly named input files.
#include "manifest.hpp"
#include <cstdio>

using namespace cx;
namespace {
bool load(const char *path, string &text) {
    auto *file = std::fopen(path, "rb");
    if (!file)
        return false;
    char block[8192];
    bool ok = true;
    for (;;) {
        const auto n = std::fread(block, 1, sizeof block, file);
        if (n > 32u * 1024 * 1024 - text.size()) {
            ok = false;
            break;
        }
        text.append(block, n);
        if (n < sizeof block) {
            ok = std::feof(file) && !std::ferror(file);
            break;
        }
    }
    return !std::fclose(file) && ok;
}

bool send(const string &text) {
    return std::fwrite(text.data(), 1, text.size(), stdout) == text.size();
}

bool corpus(const string &path, const string &text) {
    Json input;
    try {
        input = parse_toml(text, path);
    } catch (const internal::Failure &error) {
        return send(Json::array({path, "invalid", error.code}).dump() + "\n");
    }
    auto action = [&](const string &section, const string &key, const Json &value) {
        Json row = Json::array({path, section, key, value});
        try {
            auto edited = edit_toml(text, section, key, value);
            row.push_back("success");
            row.push_back(edited);
        } catch (const internal::Failure &error) {
            row.push_back(error.code);
        }
        return send(row.dump() + "\n");
    };
    for (const string section : {"dependencies", "registries", "dev-dependencies", "private-dependencies"}) {
        if (section != "dependencies" && !input.contains(section))
            continue;
        if (!action(section, "zz-new", "1") || !action(section, "zz-new", Json{{"path", "."}}))
            return false;
        if (input.contains(section) && input.at(section).is_object()) {
            const auto &table = input.at(section);
            if (!table.empty() && !action(section, table.begin().key(), nullptr))
                return false;
        } else if (!action(section, "zz-new", nullptr))
            return false;
    }
    return true;
}
} // namespace

int main(int argc, char **argv) {
    if (argc < 3)
        return 2;
    const string operation = argv[1];
    if (operation == "corpus") {
        for (int i = 2; i < argc; ++i) {
            string text;
            if (!load(argv[i], text) || !corpus(argv[i], text))
                return 3;
        }
    } else {
        if (operation != "edit" || argc != 6)
            return 2;
        string text;
        if (!load(argv[2], text))
            return 3;
        try {
            const Json value = Json::parse(argv[5], nullptr, false);
            if (value.is_discarded())
                return 2;
            if (!send(edit_toml(text, argv[3], argv[4], value)))
                return 3;
        } catch (const internal::Failure &error) {
            const auto message = error.code + ": " + error.what() + "\n";
            std::fwrite(message.data(), 1, message.size(), stderr);
            return 1;
        }
    }
    return std::fflush(stdout) ? 3 : 0;
}
