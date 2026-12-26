// SPDX-License-Identifier: Apache-2.0
#include "arguments.hpp"
#include <cassert>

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
}
