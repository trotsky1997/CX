{
  "cps_version": "0.15",
  "name": "Leaf",
  "version": "3.2.0",
  "compat_version": "3.0.0",
  "cps_path": "@prefix@/lib/cps/Leaf",
  "default_components": [
    "feature",
    "headers"
  ],
  "components": {
    "feature": {
      "type": "symbolic"
    },
    "headers": {
      "type": "interface",
      "includes": {
        "cpp": [
          "@prefix@/include/leaf"
        ]
      },
      "definitions": {
        "cpp": {
          "LEAF": "1"
        }
      }
    }
  }
}
