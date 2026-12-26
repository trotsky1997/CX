{
  "cps_version": "0.15",
  "name": "Atlas",
  "version": "1.5.0",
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
    "isa": "aarch64",
    "kernel": "linux"
  },
  "components": {
    "headers": {
      "type": "interface",
      "includes": {
        "cpp": [
          "@prefix@/include/atlas-arm"
        ]
      },
      "definitions": {
        "cpp": {
          "ATLAS_SELECTED": "ARM_ID"
        }
      },
      "configurations": {
        "Debug": {
          "definitions": {
            "cpp": {
              "ATLAS_DEBUG": "ARM_ID"
            }
          }
        },
        "Release": {
          "definitions": {
            "cpp": {
              "ATLAS_RELEASE": "ARM_ID"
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
