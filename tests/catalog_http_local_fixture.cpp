// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_local_fixture.hpp"
#include "catalog_local_publication.hpp"
namespace cx_index_local {
using namespace cx;
using namespace cx::upstream_native;
struct PublisherFixture::Impl {
    Temp arena;
    Path root=arena.dir/"publication";
};
PublisherFixture::PublisherFixture():impl_(std::make_unique<Impl>()){}
PublisherFixture::~PublisherFixture()=default;
const std::filesystem::path& PublisherFixture::root() const{return impl_->root;}
void PublisherFixture::publish(const string& snapshot,const string& version){
    const auto file=impl_->arena.dir/(snapshot+".json");
    Json identity={{"provider","p"},{"registry","r"},{"name","alpha"},{"version",version},{"revision",nullptr},{"variant",Json::object()}};
    Json record={{"format","cx-upstream-record/1"},{"id","p-alpha-"+version},{"identity",identity},
                 {"capability","metadata-only"},{"package",{{"format","cx-package/1"},{"provider","p"},
                    {"registry","r"},{"name","alpha"},{"version",version},{"dependencies",Json::array()}}}};
    write(file,Json{{"format","cx-catalog-view/1"},{"manifest",{{"snapshotId","fixture-input"}}},
                    {"coverage",{{"status","partial"}}},{"records",Json::array({record})}}.dump());
    publish_catalog_local({file},impl_->root,snapshot);
}
}
