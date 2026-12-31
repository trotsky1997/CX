// SPDX-License-Identifier: Apache-2.0
#include <cx/json_profile.hpp>

using Json = nlohmann::json;

int main() {
    Json empty_object = Json::object();
    Json empty_array = Json::array();
    Json source = Json::object();
    source["items"] = Json::array();
    source["items"].push_back(Json::object());
    source["items"][0]["name"] = "alpha";
    source["items"][0]["rank"] = 7;
    source["flags"] = Json::array();
    source["flags"].push_back(true);
    source["flags"].push_back(false);

    Json copied = source;
    if (copied != source) return 1;
    if (empty_object == empty_array) return 2;

    Json changed_value = source;
    changed_value["items"][0]["rank"] = 8;
    if (changed_value == source) return 3;

    Json changed_element = source;
    changed_element["flags"][0] = false;
    if (changed_element == source) return 4;

    Json changed_length = source;
    changed_length["flags"].push_back(true);
    if (changed_length == source) return 5;

    Json changed_key = source;
    changed_key["other"] = changed_key["flags"];
    changed_key.erase("flags");
    if (changed_key == source) return 6;

    Json left = Json::object();
    left["first"] = 1;
    left["second"] = Json::array();
    left["second"].push_back("x");
    left["second"].push_back("y");

    Json right = Json::object();
    right["second"] = Json::array();
    right["second"].push_back("x");
    right["second"].push_back("y");
    right["first"] = 1;
    if (left != right) return 7;

    Json ordered_a = Json::array();
    ordered_a.push_back("one");
    ordered_a.push_back("two");
    Json ordered_b = Json::array();
    ordered_b.push_back("two");
    ordered_b.push_back("one");
    if (ordered_a == ordered_b) return 8;

    Json capacity_a = Json::array();
    Json capacity_b = Json::array();
    capacity_a.get_ref<Json::array_t&>().reserve(2);
    capacity_b.get_ref<Json::array_t&>().reserve(32);
    capacity_a.push_back(4);
    capacity_b.push_back(4);
    if (capacity_a != capacity_b) return 9;

    const std::string embedded("a\0b", 3);
    Json nul_a = Json::object();
    Json nul_b = Json::object();
    nul_a["text"] = embedded;
    nul_b["text"] = std::string("a\0c", 3);
    if (nul_a == nul_b) return 10;
    nul_b["text"] = embedded;
    if (nul_a != nul_b) return 11;

    if (!(ordered_a < ordered_b) || ordered_b < ordered_a || ordered_a < ordered_a) return 12;
    if (!(source < changed_value) || changed_value < source || copied < source) return 13;
    if (!(source < changed_length) || changed_length < source) return 14;
    if (!(nul_a == nul_b) || nul_a < nul_b || nul_b < nul_a) return 15;
    return 42;
}
