// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"
namespace cx::cps {
// CX vendor extension x_cx_conditional_usage. Selects ordinary component usage
// before the existing resolver traverses requires/compile/link/runtime edges.
// Does not change package, component type, configuration or artifact location.
Result<SelectedComponent> conditional_usage(const Package&,const SelectedComponent&,
                                             const ResolveOptions&);
}
