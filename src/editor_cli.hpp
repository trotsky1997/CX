// SPDX-License-Identifier: Apache-2.0
#pragma once
// The actual editor command routes need only the caller's existing Options.
// Keep session state, semantic cache and wire types in their owning headers.
namespace cx {
struct Options;
namespace editor {
int command(const Options&);
int cxlsp(const Options&);
}
}
