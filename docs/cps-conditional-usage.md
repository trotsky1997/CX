# Conditional usage in the normal CPS resolver

x_cx_conditional_usage is an explicit CX vendor extension on a selected
component. It is preserved by the ordinary CPS exporter and consumed by the
normal resolver after configuration selection, before dependency traversal.
It is not presented as a generic CPS expression language.

A component can declare:

    "x_cx_conditional_usage": [
      {
        "when": {
          "configuration": ["Debug"],
          "language": "cpp",
          "platform": {"kernel": "windows", "isa": "x86_64"}
        },
        "usage": {
          "compile_requires": [":windows@@"],
          "compile_flags": {"cpp": ["/WX"]},
          "definitions": {"*": {"MODE": "windows"}}
        }
      }
    ]

Configuration and language selectors use exact strings, arrays of exact
strings, or the explicit all-values spelling *. Missing selectors impose no
condition. Platform selection uses the existing platform_matches rules,
including supported ISA aliases and version minima; required missing target
facts are errors rather than guessed host facts. All selectors in a rule
must match.

Matched rules apply in declaration order. Ordinary list usage and requires
fields append in order, preserving meaningful repeated link operands.
Language-aware includes/embeds/compile_flags retain the existing wildcard
and language-map model. Definition names merge within each language, with
later matched definitions replacing the same name. Explicit file_sets
append and cpp_module_metadata replaces the selected request.

The supported usage keys are includes, embeds, compile_flags,
compile_features, definitions, link_flags, link_features, link_libraries,
link_languages, requires, compile_requires, link_requires, dyld_requires,
file_sets and cpp_module_metadata. A rule cannot change package identity,
component type, artifact location or selected configuration. Rules are
bounded to 256; unknown selector/usage keys and malformed rule shapes
produce errors even if a rule would not match.

The resulting SelectedComponent is passed directly into the original graph
walker and component_usage consumer. Conditional dependency edges therefore
affect the actual compile/link/runtime closure and native arguments.
Unselected dependencies are not resolved. The selected material attributes
include x_cx_conditional_matches with matched rule indices and omit the
already-consumed rule array.

The implementation and unit sources cover normal Windows/Linux resolution,
configuration/language selection, ISA aliases, same-configuration component
references, definition changes, absent unselected dependencies and rejected
unsupported fields. They have not been compiled or run.
