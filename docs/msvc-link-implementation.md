# MSVC link action planner

`cx::msvc::link_actions(toolchain, target)` returns an ordered JSON array of `cx-msvc-action/1` descriptors. Each action carries an executable path, discrete arguments, working directory, environment object, and deterministic input/output lists. The function only plans work; it does not invoke tools or inspect artifact existence.

Resource compiler actions are emitted first for each declared `.rc` resource. Static targets use `lib.exe`; applications and shared libraries use `link.exe`. Shared targets may name an import library, and link targets may request a PDB, debug information, exports, libraries, and library search directories. A manifest action follows the link action when requested.

The planner preserves object and library order, rejects duplicate output paths and unsafe argument text, and uses lexical path normalization. Toolchain descriptors must provide `rc` when resources are present, `lib` for static targets, and `link` for app/shared targets; manifest targets additionally require `mt`. Relative paths remain relative to the declared action directory. Library entries are plain names and are emitted as supplied.

Limitations: machine selection is currently fixed to x64. ABI and runtime compatibility are handled by the separate profile interface. The source is uncompiled and untested.