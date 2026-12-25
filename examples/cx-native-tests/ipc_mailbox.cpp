// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/mailbox.hpp>
#include <cx/ipc/message_queue.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <array>
#include <chrono>
#include <iostream>
#include <random>
#include <stop_token>
#include <string>

namespace {
using namespace cx::ipc;
using namespace std::chrono_literals;
std::string local_name() {
    std::random_device source;
    return "cx-native-mailbox-"+std::to_string(source())+"-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
}
CX_TEST("ipc_mailbox", "owning_message_and_backpressure") {
    const auto name=local_name();
    auto producer=Mailbox::create(name,MailboxRole::producer,16);CX_REQUIRE(producer);
    auto consumer=Mailbox::open(name,MailboxRole::consumer,16);CX_REQUIRE(consumer);
    const std::array<std::byte,2> payload{std::byte{0},std::byte{255}};
    CX_REQUIRE(producer->send(payload,1000ms));
    auto full=producer->send(payload,0ms);CX_CHECK(!full);
    auto received=consumer->receive(1000ms);CX_REQUIRE(received);
    CX_REQUIRE(received->size()==2);
    CX_CHECK(received->bytes()[1]==std::byte{255});
    CX_REQUIRE(producer->send({},1000ms));
    auto empty=consumer->receive(1000ms);CX_REQUIRE(empty);CX_CHECK(empty->empty());
    CX_CHECK(received->bytes()[0]==std::byte{0});
    std::stop_source stopping;stopping.request_stop();
    auto stopped=consumer->receive(1000ms,stopping.get_token());CX_CHECK(!stopped);
    std::cout << "received:" << received->size() << "," << std::to_integer<int>(received->bytes()[0])
              << "," << std::to_integer<int>(received->bytes()[1]) << ";backpressure:" << !full
              << ";empty:" << empty->size() << ";stopped:" << !stopped << ";";
}
CX_TEST("ipc_mailbox", "ordered_bounded_queue") {
    const auto name=local_name();
    auto producer=MessageQueue::create(name,MessageQueueRole::producer,2,8);CX_REQUIRE(producer);
    auto consumer=MessageQueue::open(name,MessageQueueRole::consumer,2,8);CX_REQUIRE(consumer);
    const std::array<std::byte,1> left{std::byte{1}},right{std::byte{2}};
    CX_REQUIRE(producer->send(left,1000ms));CX_REQUIRE(producer->send(right,1000ms));
    auto full=producer->send(left,0ms);CX_CHECK(!full);
    auto a=consumer->receive(1000ms);auto b=consumer->receive(1000ms);
    CX_REQUIRE(a);CX_REQUIRE(b);CX_REQUIRE(a->size()==1 && b->size()==1);CX_CHECK(a->bytes()[0]==std::byte{1});CX_CHECK(b->bytes()[0]==std::byte{2});
    auto empty=consumer->receive(0ms);CX_CHECK(!empty);
    std::cout << "queue:" << std::to_integer<int>(a->bytes()[0]) << ","
              << std::to_integer<int>(b->bytes()[0]) << ";backpressure:" << !full
              << ";empty:" << !empty << ";";
}
}
int main(int argc,char** argv){return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);}
