// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "io.hpp"
#include "unicode.hpp"
#include <array>
#include <queue>
#include <unordered_map>

namespace dapo {
class Tokenizer {
    using View = std::string_view;
    struct Symbol {
        int id;
        int prev;
        int next;
    };
    struct Edge {
        int rank;
        int value;
    };
    struct Merge {
        int rank, index, left, right;
        bool operator<(const Merge &other) const {
            return rank != other.rank ? rank > other.rank : index > other.index;
        }
    };
    std::array<int, 256> byte{};
    std::unordered_map<std::uint64_t, Edge> edges;
    std::vector<std::string> raw;
    std::array<Tokens, 256> added;

    static std::uint64_t key(int a, int b) { return (std::uint64_t(a) << 32) | unsigned(b); }
    static unsigned first(View text) { return static_cast<unsigned char>(text.front()); }

    // Input was validated by cx.json or by the CLI before decoding.
    static unsigned codepoint(View text, std::size_t &at) {
        auto c = static_cast<unsigned char>(text[at++]);
        if (c < 128)
            return c;
        int more = c < 224 ? 1 : c < 240 ? 2 : 3;
        unsigned n = c & (0x7f >> (more + 1));
        for (int i = 0; i < more; i++)
            n = (n << 6) | (unsigned(text.at(at++)) & 63);
        return n;
    }
    static unsigned kind(unsigned c) {
        if (c == 10 || c == 13)
            return 4;
        if ((c >= 9 && c <= 13) || c == 32 || c == 0x85 || c == 0xa0 || c == 0x1680 ||
            (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
            c == 0x205f || c == 0x3000)
            return 3;
        auto it = std::lower_bound(std::begin(categories), std::end(categories), c,
                                   [](auto &range, unsigned n) { return range.last < n; });
        return it != std::end(categories) && it->first <= c ? it->type : 0;
    }

    void piece(View text, Tokens &out) const {
        if (text.empty())
            return;
        if (text.size() == 1) {
            out.push_back(byte[first(text)]);
            return;
        }
        const int n = int(text.size());
        std::vector<Symbol> syms;
        syms.reserve(n);
        std::priority_queue<Merge> todo;
        auto examine = [&](int i) {
            if (i < 0 || syms[i].next == n)
                return;
            auto left = syms[i].id, right = syms[syms[i].next].id;
            auto it = edges.find(key(left, right));
            if (it != edges.end())
                todo.push({it->second.rank, i, left, right});
        };
        for (int i = 0; i < n; ++i) {
            syms.push_back({byte[(unsigned char)text[i]], i - 1, i + 1});
            examine(i - 1);
        }
        while (!todo.empty()) {
            auto m = todo.top();
            todo.pop();
            auto &a = syms[m.index];
            if (a.id != m.left || a.next == n || syms[a.next].id != m.right)
                continue;
            auto &b = syms[a.next];
            a.id = edges.at(key(m.left, m.right)).value;
            b.id = -1;
            a.next = b.next;
            if (a.next < n)
                syms[a.next].prev = m.index;
            examine(a.prev);
            examine(m.index);
        }
        for (int i = 0; i < n; i = syms[i].next)
            out.push_back(syms[i].id);
    }

    // The ordered Split alternatives in this tokenizer precede byte-level BPE.
    // Preserve one trailing space before a word and group digits in threes.
    void regular(View s, Tokens &out) const {
        if (s.empty())
            return;
        struct C {
            std::size_t start;
            unsigned cp, type;
        };
        std::vector<C> chars;
        for (std::size_t i = 0; i < s.size();) {
            auto j = i;
            unsigned cp = codepoint(s, i);
            chars.push_back({j, cp, kind(cp)});
        }
        std::size_t n = chars.size();
        chars.push_back({s.size(), 0, 9});
        for (std::size_t i = 0; i < n;) {
            auto begin = i;
            auto cp = [&](std::size_t k) { return chars[k].cp; };
            auto type = [&](std::size_t k) { return chars[k].type; };
            if (cp(i) == '\'') {
                for (View suffix : {"s", "t", "re", "ve", "m", "ll", "d"}) {
                    if (i + suffix.size() >= n)
                        continue;
                    bool matches = true;
                    for (std::size_t k = 0; k < suffix.size(); ++k) {
                        unsigned c = cp(i + 1 + k);
                        if (c >= 'A' && c <= 'Z')
                            c += 32;
                        matches = matches && c == unsigned(suffix[k]);
                    }
                    if (matches) {
                        i += 1 + suffix.size();
                        break;
                    }
                }
            }
            if (i == begin) {
                if (type(i) == 1 || ((type(i) == 3 || type(i) == 0) && type(i + 1) == 1)) {
                    ++i;
                    while (type(i) == 1)
                        ++i;
                } else if (type(i) == 2) {
                    while (type(i) == 2 && i - begin < 3)
                        ++i;
                } else if (type(i) == 0 || (cp(i) == 32 && type(i + 1) == 0)) {
                    if (cp(i) == 32)
                        ++i;
                    while (type(i) == 0)
                        ++i;
                    while (type(i) == 4)
                        ++i;
                } else {
                    std::size_t newline = 0;
                    while (type(i) == 3 || type(i) == 4) {
                        if (type(i) == 4)
                            newline = i + 1;
                        ++i;
                    }
                    if (newline)
                        i = newline;
                    else if (i < n && i > begin + 1)
                        --i;
                }
            }
            piece(s.substr(chars[begin].start, chars[i].start - chars[begin].start), out);
        }
    }

  public:
    static constexpr int bos = 1, eos = 7;
    explicit Tokenizer(const fs::path &model) {
        auto t = document(model / "tokenizer.json");
        const auto &bpe = t.at("model");
        require(bpe.at("type").string() == "BPE" && t.at("normalizer").is<std::nullptr_t>() &&
                    !bpe.at("byte_fallback").as<bool>() && bpe.at("dropout").is<std::nullptr_t>() &&
                    !bpe.at("ignore_merges").as<bool>(),
                "unsupported BPE model");
        auto &pre = t.at("pre_tokenizer").at("pretokenizers");
        require(pre.at(0).at("type").string() == "Split" &&
                    pre.at(0).at("behavior").string() == "Isolated" &&
                    pre.at(1).at("type").string() == "ByteLevel" &&
                    !pre.at(1).at("use_regex").as<bool>() &&
                    !pre.at(1).at("add_prefix_space").as<bool>(),
                "incompatible pre-tokenizer");
        constexpr View rule =
            R"split((?i:'s|'t|'re|'ve|'m|'ll|'d)|[^\r\n\p{L}\p{N}]?\p{L}+|\p{N}{1,3}| ?[^\s\p{L}\p{N}]+[\r\n]*|\s*[\r\n]+|\s+(?!\S)|\s+)split";
        require(pre.at(0).at("pattern").at("Regex").string() == rule, "unrecognized split pattern");
        std::array<int, 512> rev;
        rev.fill(-1);
        byte.fill(-1);
        unsigned next = 256;
        for (int b = 0; b < 256; b++) {
            unsigned cp = (b >= 33 && b <= 126) || (b >= 161 && b <= 172) || b >= 174 ? b : next++;
            rev.at(cp) = b;
        }
        auto &vocab = bpe.at("vocab").as<Object>();
        require(vocab.size() == 64400, "wrong LFM2.5 tokenizer size");
        raw.resize(64402);
        for (auto &[s, value] : vocab) {
            auto id = value.integer();
            require(id >= 0 && id < 64400 && !s.empty() && raw[id].empty(), "bad vocabulary ID");
            for (std::size_t i = 0; i < s.size();) {
                auto cp = codepoint(s, i);
                require(cp < rev.size() && rev[cp] >= 0, "invalid GPT byte mapping");
                raw[id].push_back(char(rev[cp]));
            }
            if (raw[id].size() == 1)
                byte[first(raw[id])] = int(id);
        }
        require(std::find(byte.begin(), byte.end(), -1) == byte.end(),
                "incomplete byte vocabulary");
        int priority = 0;
        edges.reserve(65536);
        auto lookup = [&](const std::string &s) { return int(vocab.at(s).integer()); };
        for (auto &m : bpe.at("merges").as<Array>()) {
            auto &a = m.at(0).string();
            auto &b = m.at(1).string();
            auto k = key(lookup(a), lookup(b));
            require(edges.emplace(k, Edge{priority++, lookup(a + b)}).second,
                    "duplicate BPE merge");
        }
        for (auto &token : t.at("added_tokens").as<Array>()) {
            auto id = token.at("id").integer();
            auto &s = token.at("content").string();
            require(id >= 0 && std::size_t(id) < raw.size() && !s.empty() &&
                        !token.at("single_word").as<bool>() && !token.at("lstrip").as<bool>() &&
                        !token.at("rstrip").as<bool>(),
                    "invalid added token");
            raw[id] = s;
            added[first(s)].push_back(int(id));
        }
        for (auto &choices : added)
            std::sort(choices.begin(), choices.end(),
                      [&](int a, int b) { return raw[a].size() > raw[b].size(); });
        require(raw[bos] == "<|startoftext|>" && raw[eos] == "<|im_end|>" &&
                    std::none_of(raw.begin(), raw.end(), [](const auto &s) { return s.empty(); }),
                "wrong special tokens");
    }
    int vocabulary() const { return int(raw.size()); }
    Tokens tokenize(View text, bool prepend = false) const {
        require(text.size() <= (1U << 20) && utf8_text(text) == text,
                "invalid UTF-8 or input exceeds 1 MiB");
        Tokens ids;
        if (prepend)
            ids.push_back(bos);
        std::size_t begin = 0;
        for (std::size_t i = 0; i < text.size();) {
            int matched = -1;
            for (int id : added[(unsigned char)text[i]])
                if (text.substr(i).starts_with(raw[id])) {
                    matched = id;
                    break;
                }
            if (matched < 0) {
                ++i;
                continue;
            }
            regular(text.substr(begin, i - begin), ids);
            ids.push_back(matched);
            begin = i += raw[matched].size();
        }
        regular(text.substr(begin), ids);
        return ids;
    }
    Tokens prompt(View user, View system, bool plain) const {
        if (plain)
            return tokenize(user, true);
        require(!user.contains("<|") && !system.contains("<|"),
                "chat content contains a reserved token");
        std::string text;
        if (!system.empty())
            text = "<|im_start|>system\n" + std::string(system) + "<|im_end|>\n";
        text += "<|im_start|>user\n" + std::string(user) + "<|im_end|>\n<|im_start|>assistant\n";
        return tokenize(text, true);
    }
    std::string decode(std::span<const int> ids, bool stop = true) const {
        std::string bytes;
        for (int id : ids) {
            if (stop && id == eos)
                break;
            bytes += raw.at(id);
        }
        return utf8_text(bytes);
    }
};
} // namespace dapo
