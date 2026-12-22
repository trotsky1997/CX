#include "interactive_source.hpp"
#include <algorithm>
#include <regex>
#include <sstream>

namespace cx::session {
namespace {
// Emitted as C++23 so that saved fragments stay independent of CX.
constexpr auto library_headers = R"cpp(#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
)cpp";

constexpr auto formatter = R"cpp(
namespace cx_interactive {
template <typename T> constexpr std::string_view type() {
    constexpr std::string_view pretty = __PRETTY_FUNCTION__;
    auto name = pretty.substr(pretty.find("T = ") + 4);
    auto end = name.find(';');
    return name.substr(0, end == name.npos ? name.rfind(']') : end);
}
template <typename T> void print(T &&item, int depth = 0) {
    using V = std::remove_cvref_t<T>;
    if (depth >= 16) {
        std::cout << "...";
    } else if constexpr (requires { std::cout << item; }) {
        std::cout << item;
    } else if constexpr (std::ranges::input_range<T>) {
        std::cout << '[';
        unsigned index = 0;
        auto write_entry = [&](auto &&entry) {
            if (index) std::cout << ", ";
            if (++index > 256) {
                std::cout << "...";
                return false;
            }
            print(entry, depth + 1);
            return true;
        };
        if constexpr (std::is_pointer_v<std::ranges::iterator_t<T>>) {
            // A range-for on std::array would generate raw pointer operations.
            auto entries = std::ranges::ref_view(item);
            std::ranges::for_each(std::views::take(entries, 257), write_entry);
        } else {
            // Keep move-only and single-pass ranges in place. Do not advance
            // a stream again after detecting its first omitted element.
            for (auto &&entry : item)
                if (!write_entry(entry)) break;
        }
        std::cout << ']';
    } else if constexpr (requires { std::tuple_size<V>::value; }) {
        std::cout << '(';
        std::apply([&](auto &&...values) {
            unsigned i = 0;
            ((std::cout << (i++ ? ", " : ""), print(values, depth + 1)), ...);
        }, item);
        std::cout << ')';
    } else if constexpr (requires { item.has_value(); item.value(); }) {
        if (item.has_value()) print(item.value(), depth + 1);
        else std::cout << "<empty>";
    } else {
        std::cout << '<' << type<V>() << '>';
    }
}
// Render in the original full-expression so that references into temporaries
// are still valid. A void expression simply uses the built-in comma operator.
struct display {
    template <typename T> void operator,(T &&value) const {
        print(std::forward<T>(value));
        std::cout << '\n';
    }
};
} // namespace cx_interactive
)cpp";

// State is sent on stdin, never injected in the next translation unit or argv.
// The same toolchain, C++ mode and ABI are used for the life of the session.
// Serialization is deliberately structural. A trivially-copyable type may still
// contain a pointer, a view or an open file descriptor from a previous process.
constexpr auto snapshot_support = R"cpp(
namespace cx_interactive {
inline void require(bool valid) {
    if (!valid) throw std::runtime_error("CX session state is invalid or exceeds 256 KiB");
}
struct state {
    static constexpr std::size_t limit = 256 * 1024;
    std::string bytes;
    std::size_t next = 0;
    std::size_t elements = 0;
    void put(unsigned value) {
        constexpr std::string_view hex = "0123456789abcdef";
        require(bytes.size() < limit * 2);
        bytes += hex.at(value >> 4);
        bytes += hex.at(value & 15);
    }
    unsigned get() {
        require(next + 2 <= bytes.size());
        auto digit = [this] {
            char c = bytes.at(next++);
            return unsigned(c <= '9' ? c - '0' : c - 'a' + 10);
        };
        unsigned high = digit();
        return high * 16 + digit();
    }
    template <typename T> static constexpr bool vector = false;
    template <typename T> static constexpr bool optional = false;
    template <typename T> static constexpr bool tuple = false;
    template <typename T, std::size_t... I>
    void save_items(const T &value, std::index_sequence<I...>) {
        (save(std::get<I>(value)), ...);
    }
    template <typename T, std::size_t... I>
    T load_items(std::index_sequence<I...>) {
        return T{load<std::tuple_element_t<I, T>>()...};
    }
    template <typename T> void save(const T &value) {
        if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>) {
            auto data = std::bit_cast<std::array<unsigned char, sizeof(T)>>(value);
            for (std::size_t i = 0; i < data.size(); ++i) put(data.at(i));
        } else if constexpr (std::is_same_v<T, std::string> || vector<T>) {
            require(value.size() <= limit - elements);
            elements += value.size();
            save(value.size());
            for (std::size_t i = 0; i < value.size(); ++i)
                save<typename T::value_type>(value.at(i));
        } else if constexpr (optional<T>) {
            save(value.has_value());
            if (value) save(*value);
        } else if constexpr (tuple<T>) {
            save_items(value, std::make_index_sequence<std::tuple_size_v<T>>{});
        } else {
            static_assert(!sizeof(T), "CX cannot retain this type between cells; keep it inside a single expression");
        }
    }
    template <typename T> auto load() {
        using V = std::remove_cv_t<T>;
        if constexpr (std::is_arithmetic_v<V> || std::is_enum_v<V>) {
            std::array<unsigned char, sizeof(V)> data{};
            for (std::size_t i = 0; i < data.size(); ++i)
                data.at(i) = static_cast<unsigned char>(get());
            return std::bit_cast<V>(data);
        } else if constexpr (std::is_same_v<V, std::string> || vector<V>) {
            auto count = load<std::size_t>();
            require(count <= limit - elements);
            elements += count;
            V items;
            items.reserve(count);
            for (std::size_t i = 0; i != count; ++i)
                items.push_back(load<typename V::value_type>());
            return items;
        } else if constexpr (optional<V>) {
            if (load<bool>()) return V{load<typename V::value_type>()};
            return V{};
        } else if constexpr (tuple<V>) {
            return load_items<V>(std::make_index_sequence<std::tuple_size_v<V>>{});
        } else {
            static_assert(!sizeof(V), "CX cannot restore this type");
        }
    }
};
template <typename T> constexpr bool state::vector<std::vector<T>> = true;
template <typename T> constexpr bool state::optional<std::optional<T>> = true;
template <typename T, std::size_t N> constexpr bool state::tuple<std::array<T, N>> = true;
template <typename A, typename B> constexpr bool state::tuple<std::pair<A, B>> = !std::is_reference_v<A> && !std::is_reference_v<B>;
template <typename... T> constexpr bool state::tuple<std::tuple<T...>> = (!std::is_reference_v<T> && ...);
} // namespace cx_interactive
)cpp";

