// SPDX-License-Identifier: Apache-2.0
// Differential checks for the exact bytes consumed by Inputs::key.
#include "../src/dependency_blocks.hpp"
#include <algorithm>
#include <atomic>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using namespace cx::dependency_blocks;
using std::string;
using std::vector;
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
string value(const string &file) {
    return string(file.size() % 2 ? 64 : 128, char('a' + file.size() % 20));
}
template <size_t Slots>
Statistics verify(Table<Slots> &table, const vector<string> &names, const string &day = "") {
    string input, reference = "context", actual = reference;
    if (!day.empty()) {
        string token = string(calendar_token) + "/" + day;
        input += token + "\n";
        reference += token + '\0' + day;
    }
    for (auto &name : names) {
        input += name + "\n";
        reference += name + '\0' + value(name);
    }
    Statistics stats;
    size_t calls = 0;
    auto lookup = [&](const string &file) {
        ++calls;
        return value(file);
    };
    check(append(actual, input, &table, lookup, [&] { return day; }, stats), "rejected input");
    check(actual == reference, "wire bytes differ");
    check(calls + stats.reused == names.size(), "incorrect lookup accounting");
    return stats;
}
void invalidation() {
    Table<1> table;
    vector<string> paths{"/unit.cpp", "/inc/" + string(850, 'a')};
    verify(table, paths);
    check(verify(table, paths).hits == 1, "no reuse");
    paths.back().back() = 'b';
    check(!verify(table, paths).hits, "matched equal-length collision");
    paths.back().back() = 'a';
    check(verify(table, paths).hits == 1, "alternating colliding blocks did not share a slot");
    paths.back().back() = 'c';
    check(!verify(table, paths).hits, "matched a third block with the same route");
    paths.back().back() = 'a';
    check(!verify(table, paths).hits, "matched evicted entry");
    check(verify(table, paths, "1/1/1/1").hits == 1, "date affected shared suffix");
    auto records = paths[0] + "\n" + paths[1] + "\n";
    auto marker = string(calendar_token) + "/1/1/1/1\n";
    for (const auto &bad : vector<string>{"", "\n", "/unit.cpp", "/unit.cpp\n\n", "/first\rname\n",
                                          string("/a\0b\n", 5), records + "\n", marker + records,
                                          records + marker, marker, marker + marker + records}) {
        string sink;
        Statistics stats;
        check(!append(
                  sink, bad, &table, value, [] { return string("1/2/1/2"); }, stats),
              "accepted stale or malformed input");
    }
    bool available = false;
    auto missing = [&](const string &file) {
        return (!available && file.ends_with("gone")) ? string{} : value(file);
    };
    auto incomplete = records + "/gone\n";
    string wire;
    Statistics stats;
    auto today = [] { return string("today"); };
    check(!append(wire, incomplete, &table, missing, today, stats), "ignored missing input");
    available = true;
    wire.clear();
    stats = {};
    check(append(wire, incomplete, &table, missing, today, stats) && !stats.hits,
          "published a failed expansion");
    paths.back() = "/" + string(path_limit + 10, 'z');
    verify(table, paths);
    check(!verify(table, paths).hits, "oversized path block retained");
    paths = vector<string>(500, "/x");
    verify(table, paths);
    check(!verify(table, paths).hits, "oversized output retained");
}
void boundaries() {
    Table<> table;
    for (size_t width : {1, 2, 767, 768, 769, 4095, 4096, 4097, 8192, 16384}) {
        vector<string> names{"/first.cpp", "/" + string(width, 'f'), "/has spaces/#$/../x.h"};
        for (size_t n = 0; n < 260; ++n)
            names.push_back("/include/a_file_name_" + std::to_string(n) + ".hpp");
        verify(table, names);
        names.front() = "/a different translation unit.cpp";
        check(verify(table, names).reused != 0, "variable translation unit blocked suffix sharing");
        names.insert(names.begin() + 1, "/an/extra/local/header.hpp");
        check(verify(table, names).reused != 0, "prefix shift blocked all suffix sharing");
    }
}
void cold_recovery() {
    Table<1> table;
    vector<string> names{"/unit.cpp", ""};
    size_t attempts = 0;
    for (unsigned n = 0; n < 65; ++n) {
        names.back() = "/" + string(800, 'z') + std::to_string(n);
        auto stats = verify(table, names);
        check(!stats.hits, "reused a unique block");
        attempts += stats.misses;
    }
    check(attempts == 7, "failed to limit low-overlap publications");
    for (unsigned n = 0; n < 15; ++n) {
        auto stats = verify(table, names);
        check(!stats.hits && !stats.misses, "probed during cooldown");
    }
    check(verify(table, names).hits == 1, "did not sample again");
    check(verify(table, names).hits == 1, "did not resume sharing");
}
void racing_slots() {
    Table<3> table;
    auto work = [&](int worker) {
        for (unsigned i = 0; i < 80; ++i) {
            vector<string> paths{"/unit-" + std::to_string(worker) + ".cpp"};
            for (unsigned n = 0; n < 280; ++n)
                paths.push_back("/include/" + std::to_string((i + n + worker) % 37) + ".hpp");
            verify(table, paths);
        }
    };
    std::thread other(work, 1);
    work(2);
    other.join();
}
} // namespace

int main() {
    invalidation();
    boundaries();
    cold_recovery();
    racing_slots();
    std::cout << "verified dependency block bytes\n";
}
