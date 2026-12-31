// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cx::formal_json {
using Node=std::uint32_t;
inline constexpr Node missing=~Node{0};
enum class Kind : unsigned char { invalid,null_value,boolean,number,string,array,object };
enum class Error : unsigned char { none,syntax,size_limit,depth_limit,token_limit,duplicate_key,probe_limit,allocation };
struct Stats {
    std::size_t input_bytes=0,tokens=0,max_depth=0,indexed_children=0,object_members=0,key_probes=0;
};

// A validated, immutable counted source borrow. Source bytes must outlive
// this document and must not change while any node/view is used.
// Reparse invalidates every prior node/view; failure exposes no nodes.
class Document {
public:
    static constexpr std::size_t max_bytes=32ull*1024*1024,max_depth=64,max_tokens=1000000,max_key_probes=64;
    Document()=default;
    Document(const Document&)=delete;
    Document& operator=(const Document&)=delete;
    bool parse(std::string_view source);
    bool valid() const noexcept { return root_!=missing; }
    Error error() const noexcept { return error_; }
    const Stats& stats() const noexcept { return stats_; }
    Node root() const noexcept { return root_; }
    Kind kind(Node node) const noexcept;
    Node field(Node object,std::string_view key) const noexcept;
    std::size_t size(Node aggregate) const noexcept;
    Node child(Node aggregate,std::size_t index) const noexcept;
    bool string(Node node,std::string& out) const;
    bool text_is(Node node,std::string_view expected) const noexcept;
    bool unsigned_integer(Node node,std::uint64_t& out) const noexcept;
    bool boolean(Node node,bool& out) const noexcept;
    std::string_view raw(Node node) const noexcept;

private:
    struct Entry {
        Node begin,end,parent,key,children_begin,children_count,decoded_bytes;
        Kind kind;
        std::uint64_t decoded_hash;
    };
    std::string_view source_;
    std::vector<Entry> entries_;
    std::vector<Node> children_,keys_;
    Node root_=missing;
    Error error_=Error::none;
    Stats stats_;
    std::size_t position_=0;
    bool has(Node node) const noexcept { return valid()&&node<entries_.size(); }
    void clear_storage() noexcept;
    Node reject(Error error) noexcept;
    void whitespace() noexcept;
    Node token(Kind kind,Node parent,Node key);
    Node value(Node parent,Node key,std::size_t depth);
    Node container(Node parent,Node key,std::size_t depth,bool object);
    Node quoted(Node parent,Node key);
    Node number(Node parent,Node key);
    Node literal(Node parent,Node key,Kind kind,const char* word);
    bool index();
    bool same_key(Node a,Node b) const noexcept;
};
} // namespace cx::formal_json
