# `cx::app` environment access

`<cx/app/environment.hpp>` declares synchronous process-environment access:

```cpp
Result<std::optional<Text>, EnvironmentError> env(TextView name, EnvReadOptions options = {});
Result<void, EnvironmentError> set_env(TextView name, TextView value);
Result<void, EnvironmentError> unset_env(TextView name);
```

`EnvReadOptions::max_bytes` defaults to 1 MiB and bounds a returned value before
allocation. A disengaged optional means missing; an engaged empty `Text` means
present with an empty value. POSIX bytes are copied and validated as strict
UTF-8; invalid data reports the first invalid byte offset. Windows uses the
wide environment APIs and strict UTF-8/scalar conversion, with bounded retries
when a value changes between sizing and retrieval.

Names cannot be empty, contain `=`, or contain NUL. Values cannot contain NUL.
Errors retain a stable code, operation, byte offset (when applicable), and
native error code without retaining caller text or environment contents.
Standard allocation exceptions follow Core behavior; these `Result` values do
not convert allocation failures.

Environment reads and writes must be serialized by the caller against every
other environment reader and writer, including code outside cx. An internal
mutex cannot coordinate with external `getenv`, `setenv`, or platform calls.

The native implementation is in `environment_native.ipp`, emitted by
`environment_native.cpp`. A module integration should include the `.ipp` in
its implementation partition and provide `<cstdint>`, `<expected>`,
`<string>`, `<string_view>`, `<vector>`, plus the selected platform headers
(`windows.h`, or `cerrno`, `cstdlib`, `cstring`). Include the public header
with `CX_APP_BUILDING_MODULE` defined in the module unit.
