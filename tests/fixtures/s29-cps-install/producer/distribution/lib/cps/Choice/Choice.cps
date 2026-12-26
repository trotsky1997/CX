{
  "cps_version": "0.15",
  "name": "Choice",
  "version": "1.0.0",
  "compat_version": "1.0.0",
  "cps_path": "@prefix@/lib/cps/Choice",
  "platform": {
    "isa": "x86_64",
    "kernel": "linux"
  },
  "configurations": [
    "Release"
  ],
  "default_components": [
    "api"
  ],
  "components": {
    "api": {
      "type": "archive",
      "location": "@prefix@/lib/libchoice.a",
      "requires": [
        ":headers@@"
      ]
    },
    "headers": {
      "type": "interface",
      "includes": {
        "cpp": [
          "@prefix@/include"
        ]
      },
      "file_sets": [
        {
          "type": "includes",
          "root": "@prefix@/include",
          "files": [
            "choice/choose.hpp"
          ]
        }
      ]
    },
    "extra": {
      "type": "interface",
      "includes": {
        "cpp": [
          "@prefix@/private/include"
        ]
      },
      "file_sets": [
        {
          "type": "includes",
          "root": "@prefix@/private/include",
          "files": [
            "choice/private.hpp"
          ]
        }
      ]
    }
  }
}
