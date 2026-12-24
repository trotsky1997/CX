# Owned bounded file responses

The optional cx/api/files.hpp header, cx/api_files.hpp aggregate and
cx.api.files module add real file streaming without making the base cx.api
module depend on CoreFS. The dependency surface is cx-api plus cx-fs, using the
existing HTTP response stream and media codec.

~~~cpp
cx::api::StreamingFileOptions options;
options.content_type = "application/octet-stream";
options.chunk_bytes = 64 * 1024;
options.max_bytes = 8 * 1024 * 1024;
options.download_name = "report.bin";
auto response = cx::api::stream_file_response(selected_path, options);
~~~

The caller explicitly supplies a checked cx::Path, a CoreFS FileRef or an owned
cx::fs::File. Path/FileRef overloads open one read handle while constructing the
response; the File overload consumes the existing handle and starts at its
current cursor. The producer retains that handle, rather than reopening a path
for each chunk. The normal response holds no complete-file vector.

Content-Type must be explicitly provided and is parsed/formatted by the existing
MediaType implementation. There is no extension inference. Optional download_name
uses a restricted ASCII basename: letters, digits, internal spaces, dot,
underscore and hyphen, up to 255 bytes, excluding dot/dot-dot and edge spaces.
It rejects path separators, control characters and quoting characters, then uses
the existing ContentDisposition formatter. Unicode filename* formatting is
outside this first interface. No local source path is copied to a response header.

## Reading and budgets

StreamingFile::take(File, chunk_bytes, max_bytes) exposes the same move-only
reader independently. Its operator() returns the existing ChunkResult.
Each positive read becomes one owned chunk no larger than chunk_bytes.
transferred_bytes reports confirmed returned payload bytes; is_open and typed
file_error/secondary_close_error expose endpoint state to direct consumers.

max_bytes is a positive emitted-byte budget, not an instruction to return a
truncated prefix successfully. At an exact bound without known EOF, the reader
uses one unsent byte to distinguish actual EOF from a larger source. Actual EOF
explicitly closes the file, then returns nullopt. A larger source fails and closes
without emitting that probe byte. Values leaving no representable finite callback
budget are rejected.

CoreFS may return a confirmed read prefix and latch an error for its next read.
The adapter sends that prefix and lets the next call expose the error rather
than interpreting a short read as EOF. Zero progress without EOF is an error.
Read, close, byte-limit and endpoint count errors are sticky ProducerErrors;
typed CoreFS causes remain available on StreamingFile. Close failures remain
failures, and an error-path secondary close failure is retained.

Each nonempty callback accounts for at least one payload byte, so max_bytes+2
bounds all producer calls, including EOF/probe handling, without assuming that
every read fills a chunk. ResponseStream carries chunk and payload limits.
The HTTP server keeps its separate total wire-byte limit and socket write
timeout. File opening and reads are synchronous CoreFS operations and are not
preempted by a socket timeout.

## HTTP and lifetime behavior

The helper returns a normal 200 Response with an owned ResponseStream and no
Content-Length. The existing HTTP/1.1 writer provides chunk framing, terminal
bytes and bounded keep-alive ordering. Only successful EOF completes the message.
An error after sending begins closes the connection with an incomplete response;
it does not synthesize a successful terminator or retry the selected file.

HEAD/204/304 suppression is the existing writer's responsibility. It does not
consume the file producer, and destroying that response closes the owned handle.
Dropping an unconsumed or partially consumed response also releases the handle
through File's existing cleanup. Copies of a consuming ResponseStream share
state; create a fresh file response for each independent request.

This helper streams the remaining selected file to EOF under a cap. It does not
create a directory route, interpret request paths, infer Range or add Content-Range.
Existing CoreHTTP buffered file/range helpers keep their existing behavior.
stream_file_response_spec supplies binary string metadata for the explicitly
selected media type.

## Source integration

Implementation is header-only in support/cx/api/files.hpp, exposed separately by
api_files.hpp and support/cx/api.files.cppm. The module exports cx.api.files and
imports cx.api, cx.fs and cx.http using the repository's optional-module pattern.
MediaType and ContentDisposition use the existing HTTP media_impl.cpp.

tests/api_files.cpp constructs explicit owned temporary files and uses direct
StreamingFile calls plus actual App/TestClient. Source cases cover binary chunks,
known/exact/empty EOF, over-limit probe failure, current-cursor behavior, wrong-mode
typed read failure, preflight/header/download-name errors, early response discard,
TestClient limits and file cleanup. The test needs the normal API/TestClient
closure with CoreFS and existing HTTP media runtime; no new production cpp is
needed. examples/cx-api-files serves one explicitly selected startup file through
the ordinary runner and documents its response.

No file fixture, server, example, compiler or test runner was executed while
writing these sources.

## 显式文件路由与 Range

`add_file_route(app, route, file_ref, RangeFileOptions)` 将调用者选定且拥有路径的 FileRef 注册到普通 GET 路由，路径参数只参与路由匹配。使用现有有界 CoreHTTP 文件读取与 Range 解析，支持 200 全量响应、206 单范围响应及 Content-Range、416 范围不可满足、按 options 声明的多范围处理和清晰的 HTTP 错误。If-Range 请求采用全量响应语义，因为该 helper 没有签发表示校验器。OpenAPI 包含 200/206 binary schema、416 和实际错误状态。逐块无固定长度的下载继续由 `stream_file_response` 提供。
