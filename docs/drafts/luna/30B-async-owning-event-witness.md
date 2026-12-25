# AsyncSink owning delayed events

The actual submit implementation copies the owning Event before enqueuing it.
The separate child recorder blocks its first callback before reading that event.
Reuse the same caller object for a second submission, then mutate/clear its
message, category, source and fields before releasing the callback. A drain
must deliver two original records (caller event sequence 11/12); queue
admission sequences 1/2 are distinct. The native fixture asserts drain counters
and the independent Python reader parses the real two JSONL events plus
actual accepted/delivered/failed/dropped counters; it rejects caller mutation.
The condition variable, rather than sleep, establishes the delayed read.
Link against the actual matching Core, Logging and Logging Async archives;
run the Python fixture with the resulting native executable. This is only
a local CPU header-consumer ownership witness, not a public async module,
installed package, network, cancellation or full concurrent-close acceptance.
