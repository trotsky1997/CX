// SPDX-License-Identifier: Apache-2.0
#include <cx/async/cancel.hpp>

#include <chrono>
#include <iostream>

int main() {
    using namespace std::chrono_literals;
    cx::async::StopSource source;
    const cx::async::Cancellation cancellation{source.token(), cx::async::Deadline::after(1s)};

    // A synchronous adapter checks at a natural interruption point.
    if (cancellation.token.stop_requested() || cancellation.deadline.expired())
        return 1;

    source.request_stop(cx::async::StopReason::requested);
    std::cout << "stop requested: " << cancellation.token.stop_requested() << '\n';
    return 0;
}
