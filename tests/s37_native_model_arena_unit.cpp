#include <cx/model/model_arena.hpp>

static bool ascii(cx::ByteBuffer& bytes, const char* source) noexcept {
    bytes.clear();
    for (int i = 0; i < 64; ++i) {
        if (source[i] == 0) return true;
        if (!bytes.try_append(static_cast<unsigned char>(source[i]))) return false;
    }
    return false;
}

static bool byte_is(const cx::ByteBuffer& bytes, int at, unsigned int expected) noexcept {
    unsigned int value = 777u;
    return bytes.try_read(at, value) && value == expected;
}

static bool text_is(const cx::ByteBuffer& bytes, const char* expected) noexcept {
    int i = 0;
    for (; i < bytes.size(); ++i)
        if (expected[i] == 0 || !byte_is(bytes, i, static_cast<unsigned char>(expected[i])))
            return false;
    return expected[i] == 0;
}

static bool number_case(const char* spelling, cx::ModelStatus expected, int value) noexcept {
    cx::ModelArena model;
    cx::ByteBuffer text, observed;
    cx::ModelHandle node;
    if (!ascii(text, spelling) ||
        model.add_root(cx::ModelKind::number, false, text, node) != cx::ModelStatus::ok ||
        model.number_text(node, observed) != cx::ModelStatus::ok ||
        !text_is(observed, spelling)) return false;
    int actual = 777;
    const cx::ModelStatus status = model.integer(node, actual);
    return status == expected && actual == (expected == cx::ModelStatus::ok ? value : 777);
}

static bool invalid_number(const char* spelling) noexcept {
    cx::ModelArena model;
    cx::ByteBuffer text;
    cx::ModelHandle node;
    return ascii(text, spelling) &&
        model.add_root(cx::ModelKind::number, false, text, node) == cx::ModelStatus::invalid_number &&
        model.node_count() == 0 && model.text_bytes() == 0 && !node.valid();
}

