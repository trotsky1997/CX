# S40 CP31 actual Linux path byte conversion

Actual src/path_conversion.cpp previously allocated and converted
through a char8_t string solely to recover the Linux char path
bytes (the selected SDK owns only real std::string, not a fake
std::u8string). Linux native path conversion uses direct counted
std::string input and generic_string output. The actual CX
embedded-NUL refusal stays. Non-Linux encoding branch remains
explicit. The finite CXC path implementation owns lexical and
physical operations, not a parallel CX implementation.
Separate actual targeted maintenance gate links original changed
path_conversion.cpp plus fixture for repeated separators,
non-ASCII bytes, high byte and embedded-NUL refusal.
No full CX rebuild/PCH or bootstrap claim. Evidence pending.

Actual targeted original src/path_conversion.cpp + independent
fixture maintenance compile/link 5.217858554 s rc0, physical
executable 186424 B; target42 .007033486 s. Raw
linux-path-conversion-maintenance compile-link.json/target.json.
Actual normal repeated separator generic path, non-ASCII and raw
high-byte Linux paths, and embedded-NUL Failure passed. No prior
PCH/full CX maintenance repeated. Native selected path separate.
