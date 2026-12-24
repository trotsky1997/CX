// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "msvc_backend.hpp"

namespace cx::msvc {

// Plans the manifest-related link switches and optional mt.exe action.
// target requires kind (app or shared), output, and optionally directory,
// linkArguments, linkInputs and manifest. Paths are relative to directory.
// manifest accepts mode (link or mt), inputs and, for mt, generatedFile.
// The linker action includes the supplied linkArguments and declared linkInputs.
// The result is a cx-msvc-manifest-inputs-plan/1 object with an actions array.
Json manifest_inputs_plan(const Json& toolchain, const Json& target);

} // namespace cx::msvc
