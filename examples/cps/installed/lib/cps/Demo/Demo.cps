{
  "cps_version": "0.15",
  "name": "Demo",
  "version": "1.2.0",
  "compat_version": "1.0.0",
  "cps_path": "@prefix@/lib/cps/Demo",
  "default_components": ["headers"],
  "configurations": ["Debug", "Release"],
  "requires": {"Bar": {"version": "1.0.0"}},
  "components": {
    "headers": {
      "type": "interface",
      "includes": {"cpp": ["@prefix@/include"]},
      "compile_features": ["cxx_std_20"],
      "compile_requires": ["Bar:headers"],
      "configurations": {
        "Debug": {"definitions": {"cpp": {"DEMO_CPS_VALUE": "40", "DEMO_DEBUG": "1"}}},
        "Release": {"definitions": {"cpp": {"DEMO_CPS_VALUE": "40", "DEMO_RELEASE": "1"}}}
      }
    }
  }
}
