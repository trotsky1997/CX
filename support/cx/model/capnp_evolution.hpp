// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema.hpp"

#include <string>
#include <vector>

namespace cx::model::capnp::schema {

enum class EvolutionKind {
    declaration_added,
    declaration_removed,
    declaration_kind_changed,
    field_added,
    field_removed,
    field_renamed,
    field_ordinal_changed,
    field_type_changed,
    field_default_changed,
    field_union_membership_changed,
    enumerator_added,
    enumerator_removed,
    enumerator_renamed,
    enumerator_ordinal_changed,
    declaration_id_changed,
    method_added,
    method_removed,
    method_signature_changed,
    generic_parameters_changed,
    interface_bases_changed,
    annotation_declaration_added,
    annotation_declaration_removed,
    annotation_declaration_changed,
    annotation_applications_changed,
    file_id_changed,
    import_metadata_changed
};

enum class Compatibility { compatible, incompatible, unknown };

struct EvolutionChange {
    EvolutionKind kind=EvolutionKind::declaration_added;
    std::string declaration;
    std::string subject;
    std::string message;
    Location old_location{};
    Location new_location{};
    bool has_old_location=false;
    bool has_new_location=false;
    Compatibility compatibility=Compatibility::unknown;
};

struct EvolutionReport {
    std::vector<EvolutionChange> changes;
    Compatibility compatibility=Compatibility::compatible;
};

// Compares explicitly parsed schema documents. Matching is by qualified
// declaration name and by field/enumerator ordinal. No imports are resolved.
EvolutionReport compare(const Document& old_document, const Document& new_document);

} // namespace cx::model::capnp::schema
