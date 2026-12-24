// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/watch_changes.hpp>

#include <cassert>
#include <memory>
#include <utility>
#include <vector>

namespace {
using namespace cx;
using namespace cx::fs;

Path path(const char *text) {
    auto result = Path::from_utf8(std::string_view(text));
    assert(result);
    return std::move(*result);
}

class ScriptedSource final : public ChangeSource {
  public:
    std::vector<std::vector<ChangeEvent>> script;
    std::size_t calls = 0;
    std::vector<ChangeEvent> poll(std::stop_token) override {
        if (calls >= script.size()) return {};
        return std::move(script[calls++]);
    }
};

ChangeEvent event(ChangeKind kind, const char *name) {
    return {kind, path(name), {}, {}};
}

ChangeEvent rename_event(const char *from, const char *to) {
    return {ChangeKind::renamed, path(to), path(from), {}};
}

void coalesces_and_owns_paths() {
    auto source = std::make_unique<ScriptedSource>();
    source->script.push_back({event(ChangeKind::created, "a"),
                              event(ChangeKind::modified, "a"), rename_event("a", "b"),
                              event(ChangeKind::created, "temporary"),
                              event(ChangeKind::removed, "temporary")});
    ChangeConsumer consumer(std::move(source));
    assert(consumer.collect() == CollectStatus::collected);
    auto batch = consumer.take();
    assert(!batch.rescan_required && batch.changes.size() == 1);
    assert(!batch.changes[0].before && batch.changes[0].after);
    assert(batch.changes[0].after->path == path("b"));
    assert(batch.changes[0].after->version == 3);
    assert(consumer.take().changes.empty());
}

void preserves_rename_history() {
    auto source = std::make_unique<ScriptedSource>();
    source->script.push_back({event(ChangeKind::modified, "a"), rename_event("a", "b")});
    source->script.push_back({rename_event("b", "c"), event(ChangeKind::modified, "c")});
    ChangeConsumer consumer(std::move(source));
    assert(consumer.collect() == CollectStatus::collected);
    assert(consumer.collect() == CollectStatus::collected);
    auto batch = consumer.take();
    assert(batch.changes.size() == 1);
    const auto &change = batch.changes[0];
    assert(change.before && change.after);
    assert(change.before->path == path("a") && change.before->version == 1);
    assert(change.after->path == path("c") && change.after->version == 4);
}

void replacement_and_removal() {
    auto source = std::make_unique<ScriptedSource>();
    source->script.push_back({event(ChangeKind::removed, "a"), event(ChangeKind::created, "a"),
                              event(ChangeKind::modified, "b"), event(ChangeKind::removed, "b")});
    ChangeConsumer consumer(std::move(source));
    assert(consumer.collect() == CollectStatus::collected);
    auto batch = consumer.take();
    assert(batch.changes.size() == 2);
    assert(batch.changes[0].before && batch.changes[0].after);
    assert(batch.changes[0].after->version > batch.changes[0].before->version);
    assert(batch.changes[1].before && !batch.changes[1].after);
}

void overflow_latches_until_acknowledged() {
    auto source = std::make_unique<ScriptedSource>();
    auto *script = source.get();
    source->script.push_back({event(ChangeKind::created, "a"), event(ChangeKind::created, "b")});
    source->script.push_back({event(ChangeKind::modified, "c")});
    ChangeConsumer consumer(std::move(source), 1);
    assert(consumer.collect() == CollectStatus::rescan_required);
    auto batch = consumer.take();
    assert(batch.rescan_required && batch.changes.empty());
    assert(consumer.collect() == CollectStatus::rescan_required && script->calls == 1);
    consumer.acknowledge_rescan();
    assert(consumer.collect() == CollectStatus::collected);
    assert(consumer.take().changes.size() == 1);
}

void source_errors_and_ambiguous_renames() {
    auto source = std::make_unique<ScriptedSource>();
    source->script.push_back({{ChangeKind::overflow, {}, {},
                               WatchError{WatchErrorCode::status_unknown, WatchOperation::poll}}});
    source->script.push_back({event(ChangeKind::created, "a"), event(ChangeKind::created, "b"),
                              rename_event("a", "b")});
    ChangeConsumer consumer(std::move(source));
    assert(consumer.collect() == CollectStatus::rescan_required);
    auto batch = consumer.take();
    assert(batch.error && batch.error->code_id() == WatchErrorCode::status_unknown);
    consumer.acknowledge_rescan();
    assert(consumer.collect() == CollectStatus::rescan_required);
    assert(consumer.take().changes.empty());
}

void cancellation_and_deadline_do_not_poll() {
    auto source = std::make_unique<ScriptedSource>();
    auto *script = source.get();
    ChangeConsumer consumer(std::move(source));
    async::StopSource stop;
    stop.request_stop();
    assert(consumer.collect({stop.token(), {}}) == CollectStatus::cancelled);
    assert(consumer.collect({{}, async::Deadline::at(async::Deadline::clock::time_point::min())})
           == CollectStatus::deadline);
    assert(script->calls == 0);
}
} // namespace

int main() {
    coalesces_and_owns_paths();
    preserves_rename_history();
    replacement_and_removal();
    overflow_latches_until_acknowledged();
    source_errors_and_ambiguous_renames();
    cancellation_and_deadline_do_not_poll();
}
