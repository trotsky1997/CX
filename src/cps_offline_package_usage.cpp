// SPDX-License-Identifier: Apache-2.0
#include "cps_offline_package_usage.hpp"
#include <set>
namespace cx::cps {
Result<Resolution> offline_package_usage(const std::vector<Path>& descriptors,
    const Strings& requested,const ResolveOptions& options) {
    const auto fail=[](string message,const Path& source=Path{})->Result<Resolution> {
        return std::unexpected(Error{"cps-offline-usage",std::move(message),source});
    };
    if(descriptors.empty() || descriptors.size()>options.limits.max_packages || requested.empty())
        return fail("Offline usage needs a bounded complete descriptor set and explicit requested components");
    std::vector<Package> packages;
    std::set<Path> paths;
    for(const auto& descriptor:descriptors) {
        if(!descriptor.is_absolute() || u8(descriptor).find("://")!=string::npos)
            return fail("Offline descriptors must be explicit absolute local paths",descriptor);
        const auto selected=descriptor.lexically_normal();
        if(!paths.insert(selected).second) continue;
        auto package=load_package(selected,options.limits);
        if(!package) return std::unexpected(package.error());
        packages.push_back(std::move(*package));
    }
    return resolve(packages,requested,options);
}
}
