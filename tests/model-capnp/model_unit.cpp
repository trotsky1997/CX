// SPDX-License-Identifier: Apache-2.0
#include "unit.hpp"
#include <cx/model/capnp_model.hpp>
#include <array>
#include <optional>
#include <string>
#include <vector>
namespace cp=cx::model::capnp;
struct Child {
    std::int32_t score=7;
    std::string label="new field";
    static constexpr auto cx_capnp() {
        return cp::wire_schema({1,1},
            cp::scalar_field(0,0,cx::model::field<&Child::score>("score").range(0,100),7),
            cp::pointer_field(1,0,cx::model::field<&Child::label>("label").length(1,32)));
    }
    static constexpr auto cx_fields() { return cx_capnp().model_fields(); }
    bool operator==(const Child&) const=default;
};
enum class Color : std::uint16_t { red=0, green=1, blue=2 };
struct Record {
    std::uint64_t id=42;
    Color color=Color::green;
    bool enabled=true;
    std::string name="default";
    std::vector<std::uint32_t> values;
    std::vector<Child> children;
    std::optional<Child> optional;
    std::array<std::int16_t,3> fixed{};
    std::vector<std::string> labels;
    std::vector<bool> bits;
    std::vector<std::vector<std::uint64_t>> matrix;
    static constexpr auto cx_capnp() {
        return cp::wire_schema({2,8},
            cp::scalar_field(0,0,cx::model::field<&Record::id>("id"),std::uint64_t{42}),
            cp::scalar_field(1,64,cx::model::field<&Record::color>("color"),Color::green),
            cp::scalar_field(2,80,cx::model::field<&Record::enabled>("enabled"),true),
            cp::pointer_field(3,0,cx::model::field<&Record::name>("name").length(1,50)),
            cp::pointer_field(4,1,cx::model::field<&Record::values>("values").length(0,20)),
            cp::pointer_field(5,2,cx::model::field<&Record::children>("children")),
            cp::pointer_field(6,3,cx::model::field<&Record::optional>("optional")),
            cp::pointer_field(7,4,cx::model::field<&Record::fixed>("fixed")),
            cp::pointer_field(8,5,cx::model::field<&Record::labels>("labels")),
            cp::pointer_field(9,6,cx::model::field<&Record::bits>("bits")),
            cp::pointer_field(10,7,cx::model::field<&Record::matrix>("matrix")));
    }
    bool operator==(const Record&) const=default;
};
struct BytesModel {
    cx::Buffer data;
    static auto cx_capnp() { return cp::wire_schema({0,1},cp::pointer_field(0,0,cx::model::field<&BytesModel::data>("data"))); }
};
struct InvalidSlots {
    std::uint32_t one{},two{};
    static constexpr auto cx_capnp() {
        return cp::wire_schema({1,0},
            cp::scalar_field(0,0,cx::model::field<&InvalidSlots::one>("one")),
            cp::scalar_field(0,0,cx::model::field<&InvalidSlots::two>("two")));
    }
};
struct Narrow {
    std::uint32_t counter{};
    static constexpr auto cx_capnp() { return cp::wire_schema({1,0},cp::scalar_field(9,32,cx::model::field<&Narrow::counter>("counter"))); }
};

