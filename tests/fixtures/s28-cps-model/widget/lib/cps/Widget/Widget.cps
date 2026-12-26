{
  "cps_version": "0.15",
  "name": "Widget",
  "version": "2.3.1",
  "compat_version": "2.0.0",
  "cps_path": "@prefix@/lib/cps/Widget",
  "default_components": [
    "client"
  ],
  "configurations": [
    "Debug",
    "Release"
  ],
  "platform": {
    "kernel": "linux"
  },
  "requires": {
    "Atlas": {
      "version": "1.2.0",
      "components": [
        "headers"
      ]
    }
  },
  "description": "Task-authored CPS model, not installed library material",
  "components": {
    "client": {
      "type": "interface",
      "includes": {
        "cpp": [
          "@prefix@/include/client"
        ]
      },
      "definitions": {
        "cpp": {
          "WIDGET_CLIENT": "1"
        }
      },
      "compile_features": [
        "cxx_std_23"
      ],
      "requires": [
        ":engine@@",
        "Atlas:headers@@"
      ],
      "link_requires": [
        ":linkkit@@"
      ]
    },
    "engine": {
      "type": "archive",
      "requires": [
        "Atlas:headers@@"
      ],
      "configurations": {
        "Debug": {
          "location": "@prefix@/lib/libwidget-debug.a",
          "definitions": {
            "cpp": {
              "WIDGET_DEBUG": "1"
            }
          }
        },
        "Release": {
          "location": "@prefix@/lib/libwidget.a",
          "definitions": {
            "cpp": {
              "WIDGET_RELEASE": "1"
            }
          }
        }
      }
    },
    "linkkit": {
      "type": "archive",
      "location": "@prefix@/lib/libwidget-link.a",
      "includes": {
        "cpp": [
          "@prefix@/include/link-private"
        ]
      },
      "definitions": {
        "cpp": {
          "LINK_PRIVATE": "1"
        }
      }
    },
    "extra": {
      "type": "interface",
      "includes": {
        "cpp": [
          "@prefix@/include/unused"
        ]
      },
      "definitions": {
        "cpp": {
          "UNSELECTED": "1"
        }
      }
    }
  }
}
