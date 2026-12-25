// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_capnp_annotations.hpp"
#include <cassert>
int main() {
    using namespace cx::fmt;
    const std::string source =
        R"(@0xabcdef; annotation note @0xdead (struct,field):Text;
struct Outer{$note("a # b");value @0:Text $meta.note("x");}
const names :List(Text)=["one","two"];
const number :Float64=-1e-3;)";
    const auto out=detail::format_capnp_annotations(source);
    assert(out.ok);
    assert(out.text.find(R"cx($note("a # b"))cx")!=std::string::npos);
    assert(out.text.find(R"cx($meta.note("x"))cx")!=std::string::npos);
    assert(out.text.find("-1e-3")!=std::string::npos);
    assert(out.text.find(R"cx(["one", "two"])cx")!=std::string::npos);
    assert(apply_edits(source,out.edits)==out.text);
    assert(!detail::format_capnp_annotations("struct Bad { x @0 :List(Text) = [1; }").ok);
}
