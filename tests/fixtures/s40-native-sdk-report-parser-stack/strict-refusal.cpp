// SPDX-License-Identifier: Apache-2.0
#include <cx/json_profile.hpp>
#include <vector>
#include <set>
#include <string>
#include <string_view>
int main(){
    using Json=nlohmann::json;
    bool duplicate=false;
    std::vector<std::set<std::string>> members;
    auto callback=[&](int,Json::parse_event_t event,Json& value){
        if(event==Json::parse_event_t::object_start)members.push_back(std::set<std::string>{});
        if(event==Json::parse_event_t::key&&!members.back().insert(value.get<std::string>()).second)duplicate=true;
        if(event==Json::parse_event_t::object_end)members.pop_back();
        return true;
    };
    const auto report=Json::parse(std::string_view("{}"),callback,false);
    return duplicate||!report.is_object();
}
