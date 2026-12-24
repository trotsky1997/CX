# Explicit local provider declarations

The normal local `catalog collect` path now shares the provider-specific parsers
with its native package metadata. Homebrew formula reports accept the current
`versions.stable` form and retain bottle rebuild/platform identity and per-platform
variation dependencies. Aliases remain explicitly labelled names of that formula;
they do not authorize a package replacement or describe historical versions.

WinGet installer variants retain architecture, scope, installer type and the
declared platform value, including the normal platform-array form. Shared package
defaults are applied before installer overrides. Multiple installers produce
distinct native record identities and their own dependency declarations, while
locale/source metadata remains available. No installer is downloaded or started.

vcpkg reports retain the selected native version scheme and independent
`port-version` revision. Invalid negative or noninteger port revisions do not
silently become revision zero. Historical `git-tree` values remain opaque source
provenance. No digest is computed or compared.

BCR `MODULE.bazel` is read as source text, never as JSON or executed Starlark.
Literal multiline `bazel_dep` declarations use the shared parser. Unsupported
expressions remain issues with their actual source positions in
`moduleDependencyIssues`; missing documents stay explicit collection errors.
These records remain metadata-only observations of the caller-supplied snapshot.
