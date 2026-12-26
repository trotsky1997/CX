{
  "cps_version": "0.15",
  "name": "Atlas",
  "version": "1.4.0",
  "compat_version": "1.0.0",
  "cps_path": "@prefix@/lib/cps/Atlas",
  "default_components": [
    "headers"
  ],
  "configurations": [
    "Debug",
    "Release"
  ],
  "platform": {
    "isa": "x86_64",
    "kernel": "linux"
  },
  "components": {
    "headers": {
      "type": "interface",
      "includes": {
        "cpp": [
          "@prefix@/include/atlas-x64"
        ]
      },
      "definitions": {
        "cpp": {
          "ATLAS_SELECTED": "X64_ID"
        }
      },
      "configurations": {
        "Debug": {
          "definitions": {
            "cpp": {
              "ATLAS_DEBUG": "X64_ID"
            }
          }
        },
        "Release": {
          "definitions": {
            "cpp": {
              "ATLAS_RELEASE": "X64_ID"
            }
          }
        }
      }
    },
    "unused": {
      "type": "interface",
      "includes": {
        "cpp": [
          "@prefix@/include/atlas-unused"
        ]
      }
    }
  }
}
