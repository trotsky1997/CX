#pragma once
#include <memory>

using Marker = std::shared_ptr<int>;
struct Ticket {
    int value;
    Marker marker;
};

using Owner = std::unique_ptr<Ticket>;
inline Marker trace() { return std::make_shared<int>(42); }
inline Owner acquire(const Marker& marker) { return std::make_unique<Ticket>(*marker, marker); }
inline int active(const Marker& marker) { return int(marker.use_count()) - 1; }
inline int observe(const Owner& item) { return item ? item->value : -1; }
