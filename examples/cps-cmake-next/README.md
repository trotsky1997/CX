# CMake CPS interoperation (CMake 4.3+)

This source-only example defines the `Hello` interface target and exports its
installed usage requirements as a CPS package. The install include path is
relative to the package prefix, so the descriptor remains relocatable. CMake's
`install(PACKAGE_INFO)` writes package metadata alongside the installed export;
`DEFAULT_TARGETS` names the exported target offered when a consumer selects the
package without naming a component.

Future usage, after installing this example to a prefix, is to configure a CX
project with an explicit descriptor path and component selection:

```toml
[dependencies]
hello = { cps = 'Hello', descriptor = '/chosen/prefix/lib/cps/Hello.cps', components = ['Hello'] }
```

The descriptor path above is intentionally explicit: CX need not discover a
package through a search path. Its selected component is `Hello`, matching the
default exported target. This document records usage only; it does not invoke
configuration, installation, or builds.
