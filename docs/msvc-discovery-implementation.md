# MSVC discovery implementation

`cx::msvc::discover(root, request)` performs read-only filesystem discovery and returns a `cx-msvc-toolchain/1` descriptor. It does not invoke Visual Studio tooling, modify process environment variables, or execute a compiler.

The request can select `toolsetRoot`, `installationRoot`, `sdkRoot`, `toolsetVersion`, `sdkVersion`, `host`, `target`, `inheritPath`, and an explicitly declared `cxx23Preview` capability. Toolset versions are compared by numeric components, so `14.40` sorts after `14.9`. The result includes absolute tool paths, include and library directories, and a derived child environment. The supplied PATH string wins; otherwise the current process PATH is read safely and included without modification.

Installation fallback checks `VCToolsInstallDir`, `VSINSTALLDIR`, and bounded directory levels below the standard Microsoft Visual Studio locations. SDK fallback checks `WindowsSdkDir` and the standard Windows Kits 10 location. SDK resource compiler and manifest tool paths are included when present; the discovery result does not claim they exist when absent. C++23 preview support defaults to false and is enabled only by the explicit request flag.

The source has not been compiled or tested.