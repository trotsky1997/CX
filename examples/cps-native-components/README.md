# Native CPS interface package and consumer

This example installs an interface-only CPS package containing one public
header, then consumes that package from a native executable through an
explicit descriptor in a local installation prefix. The header is listed
explicitly in `native-layout.json`; the installer does not discover headers or
run a producer.

From the example directory, install the package into the prefix used by the
app descriptor:

```sh
cx cps install-package --installation native-layout.json --destination prefix
```

The layout's `sourceRoot` and public header `sourceRoot` are relative to the
layout file. Only `core/include/cx_sample.hpp` is delivered. The resulting
package descriptor is `prefix/lib/cps/cx-sample-core/cx-sample-core.cps`.

The app declares the CPS dependency with package name, exact version,
component, and an explicit descriptor path. Its descriptor resolves relative
to `app/`, so the local prefix above is selected directly rather than relying
on a machine-wide package search path.

Build the workspace consumer with the native CX CLI:

```sh
cx build --package cx-sample-app
```

The app includes the installed `cx_sample.hpp` and prints its greeting. This
example uses the normal native build and CPS dependency path; it does not
provide or claim a prebuilt binary artifact report.
