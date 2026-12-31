// SPDX-License-Identifier: Apache-2.0
#include "arguments.hpp"
#include <cassert>
#include <limits>
#include <type_traits>

int main() {
    cx::Path root;
    unsigned int index = 0;
    cx::cli::Command command("generate", "Generate");
    command.option("--root", root);
    command.option("--index", index)->between(1, 50);
    assert(command.parse({"cx", "generate", "--root", "some path", "--index=27"}));
    assert(cx::u8(root) == "some path" && index == 27);
    int offset=0;cx::cli::Command bounds("debug","Debug");bounds.option("--offset",offset)->nonnegative();
    try{(void)bounds.parse({"cx","debug","--offset=-1"});assert(false);}catch(const cx::cli::Invalid& e){assert(e.status==105);}
    cx::cli::Command invalid("debug", "Debug");
    invalid.option("--index", index)->between(0, 5);
    try { (void)invalid.parse({"cx", "debug", "--index", "6"}); assert(false); }
    catch (const cx::cli::Invalid& error) { assert(error.status == 105); }

    // The actual CXTSP member can be a distinct type even when both counts
    // are 64-bit. Only the matching live lvalue may be written through a tag.
    using D = cx::cli::CliDestination;
    static_assert(!std::is_constructible_v<D, const std::size_t&>);
    static_assert(!std::is_constructible_v<D, std::size_t&&>);
    static_assert(!std::is_constructible_v<D, float&>);
    cx::Options options;
    auto& readers = options.protocol_read_only_connections;
    cx::cli::Command tsp("tsp", "TSP");
    auto* connections = tsp.option("--read-only-connections", readers);
    assert(connections->type() == "UINT");
    const auto& binding = connections->destination;
    if constexpr (std::is_same_v<std::size_t, std::uint64_t>) {
        assert(binding.kind() == D::Kind::unsigned64 && !binding.as_size());
    } else if constexpr (std::is_same_v<std::size_t, unsigned int>) {
        assert(binding.kind() == D::Kind::unsigned_int && !binding.as_size());
    } else {
        assert(binding.kind() == D::Kind::size && binding.as_size() == &readers);
        assert(!binding.as_uint64() && !binding.as_uint());
    }
    const auto max_count = std::to_string(std::numeric_limits<std::size_t>::max());
    assert(tsp.parse({"cx", "tsp", "--read-only-connections", max_count}));
    assert(readers == std::numeric_limits<std::size_t>::max());
    auto reject_count = [&](const cx::string& input) {
        const auto previous = readers;
        try { connections->assign(input); assert(false); }
        catch (const cx::cli::Invalid& e) { assert(e.status == 105); }
        assert(readers == previous);
    };
    reject_count(max_count + "0");
    reject_count("-1");
    reject_count("1x");
    connections->positive();
    reject_count("0");
    connections->between(1, 64);
    reject_count(max_count);
    reject_count("65");
    connections->assign("+64");
    assert(readers == 64);
    connections->between(-2, 1);
    connections->assign("0");
    assert(readers == 0);
    connections->between(-5, -1);
    reject_count("0");

    // Actual registration owners keep Field and Command addresses stable.
    cx::cli::Catalog catalog("");
    auto* first_command=catalog.command("first","First");
    bool prerequisite=false, tail_flag=false;
    auto* first=first_command->flag("--prerequisite",prerequisite);
    int filler=0;
    for(int i=0;i!=48;++i)
        first_command->option("--field"+std::to_string(i),filler);
    auto* last=first_command->flag("--tail",tail_flag)->needs(first);
    for(int i=0;i!=32;++i)
        catalog.command("command"+std::to_string(i),"Additional command");
    assert(&catalog.selected("first")==first_command && catalog.commands.size()==33);
    assert(first_command->fields.size()==51 &&
           first_command->find("--prerequisite")==first &&
           first_command->find("--tail")==last && last->prerequisites.size()==1 &&
           last->prerequisites[0]==first);
    size_t n=0;
    for(const auto& c:catalog.commands) {
        if(n==0) assert(&c==first_command && c.name=="first");
        else assert(c.name=="command"+std::to_string(n-1));
        ++n;
    }
    assert(n==33);
    n=0;
    for(const auto& f:first_command->fields) {
        if(n==0)assert(f.name=="--help");
        else if(n==1)assert(&f==first);
        else if(n==50)assert(&f==last);
        else assert(f.name=="--field"+std::to_string(n-2));
        ++n;
    }
    assert(n==51);
    try { first_command->option("",filler);assert(false); }
    catch(const std::logic_error&) {}
    assert(first_command->fields.size()==51 && first_command->find("--tail")==last);
    auto* recovered=first_command->option("--recovered",filler);
    assert(first_command->fields.size()==52 && first_command->find("--recovered")==recovered);
    const cx::cli::Field* recovered_tail=nullptr;
    for(const auto& f:first_command->fields)recovered_tail=&f;
    assert(recovered_tail==recovered);
    try { (void)first_command->parse({"cx","first","--tail"});assert(false); }
    catch(const cx::cli::Invalid& e) { assert(e.status==107); }

    // Actual eight typed CLI destination bindings, including distinct Path.
    bool bool_value=true;cx::string txt;cx::Strings texts;
    int signed_value=0;unsigned int unsigned_value=0;std::uint64_t wide=0;
    double real=0;cx::Path path_value;
    cx::cli::Command typed("typed","Typed");
    typed.flag("--bool",bool_value);typed.option("--text",txt);typed.option("--list",texts)->split(',');
    auto* signed_field=typed.option("--int",signed_value);
    auto* uint_field=typed.option("--uint",unsigned_value);
    auto* wide_field=typed.option("--wide",wide);
    auto* real_field=typed.option("--real",real);
    auto* path_field=typed.option("--path",path_value);
    assert(typed.find("--help")->flag() && typed.find("--help")->type()=="flag");
    assert(signed_field->type()=="INT" && uint_field->type()=="UINT" &&
           wide_field->type()=="UINT" && real_field->type()=="FLOAT" && path_field->type()=="TEXT");
    assert(typed.parse({"cx","typed","--bool=false","--text=hello","--list=a,b",
           "--int=-19","--uint=28","--wide=4294967297","--real=1.25","--path=some path"}));
    assert(!bool_value && txt=="hello" && texts==cx::Strings({"a","b"}) && signed_value==-19 &&
           unsigned_value==28 && wide==4294967297ull && real==1.25 && cx::u8(path_value)=="some path");
    auto check_invalid=[&](auto& value,const cx::string& input,int expected) {
        cx::cli::Command cmd("bad","Bad");cmd.option("--bad",value);
        try {(void)cmd.parse({"cx","bad","--bad="+input});assert(false);}
        catch(const cx::cli::Invalid& e){assert(e.status==expected);}
    };
    check_invalid(bool_value,"not-bool",104);
    check_invalid(signed_value,"not-int",104);
    check_invalid(unsigned_value,"-1",105);
    check_invalid(wide,"18446744073709551616",105);
    check_invalid(real,"nan",105);
    assert(!bool_value && signed_value==-19 && unsigned_value==28 && wide==4294967297ull && real==1.25);
    cx::cli::Command bad_list("bad-list","Bad list");cx::Strings empty_list;
    bad_list.option("--bad",empty_list)->split(',');
    try {(void)bad_list.parse({"cx","bad-list","--bad=,a"});assert(false);}
    catch(const cx::cli::Invalid& e){assert(e.status==105);}
    assert(empty_list.empty());
}
