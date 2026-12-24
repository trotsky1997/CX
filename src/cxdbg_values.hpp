// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace cx::debug {

enum class ValueKind {
    signed_integer, unsigned_integer, floating, boolean, string,
    aggregate, array, unavailable, optimized_out
};

// An owning snapshot supplied by the caller. Child names are used for aggregates;
// array children are addressed by their position.
class Value {
public:
    using Children = std::vector<Value>;
    using Data = std::variant<std::int64_t, std::uint64_t, double, bool,
                              std::string, Children, std::monostate>;

    static Value signed_integer(std::string name, std::int64_t value);
    static Value unsigned_integer(std::string name, std::uint64_t value);
    static Value floating(std::string name, double value);
    static Value boolean(std::string name, bool value);
    static Value string(std::string name, std::string value);
    static Value aggregate(std::string name, Children children);
    static Value array(std::string name, Children children);
    static Value unavailable(std::string name, std::string reason);
    static Value optimized_out(std::string name, std::string reason);

    const std::string& name() const noexcept { return name_; }
    ValueKind kind() const noexcept { return kind_; }
    const Data& data() const noexcept { return data_; }
    const std::string& reason() const noexcept { return reason_; }
    const Children* children() const noexcept;

private:
    Value(std::string name, ValueKind kind, Data data, std::string reason = {});
    std::string name_;
    ValueKind kind_;
    Data data_;
    std::string reason_;
};

struct ValueLimits {
    std::size_t max_depth = 8;       // Roots have depth zero.
    std::size_t max_children = 100;  // Maximum visible children per container.
    std::size_t max_text = 256;      // Maximum bytes in a displayed value.
    std::size_t max_expression = 1024;
};

struct Variable {
    std::string name;
    std::string value;
    std::string type;
    std::uint64_t variables_reference = 0;
    std::size_t child_count = 0;     // Visible children, subject to limits.
    bool children_truncated = false;
};

// References remain stable for the lifetime of a snapshot. Replacing or clearing
// it invalidates all previously issued references. Zero denotes no children.
class ValueTable {
public:
    explicit ValueTable(ValueLimits limits = {});
    ValueTable(const ValueTable&) = delete;
    ValueTable& operator=(const ValueTable&) = delete;
    ValueTable(ValueTable&&) = delete;
    ValueTable& operator=(ValueTable&&) = delete;

    void replace(Value::Children roots);
    void clear();
    std::vector<Variable> roots();
    // An unknown reference returns nullopt. A page is limited to max_children.
    std::optional<std::vector<Variable>> children(std::uint64_t reference,
        std::size_t start = 0, std::optional<std::size_t> count = std::nullopt);

    // Grammar: identifier ('.' identifier | '[' decimal-index ']')*.
    // Only supplied roots and children are read. Errors are owned strings.
    std::optional<Variable> evaluate(std::string_view expression, std::string& error);

private:
    struct Entry {
        const Value* value;
        std::size_t depth;
    };
    Variable present(const Value& value, std::size_t depth, std::string name);
    std::uint64_t reference_for(const Value& value, std::size_t depth);
    ValueLimits limits_;
    Value::Children roots_;
    std::map<std::uint64_t, Entry> references_;
    std::map<const Value*, std::uint64_t> identities_;
    std::uint64_t next_reference_ = 1;
};

} // namespace cx::debug
