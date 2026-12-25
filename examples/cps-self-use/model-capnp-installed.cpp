// SPDX-License-Identifier: Apache-2.0
#include <cx/core/model.hpp>
#include <cx/model/capnp_model.hpp>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

struct Person {
    std::uint64_t id = 0;
    std::string name;
    std::vector<std::string> email;

    static constexpr auto cx_capnp() {
        namespace cp = cx::model::capnp;
        return cp::wire_schema({1, 2},
            cp::scalar_field(0, 0, cx::model::field<&Person::id>("id")),
            cp::pointer_field(1, 0, cx::model::field<&Person::name>("name").length(1, 80)),
            cp::pointer_field(2, 1, cx::model::field<&Person::email>("email").length(0, 8)));
    }

    static constexpr auto cx_fields() { return cx_capnp().model_fields(); }
};

int main() {
    auto name = cx::Text::from_utf8("Ada");
    if (!name) return 1;

    Person original{123, std::string(name->utf8()), {"ada@example.test", "ada@work.test"}};
    auto bytes = cx::model::capnp::encode_model(original);
    if (!bytes) {
        std::fputs(bytes.error().json().c_str(), stderr);
        return 2;
    }

    auto decoded = cx::model::capnp::decode_model<Person>(bytes->bytes());
    if (!decoded) {
        std::fputs(decoded.error().json().c_str(), stderr);
        return 3;
    }
    if (decoded->id != original.id || decoded->name != original.name ||
        decoded->email != original.email) return 4;

    auto decoded_name = cx::Text::from_utf8(decoded->name);
    if (!decoded_name || decoded_name->utf8() != name->utf8()) return 5;

    const auto wire_size = bytes->size();
    {
        auto reader = cx::model::capnp::Reader::parse(*bytes);
        if (!reader) return 6;
        auto root = reader->root().as_struct();
        if (!root || root->scalar<std::uint64_t>(0).value() != original.id) return 7;
        auto emails = root->pointer(1).as_list();
        if (!emails || emails->size() != 2 || emails->pointer(0).value().text().value() != "ada@example.test" ||
            emails->pointer(1).value().text().value() != "ada@work.test") return 8;
    }
    bytes->clear();
    if (decoded->email != original.email || decoded->name != original.name) return 9;
    std::printf("Observed installed_wire_bytes=%zu list_values=%zu owning_after_release=1\n", wire_size, decoded->email.size());
    std::printf("%llu %s (%zu unpacked bytes)\n",
                static_cast<unsigned long long>(decoded->id),
                decoded->name.c_str(), wire_size);
    return 0;
}
