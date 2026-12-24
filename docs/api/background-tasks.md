# Response-owned background tasks

`BackgroundTasks` runs a bounded collection of owned callbacks synchronously on
the response's serving thread, after that response has been completely sent.
It creates no thread, queue, worker or detached lifetime. A normal handler that
does not attach tasks retains its existing behavior.

```cpp
#include <cx/api.hpp>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>
#include <vector>

struct JobStore {
    std::mutex mutex;
    std::vector<std::string> accepted;
};
auto accepted_jobs = std::make_shared<JobStore>();
cx::api::RouteSpec route;
route.method = "POST";
route.path = "/jobs";
route.operation_id = "createJob";
auto registered = app.add(std::move(route), [accepted_jobs](const cx::api::RequestContext&) {
    cx::api::BackgroundTasks tasks({4});
    auto added = tasks.add([accepted_jobs, job = std::string("local-job")] {
        std::lock_guard lock(accepted_jobs->mutex);
        accepted_jobs->accepted.push_back(job); // Owned data; no request borrow.
    });
    if (!added) throw std::runtime_error("Unable to register background task");
    cx::http::Response response;
    response.status = 202;
    response.reason = "Accepted";
    if (!tasks.attach(response)) throw std::runtime_error("Unable to attach background tasks");
    return response;
});
```

The collection is move-only. `add` owns its callback, including move-only
captures, and rejects an empty task or a registration beyond `max_tasks`
(default 32; zero allows none). `attach(Response&)` seals registration and
transfers its completion owner to the response. It rejects a second attachment
or an existing response completion rather than replacing work. A retained
collection can still provide `report()` without keeping abandoned response
callbacks alive.

On successful delivery, tasks run once in registration order. Each exception
increments that task's failure count and subsequent tasks still run. The already
sent response and HTTP exchange outcome are not replaced by task failures.
`BackgroundTaskReport` exposes `registered`, `started`, `succeeded`, `failed` and
`status` (`pending`, `running`, `completed` or `cancelled`). It contains no private
exception strings. Running tasks cannot be interrupted; bound the work you add.
Tasks run before the same persistent connection processes its next request.

The HTTP server invokes completion only after successful header and full
buffered-body transmission, or after the complete stream including its terminal
chunk and trailers. HEAD and bodyless statuses complete after their required
headers; suppressed producers are not invoked. Success means the transport's
write operations completed, not an acknowledgment that the peer consumed the
data. Serialization, producer, budget and write failures cancel pending tasks.
Cancellation discards callbacks and releases captures without invoking them.
An abandoned response also releases its pending tasks when its last completion
owner is discarded.

The `Response::completion` member is appended after the previous fields, so
existing aggregate initializers remain valid. Response copies share a one-shot
completion: complete/cancel transitions are serialized and any later attempt is
inert. Cancellation cannot undo a callback already running. Generic CoreHTTP
users can use `ResponseCompletion::own` for one owned completion callback;
`ResponseDelivery` is the scope used by transports to cancel on early exit.
Custom transports must complete only after actual full delivery.

For an API route, App retains its real `RequestContext` and dependency scope in
the same shared completion state. They remain alive during tasks and callback
capture destruction, and are released afterward or on cancellation. Existing
stream context retention also remains in place. Capturing owned values is the
usual choice; a handler-context reference is supported only within this actual
App-managed completion lifetime. Do not retain a completion to run again from an
unrelated request, or store new asynchronous work borrowing that context.

The in-process API `TestClient` invokes the same completion only after all
buffered bytes or stream chunks and owned trailers are collected. Its error and
limit exits cancel tasks. `App::dispatch` itself does not invoke completion: an
application still owns the returned response and has not sent it yet.

`tests/api_background_tasks.cpp` contains TestClient cases for ordered tasks,
per-task failures, registration limits, streams/trailers, request-scope lifetime,
abandoned responses and actual collection failure exits.
`tests/http_response_completion.cpp` contains one-shot/cancellation and retained
capture lifetime cases, plus local loopback server source cases for buffered,
streamed, HEAD, keep-alive and failed responses. Those sources have not been
compiled or executed as part of this change.