// Other statements can contain several operations. For declarations, reject a
// second declarator instead of silently forgetting it on the next line.
void single_variable(const string &line) {
    int braces = 0, templates = 0;
    char quote = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (quote) {
            if (c == '\\')
                ++i;
            else if (c == quote)
                quote = 0;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '(' || c == '{' || c == '[') {
            ++braces;
        } else if (c == ')' || c == '}' || c == ']') {
            --braces;
        } else if (!braces) {
            if (c == '<')
                ++templates;
            else if (c == '>' && templates)
                --templates;
            else if ((c == ',' && !templates) || (c == ';' && i + 1 != line.size()))
                fail("session", "use a separate line for each retained variable");
        }
    }
}
// Keep the parser small. Ordinary C++ statements are sent verbatim to the
// compiler. Only a single initialized local declarator is a persistent binding.
string binding_name(const string &line) {
    auto stop = line.find_first_of("=({;");
    if (stop == string::npos)
        return {};
    auto left = trim(line.substr(0, stop));
    auto space = left.find_last_of(" \t&*");
    if (space == string::npos)
        return {};
    string name = left.substr(space + 1), type = trim(left.substr(0, space + 1));
    if (name.empty() || type.empty() || type.find_first_of("+-/%|^!.[]?") != string::npos ||
        !std::regex_match(name, std::regex(R"([a-zA-Z_][a-zA-Z0-9_]*)")) || type == "return" ||
        type == "throw" || type == "delete" || type == "new" || type == "using" ||
        type == "using namespace" || type.starts_with("using ") || type.ends_with("<<") ||
        type.ends_with(" >>") || type.ends_with("::"))
        return {};
    single_variable(line);
    if (line[stop] == ';')
        fail("session", "initialize " + name + " before retaining it");
    if (type.ends_with('&') || type.ends_with('*'))
        fail("session", "a pointer or reference cannot outlive its cell");
    if (name.starts_with("cx_interactive"))
        fail("session", "cx_interactive is reserved by the session");
    return name;
}
string expression(const string &code, bool type) {
    auto value = "(\n" + code + "\n)";
    auto result = "cx_interactive_result_type = cx_interactive::type<decltype(" + value + ")>();\n";
    if (type)
        return result + "std::cout << cx_interactive_result_type << '\\n';";
    return result + "(void)(cx_interactive::display{}, " + value + ");";
}
constexpr std::string_view mark = "\036cx-interactive/1\t";
} // namespace

Json History::variables() const {
    Json list = Json::array();
    for (auto &binding : bindings)
        list.push_back({{"name", binding.name}, {"type", binding.type}});
    return list;
}

