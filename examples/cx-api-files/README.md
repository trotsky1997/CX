# One explicitly selected streaming file

cx-api-files-example takes one explicit local UTF-8 file path as its first
argument. It registers only /download for that selected file, with an explicit
application/octet-stream content type and a fixed download.bin attachment name.
Request paths, query strings and route parameters never choose a filesystem path.

The optional cx-api-files surface owns a CoreFS File and reads 64 KiB chunks under
an 8 MiB payload budget. Normal EOF closes the file and terminates the HTTP
chunked response. A larger source fails rather than silently returning its
prefix as a complete download. An open failure becomes a path-free 404 problem
before response sending starts.

The remaining arguments use the ordinary runner's loopback host/port, worker,
timeout and --openapi options. /openapi.json and the existing docs page describe
the binary response. No directory mount, path prefix or automatic extension MIME
lookup is configured.

The example requires the optional CX API Files/CoreFS dependency surface.
This directory provides source only; the file server was not started.
