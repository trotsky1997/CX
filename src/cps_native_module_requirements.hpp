// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_filesets.hpp"
#include "cps_modules.hpp"

#include <optional>
#include <vector>

namespace cx::cps::native_modules {

// The caller must classify each explicitly declared module file. The classifier
// is intentionally not derived from a filename, compiler executable, or suffix.
enum class FileKind { source_module, prebuilt_bmi };

struct DeclaredFile {
    FileKind kind;
    Path path;
};

struct CompilerInput {
    FileKind kind;
    Path path;
};

enum class Status { supported, unsupported_abi };

struct Requirements {
    Status status = Status::supported;
    modules::Identity identity;
    std::vector<CompilerInput> compiler_inputs;
};

// Selects module inputs for a normal CPS consumer. `file_sets` must be the
// entries returned by expand_file_sets for the selected component. `files`
// must contain only module files explicitly declared by the consumer or its
// integration layer, with their source/BMI kind supplied by that layer.
//
// Caller integration: expand the component with expand_file_sets, obtain its
// optional request with modules::request using the actual caller Identity, and
// pass that same identity, the expanded entries, and explicit module file
// declarations here. Forward compiler_inputs as receipt inputs; do not infer
// an ABI, manufacture a BMI, or execute a producer. An empty result means the
// component has no module metadata and requires no module inputs.
Result<std::optional<Requirements>> select(
    const Package&, const SelectedComponent&, const modules::Identity& caller,
    const std::vector<FileSetEntry>& file_sets,
    const std::vector<DeclaredFile>& files,
    const std::optional<string>& module_abi);

} // namespace cx::cps::native_modules
