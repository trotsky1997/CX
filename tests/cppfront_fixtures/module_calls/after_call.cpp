#include "ticket.hpp"
#include <utility>
import relay.api;
int probe(Owner item) {
    (void)transfer(std::move(item), false);
    return observe(item);
}
