#include "ticket.hpp"
#include <utility>
import relay.api;
int probe(Owner item) {
    try {
        (void)transfer(std::move(item), true);
        return 1;
    } catch (int code) {
        if (code != 42) return 2;
    }
    return observe(item);
}
