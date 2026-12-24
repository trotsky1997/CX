// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/shared_mailbox.hpp>
#include <cassert>
#include <array>
#include <chrono>
using namespace std::chrono_literals;
int main(){
    const auto name="cx-shared-mailbox-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto owner=cx::ipc::SharedMailbox::create(name,64);assert(owner);
    auto peer=cx::ipc::SharedMailbox::open(name,64,1s);assert(peer);
    const std::array bytes1{std::byte{'a'}},bytes2{std::byte{'b'}};
    assert(owner->publish(bytes1,1s));
    assert(owner->publish(bytes2,1s));
    auto latest=peer->receive(1s);assert(latest&&*latest);
    assert((**latest).payload.size()==1&&(**latest).payload.bytes()[0]==std::byte{'b'});
    auto generation=(**latest).generation;
    auto absent=peer->receive(5ms);assert(absent&&!*absent);
    assert(owner->publish({},1s));
    auto empty=peer->receive(1s);assert(empty&&*empty&&(**empty).payload.empty());
    assert((**empty).generation!=generation);
}