int main() {
    cx::ModelArena model;
    cx::ByteBuffer empty, key, text, out;
    cx::ModelHandle root, number, string, array, null_node, yes, numeric_child;
    if (!model.try_set_limits(8, 32, 2) ||
        model.add_root(cx::ModelKind::object, false, empty, root) != cx::ModelStatus::ok ||
        model.add_root(cx::ModelKind::array, false, empty, root) != cx::ModelStatus::root_exists ||
        model.try_set_limits(64, 512, 16)) return 1;
    if (!ascii(key, "n") || !ascii(text, "4.2e1") ||
        model.append(root, true, key, cx::ModelKind::number, false, text, number) !=
            cx::ModelStatus::ok) return 2;
    int integer = 0;
    if (model.integer(number, integer) != cx::ModelStatus::ok || integer != 42 ||
        model.number_text(number, out) != cx::ModelStatus::ok || !text_is(out, "4.2e1")) return 3;

    // Exact duplicate decoded key rejection, prior output and arena.
    cx::ModelHandle previous = number;
    if (model.append(root, true, key, cx::ModelKind::null_value, false, empty, previous) !=
            cx::ModelStatus::duplicate_key || previous.index() != number.index() ||
        model.node_count() != 2 || model.text_bytes() != 6) return 4;
    if (!ascii(key, "t")) return 5;
    text.clear();
    if (!text.try_append('A') || !text.try_append(0u) ||
        !text.try_append(0xe2u) || !text.try_append(0x82u) || !text.try_append(0xacu) ||
        model.append(root, true, key, cx::ModelKind::string, false, text, string) !=
            cx::ModelStatus::ok) return 5;
    text.clear(); key.clear();
    if (model.string(string, out) != cx::ModelStatus::ok || out.size() != 5 ||
        !byte_is(out, 1, 0u) || !byte_is(out, 4, 0xacu)) return 6;

    // Empty object key is distinct from an unkeyed array child.
    if (model.append(root, true, empty, cx::ModelKind::array, false, empty, array) !=
            cx::ModelStatus::ok ||
        model.append(array, false, empty, cx::ModelKind::null_value, false, empty, null_node) !=
            cx::ModelStatus::ok ||
        model.append(array, false, empty, cx::ModelKind::boolean, true, empty, yes) !=
            cx::ModelStatus::ok ||
        !ascii(text, "1.0e2") ||
        model.append(array, false, empty, cx::ModelKind::number, false, text, numeric_child) !=
            cx::ModelStatus::ok) return 7;
    if (model.node_count() != 7 || model.text_bytes() != 17 || model.max_depth() != 2 ||
        model.size(root, integer) != cx::ModelStatus::ok || integer != 3 ||
        model.size(array, integer) != cx::ModelStatus::ok || integer != 3) return 8;
    bool value = false;
    cx::ModelKind kind = cx::ModelKind::object;
    cx::ModelHandle found, next;
    if (model.find(root, empty, found) != cx::ModelStatus::ok || found.index() != array.index() ||
        model.key(found, out) != cx::ModelStatus::ok || !out.empty() ||
        model.first_child(array, found) != cx::ModelStatus::ok ||
        model.kind(found, kind) != cx::ModelStatus::ok || kind != cx::ModelKind::null_value ||
        model.next_sibling(found, next) != cx::ModelStatus::ok ||
        model.boolean(next, value) != cx::ModelStatus::ok || !value ||
        model.child_at(array, 2, found) != cx::ModelStatus::ok ||
        model.integer(found, integer) != cx::ModelStatus::ok || integer != 100) return 9;
    if (model.next_sibling(found, next) != cx::ModelStatus::not_found ||
        next.index() != yes.index() ||
        model.child_at(array, -1, found) != cx::ModelStatus::out_of_range ||
        model.child_at(array, 3, found) != cx::ModelStatus::out_of_range ||
        model.find(array, empty, found) != cx::ModelStatus::type_mismatch ||
        model.key(null_node, out) != cx::ModelStatus::not_found) return 10;

    cx::ByteBuffer small;
    if (!small.try_set_capacity(1) || !small.try_append(7u) ||
        model.string(string, small) != cx::ModelStatus::capacity ||
        !byte_is(small, 0, 7u) ||
        model.append(number, false, empty, cx::ModelKind::null_value, false, empty, found) !=
            cx::ModelStatus::type_mismatch) return 11;
    cx::ByteBuffer malformed;
    if (!malformed.try_append(255u) ||
        model.append(root, true, malformed, cx::ModelKind::null_value, false, empty, found) !=
            cx::ModelStatus::invalid_input ||
        !ascii(key, "bad") ||
        model.append(root, true, key, cx::ModelKind::string, false, malformed, found) !=
            cx::ModelStatus::invalid_input ||
        model.append(root, false, empty, cx::ModelKind::null_value, false, empty, found) !=
            cx::ModelStatus::invalid_input ||
        model.node_count() != 7 || model.text_bytes() != 17) return 12;

    cx::ModelWork work{};
    model.observe(work);
    if (work.added_nodes != 7u || work.text_bytes_copied != 17u ||
        work.number_checks != 2u || work.key_comparisons == 0u ||
        work.key_bytes_compared == 0u || work.utf8_checks == 0u ||
        work.saturated) return 13;

    // Explicit bounded transaction, old handles and output preserved on
    // refusal, then stale/foreign handles reject after successful commit.
    cx::ModelArena destination;
    cx::ModelHandle old, new_root, foreign;
    if (!destination.try_set_limits(1, 0, 0) ||
        destination.add_root(cx::ModelKind::null_value, false, empty, old) != cx::ModelStatus::ok ||
        destination.replace_from(model) != cx::ModelStatus::capacity ||
        destination.kind(old, kind) != cx::ModelStatus::ok || kind != cx::ModelKind::null_value ||
        destination.kind(root, kind) != cx::ModelStatus::invalid_handle) return 14;
    if (destination.reset() != cx::ModelStatus::ok ||
        !destination.try_set_limits(64, 512, 16) ||
        destination.add_root(cx::ModelKind::boolean, false, empty, old) != cx::ModelStatus::ok ||
        destination.replace_from(model) != cx::ModelStatus::ok ||
        destination.kind(old, kind) != cx::ModelStatus::invalid_handle ||
        destination.root(new_root) != cx::ModelStatus::ok ||
        destination.find(new_root, empty, foreign) != cx::ModelStatus::ok ||
        destination.size(foreign, integer) != cx::ModelStatus::ok || integer != 3 ||
        model.kind(new_root, kind) != cx::ModelStatus::invalid_handle) return 15;
    destination.observe(work);
    if (work.replacement_nodes != 7u || work.replacement_bytes != 17u ||
        destination.replace_from(destination) != cx::ModelStatus::ok ||
        model.reset() != cx::ModelStatus::ok) return 16;
    if (!ascii(key, "n") || destination.find(new_root, key, found) != cx::ModelStatus::ok ||
        destination.integer(found, integer) != cx::ModelStatus::ok || integer != 42 ||
        model.kind(root, kind) != cx::ModelStatus::invalid_handle) return 17;

    // Exact decimal mathematical integer/range distinction, no float rounding.
    if (!number_case("2147483647",cx::ModelStatus::ok,2147483647) ||
        !number_case("-2147483648",cx::ModelStatus::ok,(-2147483647-1)) ||
        !number_case("2147483648",cx::ModelStatus::out_of_range,0) ||
        !number_case("-2147483649",cx::ModelStatus::out_of_range,0) ||
        !number_case("0.01e2",cx::ModelStatus::ok,1) ||
        !number_case("1000e-3",cx::ModelStatus::ok,1) ||
        !number_case("1.20",cx::ModelStatus::type_mismatch,0) ||
        !number_case("0e999999999999999999999",cx::ModelStatus::ok,0) ||
        !number_case("1e999999999999999999999",cx::ModelStatus::out_of_range,0) ||
        !number_case("1e-99999999999999999999",cx::ModelStatus::type_mismatch,0)) return 18;
    if (!invalid_number("01") || !invalid_number("1.") || !invalid_number("1e") ||
        !invalid_number("+1") || !invalid_number("NaN") || !invalid_number("--1")) return 19;
    text.clear();
    for (int i=0; i<33; ++i) if (!text.try_append('1')) return 20;
    if (model.add_root(cx::ModelKind::number, false, text, found) != cx::ModelStatus::invalid_number ||
        model.node_count() != 0) return 20;

    // Exact depth, node and owned text budget gates.
    if (!model.try_set_limits(64,512,2) ||
        model.add_root(cx::ModelKind::array,false,empty,root) != cx::ModelStatus::ok ||
        model.append(root,false,empty,cx::ModelKind::array,false,empty,array) != cx::ModelStatus::ok ||
        model.append(array,false,empty,cx::ModelKind::array,false,empty,found) != cx::ModelStatus::ok ||
        model.append(found,false,empty,cx::ModelKind::null_value,false,empty,next) != cx::ModelStatus::capacity ||
        model.node_count()!=3 || model.max_depth()!=2) return 21;
    if (model.reset()!=cx::ModelStatus::ok || !model.try_set_limits(64,512,16) ||
        model.add_root(cx::ModelKind::array,false,empty,root)!=cx::ModelStatus::ok) return 22;
    for(int i=0;i<63;++i)
        if(model.append(root,false,empty,cx::ModelKind::null_value,false,empty,found)!=cx::ModelStatus::ok) return 22;
    if(model.node_count()!=64 ||
       model.append(root,false,empty,cx::ModelKind::null_value,false,empty,found)!=cx::ModelStatus::capacity ||
       model.child_at(root,62,found)!=cx::ModelStatus::ok || found.index()!=63) return 23;
    if(model.reset()!=cx::ModelStatus::ok ||
       model.add_root(cx::ModelKind::array,false,empty,root)!=cx::ModelStatus::ok) return 24;
    text.clear();
    for(int i=0;i<64;++i) if(!text.try_append('x')) return 24;
    for(int i=0;i<8;++i)
        if(model.append(root,false,empty,cx::ModelKind::string,false,text,found)!=cx::ModelStatus::ok) return 25;
    if(model.text_bytes()!=512 || model.node_count()!=9 ||
       model.append(root,false,empty,cx::ModelKind::string,false,text,found)!=cx::ModelStatus::capacity ||
       destination.replace_from(model)!=cx::ModelStatus::ok ||
       destination.root(new_root)!=cx::ModelStatus::ok ||
       destination.child_at(new_root,7,found)!=cx::ModelStatus::ok ||
       destination.string(found,out)!=cx::ModelStatus::ok ||
       out.size()!=64 || !byte_is(out,63,'x')) return 26;
    return 42;
}
