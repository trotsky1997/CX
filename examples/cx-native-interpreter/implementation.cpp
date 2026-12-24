// SPDX-License-Identifier: Apache-2.0

namespace {

bool valid_quantity(int quantity) {
    return quantity >= 1 && quantity <= 1000;
}

class Stock {
    int available_;

public:
    explicit Stock(int available) : available_(available) {}

    bool reserve(int quantity) {
        if (!valid_quantity(quantity) || quantity > available_) return false;
        available_ -= quantity;
        return true;
    }

    void release(int quantity) {
        available_ += quantity;
    }

    int available() const {
        return available_;
    }
};

// A reservation releases its stock on scope exit unless committed.
// The referenced Stock must outlive the reservation.
class Reservation {
    Stock& stock_;
    int held_;

public:
    explicit Reservation(Stock& stock) : stock_(stock), held_(0) {}
    Reservation(const Reservation&) = delete;
    Reservation& operator=(const Reservation&) = delete;

    ~Reservation() {
        if (held_ != 0) stock_.release(held_);
    }

    bool acquire(int quantity) {
        if (!stock_.reserve(quantity)) return false;
        held_ += quantity;
        return true;
    }

    void commit() {
        held_ = 0;
    }
};

} // namespace

// Returns the total in cents, or -1 for an invalid quantity.
int order_total(int quantity, bool express) {
    if (!valid_quantity(quantity)) return -1;
    const int unit_price = quantity >= 10 ? 1050 : 1200;
    const int shipping = express ? 1750 : 300;
    return quantity * unit_price + shipping;
}

// Both orders must fit. Returns remaining stock or -1 on failure.
int fulfill_pair(int stock, int first_quantity, int second_quantity) {
    if (stock < 0) return -1;
    Stock inventory(stock);
    Reservation reservation(inventory);
    if (!reservation.acquire(first_quantity)) return -1;
    if (!reservation.acquire(second_quantity)) return -1;
    reservation.commit();
    return inventory.available();
}
