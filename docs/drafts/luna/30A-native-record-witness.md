# Actual FilteredSink JSONL record witness

The existing 30A source-marker probe checks fixture text only. This separate
header-consumer test uses the actual FilteredSink, Logger and formatter
implementation, with one recording child sink. The accepted warning contains
quotes; an info severity and an unmatched category must not reach the child.
An explicit flush propagates. Native counters report one emitted, two filtered,
one child attempt and one flush. An independent Python reader parses the actual
JSONL event and counter lines, requiring the exact message/category and absent
negative messages. Run the C++ source against the real matching Core, Regex,
Logging and Logging Filter archives, then pass its real executable to
tests/luna_30a_logging_native_record.py. This is a CPU-only header-consumer
scope, not installed package/named module/async/file-sink acceptance.
