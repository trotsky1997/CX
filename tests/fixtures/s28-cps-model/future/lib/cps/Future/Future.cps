{
  "cps_version": "0.15",
  "name": "Future",
  "version": "1.0",
  "cps_path": "@prefix@/lib/cps/Future",
  "default_components": [
    "known"
  ],
  "components": {
    "known": {
      "type": "interface",
      "includes": {
        "cpp": [
          "@prefix@/include/future-known"
        ]
      }
    },
    "unsupported": {
      "type": "x-future",
      "x_extension_marker": "opaque"
    }
  }
}
