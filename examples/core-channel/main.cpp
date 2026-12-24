#include <cx/async/channel.hpp>

#include <iostream>
#include <string>
#include <thread>

int main() {
    auto channel = cx::async::make_channel<std::string>(4);
    if (!channel)
        return 1;

    auto sender = std::move(channel->sender);
    auto receiver = std::move(channel->receiver);
    std::jthread producer([sender = std::move(sender)]() mutable {
        for (std::string value : {"first", "second", "third"}) {
            if (!sender.send(value))
                return;
        }
        sender.close();
    });

    while (auto value = receiver.receive())
        std::cout << *value << '\n';
}
