{
  "cps_version": "0.15", "name": "CrossModules", "version": "1.0.0",
  "cps_path": "@prefix@/lib/cps/CrossModules",
  "platform": {"isa": "x86_64", "kernel": "windows", "c_runtime": "msvcrt", "cpp_runtime": "msvc"},
  "configurations": ["Debug"], "default_components": ["core"],
  "requires": {"BaseModules": {"version": "1.0.0"}},
  "components": {"core": {"type": "interface", "requires": ["BaseModules:base@@"], "configurations": {"Debug": {
    "cpp_module_metadata": {"path": "@prefix@/share/CrossModules/modules.json",
      "identity": {"target": "windows-x64-msvc", "compiler": "msvc", "toolset": "14.40.33807", "crt": "MDd", "configuration": "Debug"}}
  }}}}
}
