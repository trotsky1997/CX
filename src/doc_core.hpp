// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "doc_reference.hpp"
#include "manifest.hpp"

namespace cx::reference::core {
// Maintained summaries, tied to the actual source bytes. Signatures and positions
// always come from the existing lexical declaration reader, never this table.
// This small catalogue is compiled into CX. Headers ship through the existing
// Application Core support/ inventory; no compiler, download or extra data pack.
struct Entry {
    const char *name, *header, *sha256, *available_since, *summary;
};
inline constexpr Entry entries[] = {
    {"cx::TextView", "text.hpp", "d2a2e1555bc58fa420e04a7f2b5fd9a0773a2d50fcaa6588140c6261b24f8a90", "0.2.0", "A non-owning, checked UTF-8 view. The backing bytes must remain alive and unmodified; construction validates Unicode scalar UTF-8 without allocating."},
    {"cx::TextView::check", "text.hpp", "d2a2e1555bc58fa420e04a7f2b5fd9a0773a2d50fcaa6588140c6261b24f8a90", "0.2.0", "Validate borrowed UTF-8 and return Result<TextView, TextError>. An invalid sequence reports its first invalid byte offset; temporary owning strings and nullptr are rejected by deleted overloads."},
    {"cx::TextView::slice_bytes", "text.hpp", "d2a2e1555bc58fa420e04a7f2b5fd9a0773a2d50fcaa6588140c6261b24f8a90", "0.2.0", "Return a checked borrowed slice by byte offset and count. Reject negative/out-of-range values, overflow and boundaries inside a UTF-8 code point; empty slices at valid boundaries are allowed."},
    {"cx::Buffer", "buffer.hpp", "9a840d3c975c5ef5a9b3d06609b121792aee0b5424bec568b04a4b582ffcc91b", "unreleased", "An owning byte buffer using the standard allocator. Copy ownership explicitly with clone(); bytes() borrows only from lvalues. Resizing/reserving may invalidate borrowed views; allocation failures follow the standard container."},
    {"cx::Error::format_into", "result.hpp", "642a09a81cdc53ad5b041494c9d33f9af1b9448109f2d290c8767663d6cd4177", "0.2.0", "Write the stable ASCII error code and optional [operation] into a caller-owned span, without allocation or an implicit NUL. Return FormatResult{written, required}; required excludes NUL and written < required indicates truncation. constexpr and noexcept."},
    {"cx::Text", "owned_text.hpp", "949a2119dd96a445e6654821ada538414a4244dd23e65436957a120e7ce02ba4", "unreleased", "An owning validated UTF-8 value. Checked factories preserve exact valid bytes, including NUL; copies own their storage and moves leave a valid empty source. Standard string allocation failures propagate."},
    {"cx::Text::from_utf8", "owned_text.hpp", "949a2119dd96a445e6654821ada538414a4244dd23e65436957a120e7ce02ba4", "unreleased", "Validate borrowed bytes or a string_view before allocating owned UTF-8 storage. Return Result<Text, TextError> on validation; this is not a noexcept allocation API and nullptr is deleted."},
    {"cx::Text::utf8", "owned_text.hpp", "949a2119dd96a445e6654821ada538414a4244dd23e65436957a120e7ce02ba4", "unreleased", "Borrow the owned UTF-8 string_view from an lvalue Text only. Rvalue overloads are deleted; keep the owner alive and do not invalidate its storage while using the view."},
};

inline void annotate(Index &index) {
    for (auto &item : index.results) {
        if (text(item, "source") != "declaration" && text(item, "source") != "comment")
            continue;
        for (const auto &entry : entries) {
            if (text(item, "qualified") != entry.name || item.at("sources").empty() ||
                text(item.at("sources").front(), "sha256") != entry.sha256)
                continue;
            auto source = index.root / path(text(item, "file"));
            string version = "development", version_source = "source-header";
            // A versioned package declares its version; this is provenance from
            // its manifest, not a claim that an arbitrary registry was verified.
            auto package = source.parent_path().parent_path().parent_path().parent_path();
            auto manifest = package / "cx.toml";
            std::error_code ec;
            if (source.parent_path().parent_path().parent_path().filename() == "src" &&
                fs::is_regular_file(manifest, ec) && !fs::is_symlink(manifest, ec) &&
                fs::file_size(manifest, ec) <= 65536 && !ec) {
                try {
                    auto doc = parse_toml(read(manifest), u8(manifest));
                    if (doc.contains("package") && doc.at("package").is_object() &&
                        text(doc.at("package"), "name") == "cxcore" &&
                        !text(doc.at("package"), "version").empty()) {
                        version = text(doc.at("package"), "version");
                        version_source = u8(manifest);
                    }
                } catch (const std::exception &) {
                    version = "unversioned-source";
                    version_source = "unreadable-package-manifest";
                }
            }
            item["coreReference"] = {
                {"catalog", "cx-core-reference/1"}, {"package", "cxcore"},
                {"version", version}, {"versionSource", version_source},
                {"availableSince", entry.available_since},
                {"header", string("<cx/core/") + entry.header + ">"},
                {"headerSha256", entry.sha256}, {"summary", entry.summary},
                {"summaryOrigin", "maintained-source-catalog"},
                {"signatureOrigin", "lexical-source"}};
            if (text(item, "documentation").empty()) {
                item["documentation"] = entry.summary;
                item["documentationSource"] = "maintained-source-catalog";
            }
        }
    }
}

inline void bundled(Index &index, const Options &opt) {
    if (!index.request.input.empty() || !index.request.api.empty() || !opt.selector.empty() ||
        (!index.accepts("declaration") && !index.accepts("comment")))
        return;
    // An explicitly selected source remains authoritative. Within a project,
    // prefer its actual declarations/API over a shipped fallback. A Markdown
    // mention may supplement, but must not hide the real declaration.
    for (const auto &item : index.results)
        if (text(item, "source") != "markdown")
            return;
    std::set<string> headers;
    for (const auto &entry : entries)
        if (index.query.matches(entry.name))
            headers.insert(entry.header);
    auto support = this_exe().parent_path().parent_path() / "support";
    size_t files = 0;
    for (const auto &header : headers) {
        auto file = support;
        std::error_code ec;
        bool linked = false;
        for (const auto &part : {string("cx"), string("core"), header}) {
            file /= path(part);
            if (fs::is_symlink(file, ec) || ec) {
                linked = true;
                break;
            }
        }
        if (linked || fs::is_symlink(support, ec) ||
            !fs::is_regular_file(file, ec) || fs::file_size(file, ec) > 4u * 1024 * 1024 || ec)
            continue;
        auto body = read(file);
        if (body.contains('\0'))
            continue;
        index.scanned_digest = hash(body);
        declarations(index, u8(file), body);
        ++files;
    }
    if (!headers.empty())
        index.stats["coreReference"] = {{"catalog", "cx-core-reference/1"},
                                        {"support", u8(support)}, {"files", files},
                                        {"signatureAnalysis", "lexical-source"}};
}
} // namespace cx::reference::core
