# Bounded native multipart input

The ordinary cx-api runner serves a small HTML multipart form at / and handles
POST /upload with add_multipart. It accepts one required title, up to eight
repeated tags and one uploaded file with a 1 MiB file limit and 2 MiB encoded-body
limit. The response reports text fields and explicit file metadata.

Uploaded bytes are owned memory. The original filename is metadata only and no
filesystem operation is performed. No directory route or automatic storage path
is selected. Caller applications can explicitly decide their own storage policy
after consuming the owned input.

The registered schema describes multipart/form-data, required text/file fields,
the tag array and 400/413/415/422 problem responses. Existing runner flags and
--openapi use the normal service/documentation path.

Only source is supplied; this upload service and its fixtures were not run.
