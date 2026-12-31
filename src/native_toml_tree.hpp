// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_toml_source.hpp"
#include "native_toml_scalar.hpp"
#include <string>
#include <vector>

namespace cx::toml_native {
using NodeId=std::size_t;
using EntryId=std::size_t;
inline constexpr NodeId no_node=static_cast<NodeId>(-1);
enum class NodeKind { table,array,string,integer,floating,boolean,offset_date_time,local_date_time,local_date,local_time };
enum class TableOrigin { root,implicit_header,dotted,explicit_header,inline_table,aot_element };
enum class ArrayOrigin { ordinary,array_of_tables };
enum class ParseError { none,lexical,expected_key,expected_equal,expected_value,expected_comma_or_close,
    inline_newline,duplicate_key,table_conflict,invalid_scalar,unsupported_scalar,resource_limit,
    expected_line_end,expected_header_close };
struct ParseLimits {
    std::size_t max_bytes=32u*1024u*1024u;
    std::size_t max_nodes=262144;
    std::size_t max_depth=256;
    std::size_t max_key_probes=128;
};
struct KeyPart { std::string text; SourceSpan span; };
struct Node {
    NodeKind kind=NodeKind::table;
    TableOrigin table_origin=TableOrigin::root;
    ArrayOrigin array_origin=ArrayOrigin::ordinary;
    SourceSpan span; // value extent or single declaration header, never a synthesized table-body range
    EntryId first_child=no_node;
    EntryId last_child=no_node;
    std::size_t child_count=0;
    NodeId parent=no_node;
    std::size_t height=0;
    std::string text;
    ScalarResult scalar;
};
struct Entry {
    NodeId parent=no_node;
    NodeId value=no_node;
    EntryId next=no_node;
    bool keyed=false;
    std::string key;
    SourceSpan key_span;
};
struct TreeIssue {
    ParseError code=ParseError::none;
    SourcePoint point;
    bool has_related=false;
    SourcePoint related;
};
struct TreeLookup { EntryId entry=no_node; bool limit=false; };
struct TreeHeader { NodeId table=no_node; TreeIssue issue; };

// Internal builder/owning tree. Only stable integer IDs survive vector growth;
// references from node()/entry() are strictly temporary, not retained by parser.
class Tree {
    ParseLimits limits_;
    bool node_limit_exceeded_=false;
    std::vector<Node> nodes_;
    std::vector<Entry> entries_;
    std::vector<std::size_t> slots_; // index+1; zero is vacant
    struct Find { EntryId entry=no_node; std::size_t slot=no_node; bool limit=false; };
    Find find(NodeId parent,std::string_view key) const noexcept;
    bool grow_index();
    bool attach(NodeId parent,NodeId child);
    TreeIssue insert(NodeId parent,std::string_view key,SourceSpan key_span,NodeId child);
    TreeIssue issue(ParseError code,SourcePoint point) const noexcept;
    TreeIssue conflict(ParseError code,SourcePoint point,SourcePoint previous) const noexcept;
public:
    explicit Tree(ParseLimits limits={}) : limits_(limits) {}
    NodeId add(NodeKind kind,SourceSpan span);
    Node& node(NodeId id) { return nodes_[id]; }
    const Node& node(NodeId id) const { return nodes_[id]; }
    const Entry& entry(EntryId id) const { return entries_[id]; }
    bool node_limit_exceeded() const noexcept { return node_limit_exceeded_; }
    std::size_t node_count() const noexcept { return nodes_.size(); }
    std::size_t entry_count() const noexcept { return entries_.size(); }
    TreeLookup lookup(NodeId parent,std::string_view key) const noexcept;
    bool append_array(NodeId parent,NodeId child);
    TreeIssue put_key(NodeId table,const std::vector<KeyPart>& path,NodeId child);
    TreeHeader header(const std::vector<KeyPart>& path,bool array,SourceSpan span);
};
} // namespace cx::toml_native
