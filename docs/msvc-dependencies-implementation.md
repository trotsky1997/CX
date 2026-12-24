# MSVC source dependency reader

`cx::msvc::source_dependencies(file, directory)` reads an MSVC `/sourceDependencies` JSON file without invoking the compiler. The file is capped at 16 MiB. Relative source, include, and BMI paths are interpreted relative to `directory` and lexically normalized to absolute paths.

The reader accepts a top-level object with `Version` and `Data`, where `Data` is one source object or a non-empty array of source objects. A record requires `Source`. `Includes`, `ImportedModules`, and `ImportedHeaderUnits` are optional and default to empty arrays. Include entries may be path strings or objects with a `Path` string. Module entries require `Name` and `BMI`; header unit entries require `Header` and `BMI`.

The return object has `format: "cx-msvc-dependencies/1"`, the original `version`, normalized aggregate `source`, `includes`, `modules`, and `headerUnits`, plus `records` for per-source details. A single source is returned as a string; multiple sources are returned as an array. Module and header unit observations contain a `name` and normalized `bmi`. Duplicates are removed in first-seen order. Unknown top-level fields are preserved under `unsupportedFields` and `producer`; unknown per-record fields are preserved in each record's `unsupportedFields`.

Malformed JSON, missing required fields, unsupported `Data` shapes, and wrong field types fail with specific `msvc_dependencies_*` error codes and field-oriented messages. The result reports only observations present in the dependency JSON; it does not assert that the data is complete. No hashes are computed and no object binaries are inspected.

The source has not been compiled or tested.