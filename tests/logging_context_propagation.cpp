// SPDX-License-Identifier: Apache-2.0
#include "cx/logging/context_propagation.hpp"

#include <cassert>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace cx::logging;

Field field(std::string name, std::string value) {
    return Field{std::move(name), std::move(value)};
}

void scoped_install_and_restore() {
    assert(ScopedContextPropagation::current() == nullptr);

    ContextSnapshot outer("request");
    const std::vector<Field> outer_fields{field("request_id", "r-1"), field("tenant", "acme")};
    auto outer_with_fields = outer.with_fields(outer_fields);
    assert(outer_with_fields);

    {
        ScopedContextPropagation outer_scope(*outer_with_fields);
        const auto* active = ScopedContextPropagation::current();
        assert(active != nullptr);
        assert(active->category() == "request");
        assert(active->fields().size() == 2);
        assert(active->fields()[0].name == "request_id");
        assert(active->fields()[0].value == "r-1");

        ContextSnapshot inner("job");
        const std::vector<Field> inner_fields{field("job_id", "j-7")};
        auto inner_with_fields = inner.with_fields(inner_fields);
        assert(inner_with_fields);
        {
            ScopedContextPropagation inner_scope(*inner_with_fields);
            const auto* nested = ScopedContextPropagation::current();
            assert(nested != nullptr);
            assert(nested->category() == "job");
            assert(nested->fields().size() == 1);
            assert(nested->fields()[0].value == "j-7");
        }

        // Destruction of the nested scope restores the outer snapshot intact.
        active = ScopedContextPropagation::current();
        assert(active != nullptr);
        assert(active->category() == "request");
        assert(active->fields().size() == 2);
        assert(active->fields()[1].name == "tenant");
        assert(active->fields()[1].value == "acme");
    }

    assert(ScopedContextPropagation::current() == nullptr);
}

void capture_owns_context_for_worker() {
    ContextSnapshot source("request");
    const std::vector<Field> fields{field("request_id", "r-2"), field("region", "sg")};
    auto populated = source.with_fields(fields);
    assert(populated);

    std::optional<ContextSnapshot> transferred;
    {
        ScopedContextPropagation scope(*populated);
        transferred = ScopedContextPropagation::capture();
    }
    assert(transferred);
    assert(ScopedContextPropagation::current() == nullptr);

    bool worker_saw_transferred_context = false;
    std::thread worker([snapshot = *transferred, &worker_saw_transferred_context]() mutable {
        // The worker installs its own copy. Its slot is independent of the
        // submitting thread's slot and is restored when the scope ends.
        assert(ScopedContextPropagation::current() == nullptr);
        {
            ScopedContextPropagation scope(std::move(snapshot));
            const auto* active = ScopedContextPropagation::current();
            assert(active != nullptr);
            assert(active->category() == "request");
            assert(active->fields().size() == 2);
            assert(active->fields()[0].name == "request_id");
            assert(active->fields()[0].value == "r-2");
            assert(active->fields()[1].value == "sg");
            worker_saw_transferred_context = true;
        }
        assert(ScopedContextPropagation::current() == nullptr);
    });
    worker.join();
    assert(worker_saw_transferred_context);
}

void snapshot_fields_overlay_and_bind_to_logger() {
    ContextSnapshot base("service");
    const std::vector<Field> initial{field("request_id", "old"), field("tenant", "acme")};
    auto with_initial = base.with_fields(initial);
    assert(with_initial);
    const std::vector<Field> override_fields{field("request_id", "new"), field("operation", "save")};
    auto merged = with_initial->with_fields(override_fields);
    assert(merged);
    assert(merged->fields().size() == 3);
    assert(merged->fields()[0].name == "request_id");
    assert(merged->fields()[0].value == "new");
    assert(merged->fields()[1].name == "tenant");
    assert(merged->fields()[2].name == "operation");

    Logger logger;
    auto context = merged->bind(logger);
    assert(context);
    assert(context->category() == "service");
    assert(context->fields().size() == 3);
}

} // namespace

int main() {
    scoped_install_and_restore();
    capture_owns_context_for_worker();
    snapshot_fields_overlay_and_bind_to_logger();
}