string History::program(const string &body, bool exporting, bool declaring) const {
    std::ostringstream file;
    if (std::find(imports.begin(), imports.end(), "std") == imports.end())
        file << library_headers;
    for (auto &mod : imports)
        file << "import " << mod << ";\n";
    for (auto &header : headers)
        file << header << '\n';
    file << formatter;
    if (!exporting && !bindings.empty())
        file << snapshot_support;
    for (auto &scope : scopes)
        file << scope << '\n';
    file << "\nint main() {\n    std::cout << std::boolalpha;\n"
            "    [[maybe_unused]] std::string_view cx_interactive_result_type{};\n";
    if (exporting) {
        for (auto &line : accepted)
            file << line << '\n';
        return file.str() + "}\n";
    }
    const auto restored = bindings.size() - static_cast<size_t>(declaring);
    if (restored)
        file << "    cx_interactive::state cx_interactive_in;\n"
                "    std::getline(std::cin, cx_interactive_in.bytes);\n";
    for (size_t i = 0; i < restored; ++i) {
        const auto &b = bindings[i];
        // Recover the exact C++ type in unevaluated context. A later cell may
        // use an earlier binding in its initializer, including through auto.
        file << "    using cx_interactive_" << i << " = typename decltype([&](){\n"
             << b.declaration << "\nreturn std::type_identity<decltype(" << b.name
             << ")>{};\n}())::type;\n    cx_interactive_" << i << ' ' << b.name
             << " = cx_interactive_in.load<cx_interactive_" << i << ">();\n";
    }
    if (restored)
        file << "    cx_interactive::require(cx_interactive_in.next == "
                "cx_interactive_in.bytes.size());\n";
    file << body << '\n';
    if (!bindings.empty()) {
        file << "    cx_interactive::state cx_interactive_out;\n";
        for (auto &b : bindings)
            file << "    static_assert(!std::is_reference_v<decltype(" << b.name
                 << ")>, \"CX cannot retain a reference\");\n"
                    "    cx_interactive_out.save("
                 << b.name << ");\n";
    }
    file << "    std::cerr << \"\\036cx-interactive/1\\t\" << cx_interactive_result_type";
    for (auto &b : bindings)
        file << "\n              << '\\t' << cx_interactive::type<decltype(" << b.name << ")>()";
    file << "\n              << '\\t'";
    if (!bindings.empty())
        file << " << cx_interactive_out.bytes";
    file << " << '\\037';\n}\n";
    return file.str();
}

string History::submit(const string &input, bool type, bool direct, InteractiveBuild &cell) {
    string code = trim(input);
    bool declaring = false;
    if (code.empty())
        return program({});
    if (!direct && !type) {
        if (code.starts_with(":let "))
            code = "auto " + trim(code.substr(5));
        string name = binding_name(code);
        if (!name.empty()) {
            if (bindings.size() >= 128)
                fail("session", "at most 128 variables can be retained");
            if (std::any_of(bindings.begin(), bindings.end(),
                            [&](auto &b) { return b.name == name; }))
                fail("session", name + " already exists; assign a value or :reset");
            if (!code.ends_with(';'))
                code += ';';
            bindings.push_back({name, code, {}});
            declaring = true;
        }
    }
    const bool wrapped = type || direct || !code.ends_with(';');
    if (wrapped && code.ends_with(';'))
        code.pop_back();
    const string original = code;
    if (wrapped)
        code = expression(code, type);
    accepted.push_back(code);
    string source = program(code, false, declaring);
    // Compute positions only inside the body inserted by program(). A matching
    // token in the prelude or in a restored binding is not part of this cell.
    auto start = source.rfind("\n" + code + "\n");
    if (start != string::npos && !original.empty()) {
        cell.lines = 1 + static_cast<int>(std::count(original.begin(), original.end(), '\n'));
        auto offset =
            static_cast<int>(std::count(source.begin(), source.begin() + start + 1, '\n'));
        if (wrapped) {
            cell.line_offsets.push_back(offset + 1);
            if (!type)
                cell.line_offsets.push_back(offset + cell.lines + 3);
        } else if (!input.starts_with(":let ")) {
            cell.line_offsets.push_back(offset);
        }
    }
    return source;
}

string History::receive(internal::ProcessResult &execution) {
    auto &err = execution.err;
    auto begin = err.rfind(mark);
    auto end = begin == string::npos ? string::npos : err.find('\037', begin);
    if (end == string::npos) {
        if (!execution.status)
            fail("session", "cell exited before returning its result");
        return {};
    }
    auto pos = begin + mark.size();
    auto next = [&] {
        auto tab = err.find('\t', pos);
        if (tab == string::npos || tab >= end || tab - pos > 65536)
            fail("session", "invalid cell type information");
        auto item = err.substr(pos, tab - pos);
        pos = tab + 1;
        return item;
    };
    string result = next();
    for (auto &b : bindings) {
        auto current = next();
        if (current.empty() || (!b.type.empty() && b.type != current))
            fail("session", "a retained type changed; use :reset before redefining it");
        b.type = std::move(current);
    }
    if (end - pos > 512 * 1024 || (end - pos) % 2)
        fail("session", "invalid cell snapshot size");
    snapshot = err.substr(pos, end - pos);
    if (snapshot.find_first_not_of("0123456789abcdef") != string::npos)
        fail("session", "invalid cell snapshot");
    err.erase(begin, end + 1 - begin);
    return result;
}
} // namespace cx::session
