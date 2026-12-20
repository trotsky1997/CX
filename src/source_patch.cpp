#include "upstream.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <string_view>

namespace cx {
namespace {
using View = std::string_view;
using Lines = std::vector<View>;
Lines lines(View data) {
    Lines out;
    while (!data.empty()) {
        auto n = data.find('\n');
        size_t length = n == View::npos ? data.size() : n + 1;
        out.push_back(data.substr(0, length));
        data.remove_prefix(length);
        if (out.size() > 1500000)
            fail("patch", "too many lines in source or patch");
    }
    return out;
}
View plain(View s) {
    if (s.ends_with('\n'))
        s.remove_suffix(1);
    if (s.ends_with('\r'))
        s.remove_suffix(1);
    return s;
}
string strip_name(View header, int strip) {
    auto name = plain(header.substr(4));
    name = name.substr(0, name.find('\t'));
    if (name == "/dev/null")
        return {};
    if (name.empty() || name.front() == '/' || name.contains('\\') || name.contains(':') ||
        name.contains('\0') || name.contains('"'))
        fail("patch", "invalid patch path");
    for (auto &component : path(string(name)))
        if (component.empty() || component == "." || component == ".." || component == ".git" ||
            component == ".cx")
            fail("patch", "unsafe path in patch");
    for (int i = 0; i < strip; i++) {
        auto offset = name.find('/');
        if (offset == View::npos)
            fail("patch", "insufficient path components for strip");
        name.remove_prefix(offset + 1);
    }
    if (name.empty())
        fail("patch", "empty patch target");
    return string(name);
}
size_t count(View &s) {
    size_t n = 0;
    auto [end, err] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (err != std::errc() || n > 4000000)
        fail("patch", "invalid line range");
    s.remove_prefix(end - s.data());
    return n;
}
std::array<size_t, 4> range(View s) {
    auto eat = [&](View prefix) {
        if (!s.starts_with(prefix))
            fail("patch", "invalid unified diff hunk");
        s.remove_prefix(prefix.size());
    };
    auto length = [&]() {
        if (!s.starts_with(','))
            return size_t{1};
        s.remove_prefix(1);
        return count(s);
    };
    eat("@@ -");
    size_t start = count(s), before = length();
    eat(" +");
    size_t dest = count(s), after = length();
    eat(" @@");
    return {start, before, dest, after};
}
} // namespace
// Apply only unified text diffs with matching context. No shell, external filter,
// rename, changes of permissions, absolute path or symlink is supported.
void apply_diff(const Path &dir, const string &text, int strip) {
    if (text.empty() || text.size() > 8 * 1024 * 1024 || text.contains('\0') || strip < 0 ||
        strip > 32)
        fail("patch", "invalid patch size, content or strip level");
    const auto diff = lines(text);
    size_t files = 0;
    for (size_t i = 0; i < diff.size();) {
        if (diff[i].starts_with("GIT binary patch") || diff[i].starts_with("Binary files ") ||
            diff[i].starts_with("rename from ") || diff[i].starts_with("new file mode 120000"))
            fail("patch", "non-text patch");
        if (!diff[i].starts_with("--- ") || i + 1 >= diff.size() ||
            !diff[i + 1].starts_with("+++ ")) {
            i++;
            continue;
        }
        auto old = strip_name(diff[i++], strip), next = strip_name(diff[i++], strip);
        if ((old.empty() && next.empty()) || (!old.empty() && !next.empty() && old != next))
            fail("patch", "patch cannot rename files");
        auto name = old.empty() ? next : old;
        auto file = local(dir, name, "patch");
        bool exists = fs::exists(file);
        if (old.empty() && exists)
            fail("patch", "refusing to overwrite " + name);
        if (exists && (!fs::is_regular_file(file) || fs::file_size(file) > 64 * 1024 * 1024))
            fail("patch", "invalid patch target " + name);
        auto input = exists ? read(file) : string();
        if (input.contains('\0'))
            fail("patch", "binary patch target " + name);
        auto source = lines(input);
        string output;
        bool crlf = !source.empty() && source[0].ends_with("\r\n");
        size_t cursor = 0, hunks = 0;
        while (i < diff.size() && diff[i].starts_with("@@ ")) {
            auto [from, before, to, after] = range(diff[i++]);
            (void)to;
            if (!from && before)
                fail("patch", "invalid hunk origin");
            size_t line = before ? from - 1 : from;
            Lines context, insertions;
            while (context.size() < before || insertions.size() < after) {
                if (i >= diff.size())
                    fail("patch", "truncated hunk in " + name);
                auto raw = diff[i++];
                if (raw.empty() || (raw.front() != ' ' && raw.front() != '+' && raw.front() != '-'))
                    fail("patch", "invalid hunk in " + name);
                auto body = raw.substr(1);
                if (i < diff.size() && diff[i].starts_with("\\ No newline at end of file")) {
                    body = plain(body);
                    i++;
                }
                if (raw.front() != '+')
                    context.push_back(body);
                if (raw.front() != '-')
                    insertions.push_back(body);
            }
            if (context.size() != before || insertions.size() != after)
                fail("patch", "inconsistent hunk in " + name);
            auto match = [&](size_t pos) {
                if (pos < cursor || pos + context.size() > source.size())
                    return false;
                for (size_t j = 0; j < context.size(); ++j)
                    if (plain(context[j]) != plain(source[pos + j]))
                        return false;
                return true;
            };
            if (!match(line)) {
                // Earlier patches can shift the exact context. Only a unique full
                // match near the original line can relocate a nonempty hunk.
                if (context.empty())
                    fail("patch", "bad insertion in " + name);
                size_t found = View::npos;
                for (size_t j = std::max(cursor, line > 2048 ? line - 2048 : 0);
                     j < source.size() && j <= line + 2048; ++j)
                    if (match(j)) {
                        if (found != View::npos)
                            fail("patch", "ambiguous patch context in " + name);
                        found = j;
                    }
                if (found == View::npos)
                    fail("patch",
                         "context mismatch in " + name + " at line " + std::to_string(from));
                line = found;
            }
            while (cursor < line)
                output += source[cursor++];
            cursor += before;
            for (auto v : insertions) {
                output += plain(v);
                if (v.ends_with('\n'))
                    output += crlf ? "\r\n" : "\n";
            }
            hunks++;
        }
        if (!hunks)
            fail("patch", "no hunks for " + name);
        while (cursor < source.size())
            output += source[cursor++];
        if (next.empty()) {
            if (!output.empty() || !exists)
                fail("patch", "invalid deletion of " + name);
            fs::remove(file);
        } else {
            fs::create_directories(file.parent_path());
            write(file, output);
        }
        if (++files > 4096)
            fail("patch", "too many patch targets");
    }
    if (!files)
        fail("patch", "expected unified text diff");
}
} // namespace cx
