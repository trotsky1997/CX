// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx::migration {
enum class JsonRoot { object, array, scalar };
enum class JsonIssue { malformed, duplicate, limit, root };
struct JsonBounds {
    JsonRoot root;
    size_t fields, depth, events;
};

// The DOM callback parser in the bundled nlohmann/json scans all previous
// array elements after every object. Preflight via SAX to enforce limits and
// reject duplicate keys, then build the DOM without callbacks.
class MigrationJsonCheck final : public nlohmann::json_sax<Json> {
    const JsonBounds limits;
    size_t depth = 0, records = 0, events = 0;
    std::vector<std::set<string_t>> keys;
    bool event() {
        if (depth > limits.depth || ++events > limits.events)
            throw JsonIssue::limit;
        return true;
    }
    bool value(JsonRoot kind = JsonRoot::scalar) {
        if ((!depth && kind != limits.root) || (depth == 1 && ++records > limits.fields))
            throw JsonIssue::root;
        return event();
    }

  public:
    explicit MigrationJsonCheck(JsonBounds values) : limits(values) {}
    bool null() override { return value(); }
    bool boolean(bool) override { return value(); }
    bool number_integer(number_integer_t) override { return value(); }
    bool number_unsigned(number_unsigned_t) override { return value(); }
    bool number_float(number_float_t, const string_t &) override { return value(); }
    bool string(string_t &) override { return value(); }
    bool binary(binary_t &) override { return value(); }
    bool start_array(size_t) override {
        value(JsonRoot::array);
        // Check the container depth on entry, even with zero child
        // events: an empty object/array also occupies a nesting level.
        if (depth >= limits.depth) throw JsonIssue::limit;
        ++depth;
        return true;
    }
    bool end_array() override {
        --depth;
        return event();
    }
    bool start_object(size_t) override {
        value(JsonRoot::object);
        if (depth >= limits.depth) throw JsonIssue::limit;
        ++depth;
        keys.emplace_back();
        return true;
    }
    bool key(string_t &name) override {
        if (!keys.back().insert(name).second)
            throw JsonIssue::duplicate;
        return event();
    }
    bool end_object() override {
        keys.pop_back();
        --depth;
        return event();
    }
    bool parse_error(size_t, const std::string &, const Json::exception &) override {
        return false;
    }
};

inline Json parse_migration_json(const string &bytes, JsonBounds limits) {
    MigrationJsonCheck check(limits);
    try {
        if (Json::sax_parse(bytes, &check))
            return Json::parse(bytes);
    } catch (const Json::exception &) {
        // Do not forward the parser's message. It can contain private data.
    }
    throw JsonIssue::malformed;
}
} // namespace cx::migration
