// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_dap_source_mapping.hpp"
#include <cassert>
#include <string>
#include <vector>

using namespace cx;
using namespace cx::editor;
using namespace cx::debug;

int main() {
    DebugMaterials materials;
    MaterialLine a, b, c;
    a.source = "/build/src/main.cpp";
    b.source = "/build/src/generated/a.cpp";
    c.source = "/build/src2/other.cpp";
    materials.lines = {b, a, a, c};
    const std::vector<DapSourcePathMapping> rules = {
        {"/build", "C:/work"},
        {"/build/src/generated", "D:/generated"}
    };
    DapSourceMapping mapping(materials, rules);
    assert(mapping.configuration_error() == SourceMappingError::none);
    auto main_source = mapping.from_source("\\build\\src\\.\\main.cpp");
    assert(main_source && main_source.source->local_path == "C:/work/src/main.cpp");
    auto generated = mapping.from_source(b.source);
    assert(generated && generated.source->local_path == "D:/generated/a.cpp");
    const auto reference = generated.source->source_reference;
    assert(reference > 0 && reference != main_source.source->source_reference);
    assert(mapping.from_source({}, reference).source->source_path == b.source);
    assert(mapping.from_source(a.source, reference).error == SourceMappingError::reference_mismatch);
    assert(mapping.from_source({}, -1).error == SourceMappingError::unknown_reference);
    assert(mapping.from_source({}, 999).error == SourceMappingError::unknown_reference);
    assert(mapping.from_source("/build/src/missing.cpp").error == SourceMappingError::unknown_source);
    assert(mapping.from_source("/build/../secret").error == SourceMappingError::invalid_path);
    assert(mapping.from_local("D:\\generated\\a.cpp").source->source_reference == reference);
    assert(mapping.from_local("C:/work/src/generated/a.cpp").error == SourceMappingError::unmapped_local);
    assert(mapping.from_local("C:/workshop/src/main.cpp").error == SourceMappingError::unmapped_local);
    assert(mapping.from_local("D:/generated/../a.cpp").error == SourceMappingError::invalid_path);

    materials.lines = {c, a, b};
    DapSourceMapping reordered(materials, rules);
    assert(reordered.from_source(b.source).source->source_reference == reference);
    DapSourceMapping duplicate(materials, {{"/build", "C:/a"}, {"/build/.", "C:/b"}});
    assert(duplicate.configuration_error() == SourceMappingError::duplicate_prefix);
    DapSourceMapping invalid(materials, {{"/build/..", "C:/a"}});
    assert(invalid.from_source(a.source).error == SourceMappingError::invalid_path);
    DapSourceMapping unmapped(materials, {{"/build/src", "C:/src"}});
    assert(unmapped.from_source(c.source).error == SourceMappingError::unmapped_source);
    DapSourceMapping ambiguous(materials, {{"/build/src", "C:/same"},
                                          {"/build/src2", "C:/same"}});
    assert(ambiguous.from_local("C:/same/main.cpp").error == SourceMappingError::ambiguous_mapping);

    MaterialLine alias;
    alias.source = "/build/src/./main.cpp";
    materials.lines.push_back(alias);
    DapSourceMapping collision(materials, rules);
    assert(collision.configuration_error() == SourceMappingError::ambiguous_mapping);

    LineTable table;
    LineRecord record;
    record.module = "owned";
    record.source_path = "/build/src/main.cpp";
    record.length = 1;
    record.line = 1;
    record.column = 1;
    assert(table.add(record));
    DapSourceMapping from_table(table, rules);
    assert(from_table.from_source(record.source_path));
    assert(from_table.from_source(b.source).error == SourceMappingError::unknown_source);
    return 0;
}
