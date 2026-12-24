# MSVC x64 DLL workspace

This workspace builds `owned-math.dll` and an app that links against its
`owned-math.lib` import library. The app declares the library as a workspace
dependency. Its explicit runtime stage selects the DLL by the app's ordinary
local PE import name and copies it into the configured runtime directory when the run step is requested.
CX adds that directory to the application's runtime search path.

Both native targets select the MSVC dynamic CRT with `runtime = "MD"`. Use
`"MT"` for a static CRT build, and keep the choice consistent across the DLL
and app.

Run the native CX workspace commands from this directory.

```text
cx build
cx run -p owned-math-app
```

The commands require an installed and initialized Microsoft C++ x64 toolset
and Windows SDK. CX does not install those external tools. Runtime staging is
explicit and applies to the run step; a standalone build does not stage the
DLL. A manifest may also use PE-artifact selection where supported, but this
example uses the direct import-name selection.