struct DefaultRows {
    std::vector<Child> rows{{-1,""}};
    static constexpr auto cx_capnp() { return cp::wire_schema({0,1},cp::pointer_field(0,0,cx::model::field<&DefaultRows::rows>("rows"))); }
};
struct FloatRows {
    std::vector<double> values;
    static constexpr auto cx_capnp() { return cp::wire_schema({0,1},cp::pointer_field(0,0,cx::model::field<&FloatRows::values>("values"))); }
};
int main() {
    Record value; value.id=0xfedcba9876543210ull; value.color=Color::blue; value.enabled=false;
    value.name="native"; value.values={1,2,0xffffffffu}; value.children={{1,"first"},{2,"second"}};
    value.optional=Child{99,"present"}; value.fixed={-1,0,32767}; value.labels={"a","b"};
    value.bits={true,false,true,true,false}; value.matrix={{1,2},{3},{}};
    for (bool packed:{false,true}) {
        cp::CodecOptions options; options.packed=packed; options.preferred_segment_words=3;
        auto encoded=cp::encode_model(value,options); CHECK(encoded);
        auto decoded=cp::decode_model<Record>(encoded->bytes(),options); CHECK(decoded); CHECK(*decoded==value);
    }
    // Pointer absence and zero scalar storage supply the explicitly declared defaults.
    auto older=unit::frame({{0}});
    auto defaults=cp::decode_model<Record>(older.bytes()); CHECK(defaults); CHECK(defaults->id==42);
    CHECK(defaults->color==Color::green); CHECK(defaults->enabled); CHECK(defaults->name=="default"); CHECK(!defaults->optional);
    // A newer reader sees its scalar default when the older data section is shorter.
    auto short_record=unit::frame({{0xfffffffcull}});
    auto newer=cp::decode_model<Narrow>(short_record.bytes()); CHECK(newer); CHECK(newer->counter==0);
    // Error aggregation preserves field/index paths rather than stopping at the first rule failure.
    Record invalid=value; invalid.name=""; invalid.children={{-1,""},{101,""}};
    auto failures=cp::encode_model(invalid); CHECK(!failures); CHECK(failures.error().errors.size()>=5);
    CHECK(std::get<std::string>(failures.error().errors.front().loc.front())=="name");
    cp::CodecOptions few; few.model.max_errors=1;
    auto truncated=cp::encode_model(invalid,few); CHECK(!truncated); CHECK(truncated.error().errors.size()==1); CHECK(truncated.error().truncated);
    auto bad_schema=cp::encode_model(InvalidSlots{}); CHECK(!bad_schema); CHECK(bad_schema.error().errors.size()>=2);
    // Wire errors retain field paths, segment/word coordinates and byte offsets in model diagnostics.
    auto wrong=unit::frame({{(std::uint64_t(1)<<48),std::uint64_t(1)<<32,0}});
    auto malformed=cp::decode_model<Child>(wrong.bytes()); CHECK(!malformed);
    bool wire_location=false;
    for (const auto& issue:malformed.error().errors)
        if (issue.wire) { wire_location=true; CHECK(issue.offset); CHECK(issue.wire->segment==0); CHECK(!issue.loc.empty()); }
    CHECK(wire_location); CHECK(malformed.error().json().find("wire")!=std::string::npos);
    // Data produces an owning result and survives destruction of the input owner.
    std::array bytes{std::byte{0},std::byte{255},std::byte{7}};
    BytesModel blob; blob.data=cx::Buffer::copy(bytes); auto saved=cp::encode_model(blob); CHECK(saved);
    auto loaded=cp::decode_model<BytesModel>(saved->bytes()); CHECK(loaded); saved->clear();
    CHECK(loaded->data.size()==3); CHECK(loaded->data.bytes()[1]==std::byte{255});
    // Fixed arrays reject a wire list with a different element count.
    cp::Builder mismatch; auto r=mismatch.root().init_struct({2,8}); CHECK(r); auto p=r->pointer(4); CHECK(p);
    CHECK(p->init_list(cp::ElementSize::two_bytes,2)); auto m=mismatch.finish(); CHECK(m);
    auto fixed=cp::decode_model<Record>(m->bytes()); CHECK(!fixed);
    // Existing JSON model rules remain consumable from one descriptor definition.
    auto json=cx::model::dump_json(Child{9,"json"}); CHECK(json);
    auto child=cx::model::validate_json<Child>(*json); CHECK(child); CHECK(child->score==9);

    // Missing pointer defaults still apply nested model field rules.
    auto default_rows=cp::decode_model<DefaultRows>(older.bytes()); CHECK(!default_rows);
    CHECK(default_rows.error().errors.size()>=2);
    CHECK(std::get<std::string>(default_rows.error().errors[0].loc[0])=="rows");
    FloatRows nonfinite{{std::numeric_limits<double>::infinity()}};
    CHECK(!cp::encode_model(nonfinite));
}
