// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "catalog_collect.hpp"
namespace cx::upstream_native {
// Opt-in adapters on the ordinary local collect command. Provider coordinates
// retain the registry's canonical provider, rather than using an adapter name.
string catalog_adapter_provider(const string& adapter);
CollectionResult collect_catalog_adapter(const string& adapter, const CollectionInput&, const Json& options, const Bounds& = {});
}
