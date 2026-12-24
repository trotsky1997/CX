# CPS dependency example

This small program consumes the `Foo:lib` component from a local CPS package.
The dependency is declared as an explicit object in `cx.toml`, including its
local source, package path, component, and configuration. The selected
component's interface usage supplies the include directory to the compiler;
`foo::message()` is implemented inline in the package header.

Create a compatible package in the sibling `foo` directory. Install its
header at `include/foo/foo.hpp`, and place a CPS descriptor at
`cps/Foo.cps`. The descriptor should use the standard CPS package fields
`cps_version`, `name`, `version`, `compat_version`, `version_schema`,
`default_components`, `configurations`, `platform`, and `components`. Declare
`Foo:lib` as an `interface` component with `includes: ["@prefix@/include"]`.
The `@prefix@` spelling keeps the include path relocatable when the package
directory moves. A header-only interface component needs no archive location.

The package header can be as small as:

```cpp
#pragma once
#include <string_view>

namespace foo {
inline constexpr std::string_view message() noexcept {
    return "Hello from the local CPS package";
}
}
```

A CPS package can also advertise an `archive` component by providing a
relocatable `location`, such as `@prefix@/lib/libfoo.a`, along with any
component-specific includes, definitions, or link requirements. Component
`requires` entries express dependencies on other CPS components; resolution
must include their usage requirements and report missing or incompatible
components as structured JSON errors.
