# MSVC CPP2 geometry example

This Windows x64 workspace contains a static C++ geometry library and a CPP2 application. The application constructs `geometry::Point` values and calls the library's distance and triangle-area functions through the C++ header and ABI.

## Requirements

- CX/CXC with the MSVC CPP2 translation and hosted CXC Strict support described by the project's `msvc_cpp2` integration.
- Visual Studio C++ x64 build tools and a Windows SDK.
- A Windows x64 environment with the CX executable available.

## Build and run

From this example workspace directory:

```powershell
cx build -p geometry-cpp2 --target windows-x64-msvc
cx run -p geometry-cpp2 --target windows-x64-msvc
```

The application computes the hypotenuse and area of a right triangle with legs 3 and 4. Its expected output is

```text
Hypotenuse: 5.00
Triangle area: 6.00
```

The application depends on the workspace package geometry. Both packages select
MSVC with an x64 host/target and the explicit C++23 preview mode. The ordinary
C++ library declares legacy safety; the CPP2 application declares Strict. Its
built-in translation and actual hosted CXC Strict precondition run before the
generated C++ reaches cl.exe. This precondition does not establish MSVC ABI or
target layout. The library produces geometry.lib, and the application links it
through the normal workspace graph. No MSVC C++29/Strict implementation is
claimed, and this source-writing task did not build or run the example.

## Unit test source

`lib/geometry.cpp` contains optional assertion-based tests under `GEOMETRY_TESTS`. Define that macro when compiling the file as a standalone test executable with assertions enabled. The normal static library build leaves the macro undefined.
