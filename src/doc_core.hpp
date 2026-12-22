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
    {"cx::Buffer", "buffer.hpp", "9a840d3c975c5ef5a9b3d06609b121792aee0b5424bec568b04a4b582ffcc91b", "0.3.0", "An owning byte buffer using the standard allocator. Copy ownership explicitly with clone(); bytes() borrows only from lvalues. Resizing/reserving may invalidate borrowed views; allocation failures follow the standard container."},
    {"cx::Error::format_into", "result.hpp", "642a09a81cdc53ad5b041494c9d33f9af1b9448109f2d290c8767663d6cd4177", "0.2.0", "Write the stable ASCII error code and optional [operation] into a caller-owned span, without allocation or an implicit NUL. Return FormatResult{written, required}; required excludes NUL and written < required indicates truncation. constexpr and noexcept."},
    {"cx::Text", "owned_text.hpp", "949a2119dd96a445e6654821ada538414a4244dd23e65436957a120e7ce02ba4", "0.3.0", "An owning validated UTF-8 value. Checked factories preserve exact valid bytes, including NUL; copies own their storage and moves leave a valid empty source. Standard string allocation failures propagate."},
    {"cx::Text::from_utf8", "owned_text.hpp", "949a2119dd96a445e6654821ada538414a4244dd23e65436957a120e7ce02ba4", "0.3.0", "Validate borrowed bytes or a string_view before allocating owned UTF-8 storage. Return Result<Text, TextError> on validation; this is not a noexcept allocation API and nullptr is deleted."},
    {"cx::Text::utf8", "owned_text.hpp", "949a2119dd96a445e6654821ada538414a4244dd23e65436957a120e7ce02ba4", "0.3.0", "Borrow the owned UTF-8 string_view from an lvalue Text only. Rvalue overloads are deleted; keep the owner alive and do not invalidate its storage while using the view."},
    {"cx::Path", "path.hpp", "051410ca473f80d4707df080305eb63c33e4ca5adbd47b94576847350a82867e", "0.4.0", "Own a native filesystem path without embedded NUL. Native byte/UTF-16 spelling is preserved; lexical operations do not resolve links or prove directory containment."},
    {"cx::Path::from_utf8", "path.hpp", "051410ca473f80d4707df080305eb63c33e4ca5adbd47b94576847350a82867e", "0.4.0", "Validate NUL-free Unicode scalar UTF-8, then convert without using the current locale. Errors own an encoding or NUL offset; standard allocation failures propagate."},
    {"cx::Path::to_text", "path.hpp", "051410ca473f80d4707df080305eb63c33e4ca5adbd47b94576847350a82867e", "0.4.0", "Produce owning UTF-8 Text without replacement. Reject non-UTF-8 POSIX byte names and ill-formed Windows UTF-16 instead of losing their original spelling."},
    {"cx::Path::join", "path.hpp", "051410ca473f80d4707df080305eb63c33e4ca5adbd47b94576847350a82867e", "0.4.0", "Join a relative native path lexically. Reject a rooted or drive-relative right operand; preserve dot-dot segments and make no filesystem containment claim."},
    {"cx::io::Read", "stream.hpp", "96893b119358156b6cc0645b42abfe01b0fec03d6cde8fc6fe2f38011b0ca990", "0.4.0", "A read result with initialized prefix count and an explicit EOF flag. A final nonempty block may also carry EOF."},
    {"cx::io::read_exact", "stream.hpp", "96893b119358156b6cc0645b42abfe01b0fec03d6cde8fc6fe2f38011b0ca990", "0.4.0", "Fill the requested mutable byte span through short reads. Preserve confirmed progress and endpoint cause on failure; distinguish early EOF, no progress and invalid counts. An empty request never calls the endpoint."},
    {"cx::io::write_all", "stream.hpp", "96893b119358156b6cc0645b42abfe01b0fec03d6cde8fc6fe2f38011b0ca990", "0.4.0", "Write the complete byte span through short writes. Preserve confirmed progress and endpoint cause; return zero-progress or invalid-count failures without busy retry. The endpoint error contract reports zero new progress for that call."},
    {"cx::io::SpanReader", "memory_stream.hpp", "504d2394124fb139d83447fd8e12465a543f5b0d3c64bc563b89eb3b6a1742ae", "0.4.0", "A synchronous borrowing reader over Bytes, with cursor, remaining count and explicit EOF. It allocates no storage and requires the backing owner to outlive its use."},
    {"cx::io::SpanWriter", "memory_stream.hpp", "504d2394124fb139d83447fd8e12465a543f5b0d3c64bc563b89eb3b6a1742ae", "0.4.0", "A synchronous borrowing writer over MutableBytes. Accept a bounded prefix, report no_space once full, and expose cursor and remaining capacity without allocating storage."},
    {"cx::io::transfer", "transfer.hpp", "836328aeec2ba48ba3968c653b62d48621e7c4363c9bd035e4c329440a3da449", "0.4.0", "Copy through caller-owned scratch to EOF, a limit or an exact length. Return consumed and accepted counts, completion or typed causes, and the pending tail on failure. No close, flush, hidden buffer allocation or automatic resume."},
    {"cx::StaticVec", "static_vec.hpp", "0732768013a1b6cd3fce7f3fc379f4ec5e16642fe6cdaec8ba03fea9016a37b4", "0.5.0", "A fixed-capacity vector with inline optional slots. No container storage allocation or contiguous span is promised; elements may allocate. Checked borrows must end before invalidating a slot."},
    {"cx::StaticVec::try_push", "static_vec.hpp", "0732768013a1b6cd3fce7f3fc379f4ec5e16642fe6cdaec8ba03fea9016a37b4", "0.5.0", "Append after checking capacity, before forwarding the source. Return StaticVecError::full without moving the source when full; commit size only after construction succeeds. Element construction may throw."},
    {"cx::StaticVec::try_at", "static_vec.hpp", "0732768013a1b6cd3fce7f3fc379f4ec5e16642fe6cdaec8ba03fea9016a37b4", "0.5.0", "Borrow a checked element from an lvalue container through a reference_wrapper. Report out_of_range and reject rvalue borrows. End the borrow before pop, clear, assignment, move or destruction invalidates its slot."},
    {"cx::StaticVec::try_pop", "static_vec.hpp", "0732768013a1b6cd3fce7f3fc379f4ec5e16642fe6cdaec8ba03fea9016a37b4", "0.5.0", "Remove and return the last element as an owning optional, or nullopt when empty. Requires nonthrowing move construction so removing the element cannot lose it to an exception."},
    {"cx::Ring", "ring.hpp", "1859d4e11fdd1d4ba2b6c31ec7b7cff65f8075386d980d48c959846e44728b50", "0.5.0", "A fixed-capacity, single-threaded FIFO using inline optional slots and a wrapped head cursor. No container storage allocation, contiguous span, atomics or concurrency guarantee; elements may allocate."},
    {"cx::Ring::try_push", "ring.hpp", "1859d4e11fdd1d4ba2b6c31ec7b7cff65f8075386d980d48c959846e44728b50", "0.5.0", "Append at the wrapped FIFO tail after checking capacity. A full ring returns RingError::full before forwarding the source and never overwrites an unread element; size commits after successful construction."},
    {"cx::Ring::try_front", "ring.hpp", "1859d4e11fdd1d4ba2b6c31ec7b7cff65f8075386d980d48c959846e44728b50", "0.5.0", "Borrow the oldest FIFO element from an lvalue ring through a reference_wrapper, or report RingError::empty. Mutable and const overloads are written in the header; rvalue borrows are deleted. End the borrow before mutation or slot reuse."},
    {"cx::Ring::try_pop", "ring.hpp", "1859d4e11fdd1d4ba2b6c31ec7b7cff65f8075386d980d48c959846e44728b50", "0.5.0", "Remove and return the oldest FIFO element as an owning optional, or nullopt when empty. Advance the wrapped head and preserve FIFO order; requires nonthrowing move construction."},
    {"cx::error_code", "static_vec.hpp", "0732768013a1b6cd3fce7f3fc379f4ec5e16642fe6cdaec8ba03fea9016a37b4", "0.5.0", "This written overload accepts StaticVecError and returns its stable ASCII code: cx.core.full, cx.core.out_of_range, or the unknown fallback. The source catalogue does not perform C++ overload resolution."},
    {"cx::error_code", "ring.hpp", "1859d4e11fdd1d4ba2b6c31ec7b7cff65f8075386d980d48c959846e44728b50", "0.5.0", "This written overload accepts RingError and returns its stable ASCII code: cx.core.full, cx.core.empty, or the unknown fallback. It is distinct from io::error_code; the catalogue does not perform C++ overload resolution."},
    // Additional 0.6 header snapshots; earlier release records above stay intact.
    {"cx::TextView", "text.hpp", "c67b7a723b3d1cbf2e6e5b6577b26b5df44af671e557dcbb3a859a0262b14db9", "0.2.0", "A non-owning, checked UTF-8 view. The backing bytes must remain alive and unmodified; construction validates Unicode scalar UTF-8 without allocating."},
    {"cx::TextView::check", "text.hpp", "c67b7a723b3d1cbf2e6e5b6577b26b5df44af671e557dcbb3a859a0262b14db9", "0.2.0", "Validate borrowed UTF-8 and return Result<TextView, TextError>. An invalid sequence reports its first invalid byte offset; temporary owning strings and nullptr are rejected by deleted overloads. Since 0.6, direct lvalue char arrays use their full bound minus only one final NUL; rvalue arrays are deleted."},
    {"cx::TextView::slice_bytes", "text.hpp", "c67b7a723b3d1cbf2e6e5b6577b26b5df44af671e557dcbb3a859a0262b14db9", "0.2.0", "Return a checked borrowed slice by byte offset and count. Reject negative/out-of-range values, overflow and boundaries inside a UTF-8 code point; empty slices at valid boundaries are allowed."},
    {"cx::Text", "owned_text.hpp", "807f7d52fa7883104955f3e901e834b2a06cae923505437a09013992da747ea4", "0.3.0", "An owning validated UTF-8 value. Checked factories preserve exact valid bytes, including NUL; copies own their storage and moves leave a valid empty source. Standard string allocation failures propagate."},
    {"cx::Text::from_utf8", "owned_text.hpp", "807f7d52fa7883104955f3e901e834b2a06cae923505437a09013992da747ea4", "0.3.0", "Validate borrowed bytes or a string_view before allocating owned UTF-8 storage. Return Result<Text, TextError> on validation; this is not a noexcept allocation API and nullptr is deleted. Since 0.6, direct char arrays preserve interior NUL and copy their bounded bytes, stripping at most one final terminator."},
    {"cx::Text::utf8", "owned_text.hpp", "807f7d52fa7883104955f3e901e834b2a06cae923505437a09013992da747ea4", "0.3.0", "Borrow the owned UTF-8 string_view from an lvalue Text only. Rvalue overloads are deleted; keep the owner alive and do not invalidate its storage while using the view."},
    {"cx::Path", "path.hpp", "2f820b6826e7563b2fb7df6ad3ed26684d2b099041b2b4437326a1893bb608de", "0.4.0", "Own a native filesystem path without embedded NUL. Native byte/UTF-16 spelling is preserved; lexical operations do not resolve links or prove directory containment."},
    {"cx::Path::from_utf8", "path.hpp", "2f820b6826e7563b2fb7df6ad3ed26684d2b099041b2b4437326a1893bb608de", "0.4.0", "Validate NUL-free Unicode scalar UTF-8, then convert without using the current locale. Errors own an encoding or NUL offset; standard allocation failures propagate. Since 0.6, direct char arrays retain interior NUL for precise rejection and use all N bytes when not terminated."},
    {"cx::Path::to_text", "path.hpp", "2f820b6826e7563b2fb7df6ad3ed26684d2b099041b2b4437326a1893bb608de", "0.4.0", "Produce owning UTF-8 Text without replacement. Reject non-UTF-8 POSIX byte names and ill-formed Windows UTF-16 instead of losing their original spelling."},
    {"cx::Path::join", "path.hpp", "2f820b6826e7563b2fb7df6ad3ed26684d2b099041b2b4437326a1893bb608de", "0.4.0", "Join a relative native path lexically. Reject a rooted or drive-relative right operand; preserve dot-dot segments and make no filesystem containment claim."},
    // New 0.7 whole-stream reader header snapshot; earlier records remain unchanged.
    {"cx::io::default_read_max_bytes", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "The default inclusive whole-stream byte limit is 16 MiB. Reaching this limit without EOF permits at most one additional consumed probe byte; that byte is not appended to the result."},
    {"cx::io::ReadOptions", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "Options for bounded whole-stream collection. max_bytes defaults to default_read_max_bytes and success requires EOF within that inclusive limit. A zero limit still needs nonempty caller-owned scratch and may perform one one-byte EOF probe."},
    {"cx::io::ReadOptions::max_bytes", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "Inclusive maximum number of bytes in the owning result, defaulting to 16 MiB. The reader can consume one extra overflow-probe byte; no byte is appended beyond this limit."},
    {"cx::io::ReadFailure", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "Typed whole-stream failure reasons: empty_scratch, limit_exceeded, no_progress, reader_error, invalid_count and invalid_utf8. error_code(ReadFailure) supplies stable ASCII codes; invalid_utf8 uses cx.text.invalid_utf8."},
    {"cx::io::ReadError", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "A typed whole-stream error owning its failure reason, consumed count, optional endpoint cause, progressKnown flag and optional UTF-8 offset. It contains no input bytes or resumable token; collected owning bytes are discarded on failure."},
    {"cx::io::ReadError::reason", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "The ReadFailure category for this whole-stream error. code() maps it to a stable ASCII diagnostic without echoing input bytes."},
    {"cx::io::ReadError::consumed", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "Confirmed source bytes consumed, or a previously confirmed lower bound when progressKnown is false. A successful overflow probe counts its extra byte when representable. This diagnostic count is not a resumable token."},
    {"cx::io::ReadError::cause", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "Optional original endpoint error E for reader_error. Endpoint failure is propagated immediately under the existing zero-new-progress-on-error contract; it is not retried."},
    {"cx::io::ReadError::progressKnown", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "Whether consumed is confirmed progress rather than only a lower bound. False for invalid_count or when adding the overflow-probe byte would exceed size_t; the error does not grant permission to resume automatically."},
    {"cx::io::ReadError::utf8Offset", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "Optional exact byte offset in the complete collected stream for invalid_utf8. Validation occurs at EOF after bounded collection, preserving chunk-split UTF-8 and embedded NUL; input bytes are not replaced or returned on failure."},
    {"cx::io::read_bytes", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "Collect synchronous read_some results into an owning Buffer, succeeding only at EOF within max_bytes. Caller-owned scratch must be nonempty, including at a zero limit. At most one extra overflow-probe byte is consumed. Preserve typed progress/cause failures; no close, flush, busy retry or hidden scratch allocation. Standard allocation failures propagate."},
    {"cx::io::read_text", "read.hpp", "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2", "0.7.0", "Collect bounded bytes through read_bytes, then validate strict Unicode scalar UTF-8 once at EOF into owning Text. Preserve embedded NUL and sequences split across chunks; invalid/truncated input reports invalid_utf8 with its exact stream byte offset and no replacement. Standard allocation failures propagate."},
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
