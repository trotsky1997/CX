#include "document_outline.hpp"

#include <utility>

namespace cx::gpui {
namespace {

// TextDocument contains UTF-8. An offset is a boundary if it is at the end
// or does not point into a continuation byte.
bool byte_boundary(const std::string& text, std::size_t offset) noexcept {
    return offset == text.size() ||
           (offset < text.size() &&
            (static_cast<unsigned char>(text[offset]) & 0xC0U) != 0x80U);
}

constexpr TreeNodeId outline_root = 1;

TreeNodeId node_id(std::size_t index) noexcept {
    return static_cast<TreeNodeId>(index) + 2;
}

} // namespace

DocumentOutline::DocumentOutline(const DocumentWorkspace& workspace)
    : workspace_(&workspace) {}

std::expected<void, DocumentOutlineFailure>
DocumentOutline::replace(DocumentId document, std::uint64_t version,
                         std::span<const DocumentOutlineRecord> records) {
    const auto* text = workspace_->document(document);
    if (!workspace_->is_open(document) || !text)
        return std::unexpected(DocumentOutlineFailure{DocumentOutlineError::document_not_open, {}});
    if (text->version() != version)
        return std::unexpected(DocumentOutlineFailure{DocumentOutlineError::stale_version, {}});
    if (records.size() >= tree_.maximum_count())
        return std::unexpected(DocumentOutlineFailure{DocumentOutlineError::capacity_exceeded, {}});

    std::unordered_map<OutlineId, std::size_t> index;
    index.reserve(records.size());
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto& item = records[i];
        if (item.id == 0)
            return std::unexpected(DocumentOutlineFailure{DocumentOutlineError::invalid_id, i});
        if (!index.emplace(item.id, i).second)
            return std::unexpected(DocumentOutlineFailure{DocumentOutlineError::duplicate_id, i});
        if (item.begin > item.end || item.end > text->text().size())
            return std::unexpected(DocumentOutlineFailure{DocumentOutlineError::invalid_range, i});
        if (!byte_boundary(text->text(), item.begin) || !byte_boundary(text->text(), item.end))
            return std::unexpected(DocumentOutlineFailure{DocumentOutlineError::invalid_boundary, i});
    }

    // Build adjacency in input order, including all top-level symbols under
    // the synthetic root. Parent IDs need not precede their children.
    std::vector<std::vector<std::size_t>> children(records.size());
    std::vector<std::size_t> roots;
    for (std::size_t i = 0; i < records.size(); ++i) {
        if (records[i].parent == 0) {
            roots.push_back(i);
        } else {
            const auto parent = index.find(records[i].parent);
            if (parent == index.end())
                return std::unexpected(DocumentOutlineFailure{DocumentOutlineError::missing_parent, i});
            children[parent->second].push_back(i);
        }
    }

    // A unique parent per symbol means every node reachable from a root is
    // acyclic. Unreachable nodes belong to, or descend from, a parent cycle.
    std::vector<std::size_t> order;
    order.reserve(records.size());
    std::vector<std::size_t> stack(roots.rbegin(), roots.rend());
    while (!stack.empty()) {
        const auto i = stack.back();
        stack.pop_back();
        order.push_back(i);
        for (auto it = children[i].rbegin(); it != children[i].rend(); ++it)
            stack.push_back(*it);
    }
    if (order.size() != records.size()) {
        // Identify a member of a cycle by following parents from an unvisited
        // node until a repeated index is encountered.
        std::vector<bool> visited(records.size(), false);
        for (const auto i : order) visited[i] = true;
        std::size_t i = 0;
        while (visited[i]) ++i;
        while (!visited[i]) {
            visited[i] = true;
            i = index.at(records[i].parent);
        }
        return std::unexpected(DocumentOutlineFailure{DocumentOutlineError::parent_cycle, i});
    }

    TreeModel next(tree_.maximum_count());
    if (!next.add(outline_root, 0, "Outline"))
        return std::unexpected(DocumentOutlineFailure{DocumentOutlineError::capacity_exceeded, {}});
    for (const auto i : order) {
        const auto& item = records[i];
        const auto parent = item.parent == 0 ? outline_root : node_id(index.at(item.parent));
        if (!next.add(node_id(i), parent, item.label))
            return std::unexpected(DocumentOutlineFailure{DocumentOutlineError::capacity_exceeded, i});
    }

    std::vector<DocumentOutlineRecord> next_records(records.begin(), records.end());
    tree_ = std::move(next);
    records_.swap(next_records);
    index_.swap(index);
    document_ = document;
    version_ = version;
    root_id_ = outline_root;
    return {};
}

void DocumentOutline::clear() {
    tree_ = TreeModel(tree_.maximum_count());
    records_.clear();
    index_.clear();
    document_ = 0;
    version_ = 0;
    root_id_ = 0;
}

DocumentOutlineStatus DocumentOutline::status() const noexcept {
    if (root_id_ == 0) return DocumentOutlineStatus::empty;
    const auto* text = workspace_->document(document_);
    if (!workspace_->is_open(document_) || !text) return DocumentOutlineStatus::document_closed;
    return text->version() == version_ ? DocumentOutlineStatus::current : DocumentOutlineStatus::stale;
}

std::optional<TreeNodeId> DocumentOutline::tree_id(OutlineId id) const noexcept {
    const auto it = index_.find(id);
    if (it == index_.end()) return std::nullopt;
    const auto result = node_id(it->second);
    if (!tree_.contains(result)) return std::nullopt;
    return result;
}

std::optional<OutlineId> DocumentOutline::source_id(TreeNodeId id) const noexcept {
    if (id < 2 || id - 2 >= records_.size() || !tree_.contains(id)) return std::nullopt;
    return records_[static_cast<std::size_t>(id - 2)].id;
}

const DocumentOutlineRecord* DocumentOutline::record(OutlineId id) const noexcept {
    const auto it = index_.find(id);
    return it == index_.end() ? nullptr : &records_[it->second];
}

const DocumentOutlineRecord* DocumentOutline::selected_record() const noexcept {
    const auto selection = tree_.selection();
    if (!selection) return nullptr;
    const auto id = source_id(*selection);
    return id ? record(*id) : nullptr;
}

bool DocumentOutline::select(OutlineId id) {
    if (status() != DocumentOutlineStatus::current) return false;
    const auto target = tree_id(id);
    if (!target) return false;
    const auto* item = record(id);
    if (!item) return false;
    if (!tree_.expand(root_id_)) return false;
    auto parent = item->parent;
    while (parent != 0) {
        const auto parent_node = tree_id(parent);
        const auto* parent_record = record(parent);
        if (!parent_node || !parent_record || !tree_.expand(*parent_node)) return false;
        parent = parent_record->parent;
    }
    return tree_.select(*target);
}

} // namespace cx::gpui
