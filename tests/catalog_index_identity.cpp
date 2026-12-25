// SPDX-License-Identifier: Apache-2.0
#include "catalog_index_identity.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
int main() {
    const Json nested={{"identity",{{"provider","p"},{"registry","r"},{"name","fmt"},{"version","1"}}}};
    const CatalogIndexIdentity exact{"p","r","fmt","1"};
    assert(catalog_index_identity(nested)==exact);
    assert(catalog_index_identity(nested,true)==CatalogIndexIdentity{});
    Json mixed=nested;mixed["provider"]="p";mixed["name"]="";
    assert(catalog_index_identity(mixed)==exact);
    const Json legacy={{"provider","p"},{"registry","r"},{"name","fmt"},{"version","1"}};
    assert(catalog_index_identity(legacy)==exact);
    mixed["registry"]="wrong";
    try{(void)catalog_index_identity(mixed);assert(false);}catch(const internal::Failure& e){assert(e.code=="catalog.index.invalid_record");}
    mixed=nested;mixed["identity"]["version"]=17;
    try{(void)catalog_index_identity(mixed);assert(false);}catch(const internal::Failure& e){assert(e.code=="catalog.index.invalid_record");}
    mixed=nested;mixed["identity"]=nullptr;
    try{(void)catalog_index_identity(mixed);assert(false);}catch(const internal::Failure& e){assert(e.code=="catalog.index.invalid_record");}
}
