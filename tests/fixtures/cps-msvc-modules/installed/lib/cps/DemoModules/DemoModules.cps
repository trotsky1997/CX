{
  "cps_version": "0.15",
  "name": "DemoModules",
  "version": "1.0.0",
  "cps_path": "@prefix@/lib/cps/DemoModules",
  "platform": {"isa": "x86_64", "kernel": "windows", "c_runtime": "msvcrt", "cpp_runtime": "msvc"},
  "configurations": ["Debug"],
  "default_components": ["core"],
  "components": {
    "chain": {
      "type": "interface",
      "configurations": {
        "Debug": {
          "cpp_module_metadata": {
            "path": "@prefix@/share/DemoModules/modules-transitive.json",
            "identity": {"target": "windows-x64-msvc", "compiler": "msvc", "toolset": "14.40.33807", "crt": "MDd", "configuration": "Debug"}
          }
        }
      }
    },
    "core": {
      "type": "interface",
      "configurations": {
        "Debug": {
          "cpp_module_metadata": {
            "path": "@prefix@/share/DemoModules/modules.json",
            "identity": {"target": "windows-x64-msvc", "compiler": "msvc", "toolset": "14.40.33807", "crt": "MDd", "configuration": "Debug"}
          }
        }
      }
    }
  }
}
