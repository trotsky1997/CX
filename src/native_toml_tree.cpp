// SPDX-License-Identifier: Apache-2.0
#include "native_toml_tree.hpp"
#include <utility>

namespace cx::toml_native {
namespace {
std::uint64_t key_hash(NodeId parent,std::string_view key) noexcept {
    std::uint64_t hash=14695981039346656037ULL;
    hash^=static_cast<std::uint64_t>(parent);
    hash*=1099511628211ULL;
    for (char c:key) {
        hash^=static_cast<unsigned char>(c);
        hash*=1099511628211ULL;
    }
    return hash;
}
std::string_view bytes(const std::string& key) noexcept {
    return {key.data(),key.size()};
}
} // namespace

Tree::Find Tree::find(NodeId parent,std::string_view key) const noexcept {
    if (slots_.empty()) return {};
    const auto mask=slots_.size()-1;
    auto slot=static_cast<std::size_t>(key_hash(parent,key))&mask;
    for (std::size_t probe=0;probe<limits_.max_key_probes && probe<slots_.size();++probe) {
        const auto stored=slots_[slot];
        if (!stored) return {no_node,slot,false};
        const auto id=stored-1;
        const auto& e=entries_[id];
        if (e.parent==parent && bytes(e.key)==key) return {id,slot,false};
        slot=(slot+1)&mask;
    }
    return {no_node,no_node,true};
}
TreeLookup Tree::lookup(NodeId parent,std::string_view key) const noexcept {
    const auto found=find(parent,key);
    return {found.entry,found.limit};
}
bool Tree::grow_index() {
    if (!slots_.empty() && entries_.size()<slots_.size()/2) return true;
    std::size_t capacity=slots_.empty()?16:slots_.size();
    while (entries_.size()>=capacity/2) {
        if (capacity>static_cast<std::size_t>(-1)/2) return false;
        capacity*=2;
    }
    if (!limits_.max_key_probes) return false;
    std::vector<std::size_t> next;
    next.resize(capacity,0);
    const auto mask=capacity-1;
    for (EntryId id=0;id<entries_.size();++id) {
        const auto& e=entries_[id];
        if (!e.keyed) continue;
        auto slot=static_cast<std::size_t>(key_hash(e.parent,bytes(e.key)))&mask;
        std::size_t probe=0;
        while (next[slot] && probe<limits_.max_key_probes && probe<capacity) {
            slot=(slot+1)&mask; ++probe;
        }
        if (probe>=limits_.max_key_probes || probe>=capacity) return false;
        next[slot]=id+1;
    }
    slots_=std::move(next);
    return true;
}
TreeIssue Tree::issue(ParseError code,SourcePoint point) const noexcept { return {code,point,false,{}}; }
TreeIssue Tree::conflict(ParseError code,SourcePoint point,SourcePoint previous) const noexcept { return {code,point,true,previous}; }
NodeId Tree::add(NodeKind kind,SourceSpan span) {
    if (nodes_.size()>=limits_.max_nodes) {
        node_limit_exceeded_=true;
        return no_node;
    }
    Node n;
    n.kind=kind;n.span=span;
    const auto id=nodes_.size();
    nodes_.push_back(std::move(n));
    return id;
}
bool Tree::attach(NodeId parent,NodeId child) {
    if (parent>=nodes_.size() || child>=nodes_.size() || nodes_[child].parent!=no_node)
        return false;
    std::size_t depth=0;
    for (auto p=parent;p!=no_node;p=nodes_[p].parent) {
        if (p==child || depth>=limits_.max_depth) return false;
        ++depth;
    }
    if (nodes_[child].height>limits_.max_depth-depth) return false;
    nodes_[child].parent=parent;
    auto height=nodes_[child].height+1;
    for (auto p=parent;p!=no_node;p=nodes_[p].parent) {
        if (nodes_[p].height>=height) break;
        nodes_[p].height=height;
        ++height;
    }
    return true;
}
TreeIssue Tree::insert(NodeId parent,std::string_view key,SourceSpan key_span,NodeId child) {
    if (parent>=nodes_.size() || nodes_[parent].kind!=NodeKind::table)
        return issue(ParseError::table_conflict,key_span.begin);
    auto f=find(parent,key);
    if (f.limit) return issue(ParseError::resource_limit,key_span.begin);
    if (f.entry!=no_node) return conflict(ParseError::duplicate_key,key_span.begin,entries_[f.entry].key_span.begin);
    if (entries_.size()>=limits_.max_nodes || !grow_index())
        return issue(ParseError::resource_limit,key_span.begin);
    f=find(parent,key);
    if (f.limit || f.slot==no_node) return issue(ParseError::resource_limit,key_span.begin);
    if (f.entry!=no_node) return conflict(ParseError::duplicate_key,key_span.begin,entries_[f.entry].key_span.begin);
    Entry e;
    e.parent=parent;e.value=child;e.keyed=true;e.key_span=key_span;
    if (!key.empty()) e.key.append(key.data(),key.size());
    if (!attach(parent,child)) return issue(ParseError::resource_limit,key_span.begin);
    const auto idx=entries_.size();
    entries_.push_back(std::move(e));
    const auto last=nodes_[parent].last_child;
    if (last==no_node) nodes_[parent].first_child=idx;
    else entries_[last].next=idx;
    nodes_[parent].last_child=idx;
    ++nodes_[parent].child_count;
    slots_[f.slot]=idx+1;
    return {};
}
bool Tree::append_array(NodeId parent,NodeId child) {
    if (parent>=nodes_.size() || nodes_[parent].kind!=NodeKind::array ||
        entries_.size()>=limits_.max_nodes || !attach(parent,child)) return false;
    Entry e;
    e.parent=parent;e.value=child;
    const auto idx=entries_.size();
    entries_.push_back(std::move(e));
    const auto last=nodes_[parent].last_child;
    if (last==no_node) nodes_[parent].first_child=idx;
    else entries_[last].next=idx;
    nodes_[parent].last_child=idx;
    ++nodes_[parent].child_count;
    return true;
}
TreeIssue Tree::put_key(NodeId table,const std::vector<KeyPart>& path,NodeId child) {
    if (path.empty()) return issue(ParseError::expected_key,{});
    if (path.size()>limits_.max_depth) return issue(ParseError::resource_limit,path.back().span.begin);
    auto current=table;
    for (std::size_t i=0;i+1<path.size();++i) {
        const auto& part=path[i];
        if (current>=nodes_.size() || nodes_[current].kind!=NodeKind::table)
            return issue(ParseError::table_conflict,part.span.begin);
        const auto f=find(current,bytes(part.text));
        if (f.limit) return issue(ParseError::resource_limit,part.span.begin);
        if (f.entry==no_node) {
            const auto id=add(NodeKind::table,part.span);
            if (id==no_node) return issue(ParseError::resource_limit,part.span.begin);
            nodes_[id].table_origin=TableOrigin::dotted;
            const auto result=insert(current,bytes(part.text),part.span,id);
            if (result.code!=ParseError::none) return result;
            current=id;
        } else {
            const auto id=entries_[f.entry].value;
            const auto origin=nodes_[id].table_origin;
            if (nodes_[id].kind!=NodeKind::table ||
                (origin!=TableOrigin::dotted && origin!=TableOrigin::implicit_header))
                return conflict(ParseError::table_conflict,part.span.begin,nodes_[id].span.begin);
            // A dotted definition of an implicit supertable is now a defined table.
            if (origin==TableOrigin::implicit_header) nodes_[id].table_origin=TableOrigin::dotted;
            current=id;
        }
    }
    const auto& last=path.back();
    return insert(current,bytes(last.text),last.span,child);
}
TreeHeader Tree::header(const std::vector<KeyPart>& path,bool array,SourceSpan span) {
    if (path.empty()) return {no_node,issue(ParseError::expected_key,span.begin)};
    if (path.size()>limits_.max_depth) return {no_node,issue(ParseError::resource_limit,span.begin)};
    auto current=NodeId{0};
    for (std::size_t i=0;i+1<path.size();++i) {
        const auto& part=path[i];
        const auto f=find(current,bytes(part.text));
        if (f.limit) return {no_node,issue(ParseError::resource_limit,part.span.begin)};
        if (f.entry==no_node) {
            // The first declaring header anchors the implicit table value.
            // The key itself still has its own segment span in the entry.
            const auto id=add(NodeKind::table,span);
            if (id==no_node) return {no_node,issue(ParseError::resource_limit,part.span.begin)};
            nodes_[id].table_origin=TableOrigin::implicit_header;
            const auto r=insert(current,bytes(part.text),part.span,id);
            if (r.code!=ParseError::none) return {no_node,r};
            current=id;
        } else {
            const auto id=entries_[f.entry].value;
            if (nodes_[id].kind==NodeKind::table && nodes_[id].table_origin!=TableOrigin::inline_table)
                current=id;
            else if (nodes_[id].kind==NodeKind::array && nodes_[id].array_origin==ArrayOrigin::array_of_tables &&
                     nodes_[id].last_child!=no_node)
                current=entries_[nodes_[id].last_child].value;
            else return {no_node,conflict(ParseError::table_conflict,part.span.begin,nodes_[id].span.begin)};
        }
    }
    const auto& last=path.back();
    const auto f=find(current,bytes(last.text));
    if (f.limit) return {no_node,issue(ParseError::resource_limit,last.span.begin)};
    if (!array) {
        if (f.entry!=no_node) {
            const auto id=entries_[f.entry].value;
            if (nodes_[id].kind!=NodeKind::table || nodes_[id].table_origin!=TableOrigin::implicit_header)
                return {no_node,conflict(ParseError::table_conflict,last.span.begin,nodes_[id].span.begin)};
            nodes_[id].table_origin=TableOrigin::explicit_header;
            nodes_[id].span=span;
            return {id,{}};
        }
        const auto id=add(NodeKind::table,span);
        if (id==no_node) return {no_node,issue(ParseError::resource_limit,last.span.begin)};
        nodes_[id].table_origin=TableOrigin::explicit_header;
        const auto r=insert(current,bytes(last.text),last.span,id);
        if (r.code!=ParseError::none) return {no_node,r};
        return {id,{}};
    }
    NodeId array_id=no_node;
    if (f.entry==no_node) {
        array_id=add(NodeKind::array,span);
        if (array_id==no_node) return {no_node,issue(ParseError::resource_limit,last.span.begin)};
        nodes_[array_id].array_origin=ArrayOrigin::array_of_tables;
        const auto r=insert(current,bytes(last.text),last.span,array_id);
        if (r.code!=ParseError::none) return {no_node,r};
    } else {
        array_id=entries_[f.entry].value;
        if (nodes_[array_id].kind!=NodeKind::array || nodes_[array_id].array_origin!=ArrayOrigin::array_of_tables)
            return {no_node,conflict(ParseError::table_conflict,last.span.begin,nodes_[array_id].span.begin)};
    }
    const auto id=add(NodeKind::table,span);
    if (id==no_node) return {no_node,issue(ParseError::resource_limit,last.span.begin)};
    nodes_[id].table_origin=TableOrigin::aot_element;
    if (!append_array(array_id,id)) return {no_node,issue(ParseError::resource_limit,last.span.begin)};
    return {id,{}};
}
} // namespace cx::toml_native
