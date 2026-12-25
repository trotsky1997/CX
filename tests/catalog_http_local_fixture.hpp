// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <filesystem>
#include <memory>
#include <string>
namespace cx_index_local {
class PublisherFixture {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    PublisherFixture();
    ~PublisherFixture();
    const std::filesystem::path& root() const;
    void publish(const std::string& snapshot,const std::string& version);
};
}
