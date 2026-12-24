// SPDX-License-Identifier: Apache-2.0
#include "person.hpp"
#include <cstdio>
int main() {
    Person original{123,"Ada",{"ada@example.test"}};
    auto bytes=cx::model::capnp::encode_model(original);
    if (!bytes) { std::fputs(bytes.error().json().c_str(),stderr); return 1; }
    auto person=cx::model::capnp::decode_model<Person>(bytes->bytes());
    if (!person) { std::fputs(person.error().json().c_str(),stderr); return 1; }
    std::printf("%llu %s (%zu unpacked bytes)\n",static_cast<unsigned long long>(person->id),person->name.c_str(),bytes->size());
    return 0;
}
