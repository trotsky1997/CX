// SPDX-License-Identifier: Apache-2.0
module;
#include "cx/model/capnp_schema_tools.hpp"
#include "cx/model/capnp_schema_field_lookup.hpp"

export module cx.model.capnp.schema;
export import cx.model;
export import cx.model.capnp;
export namespace cx::model::capnp::schema {
using ::cx::model::capnp::schema::Document;
using ::cx::model::capnp::schema::Error;
using ::cx::model::capnp::schema::Location;
using ::cx::model::capnp::schema::Type;
using ::cx::model::capnp::schema::Field;
using ::cx::model::capnp::schema::Declaration;
using ::cx::model::capnp::schema::Kind;
using ::cx::model::capnp::schema::ParseLimits;
using ::cx::model::capnp::schema::parse;
using ::cx::model::capnp::schema::WireType;
using ::cx::model::capnp::schema::ResolvedType;
using ::cx::model::capnp::schema::DefaultValue;
using ::cx::model::capnp::schema::FieldStorage;
using ::cx::model::capnp::schema::FieldLayout;
using ::cx::model::capnp::schema::StructureLayout;
using ::cx::model::capnp::schema::EnumerationLayout;
using ::cx::model::capnp::schema::LayoutDocument;
using ::cx::model::capnp::schema::LayoutOptions;
using ::cx::model::capnp::schema::layout_document;
using ::cx::model::capnp::schema::FieldPlanStatus;
using ::cx::model::capnp::schema::FieldEvolutionEntry;
using ::cx::model::capnp::schema::StructureEvolutionPlan;
using ::cx::model::capnp::schema::FieldEvolutionPlan;
using ::cx::model::capnp::schema::plan_field_evolution;
using ::cx::model::capnp::schema::DeclarationIdentity;
using ::cx::model::capnp::schema::FieldIdentity;
using ::cx::model::capnp::schema::LookupError;
using ::cx::model::capnp::schema::FieldDescription;
using ::cx::model::capnp::schema::lookup_field;
using ::cx::model::capnp::schema::ChildDeclaration;
using ::cx::model::capnp::schema::DeclarationDescription;
using ::cx::model::capnp::schema::query_declaration;
using ::cx::model::capnp::schema::EnumeratorIdentity;
using ::cx::model::capnp::schema::EnumLookupError;
using ::cx::model::capnp::schema::EnumDescription;
using ::cx::model::capnp::schema::EnumeratorDescription;
using ::cx::model::capnp::schema::lookup_enum;
using ::cx::model::capnp::schema::lookup_enumerator;
using ::cx::model::capnp::schema::DefaultQueryErrorCode;
using ::cx::model::capnp::schema::DefaultQueryError;
using ::cx::model::capnp::schema::AbsentDefaultPolicy;
using ::cx::model::capnp::schema::NestedDefaultPolicy;
using ::cx::model::capnp::schema::UnionDefaultPolicy;
using ::cx::model::capnp::schema::DefaultQueryOptions;
using ::cx::model::capnp::schema::query_default;
using ::cx::model::capnp::schema::DependencyReferenceKind;
using ::cx::model::capnp::schema::DependencyReference;
using ::cx::model::capnp::schema::DeclarationDependencies;
using ::cx::model::capnp::schema::query_declaration_dependencies;
using ::cx::model::capnp::schema::MethodIdentity;
using ::cx::model::capnp::schema::MethodLookupError;
using ::cx::model::capnp::schema::MethodDescription;
using ::cx::model::capnp::schema::lookup_method;
}
export namespace cx::model::capnp::dynamic {
using ::cx::model::capnp::dynamic::ErrorCode;
using ::cx::model::capnp::dynamic::Error;
using ::cx::model::capnp::dynamic::Result;
using ::cx::model::capnp::dynamic::Options;
using ::cx::model::capnp::dynamic::PathElement;
using ::cx::model::capnp::dynamic::ListPathStep;
using ::cx::model::capnp::dynamic::ListStreamLimits;
using ::cx::model::capnp::dynamic::ListStreamCancelled;
using ::cx::model::capnp::dynamic::DynamicListStream;
using ::cx::model::capnp::dynamic::encode;
using ::cx::model::capnp::dynamic::decode;
using ::cx::model::capnp::dynamic::decode_path;
using ::cx::model::capnp::dynamic::list_insert;
using ::cx::model::capnp::dynamic::list_replace;
using ::cx::model::capnp::dynamic::list_erase;
using ::cx::model::capnp::dynamic::PathError;
using ::cx::model::capnp::dynamic::PathErrorCode;
using ::cx::model::capnp::dynamic::query;
using ::cx::model::capnp::dynamic::patch_union;
}
